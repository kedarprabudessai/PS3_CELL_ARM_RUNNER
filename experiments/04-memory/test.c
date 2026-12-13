#include <vulkan/vulkan_core.h>
typedef unsigned U;
typedef unsigned long L;
typedef float V __attribute__((vector_size(16)));
typedef U W __attribute__((vector_size(16)));
#include "shader.h"
extern int printf(const char*,...),fflush(void*),clock_gettime(int,L*);
extern void _exit(int),*memcpy(void*,const void*,L);
extern int pthread_create(L*,void*,void*(*)(void*),void*),pthread_join(L,void**);
extern int pthread_barrier_init(void*,void*,U),pthread_barrier_wait(void*);
#define REQ(x) do{int err=(x);if(err){printf("error line %d code %d\n",__LINE__,err);fflush(0);_exit(1);}}while(0)
static L now(){L a[2];REQ(clock_gettime(1,a));return a[0]*1000000000+a[1];}
#define N 98304
static V input[N],output[N],ref[N],local[N],*mapped;
static U size,job,endjob,copyback;
static L barrier[16],th[6];
static void waitall(){pthread_barrier_wait(barrier);}
static inline V transform(V a){return __builtin_shufflevector(a,a,1,2,3,0)*0.5f+__builtin_shufflevector(a,a,3,0,1,2)*0.25f+(V){.125f,-.25f,.5f,.125f};}
static void compute(V *p,U n,U op){
 if(op==3){for(U i=0;i<n;i+=4){V a=p[i],b=p[i+1],c=p[i+2],d=p[i+3];for(U j=i;j<i+4;j++){V r=p[j];p[j]=a*r[0]+b*r[1]+c*r[2]+d*r[3];}}return;}
 for(U i=0;i<n;i++){
 V a=p[i];
 if(op==0){W u=(W)a;for(U j=0;j<128;j++){u+=(W){1,3,5,7};u=((u<<7)|(u>>25))^(W){0x98765432,0xabcd4321,0x12345678,0x87654321};}a=(V)u;}
 if(op==1)a=transform(a);
 if(op==2)a=transform(a)*.75f+(__builtin_shufflevector(a,a,2,0,1,3)*.5f+a*.25f)*.25f;
 if(op==4){V vel=__builtin_shufflevector(a,a,3,0,1,2)*.125f;for(int j=0;j<16;j++){vel[1]-=.015625f;a+=vel*.25f;}}
 if(op==5){U hit=a[0]*a[0]+a[1]*a[1]+a[2]*a[2]<.5f;if(hit)a=-a;a[3]=hit;}
 p[i]=a;}
}
static void *worker(void *id){for(;;){waitall();if(job==99)return 0;
 U count=size/6;if(copyback)memcpy(output+(L)id*count,mapped+(L)id*count,count*16);else for(U j=job;j<=endjob;j++)compute(local+(L)id*count,count,j);waitall();}}
static VkDeviceMemory dm;static VkBuffer buf;static VkMemoryRequirements mr;
static VkPhysicalDeviceMemoryProperties mem;static U typ;static VkMappedMemoryRange range;
static VkDevice dev;static VkQueue q;static VkCommandBuffer cb;
static VkPipeline pipe;static VkPipelineLayout layout;static VkDescriptorSet ds;
static VkQueryPool qp;static float period;static U bits;
static void bindmem(U t){
 typ=t;VkMemoryAllocateInfo ma={VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,0,mr.size,t};
 REQ(vkAllocateMemory(dev,&ma,0,&dm));REQ(vkBindBufferMemory(dev,buf,dm,0));REQ(vkMapMemory(dev,dm,0,mr.size,0,(void**)&mapped));
 range=(VkMappedMemoryRange){VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,0,dm,0,VK_WHOLE_SIZE};
 printf("# type %u flags %u\n",t,mem.memoryTypes[t].propertyFlags);
}
static void init(){
 VkInstance inst;VkPhysicalDevice ph;U n=1;
 VkInstanceCreateInfo ic={.sType=VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
 REQ(vkCreateInstance(&ic,0,&inst));REQ(vkEnumeratePhysicalDevices(inst,&n,&ph));
 VkPhysicalDeviceProperties props;vkGetPhysicalDeviceProperties(ph,&props);period=props.limits.timestampPeriod;
 VkQueueFamilyProperties fam[8];n=8;vkGetPhysicalDeviceQueueFamilyProperties(ph,&n,fam);U fi=0;while(fi<n&&!(fam[fi].queueFlags&2))fi++;REQ(fi==n);bits=fam[fi].timestampValidBits;
 printf("# %s timestamp bits %u period_ps %lu\n",props.deviceName,bits,(L)(period*1000));fflush(0);
 float priority=1;
 VkDeviceQueueCreateInfo qc={.sType=VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,.queueFamilyIndex=fi,.queueCount=1,.pQueuePriorities=&priority};
 VkDeviceCreateInfo dc={.sType=VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,.queueCreateInfoCount=1,.pQueueCreateInfos=&qc};
 REQ(vkCreateDevice(ph,&dc,0,&dev));vkGetDeviceQueue(dev,fi,0,&q);
 VkBufferCreateInfo bi={.sType=VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,.size=sizeof input,.usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT};
 REQ(vkCreateBuffer(dev,&bi,0,&buf));vkGetBufferMemoryRequirements(dev,buf,&mr);
 vkGetPhysicalDeviceMemoryProperties(ph,&mem);
 printf("# memory mask %x count %u\n",mr.memoryTypeBits,mem.memoryTypeCount); U mi=0;while(mi<mem.memoryTypeCount&&(!(mr.memoryTypeBits&(1u<<mi))||(mem.memoryTypes[mi].propertyFlags&6)!=6))mi++;REQ(mi==mem.memoryTypeCount);
 bindmem(mi);
 VkDescriptorSetLayoutBinding binding={0,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,0};
 VkDescriptorSetLayoutCreateInfo li={VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,0,0,1,&binding};
 VkDescriptorSetLayout dl;REQ(vkCreateDescriptorSetLayout(dev,&li,0,&dl));
 VkPushConstantRange pc={VK_SHADER_STAGE_COMPUTE_BIT,0,4};
 VkPipelineLayoutCreateInfo pl={VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,0,0,1,&dl,1,&pc};
 REQ(vkCreatePipelineLayout(dev,&pl,0,&layout));
 VkShaderModule sm;VkShaderModuleCreateInfo sc={VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,0,0,sizeof shader,shader};
 REQ(vkCreateShaderModule(dev,&sc,0,&sm));
 VkComputePipelineCreateInfo cp={.sType=VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,.layout=layout,.stage={.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,.stage=VK_SHADER_STAGE_COMPUTE_BIT,.module=sm,.pName="main"}};
 REQ(vkCreateComputePipelines(dev,0,1,&cp,0,&pipe));
 VkDescriptorPoolSize ps={VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1};
 VkDescriptorPoolCreateInfo pi={VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,0,0,1,1,&ps};
 VkDescriptorPool pool;REQ(vkCreateDescriptorPool(dev,&pi,0,&pool));
 VkDescriptorSetAllocateInfo ai={VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,0,pool,1,&dl};
 REQ(vkAllocateDescriptorSets(dev,&ai,&ds));
 VkDescriptorBufferInfo db={buf,0,sizeof input};
 VkWriteDescriptorSet wr={.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,.dstSet=ds,.descriptorCount=1,.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,.pBufferInfo=&db};
 vkUpdateDescriptorSets(dev,1,&wr,0,0);
 VkCommandPoolCreateInfo ci={VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,0,2,fi};
 VkCommandPool pool2;REQ(vkCreateCommandPool(dev,&ci,0,&pool2));
 VkCommandBufferAllocateInfo ca={VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,0,pool2,0,1};
 REQ(vkAllocateCommandBuffers(dev,&ca,&cb));
 VkQueryPoolCreateInfo qi={.sType=VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,.queryType=VK_QUERY_TYPE_TIMESTAMP,.queryCount=2};
 REQ(vkCreateQueryPool(dev,&qi,0,&qp));
}
static void change(U t){
 if(t==typ)return;
 vkUnmapMemory(dev,dm);vkDestroyBuffer(dev,buf,0);vkFreeMemory(dev,dm,0);
 VkBufferCreateInfo bi={.sType=VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,.size=sizeof input,.usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT};
 REQ(vkCreateBuffer(dev,&bi,0,&buf));bindmem(t);
 VkDescriptorBufferInfo db={buf,0,sizeof input};
 VkWriteDescriptorSet wr={.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,.dstSet=ds,.descriptorCount=1,.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,.pBufferInfo=&db};
 vkUpdateDescriptorSets(dev,1,&wr,0,0);
}
static void record(U first,U last){
 VkCommandBufferBeginInfo bb={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
 REQ(vkBeginCommandBuffer(cb,&bb));vkCmdResetQueryPool(cb,qp,0,2);
 vkCmdBindPipeline(cb,VK_PIPELINE_BIND_POINT_COMPUTE,pipe);
 vkCmdBindDescriptorSets(cb,VK_PIPELINE_BIND_POINT_COMPUTE,layout,0,1,&ds,0,0);
 vkCmdWriteTimestamp(cb,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,qp,0);
 for(U j=first;j<=last;j++){
 if(j>first){VkMemoryBarrier dep={VK_STRUCTURE_TYPE_MEMORY_BARRIER,0,VK_ACCESS_SHADER_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT};
 vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,1,&dep,0,0,0,0);}
 vkCmdPushConstants(cb,layout,VK_SHADER_STAGE_COMPUTE_BIT,0,4,&j);
 vkCmdDispatch(cb,size/(j==3?256:64),1,1);
 }
 vkCmdWriteTimestamp(cb,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,qp,1);
 VkMemoryBarrier b={VK_STRUCTURE_TYPE_MEMORY_BARRIER,0,VK_ACCESS_SHADER_WRITE_BIT,VK_ACCESS_HOST_READ_BIT};
 vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&b,0,0,0,0);
 REQ(vkEndCommandBuffer(cb));}
static void prepare(U a,U b){
 job=a;endjob=b;memcpy(ref,input,size*16);for(U j=a;j<=b;j++)compute(ref,size,j);
}
static void check(){
 for(U i=0;i<size;i++)for(U j=0;j<4;j++)if(((W)ref[i])[j]!=((W)output[i])[j] && !(job!=0 && ref[i][j]==output[i][j])){
 printf("mismatch %u %u %x %x\n",i,j,((W)ref[i])[j],((W)output[i])[j]);REQ(1);}
}
static const char *labels[]={"arm1","arm6","gpu","split","serial","async","gpu6copy"};
static L emit(U rep,U m,L in,L exec,L out,L gpu,L total){
 check();printf("%u,%u,%u,%u,%u,%s,%lu,%lu,%lu,%lu,%lu\n",size,job,endjob,m==2||m==3||m==6?typ:99,rep,labels[m],in,exec,out,gpu,total);fflush(0);return total;
}
static L test(U rep,U m){
 L in=0,ex=0,out=0,gpu=0;
 for(U j=job;j<=(m==3?endjob:job);j++){
 if(m>=2)record(j,m==3?j:endjob);
 V *p=m>=2?mapped:local;
 L a=now();memcpy(p,j==job?input:output,size*16);
 if(m>=2&&!(mem.memoryTypes[typ].propertyFlags&4))REQ(vkFlushMappedMemoryRanges(dev,1,&range));
 L b=now();
 if(!m){for(U z=job;z<=endjob;z++)compute(p,size,z);}
 else if(m==1){waitall();waitall();}
 else{VkSubmitInfo sub={.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&cb};
 REQ(vkQueueSubmit(q,1,&sub,0));REQ(vkQueueWaitIdle(q));}
 L c=now();
 if(m>=2&&!(mem.memoryTypes[typ].propertyFlags&4))REQ(vkInvalidateMappedMemoryRanges(dev,1,&range));
 if(m==6){copyback=1;waitall();waitall();copyback=0;}else memcpy(output,p,size*16);L d=now();in+=b-a;ex+=c-b;out+=d-c;
 if(m>=2){L ts[2];REQ(vkGetQueryPoolResults(dev,qp,0,2,sizeof ts,ts,8,VK_QUERY_RESULT_64_BIT|VK_QUERY_RESULT_WAIT_BIT));gpu+=(L)(((ts[1]-ts[0])&(~0ul>>(64-bits)))*(double)period);}
 }
 return emit(rep,m,in,ex,out,gpu,in+ex+out);
}
// Double-buffered transfer model. Producer copies a new tile while consumer processes the other.
static L sync2[16],producer;
static U tile=4096;
static void meet(){pthread_barrier_wait(sync2);}
static void *copyloop(void *unused){
 for(;;){meet();if(job==99)return 0;
 for(U i=0;i<size;i+=tile){
 memcpy(local+(i%(tile*2)),input+i,tile*16);meet();}
 meet();}}
static void stream(U r,U m){
 L a=now();
 if(m==5){meet();meet();}
 for(U i=0;i<size;i+=tile){
 V *p=local+(i%(tile*2));if(m==4)memcpy(p,input+i,tile*16);
 compute(p,tile,job);memcpy(output+i,p,tile*16);
 if(m==5)meet();
 }
 L d=now();emit(r,m,0,d-a,0,0,d-a);
}
static L med(L *a,U n){
 for(U i=0;i<n;i++)for(U j=i+1;j<n;j++)if(a[j]<a[i]){L v=a[i];a[i]=a[j];a[j]=v;}
 return a[n/2];}
void run(){
 init();REQ(pthread_barrier_init(sync2,0,2));REQ(pthread_barrier_init(barrier,0,7));
 for(L i=0;i<6;i++)REQ(pthread_create(th+i,0,worker,(void*)i));
 REQ(pthread_create(&producer,0,copyloop,0));
 U seed=7530;
 for(U i=0;i<N;i++)for(U j=0;j<4;j++){seed=seed*1664525+1013904223;input[i][j]=((int)(seed>>24)-128)/128.f;}
 printf("vectors,first,last,type,rep,engine,in_ns,execution_ns,out_ns,gpu_ns,total_ns\n");
 size=N;prepare(0,0);L best=~0ul;U bt=typ;
 for(U t=0;t<mem.memoryTypeCount;t++)if((mr.memoryTypeBits&(1u<<t))&&(mem.memoryTypes[t].propertyFlags&2)){
 change(t);L times[7];test(0,2);for(U i=0;i<7;i++)times[i]=test(i+1,2);
 L v=med(times,7);if(v<best){best=v;bt=t;}}
 change(bt);printf("# chosen %u\n",bt);
 for(U s=0;s<2;s++){
 size=s?N:6144;
 for(U a=0;a<8;a++){
 U first=a==6?1:a==7?4:a;U last=a>=6?first+1:first;
 prepare(first,last);U count=a>=6?5:4;
 L times[7][5];
 for(U rep=0;rep<=10;rep++)for(U z=0;z<count;z++){
 U m=(z+rep)%count;if(m==count-1)m=6;L v=test(rep,m);if(rep&&rep<=5)times[m][rep-1]=v;}
 U pick=0;L min=~0ul;for(U m=0;m<=6;m++){if(m>2&&m!=6)continue;L v=med(times[m],5);if(v<min){min=v;pick=m;}}
 printf("# pick %u %u %u %s\n",size,first,last,labels[pick]);test(11,pick);
 }}
 for(U op=1;op<=4;op+=3){prepare(op,op);
 for(U r=0;r<=10;r++){stream(r,4+(r%2));stream(r,5-(r%2));}}
 job=99;meet();waitall();REQ(pthread_join(producer,0));for(U i=0;i<6;i++)REQ(pthread_join(th[i],0));
 printf("# verified\n");fflush(0);_exit(0);
}
asm(".global _start\n_start: b run");
