// One serialized 720p compute pass per guest process. No swapchain ownership.
#include <vulkan/vulkan_core.h>
#include "scanout.inc"
extern int __android_log_print(int,const char*,const char*,...);
#define LOG(...) __android_log_print(4,"CellGPU",__VA_ARGS__)
#define CHECK(call) do { VkResult r=(call); if(r){LOG("CPU fallback at %d (%d)",__LINE__,r);return 0;} } while(0)
enum { pixels=1280*720, bytes=pixels*4 };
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
    VkBufferCreateInfo bc={.sType=VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,.size=bytes,.usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT};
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
    VkDeviceMemory mem;
    VkMemoryAllocateInfo ma={VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,0,req.size,i};
    CHECK(vkAllocateMemory(dev,&ma,0,&mem));
    CHECK(vkBindBufferMemory(dev,buffer,mem,0));
    void *ptr;
    CHECK(vkMapMemory(dev,mem,0,bytes,0,&ptr));
    mapped=ptr;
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
    VkDescriptorBufferInfo info={buffer,0,bytes};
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
    VkMemoryBarrier barrier={VK_STRUCTURE_TYPE_MEMORY_BARRIER,0,VK_ACCESS_SHADER_WRITE_BIT,VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&barrier,0,0,0,0);
    CHECK(vkEndCommandBuffer(cmd));
    LOG("Vulkan device %s",props.deviceName);
    return 1;
}

static int prepare(void){
    if(!setup(scanout,sizeof(scanout)))return 0;
    uint32_t i;
    for(i=0;i<pixels;i++)mapped[i]=i*2654435761u;
    if(!dispatch())return 0;
    for(i=0;i<pixels;i++)if(mapped[i]!=(((i*2654435761u)>>8)|0xff000000u))return 0;
    LOG("921600 pixel self-test passed");
    return 1;
}

int gpu_scanout(const uint32_t *src,uint32_t *dst,int stride){
    static int state;
    if(!state)state=prepare()?1:-1;
    if(state<0)return 0;
    __builtin_memcpy(mapped,src,bytes);
    if(!dispatch()){state=-1;return 0;}
    for(int y=0;y<720;y++)__builtin_memcpy(dst+y*stride,mapped+y*1280,5120);
    if(state==1){LOG("Converted first guest frame");state=2;}
    return 1;
}
