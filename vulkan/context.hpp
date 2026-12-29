#pragma once
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan_core.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <dlfcn.h>
#endif
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace mobile {
using std::vector;
using std::string;
namespace fs=std::filesystem;
inline void ensure(bool test,const string& message){
    if(!test)throw std::runtime_error(message);
}
inline void check(VkResult r,const char* command){
    if(r!=VK_SUCCESS)throw std::runtime_error(string(command)+" returned VkResult "+std::to_string(int(r)));
}
#define VK_OK(call) ::mobile::check((call),#call)
#define INSTANCE_COMMANDS(X) \
 X(DestroyInstance) X(EnumeratePhysicalDevices) X(GetPhysicalDeviceProperties) \
 X(GetPhysicalDeviceMemoryProperties) X(GetPhysicalDeviceQueueFamilyProperties) \
 X(GetPhysicalDeviceFormatProperties) X(CreateDevice) X(GetDeviceProcAddr)
#define DEVICE_COMMANDS(X) \
 X(DestroyDevice) X(GetDeviceQueue) X(DeviceWaitIdle) X(CreateCommandPool) X(DestroyCommandPool) \
 X(AllocateCommandBuffers) X(BeginCommandBuffer) X(EndCommandBuffer) X(ResetCommandBuffer) \
 X(CreateFence) X(ResetFences) X(WaitForFences) X(DestroyFence) X(QueueSubmit) \
 X(CreateBuffer) X(DestroyBuffer) X(GetBufferMemoryRequirements) X(BindBufferMemory) \
 X(CreateImage) X(DestroyImage) X(GetImageMemoryRequirements) X(BindImageMemory) \
 X(CreateImageView) X(DestroyImageView) X(AllocateMemory) X(FreeMemory) \
 X(MapMemory) X(UnmapMemory) X(FlushMappedMemoryRanges) X(InvalidateMappedMemoryRanges) \
 X(CreateRenderPass) X(DestroyRenderPass) X(CreateFramebuffer) X(DestroyFramebuffer) \
 X(CreateShaderModule) X(DestroyShaderModule) X(CreatePipelineLayout) X(DestroyPipelineLayout) \
 X(CreateGraphicsPipelines) X(DestroyPipeline) X(CreateDescriptorSetLayout) X(DestroyDescriptorSetLayout) \
 X(CreateDescriptorPool) X(DestroyDescriptorPool) X(AllocateDescriptorSets) X(UpdateDescriptorSets) \
 X(CreateQueryPool) X(DestroyQueryPool) X(GetQueryPoolResults) X(CmdResetQueryPool) X(CmdWriteTimestamp) \
 X(CmdBeginRenderPass) X(CmdEndRenderPass) X(CmdNextSubpass) X(CmdBindPipeline) \
 X(CmdBindVertexBuffers) X(CmdBindDescriptorSets) X(CmdDraw) X(CmdPipelineBarrier) X(CmdCopyImageToBuffer)
#define PFN_ENTRY(name) inline PFN_vk##name vk##name=nullptr;
INSTANCE_COMMANDS(PFN_ENTRY)
DEVICE_COMMANDS(PFN_ENTRY)
#undef PFN_ENTRY

// A single-device, headless test process. There is no surface or swapchain.
struct Context {
#ifdef _WIN32
    HMODULE module=nullptr;
#else
    void* module=nullptr;
#endif
    VkInstance instance{};
    VkPhysicalDevice card{};
    VkPhysicalDeviceProperties properties{};
    VkPhysicalDeviceMemoryProperties memory{};
    VkDevice device{};
    VkQueue queue{};
    VkCommandPool pool{};
    VkCommandBuffer commands{};
    VkFence fence{};
    VkQueryPool queries{};
    uint32_t family=0,timestampBits=0;
    VkFormat depthFormat=VK_FORMAT_UNDEFINED;
    Context()=default;
    Context(const Context&)=delete;
    Context& operator=(const Context&)=delete;
    ~Context(){
        if(device&&vkDestroyDevice){
            if(vkDeviceWaitIdle)vkDeviceWaitIdle(device);
            if(queries)vkDestroyQueryPool(device,queries,nullptr);
            if(fence)vkDestroyFence(device,fence,nullptr);
            if(pool)vkDestroyCommandPool(device,pool,nullptr);
            vkDestroyDevice(device,nullptr);
        }
        if(instance&&vkDestroyInstance)vkDestroyInstance(instance,nullptr);
#ifdef _WIN32
        if(module)FreeLibrary(module);
#else
        if(module)dlclose(module);
#endif
    }
    void init(uint32_t adapter,bool validation){
#ifdef _WIN32
        module=LoadLibraryExW(L"vulkan-1.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        ensure(module!=nullptr,"No Vulkan runtime in System32. Install the graphics vendor driver.");
        auto proc=reinterpret_cast<PFN_vkGetInstanceProcAddr>(GetProcAddress(module,"vkGetInstanceProcAddr"));
#else
        module=dlopen("libvulkan.so",RTLD_NOW|RTLD_LOCAL);
        if(!module)module=dlopen("libvulkan.so.1",RTLD_NOW|RTLD_LOCAL);
        ensure(module!=nullptr,"Vulkan loader is unavailable");
        auto proc=reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(module,"vkGetInstanceProcAddr"));
#endif
        ensure(proc!=nullptr,"No Vulkan entry point");
        auto create=reinterpret_cast<PFN_vkCreateInstance>(proc(nullptr,"vkCreateInstance"));
        ensure(create!=nullptr,"No vkCreateInstance");
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        app.pApplicationName="Atria Subpasses";app.applicationVersion=VK_MAKE_VERSION(3,0,0);
        app.pEngineName="Atria";app.apiVersion=VK_API_VERSION_1_0;
        VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        ci.pApplicationInfo=&app;
        const char* layer="VK_LAYER_KHRONOS_validation";
        if(validation){ci.enabledLayerCount=1;ci.ppEnabledLayerNames=&layer;}
        VK_OK(create(&ci,nullptr,&instance));
#define LOAD_I(name) vk##name=reinterpret_cast<PFN_vk##name>(proc(instance,"vk"#name));ensure(vk##name!=nullptr,"Missing vk"#name);
        INSTANCE_COMMANDS(LOAD_I)
#undef LOAD_I
        uint32_t count=0;
        VK_OK(vkEnumeratePhysicalDevices(instance,&count,nullptr));
        ensure(count>0&&adapter<count,"No Vulkan adapter at requested index");
        vector<VkPhysicalDevice> cards(count);
        VK_OK(vkEnumeratePhysicalDevices(instance,&count,cards.data()));card=cards[adapter];
        vkGetPhysicalDeviceProperties(card,&properties);
        vkGetPhysicalDeviceMemoryProperties(card,&memory);
        vkGetPhysicalDeviceQueueFamilyProperties(card,&count,nullptr);
        vector<VkQueueFamilyProperties> queues(count);
        vkGetPhysicalDeviceQueueFamilyProperties(card,&count,queues.data());
        for(family=0;family<count;++family)
            if(queues[family].queueCount&&(queues[family].queueFlags&VK_QUEUE_GRAPHICS_BIT))break;
        ensure(family<count,"No graphics queue");
        timestampBits=queues[family].timestampValidBits;
        for(auto format:{VK_FORMAT_D16_UNORM,VK_FORMAT_D32_SFLOAT,VK_FORMAT_D24_UNORM_S8_UINT}){
            VkFormatProperties p{};
            vkGetPhysicalDeviceFormatProperties(card,format,&p);
            if(p.optimalTilingFeatures&VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT){depthFormat=format;break;}
        }
        ensure(depthFormat!=VK_FORMAT_UNDEFINED,"No depth attachment format");
        float priority=1;
        VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
        q.queueFamilyIndex=family;q.queueCount=1;q.pQueuePriorities=&priority;
        VkDeviceCreateInfo d{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
        d.queueCreateInfoCount=1;d.pQueueCreateInfos=&q;
        VK_OK(vkCreateDevice(card,&d,nullptr,&device));
#define LOAD_D(name) vk##name=reinterpret_cast<PFN_vk##name>(vkGetDeviceProcAddr(device,"vk"#name));ensure(vk##name!=nullptr,"Missing vk"#name);
        DEVICE_COMMANDS(LOAD_D)
#undef LOAD_D
        vkGetDeviceQueue(device,family,0,&queue);
        VkCommandPoolCreateInfo pc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pc.queueFamilyIndex=family;pc.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        VK_OK(vkCreateCommandPool(device,&pc,nullptr,&pool));
        VkCommandBufferAllocateInfo ac{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ac.commandPool=pool;ac.commandBufferCount=1;ac.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        VK_OK(vkAllocateCommandBuffers(device,&ac,&commands));
        VkFenceCreateInfo fc{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        VK_OK(vkCreateFence(device,&fc,nullptr,&fence));
        if(timestampBits){
            VkQueryPoolCreateInfo qc{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
            qc.queryType=VK_QUERY_TYPE_TIMESTAMP;qc.queryCount=2;
            VK_OK(vkCreateQueryPool(device,&qc,nullptr,&queries));
        }
        std::cout<<"Vulkan "<<VK_VERSION_MAJOR(properties.apiVersion)<<'.'<<VK_VERSION_MINOR(properties.apiVersion)
                 <<'.'<<VK_VERSION_PATCH(properties.apiVersion)<<" | "<<properties.deviceName<<" | family "<<family
                 <<" | timestamp bits "<<timestampBits<<" period "<<properties.limits.timestampPeriod<<" ns\n";
    }
    uint32_t choose(uint32_t bits,VkMemoryPropertyFlags required,VkMemoryPropertyFlags prefer)const{
        uint32_t fallback=UINT32_MAX;
        for(uint32_t i=0;i<memory.memoryTypeCount;++i){
            auto flags=memory.memoryTypes[i].propertyFlags;
            if(!(bits&(1u<<i))||(flags&required)!=required)continue;
            if((flags&VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT)&&!(prefer&VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT))continue;
            if((flags&prefer)==prefer)return i;
            if(fallback==UINT32_MAX)fallback=i;
        }
        ensure(fallback!=UINT32_MAX,"No compatible image or buffer memory type");
        return fallback;
    }
    double submit(){
        VkSubmitInfo info{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        info.commandBufferCount=1;info.pCommandBuffers=&commands;
        VK_OK(vkResetFences(device,1,&fence));
        VK_OK(vkQueueSubmit(queue,1,&info,fence));
        VK_OK(vkWaitForFences(device,1,&fence,VK_TRUE,UINT64_MAX));
        if(!timestampBits)return 0.;
        uint64_t t[2]{};
        VK_OK(vkGetQueryPoolResults(device,queries,0,2,sizeof(t),t,sizeof(uint64_t),VK_QUERY_RESULT_64_BIT|VK_QUERY_RESULT_WAIT_BIT));
        const uint64_t mask=timestampBits<64?((uint64_t(1)<<timestampBits)-1):UINT64_MAX;
        return double((t[1]-t[0])&mask)*properties.limits.timestampPeriod/1.e6;
    }
};
#undef INSTANCE_COMMANDS
#undef DEVICE_COMMANDS

struct Image {
    VkImage handle{};
    VkImageView view{};
    bool lazy=false;
};
struct Buffer{VkBuffer handle{};VkDeviceMemory memory{};VkDeviceSize size=0;bool coherent=false;};
struct Resources {
    Context& ctx;
    VkDevice device;
    vector<std::function<void()>> dispose;
    explicit Resources(Context& context):ctx(context),device(context.device){}
    Resources(const Resources&)=delete;
    Resources& operator=(const Resources&)=delete;
    ~Resources(){
        vkDeviceWaitIdle(device);
        for(auto i=dispose.rbegin();i!=dispose.rend();++i)(*i)();
    }
    VkDeviceMemory allocate(VkMemoryRequirements requirements,uint32_t index){
        VkMemoryAllocateInfo info{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        info.allocationSize=requirements.size;info.memoryTypeIndex=index;
        VkDeviceMemory block{};
        VK_OK(vkAllocateMemory(device,&info,nullptr,&block));
        dispose.emplace_back([this,block]{vkFreeMemory(device,block,nullptr);});
        return block;
    }
    Buffer buffer(VkDeviceSize bytes,VkBufferUsageFlags usage){
        VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bi.size=bytes;bi.usage=usage;bi.sharingMode=VK_SHARING_MODE_EXCLUSIVE;
        Buffer b{};b.size=bytes;
        VK_OK(vkCreateBuffer(device,&bi,nullptr,&b.handle));
        VkMemoryRequirements req{};vkGetBufferMemoryRequirements(device,b.handle,&req);
        try{
            auto type=ctx.choose(req.memoryTypeBits,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
            b.coherent=(ctx.memory.memoryTypes[type].propertyFlags&VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)!=0;
            b.memory=allocate(req,type);
        }catch(...){vkDestroyBuffer(device,b.handle,nullptr);throw;}
        dispose.emplace_back([this,b]{vkDestroyBuffer(device,b.handle,nullptr);});
        VK_OK(vkBindBufferMemory(device,b.handle,b.memory,0));return b;
    }
    void transfer(Buffer b,void* data,bool upload){
        void* mapped=nullptr;
        VK_OK(vkMapMemory(device,b.memory,0,VK_WHOLE_SIZE,0,&mapped));
        VkMappedMemoryRange range{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE};
        range.memory=b.memory;range.size=VK_WHOLE_SIZE;
        VkResult status=VK_SUCCESS;
        if(!upload&&!b.coherent)status=vkInvalidateMappedMemoryRanges(device,1,&range);
        if(status==VK_SUCCESS){
            if(upload)std::memcpy(mapped,data,size_t(b.size));
            else std::memcpy(data,mapped,size_t(b.size));
        }
        if(upload&&!b.coherent)status=vkFlushMappedMemoryRanges(device,1,&range);
        vkUnmapMemory(device,b.memory);check(status,"Host memory visibility");
    }
    Image image(VkExtent2D extent,VkFormat format,VkImageUsageFlags usage,bool depth=false){
        VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ii.imageType=VK_IMAGE_TYPE_2D;ii.format=format;ii.extent={extent.width,extent.height,1};
        ii.mipLevels=1;ii.arrayLayers=1;ii.samples=VK_SAMPLE_COUNT_1_BIT;
        ii.tiling=VK_IMAGE_TILING_OPTIMAL;ii.usage=usage;ii.sharingMode=VK_SHARING_MODE_EXCLUSIVE;
        ii.initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;
        Image out{};
        VK_OK(vkCreateImage(device,&ii,nullptr,&out.handle));
        VkMemoryRequirements req{};vkGetImageMemoryRequirements(device,out.handle,&req);
        VkDeviceMemory block{};
        try{
            auto flags=(usage&VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT)?VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT:VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
            auto type=ctx.choose(req.memoryTypeBits,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,flags);
            out.lazy=(ctx.memory.memoryTypes[type].propertyFlags&VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT)!=0;
            block=allocate(req,type);
        }catch(...){vkDestroyImage(device,out.handle,nullptr);throw;}
        dispose.emplace_back([this,out]{vkDestroyImage(device,out.handle,nullptr);});
        VK_OK(vkBindImageMemory(device,out.handle,block,0));
        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image=out.handle;vi.viewType=VK_IMAGE_VIEW_TYPE_2D;vi.format=format;
        vi.subresourceRange.aspectMask=depth?VK_IMAGE_ASPECT_DEPTH_BIT:VK_IMAGE_ASPECT_COLOR_BIT;
        if(format==VK_FORMAT_D24_UNORM_S8_UINT)vi.subresourceRange.aspectMask|=VK_IMAGE_ASPECT_STENCIL_BIT;
        vi.subresourceRange.levelCount=vi.subresourceRange.layerCount=1;
        VK_OK(vkCreateImageView(device,&vi,nullptr,&out.view));
        dispose.emplace_back([this,out]{vkDestroyImageView(device,out.view,nullptr);});
        return out;
    }
};
} // namespace mobile
