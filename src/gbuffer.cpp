#include "renderer.hpp"
namespace atria {
void Pipelines::Resolve::build(const string& defines) {
    single.build("screen.vert","deferred.frag",defines);
    uniform4.build("screen.vert","deferred.frag",defines+"#define UNIFORM_4X\n");
    sample4.build("screen.vert","deferred.frag",defines+"#define PER_SAMPLE\n");
}
void GBuffer::init(const Surface& hdr,bool packed,int samples) {
    // The prepass owns depth and stencil. The lighting FBO intentionally has
    // no depth attachment: it samples that same depth texture during resolve.
    const std::array<GLenum,4> formats={GL_RGBA8,GL_RG16,GL_R11F_G11F_B10F,GL_RGBA8};
    std::array<GLenum,4> draw{};
    size_t bytesPerSample=0;
    glCreateFramebuffers(1,&mrt.id);
    for(unsigned i=0;i<4;++i) {
        GLenum format=packed?formats[i]:GL_RGBA16F;
        auto& t=attributes[i];
        t=texture(samples==1?GL_TEXTURE_2D:GL_TEXTURE_2D_MULTISAMPLE,format,hdr.width,hdr.height,1,samples);
        if(samples==1) {
            glTextureParameteri(t,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
            glTextureParameteri(t,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        } else {
            GLint count=0,fixedXY=0;
            glGetTextureLevelParameteriv(t,0,GL_TEXTURE_SAMPLES,&count);
            glGetTextureLevelParameteriv(t,0,GL_TEXTURE_FIXED_SAMPLE_LOCATIONS,&fixedXY);
            require(count==samples&&fixedXY,"Unexpected MRT sample layout");
        }
        draw[i]=GL_COLOR_ATTACHMENT0+i;
        glNamedFramebufferTexture(mrt,draw[i],t,0);
        // Check the actual channel sizes returned by the driver.
        GLint bits=0;
        for(GLenum channel:{GL_TEXTURE_RED_SIZE,GL_TEXTURE_GREEN_SIZE,GL_TEXTURE_BLUE_SIZE,GL_TEXTURE_ALPHA_SIZE}){
            GLint n=0;glGetTextureLevelParameteriv(t,0,channel,&n);bits+=n;
        }
        require(bits==(packed?32:64),"Unexpected G-buffer attachment size");
        bytesPerSample+=size_t(bits)/8;
    }
    glNamedFramebufferTexture(mrt,GL_DEPTH_STENCIL_ATTACHMENT,hdr.depth,0);
    glNamedFramebufferDrawBuffers(mrt,4,draw.data());
    require(glCheckNamedFramebufferStatus(mrt,GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE,"Incomplete G-buffer");
    attach(colorOnly,hdr.color);
    bytes=bytesPerSample*hdr.width*hdr.height*samples;
    require(bytes==payload(hdr.width,hdr.height,packed,samples),"G-buffer payload mismatch");
    checkGL("G-buffer allocation");
}
void FrameTargets::prepareStencil(bool forceCombined) {
    if(edgeBytes)return;
    // Some implementations only expose a multisample stencil plane via D24S8.
    // In both cases this is a private allocation, never the sampled depth map.
    constexpr GLenum kind=GL_TEXTURE_2D_MULTISAMPLE;
    GLint count=0;
    glGetInternalformativ(kind,GL_STENCIL_INDEX8,GL_NUM_SAMPLE_COUNTS,1,&count);
    vector<GLint> counts(count);
    if(count)glGetInternalformativ(kind,GL_STENCIL_INDEX8,GL_SAMPLES,count,counts.data());
    bool standalone=!forceCombined&&std::find(counts.begin(),counts.end(),samples)!=counts.end();
    edgeStencil=texture(kind,standalone?GL_STENCIL_INDEX8:GL_DEPTH24_STENCIL8,w,h,1,samples);
    glCreateFramebuffers(1,&adaptiveTarget.id);
    glNamedFramebufferTexture(adaptiveTarget,GL_COLOR_ATTACHMENT0,multi.color,0);
    glNamedFramebufferTexture(adaptiveTarget,GL_STENCIL_ATTACHMENT,edgeStencil,0);
    glNamedFramebufferDrawBuffer(adaptiveTarget,GL_COLOR_ATTACHMENT0);
    require(glCheckNamedFramebufferStatus(adaptiveTarget,GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE,
            "Incomplete MSAA classification framebuffer");
    GLint bits=0,z=0;
    glGetNamedFramebufferAttachmentParameteriv(adaptiveTarget,GL_STENCIL_ATTACHMENT,GL_FRAMEBUFFER_ATTACHMENT_STENCIL_SIZE,&bits);
    glGetTextureLevelParameteriv(edgeStencil,0,GL_TEXTURE_DEPTH_SIZE,&z);
    info("Classification ",standalone?"S8":"D24S8"," | stencil bits ",bits," depth bits ",z);
    require(bits==8&&z==(standalone?0:24),"Unexpected classification format");
    edgeBytes=size_t(w)*h*samples*(bits+z)/8;
    checkGL("Adaptive stencil allocation");
}
void FrameTargets::selectBuffer(const Settings& s,bool retain) {
    bool needsStencil=s.deferred()&&samples==4&&s.splitLighting()&&s.viewMode!=15;
    if(!retain) {
        if(!needsStencil&&edgeBytes)releaseStencil();
        for(int i=0;i<2;++i)
            if(buffers[i].bytes&&(!s.deferred()||i!=int(s.packed)))buffers[i]=GBuffer{};
    }
    if(!s.deferred())return;
    if(needsStencil)prepareStencil();
    auto& g=buffers[int(s.packed)];
    if(!g.bytes)g.init(samples==1?hdr:multi,s.packed,samples);
}
} // namespace atria
