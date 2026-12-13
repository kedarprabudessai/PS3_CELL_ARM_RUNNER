#include "runtime.h"
#include "vert.h"
#include "frag.h"
#define OK(cmd) MUST((cmd)==VK_SUCCESS)
#define NV 3024
static VkDevice dev;static VkQueue queue;static VkCommandBuffer cb;
static VkPhysicalDeviceMemoryProperties mp;
static VkImage img;static VkBuffer vb,readbuf;static B *vertices,*pixels;
static VkRenderPass rp;static VkFramebuffer fb;static VkPipeline pipeline;
static U width,height;
static void buffer(VkBuffer *buf,U len,U use,B **ptr){
 VkBufferCreateInfo info={.sType=VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,.size=len,.usage=use};
 OK(vkCreateBuffer(dev,&info,0,buf));VkMemoryRequirements mr;vkGetBufferMemoryRequirements(dev,*buf,&mr);
 U i=0;while(i<mp.memoryTypeCount&&(!(mr.memoryTypeBits&(1u<<i))||(mp.memoryTypes[i].propertyFlags&6)!=6))i++;
 MUST(i<mp.memoryTypeCount);VkDeviceMemory dm;VkMemoryAllocateInfo ai={VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,0,mr.size,i};
 OK(vkAllocateMemory(dev,&ai,0,&dm));OK(vkBindBufferMemory(dev,*buf,dm,0));OK(vkMapMemory(dev,dm,0,mr.size,0,(void**)ptr));
}
static void init(){
 VkInstance inst;VkPhysicalDevice ph;U n=1;
 VkInstanceCreateInfo ic={.sType=VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
 OK(vkCreateInstance(&ic,0,&inst));OK(vkEnumeratePhysicalDevices(inst,&n,&ph));
 vkGetPhysicalDeviceMemoryProperties(ph,&mp);
 VkQueueFamilyProperties fam[8];n=8;vkGetPhysicalDeviceQueueFamilyProperties(ph,&n,fam);U fi=0;while(fi<n&&!(fam[fi].queueFlags&1))fi++;MUST(fi<n);
 float priority=1;
 VkDeviceQueueCreateInfo qc={.sType=VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,.queueFamilyIndex=fi,.queueCount=1,.pQueuePriorities=&priority};
 VkDeviceCreateInfo dc={.sType=VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,.queueCreateInfoCount=1,.pQueueCreateInfos=&qc};
 OK(vkCreateDevice(ph,&dc,0,&dev));vkGetDeviceQueue(dev,fi,0,&queue);
 buffer(&vb,NV*32,VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,&vertices);
 buffer(&readbuf,1920*1080*4,VK_BUFFER_USAGE_TRANSFER_DST_BIT,&pixels);
 VkCommandPoolCreateInfo ci={VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,0,2,fi};
 VkCommandPool pool;OK(vkCreateCommandPool(dev,&ci,0,&pool));
 VkCommandBufferAllocateInfo ca={VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,0,pool,0,1};
 OK(vkAllocateCommandBuffers(dev,&ca,&cb));
 VkFormat fmt=VK_FORMAT_R8G8B8A8_UNORM;
 VkImageCreateInfo ii={.sType=VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,.imageType=VK_IMAGE_TYPE_2D,.format=fmt,.extent={1920,1080,1},.mipLevels=1,.arrayLayers=1,.samples=1,.usage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT};
 OK(vkCreateImage(dev,&ii,0,&img));VkMemoryRequirements mr;vkGetImageMemoryRequirements(dev,img,&mr);
 VkDeviceMemory dm;VkMemoryAllocateInfo ai={VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,0,mr.size,__builtin_ctz(mr.memoryTypeBits)};
 OK(vkAllocateMemory(dev,&ai,0,&dm));OK(vkBindImageMemory(dev,img,dm,0));
 VkImageView view;VkImageViewCreateInfo vi={.sType=VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,.image=img,.viewType=VK_IMAGE_VIEW_TYPE_2D,.format=fmt,.subresourceRange={1,0,1,0,1}};
 OK(vkCreateImageView(dev,&vi,0,&view));
 VkAttachmentDescription ad={.format=fmt,.samples=1,.loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR,.storeOp=VK_ATTACHMENT_STORE_OP_STORE,.stencilLoadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE,.stencilStoreOp=VK_ATTACHMENT_STORE_OP_DONT_CARE,.initialLayout=VK_IMAGE_LAYOUT_UNDEFINED,.finalLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL};
 VkAttachmentReference ref={0,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
 VkSubpassDescription sub={.colorAttachmentCount=1,.pColorAttachments=&ref};
 VkSubpassDependency dep={0,VK_SUBPASS_EXTERNAL,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,VK_ACCESS_TRANSFER_READ_BIT,0};
 VkRenderPassCreateInfo ri={VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,0,0,1,&ad,1,&sub,1,&dep};
 OK(vkCreateRenderPass(dev,&ri,0,&rp));
 VkFramebufferCreateInfo fbi={VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,0,0,rp,1,&view,1920,1080,1};
 OK(vkCreateFramebuffer(dev,&fbi,0,&fb));
 VkPipelineLayout layout;VkPipelineLayoutCreateInfo li={.sType=VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
 OK(vkCreatePipelineLayout(dev,&li,0,&layout));
 VkPipelineShaderStageCreateInfo stages[2];
 for(U j=0;j<2;j++){
 VkShaderModule sm;VkShaderModuleCreateInfo sc={VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,0,0,j?sizeof frag:sizeof vert,j?frag:vert};
 OK(vkCreateShaderModule(dev,&sc,0,&sm));
 stages[j]=(VkPipelineShaderStageCreateInfo){.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,.stage=j?VK_SHADER_STAGE_FRAGMENT_BIT:VK_SHADER_STAGE_VERTEX_BIT,.module=sm,.pName="main"};}
 VkVertexInputBindingDescription bd={0,32,0};
 VkVertexInputAttributeDescription attr[]={{0,0,VK_FORMAT_R32G32B32A32_SFLOAT,0},{1,0,VK_FORMAT_R32G32B32A32_SFLOAT,16}};
 VkPipelineVertexInputStateCreateInfo vsi={VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,0,0,1,&bd,2,attr};
 VkPipelineInputAssemblyStateCreateInfo ia={.sType=VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
 VkPipelineViewportStateCreateInfo vp={.sType=VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,.viewportCount=1,.scissorCount=1};
 VkPipelineRasterizationStateCreateInfo raster={.sType=VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,.lineWidth=1};
 VkPipelineMultisampleStateCreateInfo multi={.sType=VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,.rasterizationSamples=1};
 VkPipelineColorBlendAttachmentState ba={.colorWriteMask=15};
 VkPipelineColorBlendStateCreateInfo blend={.sType=VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,.attachmentCount=1,.pAttachments=&ba};
 VkDynamicState dyn[]={VK_DYNAMIC_STATE_VIEWPORT,VK_DYNAMIC_STATE_SCISSOR};
 VkPipelineDynamicStateCreateInfo ds={VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,0,0,2,dyn};
 VkGraphicsPipelineCreateInfo pi={.sType=VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,.stageCount=2,.pStages=stages,.pVertexInputState=&vsi,.pInputAssemblyState=&ia,.pViewportState=&vp,.pRasterizationState=&raster,.pMultisampleState=&multi,.pColorBlendState=&blend,.pDynamicState=&ds,.layout=layout,.renderPass=rp};
 OK(vkCreateGraphicsPipelines(dev,0,1,&pi,0,&pipeline));
}
static U capture;
static void render(U color,U num){
 VkCommandBufferBeginInfo bb={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
 OK(vkBeginCommandBuffer(cb,&bb));
 VkClearValue clear={.color.float32={((color>>16)&255)/255.f,((color>>8)&255)/255.f,(color&255)/255.f,1}};
 VkRect2D rect={{0,0},{width,height}};VkViewport vp={0,0,width,height,0,1};
 VkRenderPassBeginInfo begin={VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,0,rp,fb,rect,1,&clear};
 vkCmdBeginRenderPass(cb,&begin,VK_SUBPASS_CONTENTS_INLINE);
 vkCmdBindPipeline(cb,VK_PIPELINE_BIND_POINT_GRAPHICS,pipeline);
 vkCmdSetViewport(cb,0,1,&vp);vkCmdSetScissor(cb,0,1,&rect);
 VkDeviceSize zero=0;vkCmdBindVertexBuffers(cb,0,1,&vb,&zero);
 vkCmdDraw(cb,num,1,0,0);vkCmdEndRenderPass(cb);
 if(capture){
 VkBufferImageCopy copy={.imageSubresource={1,0,0,1},.imageExtent={width,height,1}};
 vkCmdCopyImageToBuffer(cb,img,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,readbuf,1,&copy);
 VkMemoryBarrier mb={VK_STRUCTURE_TYPE_MEMORY_BARRIER,0,VK_ACCESS_TRANSFER_WRITE_BIT,VK_ACCESS_HOST_READ_BIT};
 vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&mb,0,0,0,0);}
 OK(vkEndCommandBuffer(cb));
 VkSubmitInfo submit={.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&cb};
 OK(vkQueueSubmit(queue,1,&submit,0));OK(vkQueueWaitIdle(queue));
}
asm(".pushsection .rodata\n.global assets,assetend\nassets: .incbin \"assets.bin\"\nassetend:\n.global ppelf\nppelf: .incbin \"scene.elf\"\n.popsection");
extern B assets[],assetend[],ppelf[];
static B mainmem[0x80000],saved[0x80000];
static inline B *addr(L a){MUST(a<=sizeof mainmem-8);return mainmem+a;}
static inline L get64(B*p){return ((L)get(p)<<32)|get(p+4);}
static inline void put64(B*p,L a){put(p,a>>32);put(p+4,a);}
static L barrier[16],threads[6],times[4];
static U rounds,serial,verify;
static void process(State *s,U id,int interpreted){
 memcpy(ram,mainmem+65536+id*16384,16384);
 reset(s,rounds);
 int code=interpreted?execute(s):guests[0].fn(s);
 MUST(code==8192&&reads==1&&writes==1&&mbox==8);
 if(!interpreted)memcpy(mainmem+0x30000+id*16384,ram+16384,16384);
}
static void *thread(void *arg){
 L id=(L)arg;
 for(;;){pthread_barrier_wait(barrier);if(!rounds)return 0;
 process(states+id,id,0);pthread_barrier_wait(barrier);}
}
static void service(U op){
 if(op==1){
 times[0]=now();
 if(serial)for(U i=0;i<6;i++)process(states+i,i,0);
 else {pthread_barrier_wait(barrier);pthread_barrier_wait(barrier);}
 times[1]=now();
 if(verify)for(U i=0;i<6;i++){process(&gold,i,1);MUST(!memcmp(&gold,states+i,sizeof gold));}
 }else{
 MUST(op==2);times[2]=now();
 B *p=mainmem+0x50000;U color=0,num=0;V col={0};U begun=0;
 for(U cmd=0;cmd<2*NV+4;cmd++){
 U w=get(p);p+=4;U method=w&0x3ffff,len=w>>18;MUST(len==1||len==4);
 if(method==0x1d90&&len==1)color=get(p);
 else if(method==0x1d94&&len==1){MUST(get(p)==240);}
 else if(method==0x1808&&len==1){MUST(get(p)==(begun?0:5));begun=!begun;}
 else if((method==0x1c30||method==0x1c00)&&len==4&&begun){
 V v={get(p),get(p+4),get(p+8),get(p+12)};
 if(method==0x1c30)col=v;
 else{MUST(num<NV);((V*)vertices)[2*num]=v;((V*)vertices)[2*num+1]=col;num++;}
 }else MUST(0);
 p+=len*4;
 }
 MUST(!begun&&num==NV);times[3]=now();render(color,num);
 }}
#include "ppe.h"
static void interpret(U phase){
 L g[32]={0},ctr=0,eq=0;g[3]=phase*48;
 for(U i=0;i<100000;i++){
 U w=get(ppelf+0x1000+4*i),op=w>>26,t=w>>21&31,a=w>>16&31,b=w>>11&31;
 int d=(short)w;L at=g[a]+d;
 switch(op){
 case 14:case 15:g[t]=(a?g[a]:0)+(L)d*(op==14?1:65536);break;
 case 24:g[a]=g[t]|(w&65535);break;
 case 31:if(((w>>1)&1023)==266)g[t]=g[a]+g[b];else ctr=g[t];break;
 case 32:g[t]=get(addr(at));break;case 36:put(addr(at),g[t]);break;
 case 58:g[t]=get64(addr(at));break;case 62:put64(addr(at),g[t]);break;
 case 11:eq=g[a]==(L)d;break;
 case 16:if(t==16?--ctr:!eq)i+=d/4-1;break;
 case 17:service(g[11]);break;
 case 19:return;default:MUST(0);}
 }
 MUST(0);
}
static void frame(U phase,U rep,U group){
 L a=now();ppe(phase);L stop=now();
 L record[]={group,rep,phase,rounds,width,serial,times[0]-a,times[1]-times[0],times[2]-times[1],times[3]-times[2],stop-times[3],stop-a};
 emit((B*)record,sizeof record);
}
void run(){
 init();MUST(!pthread_barrier_init(barrier,0,7));
 memcpy(mainmem+65536,assets,assetend-assets);
 for(L i=0;i<6;i++){MUST(load(states+i,guests[0].data,guests[0].size));MUST(!pthread_create(threads+i,0,thread,(void*)i));}
 MUST(load(&gold,guests[0].data,guests[0].size));
 width=1280;height=720;capture=1;verify=1;
 for(U i=0;i<3;i++){
 rounds=i==0?1:i==1?32:128;
 ppe(i*37);memcpy(saved,mainmem,sizeof saved);
 emit(mainmem+0x50000,32+NV*40);
 emit(pixels,width*height*4);
 interpret(i*37);MUST(!memcmp(saved,mainmem,sizeof saved));
 }
 verify=0;capture=0;
 for(U group=0;group<8;group++){
 width=group==0?640:group==2?1920:1280;height=width*9/16;
 rounds=group<=2?1:group<=4?32:128;serial=group==4||group==6;
 for(U rep=0;rep<65;rep++)frame(rep,rep,group);
 }
 L t=now();rounds=32;serial=0;
 for(U i=0;i<5000&&now()-t<30000000000UL;i++)frame(i%120,i,8);
 rounds=0;pthread_barrier_wait(barrier);for(U i=0;i<6;i++)MUST(!pthread_join(threads[i],0));
 emit((B*)"verified",8);quit(0);
}
