// One serialized 720p compute pass per guest process. No swapchain ownership.
#include <vulkan/vulkan_core.h>
#include "scanout.inc"
extern int __android_log_print(int,const char*,const char*,...);
#define LOG(...) __android_log_print(4,"CellGPU",__VA_ARGS__)
#define CHECK(call) do { VkResult r=(call); if(r){LOG("CPU fallback at %d (%d)",__LINE__,r);return 0;} } while(0)
enum { pixels=1280*720, bytes=pixels*4 };
typedef struct {
    uint32_t pixel[pixels];
    uint32_t mode,width,height,pitch,format,linear,lequal,alpha;
    float depth[pixels];
    uint32_t offsets[3601],refs[262144];
    float vertices[24576][7];
    uint32_t texels[1048576];
} Batch;
// Word offsets consumed by the flat SSBO in scanout.comp.
#define WORD_OFFSET(field,index) _Static_assert(__builtin_offsetof(Batch,field)==4*(index),"GPU layout: " #field)
WORD_OFFSET(mode,921600);
WORD_OFFSET(depth,921608);
WORD_OFFSET(offsets,1843208);
WORD_OFFSET(refs,1846809);
WORD_OFFSET(vertices,2108953);
WORD_OFFSET(texels,2280985);
static Batch *batch;
static int state;
static void *resident_color,*dirty_color;
static float *resident_depth,*dirty_depth;
void gpu_sync(void){
    if(dirty_color){__builtin_memcpy(dirty_color,batch->pixel,bytes);dirty_color=0;}
    if(dirty_depth){__builtin_memcpy(dirty_depth,batch->depth,bytes);dirty_depth=0;}
}
void gpu_invalidate(void){gpu_sync();resident_color=0;resident_depth=0;}
static VkDevice dev;
static VkQueue queue;
static VkCommandBuffer cmd;
static uint32_t *mapped;

static int dispatch(void){
    VkSubmitInfo submit={.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&cmd};
    CHECK(vkQueueSubmit(queue,1,&submit,VK_NULL_HANDLE));
    CHECK(vkQueueWaitIdle(queue));
    return 1;
}

static int setup(const uint32_t *shader,unsigned length){
    VkInstance instance;
    VkInstanceCreateInfo ic={.sType=VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    CHECK(vkCreateInstance(&ic,0,&instance));
    VkPhysicalDevice gpu;
    uint32_t n=1;
    CHECK(vkEnumeratePhysicalDevices(instance,&n,&gpu));
    if(!n)return 0;
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(gpu,&props);
    VkQueueFamilyProperties families[32];
    n=32;
    vkGetPhysicalDeviceQueueFamilyProperties(gpu,&n,families);
    uint32_t q=0;
    while(q<n && !(families[q].queueFlags&VK_QUEUE_COMPUTE_BIT))q++;
    if(q==n)return 0;
    float priority=1;
    VkDeviceQueueCreateInfo qc={.sType=VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex=q,.queueCount=1,.pQueuePriorities=&priority};
    VkDeviceCreateInfo dc={.sType=VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,.queueCreateInfoCount=1,.pQueueCreateInfos=&qc};
    CHECK(vkCreateDevice(gpu,&dc,0,&dev));
    vkGetDeviceQueue(dev,q,0,&queue);
    VkBuffer buffer;
    VkBufferCreateInfo bc={.sType=VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,.size=sizeof(Batch),.usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT};
    CHECK(vkCreateBuffer(dev,&bc,0,&buffer));
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(dev,buffer,&req);
    VkPhysicalDeviceMemoryProperties mp;
    vkGetPhysicalDeviceMemoryProperties(gpu,&mp);
    uint32_t flags=VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    uint32_t i=0;
    for(;i<mp.memoryTypeCount;i++)
        if((req.memoryTypeBits&(1u<<i)) && (mp.memoryTypes[i].propertyFlags&flags)==flags)break;
    if(i==mp.memoryTypeCount)return 0;
    for(uint32_t j=i;j<mp.memoryTypeCount;j++){
        uint32_t wanted=flags|VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
        if((req.memoryTypeBits&(1u<<j))&&(mp.memoryTypes[j].propertyFlags&wanted)==wanted){i=j;break;}
    }
    LOG("Buffer flags %x",mp.memoryTypes[i].propertyFlags);
    VkDeviceMemory mem;
    VkMemoryAllocateInfo ma={VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,0,req.size,i};
    CHECK(vkAllocateMemory(dev,&ma,0,&mem));
    CHECK(vkBindBufferMemory(dev,buffer,mem,0));
    void *ptr;
    CHECK(vkMapMemory(dev,mem,0,sizeof(Batch),0,&ptr));
    mapped=ptr;batch=ptr;batch->mode=0;
    VkDescriptorSetLayoutBinding binding={0,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,0};
    VkDescriptorSetLayoutCreateInfo lc={VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,0,0,1,&binding};
    VkDescriptorSetLayout layout;
    CHECK(vkCreateDescriptorSetLayout(dev,&lc,0,&layout));
    VkDescriptorPoolSize size={VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1};
    VkDescriptorPoolCreateInfo pc={VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,0,0,1,1,&size};
    VkDescriptorPool pool;
    CHECK(vkCreateDescriptorPool(dev,&pc,0,&pool));
    VkDescriptorSetAllocateInfo sa={VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,0,pool,1,&layout};
    VkDescriptorSet set;
    CHECK(vkAllocateDescriptorSets(dev,&sa,&set));
    VkDescriptorBufferInfo info={buffer,0,sizeof(Batch)};
    VkWriteDescriptorSet write={VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,0,set,0,0,1,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,0,&info,0};
    vkUpdateDescriptorSets(dev,1,&write,0,0);
    VkPipelineLayout pl;
    VkPipelineLayoutCreateInfo plc={VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,0,0,1,&layout};
    CHECK(vkCreatePipelineLayout(dev,&plc,0,&pl));
    VkShaderModule module;
    VkShaderModuleCreateInfo sc={VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,0,0,length,shader};
    CHECK(vkCreateShaderModule(dev,&sc,0,&module));
    VkPipeline pipeline;
    VkComputePipelineCreateInfo cc={.sType=VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,.layout=pl,
        .stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,0,0,VK_SHADER_STAGE_COMPUTE_BIT,module,"main",0}};
    CHECK(vkCreateComputePipelines(dev,0,1,&cc,0,&pipeline));
    vkDestroyShaderModule(dev,module,0);
    VkCommandPool cp;
    VkCommandPoolCreateInfo cpc={VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,0,0,q};
    CHECK(vkCreateCommandPool(dev,&cpc,0,&cp));
    VkCommandBufferAllocateInfo ca={VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,0,cp,VK_COMMAND_BUFFER_LEVEL_PRIMARY,1};
    CHECK(vkAllocateCommandBuffers(dev,&ca,&cmd));
    VkCommandBufferBeginInfo begin={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    CHECK(vkBeginCommandBuffer(cmd,&begin));
    vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline);
    vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pl,0,1,&set,0,0);
    vkCmdDispatch(cmd,80,45,1);
    VkMemoryBarrier barrier={VK_STRUCTURE_TYPE_MEMORY_BARRIER,0,VK_ACCESS_SHADER_WRITE_BIT,VK_ACCESS_HOST_READ_BIT|VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT};
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_HOST_BIT|VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,1,&barrier,0,0,0,0);
    CHECK(vkEndCommandBuffer(cmd));
    LOG("Vulkan device %s",props.deviceName);
    return 1;
}

static int prepare(void){
    if(!setup(scanout,sizeof(scanout)))return 0;
    uint32_t i;
    for(i=0;i<pixels;i++)mapped[i]=i*2654435761u;
    if(!dispatch())return 0;
    for(i=0;i<pixels;i++)if(mapped[i]!=(((i*2654435761u)>>8)|0xff000000u)){LOG("Mismatch %u got %x mode %u",i,mapped[i],batch->mode);return 0;}
    LOG("921600 pixel self-test passed");
    return 1;
}

int gpu_scanout(const uint32_t *src,uint32_t *dst,int stride){

    if(!state)state=prepare()?1:-1;
    if(state<0)return 0;
    gpu_invalidate();
    batch->mode=0;
    __builtin_memcpy(mapped,src,bytes);
    if(!dispatch()){state=-1;return 0;}
    for(int y=0;y<720;y++)__builtin_memcpy(dst+y*stride,mapped+y*1280,5120);
    if(state==1){LOG("Converted first guest frame");state=2;}
    return 1;
}

// Only commit color and depth together after the entire dispatch succeeds.
int gpu_draw(void *dst,float *z,const void *texture,const uint32_t *cfg,
             const void *verts,uint32_t count,const uint32_t *offsets,const uint32_t *refs){
    if(state<=0||count>8192||cfg[7]>sizeof(batch->texels)||offsets[3600]>262144)return 0;
    batch->mode=1;
    batch->width=cfg[0];batch->height=cfg[1];batch->pitch=cfg[2];
    batch->format=cfg[3];batch->linear=cfg[4];batch->lequal=cfg[5];batch->alpha=cfg[6];
    static unsigned reused;
    if(resident_color==dst&&resident_depth==z)reused++;
    else{
        gpu_sync();
        __builtin_memcpy(batch->pixel,dst,bytes);
        __builtin_memcpy(batch->depth,z,bytes);
    }
    __builtin_memcpy(batch->texels,texture,cfg[7]);
    __builtin_memcpy(batch->vertices,verts,count*3*28);
    __builtin_memcpy(batch->offsets,offsets,sizeof(batch->offsets));
    __builtin_memcpy(batch->refs,refs,offsets[3600]*4);
    if(!dispatch()){state=-1;return 0;}
    resident_color=dst;resident_depth=z;dirty_color=dst;dirty_depth=z;
    static unsigned calls;
    if(++calls==1||calls%100==0)LOG("Textured batches %u, triangles %u, format %x reused %u",calls,count,cfg[3],reused);
    return 1;
}
