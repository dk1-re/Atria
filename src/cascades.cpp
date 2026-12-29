#include "renderer.hpp"
namespace atria {
void SunCascades::allocate(int side){
    require(side==512||side==1024||side==2048,"Expected 512, 1024 or 2048 cascade texels");
    if(size==side)return;
    release();
    glCreateTextures(GL_TEXTURE_2D_ARRAY,1,&map.id);
    glTextureStorage3D(map,1,GL_DEPTH_COMPONENT24,side,side,count);
    map.storage(texturePayload(GL_DEPTH_COMPONENT24,side,side,count));
    // Read raw blockers and filtered depth comparisons from the same storage.
    glTextureParameteri(map,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
    glTextureParameteri(map,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    glTextureParameteri(map,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTextureParameteri(map,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glCreateSamplers(1,&compare.id);
    glSamplerParameteri(compare,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glSamplerParameteri(compare,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glSamplerParameteri(compare,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glSamplerParameteri(compare,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glSamplerParameteri(compare,GL_TEXTURE_COMPARE_MODE,GL_COMPARE_REF_TO_TEXTURE);
    glSamplerParameteri(compare,GL_TEXTURE_COMPARE_FUNC,GL_LEQUAL);
    glCreateFramebuffers(1,&fbo.id);
    glNamedFramebufferDrawBuffer(fbo,GL_NONE);
    glNamedFramebufferReadBuffer(fbo,GL_NONE);
    size=side;
    checkGL("Cascaded shadow array");
}
void Renderer::sunCascades(const Settings& s){
    auto& c=cascades;c.allocate(s.cascadeSize);
    const auto& camera=s.camera; // Always fit the unjittered frustum.
    const float near=camera.nearClip;
    const float end=std::min(camera.farClip,std::max(near+.1f,std::min(60.f,2.6f*s.shadowExtent)));
    const float tangent=std::tan(glm::radians(camera.fov)*.5f);
    const float aspect=float(targets.w)/targets.h;
    const vec3 forward=glm::normalize(camera.look-camera.eye);
    const vec3 up=std::abs(sun.z)>.999f?vec3(0,1,0):vec3(0,0,1);
    const mat4 axes=glm::lookAt(vec3(0),-sun,up);
    const float anchor=(axes*vec4(s.shadowCenter,1)).z;
    c.changes=0;
    for(int i=0;i<c.count;++i){
        float fraction=float(i+1)/c.count;
        float logarithmic=near*std::pow(end/near,fraction);
        c.farEnds[i]=i==c.count-1?end:glm::mix(near+(end-near)*fraction,logarithmic,.71f);
        float previous=i==0?near:c.farEnds[i-1];
        c.blendStart[i]=glm::mix(previous,c.farEnds[i],.87f);
        const float first=i==0?near:c.blendStart[i-1];
        const float last=c.farEnds[i];
        const float centerDepth=(first+last)*.5f;
        const vec3 middle=camera.eye+forward*centerDepth;
        // Enclose the eight corners in a sphere, independent of camera angle.
        // Padding keeps the largest PCSS kernel inside the map at all resolutions.
        float radius=glm::length(vec3(last*tangent*aspect,last*tangent,last-centerDepth));
        radius=std::ceil(radius*16.f/(1.f-60.f/c.size))/16.f;
        const float pitch=2*radius/c.size;
        vec3 center=vec3(axes*vec4(middle,1));
        center.x=std::round(center.x/pitch)*pitch;
        center.y=std::round(center.y/pitch)*pitch;
        // Stable near/far planes include off-camera casters on the sun side.
        const float reach=std::max(s.shadowDistance+1.f,2.f*s.shadowExtent);
        const float halfZ=std::ceil(std::max(reach,std::abs(center.z-anchor)+radius+2.f));
        center.z=anchor+halfZ;
        const mat4 matrix=glm::ortho(-radius,radius,-radius,radius,0.f,2*halfZ)
                         *glm::translate(mat4(1),-center)*axes;
        c.texel[i]=pitch;c.span[i]=2*halfZ;
        if(c.valid&&!sunRebuilt&&matrix==c.vp[i])continue;
        c.vp[i]=matrix;c.changes|=1u<<i;
        glNamedFramebufferTextureLayer(c.fbo,GL_DEPTH_ATTACHMENT,c.map,0,i);
        require(glCheckNamedFramebufferStatus(c.fbo,GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE,"Incomplete cascade");
        glBindFramebuffer(GL_FRAMEBUFFER,c.fbo);glViewport(0,0,c.size,c.size);
        glClear(GL_DEPTH_BUFFER_BIT);
        glEnable(GL_POLYGON_OFFSET_FILL);glPolygonOffset(1.25f,1.5f);
        pipe.depth.use();pipe.depth.set("uVP",matrix);
        drawScene(pipe.depth,Pass::Shadow,matrix);
        glDisable(GL_POLYGON_OFFSET_FILL);
    }
    c.valid=true;
}
void Renderer::bindSun(const Program& p,const Settings& s,bool capture) const {
    const bool use=!capture&&s.useCascades();
    const bool contact=!capture&&s.useContact();
    p.set("uSunStyle",use?int(s.sunFilter):0);
    p.set("uContact",int(contact));
    p.set("uDebugSun",!capture&&s.sunView()?int(s.inspect)-int(Inspect::Cascades)+1:0);
    if(use){
        auto& c=cascades;
        glBindTextureUnit(13,c.map);glBindSampler(13,c.compare);
        glBindTextureUnit(14,c.map);
        p.set("uEnd",c.farEnds);p.set("uFadeAt",c.blendStart);
        p.set("uTexel",c.texel);p.set("uSpan",c.span);
        p.set("uSunSlope",std::tan(glm::radians(s.sunRadius)));
        glProgramUniformMatrix4fv(p.obj,p.loc("uCascade[0]"),c.count,GL_FALSE,glm::value_ptr(c.vp[0]));
    }
    if(contact)glBindTextureUnit(15,contacts.color);
}
void Renderer::contactPass(const Settings& s){
    auto& t=targets;
    if(contacts.width!=t.w||contacts.height!=t.h)contacts.init(t.w,t.h,GL_RG16F);
    contacts.bind();glBindTextureUnit(0,hiZ.range);
    auto& p=pipe.contact;
    bindCamera(p,frameCamera,t.w,t.h);p.set("uSun",sun);
    p.set("uDistance",s.contactLength);p.set("uLastLevel",hiZ.levels-1);
    quad(p);
}
}
