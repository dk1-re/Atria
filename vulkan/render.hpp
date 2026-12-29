#pragma once
#include "context.hpp"
#include "passes.hpp"
#include "sculpture.hpp"

namespace mobile {
struct Variant:Resources {
    VkExtent2D extent{};
    static constexpr auto rgba=VK_FORMAT_R8G8B8A8_UNORM;
    VkFormat format=rgba;
    bool fused=false;
    Image a,b,depth,output;
    Buffer vertices,download;
    uint32_t vertexCount=0;
    VkRenderPass first{},last{};
    VkFramebuffer fbFirst{},fbLast{};
    VkDescriptorSet inputSet{};
    VkPipelineLayout meshLayout{},lightLayout{};
    VkPipeline mesh{},light{};
    template<typename Handle,typename Destroy>void own(Handle object,Destroy destroy){
        dispose.emplace_back([d=device,object,destroy]{destroy(d,object,nullptr);});
    }
    explicit Variant(Context& c):Resources(c){}
    void init(VkExtent2D viewport,Buffer data,uint32_t count,bool merged,bool wide){
        extent=viewport;vertices=data;vertexCount=count;fused=merged;
        format=wide?VK_FORMAT_R16G16B16A16_SFLOAT:rgba;
        VkFormatProperties features{};
        vkGetPhysicalDeviceFormatProperties(ctx.card,format,&features);
        ensure((features.optimalTilingFeatures&VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT)!=0,
               "Selected G-buffer format not renderable");
        const VkImageUsageFlags usage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT|
                                         (fused?VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT:0);
        a=image(extent,format,usage);b=image(extent,format,usage);
        depth=image(extent,ctx.depthFormat,VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT,true);
        output=image(extent,rgba,VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
        download=buffer(VkDeviceSize(extent.width)*extent.height*4,VK_BUFFER_USAGE_TRANSFER_DST_BIT);
        first=renderPass(true,fused);
        if(fused){
            last=first;
            fbLast=fbFirst=framebuffer(first,{a.view,b.view,depth.view,output.view});
        }else{
            last=renderPass(false,true);
            fbFirst=framebuffer(first,{a.view,b.view,depth.view});
            fbLast=framebuffer(last,{a.view,b.view,output.view});
        }
        descriptors();
        mesh=pipeline(false);light=pipeline(true);
    }
    VkRenderPass renderPass(bool geometry,bool lighting){
        const bool merge=geometry&&lighting;
        constexpr auto color=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        constexpr auto read=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        constexpr auto depthLayout=VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        VkAttachmentDescription g{};
        g.format=format;g.samples=VK_SAMPLE_COUNT_1_BIT;
        g.loadOp=geometry?VK_ATTACHMENT_LOAD_OP_CLEAR:VK_ATTACHMENT_LOAD_OP_LOAD;
        g.storeOp=lighting?VK_ATTACHMENT_STORE_OP_DONT_CARE:VK_ATTACHMENT_STORE_OP_STORE;
        g.stencilLoadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE;g.stencilStoreOp=VK_ATTACHMENT_STORE_OP_DONT_CARE;
        g.initialLayout=geometry?VK_IMAGE_LAYOUT_UNDEFINED:read;g.finalLayout=lighting?read:color;
        vector<VkAttachmentDescription> attachments{g,g};
        if(geometry){
            auto z=g;z.format=ctx.depthFormat;z.storeOp=VK_ATTACHMENT_STORE_OP_DONT_CARE;
            z.finalLayout=depthLayout;attachments.push_back(z);
        }
        if(lighting){
            auto o=g;o.format=rgba;o.loadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE;o.storeOp=VK_ATTACHMENT_STORE_OP_STORE;
            o.initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;o.finalLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;attachments.push_back(o);
        }
        VkAttachmentReference writes[]={{0,color},{1,color}},z{2,depthLayout};
        VkAttachmentReference inputs[]={{0,read},{1,read}},screen{merge?3u:2u,color};
        VkSubpassDescription meshPass{},lightPass{};
        meshPass.pipelineBindPoint=lightPass.pipelineBindPoint=VK_PIPELINE_BIND_POINT_GRAPHICS;
        meshPass.colorAttachmentCount=2;meshPass.pColorAttachments=writes;meshPass.pDepthStencilAttachment=&z;
        lightPass.inputAttachmentCount=2;lightPass.pInputAttachments=inputs;
        lightPass.colorAttachmentCount=1;lightPass.pColorAttachments=&screen;
        vector<VkSubpassDescription> sub;
        if(geometry)sub.push_back(meshPass);
        if(lighting)sub.push_back(lightPass);
        vector<VkSubpassDependency> deps;
        if(merge)deps.push_back({0,1,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                         VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,VK_ACCESS_INPUT_ATTACHMENT_READ_BIT,VK_DEPENDENCY_BY_REGION_BIT});
        if(lighting)deps.push_back({merge?1u:0u,VK_SUBPASS_EXTERNAL,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,VK_ACCESS_TRANSFER_READ_BIT,0});
        VkRenderPassCreateInfo ri{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        ri.attachmentCount=uint32_t(attachments.size());ri.pAttachments=attachments.data();
        ri.subpassCount=uint32_t(sub.size());ri.pSubpasses=sub.data();
        ri.dependencyCount=uint32_t(deps.size());ri.pDependencies=deps.data();
        VkRenderPass pass{};VK_OK(vkCreateRenderPass(device,&ri,nullptr,&pass));own(pass,vkDestroyRenderPass);
        return pass;
    }
    VkFramebuffer framebuffer(VkRenderPass pass,const vector<VkImageView>& views){
        VkFramebufferCreateInfo fi{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        fi.renderPass=pass;fi.attachmentCount=uint32_t(views.size());fi.pAttachments=views.data();
        fi.width=extent.width;fi.height=extent.height;fi.layers=1;
        VkFramebuffer fb{};VK_OK(vkCreateFramebuffer(device,&fi,nullptr,&fb));own(fb,vkDestroyFramebuffer);
        return fb;
    }
    void descriptors(){
        VkDescriptorSetLayoutBinding bindings[2]{};
        for(uint32_t i=0;i<2;++i)bindings[i]={i,VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT,1,VK_SHADER_STAGE_FRAGMENT_BIT,nullptr};
        VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        li.bindingCount=2;li.pBindings=bindings;
        VkDescriptorSetLayout set{};
        VK_OK(vkCreateDescriptorSetLayout(device,&li,nullptr,&set));own(set,vkDestroyDescriptorSetLayout);
        VkPipelineLayoutCreateInfo pi{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        VK_OK(vkCreatePipelineLayout(device,&pi,nullptr,&meshLayout));own(meshLayout,vkDestroyPipelineLayout);
        pi.setLayoutCount=1;pi.pSetLayouts=&set;
        VK_OK(vkCreatePipelineLayout(device,&pi,nullptr,&lightLayout));own(lightLayout,vkDestroyPipelineLayout);
        VkDescriptorPoolSize count{VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT,2};
        VkDescriptorPoolCreateInfo ci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        ci.maxSets=1;ci.poolSizeCount=1;ci.pPoolSizes=&count;
        VkDescriptorPool pool{};
        VK_OK(vkCreateDescriptorPool(device,&ci,nullptr,&pool));own(pool,vkDestroyDescriptorPool);
        VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        alloc.descriptorPool=pool;alloc.descriptorSetCount=1;alloc.pSetLayouts=&set;
        VK_OK(vkAllocateDescriptorSets(device,&alloc,&inputSet));
        VkDescriptorImageInfo colors[2]{};
        VkWriteDescriptorSet writes[2]{};
        for(uint32_t i=0;i<2;++i){
            colors[i].imageView=i?b.view:a.view;colors[i].imageLayout=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            writes[i].sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[i].dstSet=inputSet;writes[i].dstBinding=i;writes[i].descriptorCount=1;
            writes[i].descriptorType=VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT;writes[i].pImageInfo=&colors[i];
        }
        vkUpdateDescriptorSets(device,2,writes,0,nullptr);
    }
    template<size_t N>VkShaderModule shader(const uint32_t (&words)[N]){
        VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        mi.pCode=words;mi.codeSize=sizeof(words);
        VkShaderModule module{};
        VK_OK(vkCreateShaderModule(device,&mi,nullptr,&module));own(module,vkDestroyShaderModule);
        return module;
    }
    VkPipeline pipeline(bool isLight){
        VkPipelineShaderStageCreateInfo stages[2]{};
        for(auto& stage:stages){stage.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;stage.pName="main";}
        stages[0].stage=VK_SHADER_STAGE_VERTEX_BIT;
        stages[0].module=isLight?shader(passes::screenVert):shader(passes::sceneVert);
        stages[1].stage=VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[1].module=isLight?shader(passes::lightFrag):shader(passes::gbufferFrag);
        VkVertexInputBindingDescription layout{0,sizeof(orbit::Vertex),VK_VERTEX_INPUT_RATE_VERTEX};
        VkVertexInputAttributeDescription attr[3]{};
        for(uint32_t i=0;i<3;++i)attr[i]={i,0,VK_FORMAT_R32G32B32A32_SFLOAT,i*16};
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        vi.vertexBindingDescriptionCount=1;vi.pVertexBindingDescriptions=&layout;
        vi.vertexAttributeDescriptionCount=isLight?1:3;vi.pVertexAttributeDescriptions=attr;
        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkViewport viewport{0,0,float(extent.width),float(extent.height),0,1};
        VkRect2D scissor{{0,0},extent};
        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vp.viewportCount=1;vp.pViewports=&viewport;vp.scissorCount=1;vp.pScissors=&scissor;
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode=VK_POLYGON_MODE_FILL;rs.cullMode=VK_CULL_MODE_NONE;
        rs.frontFace=VK_FRONT_FACE_COUNTER_CLOCKWISE;rs.lineWidth=1.f;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        ds.depthTestEnable=ds.depthWriteEnable=isLight?VK_FALSE:VK_TRUE;ds.depthCompareOp=VK_COMPARE_OP_LESS;
        VkPipelineColorBlendAttachmentState ba[2]{};
        for(auto& x:ba)x.colorWriteMask=0xf;
        VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        blend.attachmentCount=isLight?1:2;blend.pAttachments=ba;
        VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        info.stageCount=2;info.pStages=stages;info.pVertexInputState=&vi;info.pInputAssemblyState=&ia;
        info.pViewportState=&vp;info.pRasterizationState=&rs;info.pMultisampleState=&ms;
        info.pDepthStencilState=&ds;info.pColorBlendState=&blend;
        info.layout=isLight?lightLayout:meshLayout;info.renderPass=isLight?last:first;info.subpass=isLight&&fused?1:0;
        VkPipeline result{};
        VK_OK(vkCreateGraphicsPipelines(device,VK_NULL_HANDLE,1,&info,nullptr,&result));own(result,vkDestroyPipeline);
        return result;
    }
    void record(bool capture){
        auto cmd=ctx.commands;
        VK_OK(vkResetCommandBuffer(cmd,0));
        VkCommandBufferBeginInfo start{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        start.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        VK_OK(vkBeginCommandBuffer(cmd,&start));
        if(ctx.queries){
            vkCmdResetQueryPool(cmd,ctx.queries,0,2);
            vkCmdWriteTimestamp(cmd,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,ctx.queries,0);
        }
        VkClearValue clear[3]{};
        clear[0].color={{.009f,.021f,.052f,.34f}};
        clear[1].color={{.5f,.5f,1,0}};
        clear[2].depthStencil={1,0};
        VkRenderPassBeginInfo begin{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        begin.renderPass=first;begin.framebuffer=fbFirst;begin.renderArea={{0,0},extent};
        begin.clearValueCount=3;begin.pClearValues=clear;
        vkCmdBeginRenderPass(cmd,&begin,VK_SUBPASS_CONTENTS_INLINE);
        VkDeviceSize zero=0;
        vkCmdBindVertexBuffers(cmd,0,1,&vertices.handle,&zero);
        vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,mesh);
        vkCmdDraw(cmd,vertexCount,1,0,0);
        if(fused){
            vkCmdNextSubpass(cmd,VK_SUBPASS_CONTENTS_INLINE);
        }else{
            vkCmdEndRenderPass(cmd);
            VkImageMemoryBarrier barriers[2]{};
            for(int i=0;i<2;++i){
                auto& t=barriers[i];t.sType=VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
                t.image=i?b.handle:a.handle;t.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
                t.oldLayout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
                t.newLayout=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                t.srcQueueFamilyIndex=t.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
                t.srcAccessMask=VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
                t.dstAccessMask=VK_ACCESS_INPUT_ATTACHMENT_READ_BIT|VK_ACCESS_COLOR_ATTACHMENT_READ_BIT;
            }
            vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                 VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT|VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                 0,0,nullptr,0,nullptr,2,barriers);
            begin.renderPass=last;begin.framebuffer=fbLast;begin.clearValueCount=0;begin.pClearValues=nullptr;
            vkCmdBeginRenderPass(cmd,&begin,VK_SUBPASS_CONTENTS_INLINE);
        }
        vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,light);
        vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,lightLayout,0,1,&inputSet,0,nullptr);
        vkCmdBindVertexBuffers(cmd,0,1,&vertices.handle,&zero);
        vkCmdDraw(cmd,3,1,vertexCount,0);
        vkCmdEndRenderPass(cmd);
        if(ctx.queries)vkCmdWriteTimestamp(cmd,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,ctx.queries,1);
        if(capture){
            VkBufferImageCopy copy{};copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
            copy.imageExtent={extent.width,extent.height,1};
            vkCmdCopyImageToBuffer(cmd,output.handle,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,download.handle,1,&copy);
            VkMemoryBarrier end{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            end.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;end.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
            vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&end,0,nullptr,0,nullptr);
        }
        VK_OK(vkEndCommandBuffer(cmd));
    }
    vector<uint8_t> capture(){
        record(true);ctx.submit();
        vector<uint8_t> result(size_t(download.size));transfer(download,result.data(),false);return result;
    }
};
} // namespace mobile
