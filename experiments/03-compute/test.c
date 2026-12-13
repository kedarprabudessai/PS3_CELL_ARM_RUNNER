#include <vulkan/vulkan_core.h>
typedef unsigned U;
typedef unsigned long L;
typedef U V __attribute__((vector_size(16)));
#include "generated.h"
#include "shader.h"
extern int printf(const char*,...),fflush(void*),clock_gettime(int,L*);
extern void _exit(int),*memcpy(void*,const void*,L);
extern int pthread_create(L*,void*,void*(*)(void*),void*),pthread_join(L,void**);
extern int pthread_barrier_init(void*,void*,U),pthread_barrier_wait(void*);
#define REQ(x) do{int err=(x);if(err){printf("error line %d code %d\n",__LINE__,err);fflush(0);_exit(1);}}while(0)
static L now(){L a[2];REQ(clock_gettime(1,a));return a[0]*1000000000+a[1];}
#define S 16384
#define N (6*S)
static V input[N],output[N],ref[N],local[N],*mapped;
static V k={1,3,5,7},mask={0x98765432,0xabcd4321,0x12345678,0x87654321};
static U rounds,mode;
static L ring[16],barrier[16],th[6];
static void waitall(){pthread_barrier_wait(barrier);}
__attribute__((noinline)) static V interp(V x){
 V r[128];r[0]=x;r[1]=k;r[2]=mask;
 for(U j=0;j<rounds;j++)for(U i=0;i<3;i++){
 U w=code[i],t=w&127,a=w>>7&127,b=w>>14&127;
 switch(w>>21){
 case 192:r[t]=r[a]+r[b];break;
 case 120:r[t]=(r[a]<<b)|(r[a]>>(32-b));break;
 case 577:r[t]=r[a]^r[b];break;
 default:_exit(3);
 }}
 return r[0];
}
__attribute__((noinline)) static void native(V *a,U size,U count){
 for(U i=0;i<size;i++){
 V x=a[i];for(U j=0;j<count;j++)x=block(x,k,mask);a[i]=x;
 }}
static void *worker(void *id){
 L off=(L)id*S;
 for(;;){
 waitall();if(mode==9)return 0;
 memcpy(local+off,input+off,S*16);waitall();waitall();
 if(mode==4){
 for(U j=0;j<rounds;j+=8){
 native(local+off,S,8);
 memcpy(output+off,local+off,S*16);pthread_barrier_wait(ring);
 memcpy(local+off,output+(off+S)%N,S*16);pthread_barrier_wait(ring);
 }}else native(local+off,S,rounds);
 waitall();waitall();memcpy(output+off,local+off,S*16);waitall();
 }}
static VkDevice dev;static VkQueue q;static VkCommandBuffer cb;
static VkPipeline pipe;static VkPipelineLayout layout;static VkDescriptorSet ds;
static VkQueryPool qp;static float period;static U bits;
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
 VkBuffer buf;VkBufferCreateInfo bi={.sType=VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,.size=sizeof input,.usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT};
 REQ(vkCreateBuffer(dev,&bi,0,&buf));VkMemoryRequirements mr;vkGetBufferMemoryRequirements(dev,buf,&mr);
 VkPhysicalDeviceMemoryProperties mem;vkGetPhysicalDeviceMemoryProperties(ph,&mem);
 U mi=0;while(mi<mem.memoryTypeCount&&(!(mr.memoryTypeBits&(1u<<mi))||(mem.memoryTypes[mi].propertyFlags&6)!=6))mi++;REQ(mi==mem.memoryTypeCount);
 VkDeviceMemory dm;VkMemoryAllocateInfo ma={VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,0,mr.size,mi};
 REQ(vkAllocateMemory(dev,&ma,0,&dm));REQ(vkBindBufferMemory(dev,buf,dm,0));REQ(vkMapMemory(dev,dm,0,mr.size,0,(void**)&mapped));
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
static void record(){
 VkCommandBufferBeginInfo bb={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
 REQ(vkBeginCommandBuffer(cb,&bb));vkCmdResetQueryPool(cb,qp,0,2);
 vkCmdBindPipeline(cb,VK_PIPELINE_BIND_POINT_COMPUTE,pipe);
 vkCmdBindDescriptorSets(cb,VK_PIPELINE_BIND_POINT_COMPUTE,layout,0,1,&ds,0,0);
 vkCmdPushConstants(cb,layout,VK_SHADER_STAGE_COMPUTE_BIT,0,4,&rounds);
 vkCmdWriteTimestamp(cb,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,qp,0);
 vkCmdDispatch(cb,N/64,1,1);
 vkCmdWriteTimestamp(cb,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,qp,1);
 VkMemoryBarrier b={VK_STRUCTURE_TYPE_MEMORY_BARRIER,0,VK_ACCESS_SHADER_WRITE_BIT,VK_ACCESS_HOST_READ_BIT};
 vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&b,0,0,0,0);
 REQ(vkEndCommandBuffer(cb));
}
static void test(U rep,U m){
 mode=m;L gpu=0,a=now(),b,c,d;
 if(m==2||m==4){
 waitall();waitall();b=now();waitall();waitall();c=now();waitall();waitall();d=now();
 }else{
 V *p=m==3?mapped:local;
 memcpy(p,input,sizeof input);b=now();
 if(m==0)for(U i=0;i<N;i++)p[i]=interp(p[i]);
 else if(m==1)native(p,N,rounds);
 else{
 VkSubmitInfo sub={.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&cb};
 REQ(vkQueueSubmit(q,1,&sub,0));REQ(vkQueueWaitIdle(q));}
 c=now();memcpy(output,p,sizeof input);d=now();
 if(m==3){L ts[2];REQ(vkGetQueryPoolResults(dev,qp,0,2,sizeof ts,ts,8,VK_QUERY_RESULT_64_BIT|VK_QUERY_RESULT_WAIT_BIT));gpu=(L)(((ts[1]-ts[0])&(~0ul>>(64-bits)))*(double)period);}
 }
 U shift=m==4?(rounds/8*S)%N:0;
 for(U i=0;i<N;i++)for(U j=0;j<4;j++)REQ(output[i][j]!=ref[(i+shift)%N][j]);
 const char *names[]={"interp","arm1","arm6","gpu","ring6"};
 printf("%u,%u,%s,%lu,%lu,%lu,%lu,%lu\n",rounds,rep,names[m],b-a,c-b,d-c,d-a,gpu);fflush(0);
}
void run(){
 init();REQ(pthread_barrier_init(ring,0,6));REQ(pthread_barrier_init(barrier,0,7));
 for(L i=0;i<6;i++)REQ(pthread_create(th+i,0,worker,(void*)i));
 U seed=7530;
 for(U i=0;i<N;i++)for(U j=0;j<4;j++)input[i][j]=seed=seed*1664525+1013904223;
 printf("rounds,rep,engine,in_ns,execute_ns,out_ns,total_ns,gpu_ns\n");
 for(rounds=8;rounds<=128;rounds*=4){
 record();
 for(U i=0;i<N;i++)for(U j=0;j<4;j++){
 U x=input[i][j];
 for(U r=0;r<rounds;r++){x+=2*j+1;x=((x>>25)|(x<<7))^mask[j];}
 ref[i][j]=x;}
 for(U rep=0;rep<=5;rep++)for(U i=0;i<5;i++)test(rep,(rep+i)%5);
 }
 mode=9;waitall();for(U i=0;i<6;i++)REQ(pthread_join(th[i],0));
 printf("# verified\n");fflush(0);_exit(0);
}
asm(".global _start\n_start: b run");
