#include "renderer.hpp"
namespace atria {
namespace {
float halton(int index,int base) {
    float scale=1,answer=0;
    while(index>0) {scale/=base;answer+=float(index%base)*scale;index/=base;}
    return answer;
}
void attachOutputs(GLuint f,GLuint diagnostic,GLuint motion) {
    constexpr GLenum draw[]={GL_COLOR_ATTACHMENT0,GL_COLOR_ATTACHMENT1,GL_COLOR_ATTACHMENT2};
    glNamedFramebufferTexture(f,GL_COLOR_ATTACHMENT1,diagnostic,0);
    glNamedFramebufferTexture(f,GL_COLOR_ATTACHMENT2,motion,0);
    glNamedFramebufferDrawBuffers(f,3,draw);
    require(glCheckNamedFramebufferStatus(f,GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE,"Incomplete temporal MRT");
}
}
vec2 Temporal::offset(int index) {
    // Finite, exactly centred sequence. Eight phases fit the accumulation window.
    static const auto sequence=[](){
        std::array<vec2,8> offsets;
        vec2 mean(0);
        for(int i=0;i<8;++i) {
            offsets[i]={halton(i+1,2),halton(i+1,3)};
            mean+=offsets[i]/8.f;
        }
        for(auto& p:offsets)p-=mean;
        return offsets;
    }();
    return sequence[index%8];
}
void Temporal::begin(const Settings& s,FrameTargets& t,Camera& camera,vector<Placement>& items) {
    if(!s.useTemporal()){
        if(active) {
            invalidate();active=false;poses.clear();
            motionBuffer.reset();motions.clear();velocity.reset();diagnostic.reset();history={};width=height=0;
        }
        return;
    }
    active=true;
    if(width!=t.w||height!=t.h) {
        invalidate();width=t.w;height=t.h;
        history={};
        velocity=texture(GL_TEXTURE_2D,GL_RGBA16F,width,height);
        diagnostic=texture(GL_TEXTURE_2D,GL_RGBA8,width,height);
        if(!motionBuffer.id)buffer(motionBuffer,sizeof(Motion));
        for(auto& output:history){
            output.init(width,height);attachOutputs(output.fbo,diagnostic,velocity);
            const float zero[4]{};
            glClearTexImage(output.color,0,GL_RGBA,GL_FLOAT,zero);
        }
    }
    const auto& c=s.camera;
    const int flags=int(s.packed)|s.ibl<<1|s.shadows<<2|s.ssao<<3|s.normalMap<<4|s.localShadows<<5|
                    s.markers<<6|int(s.sky.style)<<7|int(s.probe)<<10|int(s.reflections)<<13|
                    int(s.sunFilter)<<16|s.contact<<18|s.resolve<<19|s.rt<<20|s.rtStride<<23|s.rtSamples<<26;
    Key current{s.scene,s.lights,flags,s.shadowBudget,s.path,s.name,s.environment};
    if(age>0&&(!(key==current)||std::abs(previousTime-s.time)>.35f||s.time<previousTime||
       poses.size()!=items.size()||glm::distance(c.eye,previousCamera.eye)>1.5f||
       previousCamera.nearClip!=c.nearClip||previousCamera.farClip!=c.farClip||
       std::abs(previousCamera.fov-c.fov)>6.f||
       glm::dot(glm::normalize(previousCamera.look-previousCamera.eye),glm::normalize(c.look-c.eye))<.94f||
       glm::dot(c.up,previousCamera.up)<.96f))invalidate();
    key=std::move(current);
    poses.resize(items.size());
    size_t i=0;
    for(const auto& spec:s.models)if(spec.visible){
        auto& pose=poses[i];auto& item=items[i++];
        if(age&&(pose.name!=spec.name||pose.model!=item.model))invalidate();
        item.previous=age?pose.world:item.transform;
        pose={item.model,spec.name,item.transform};
    }
    if(!age){
        settled=16;
        ++resets;
        previousVP=c.proj(float(width)/height)*c.view();
        for(auto& item:items)item.previous=item.transform;
    }
    // Estimate camera motion on a coarse frustum grid at two distances.
    // A uniform jitter radius avoids a projection discontinuity across tiles.
    cameraSpeed=0.f;
    if(age&&s.resolve){
        const mat4 now=c.proj(float(width)/height)*c.view();
        if(previousVP!=now){
            const glm::dmat4 toPrev=glm::dmat4(previousVP)*glm::inverse(glm::dmat4(now));
            double energy=0;
            for(int layer=0;layer<2;++layer){
                double depth=std::clamp(double(glm::distance(c.eye,c.look))*(layer?.34:1.0),
                                       double(c.nearClip)*1.1,double(c.farClip));
                double z=(c.farClip+c.nearClip-2.*c.farClip*c.nearClip/depth)/(c.farClip-c.nearClip);
                for(double y:{-.67,.67})for(double x:{-.67,.67}){
                    auto old=toPrev*glm::dvec4(x,y,z,1);
                    auto motion=(glm::dvec2(old)/std::max(.001,old.w)-glm::dvec2(x,y))*glm::dvec2(width,height)*.5;
                    energy+=glm::dot(motion,motion);
                }
            }
            cameraSpeed=float(std::sqrt(energy/8.));
        }
    }
    motionFactor=glm::smoothstep(.035f,.35f,cameraSpeed);
    previousTime=s.time;
    previousCamera=c;
    const float recovery=s.resolve?glm::smoothstep(0.f,8.f,float(settled)):1.f;
    const float radius=glm::mix(glm::mix(.57f,1.f,recovery),.20f,motionFactor);
    camera.jitter=offset(phase)*radius/vec2(width,height);
}
void Temporal::commit(const Camera& camera,int w,int h) {
    previousVP=camera.proj(float(w)/h)*camera.view();
    phase=(phase+1)%8;
    age=std::min(age+1,1000000);
    read=1-read;
}
void Renderer::accumulate(const Settings& s){
    auto& t=targets;auto& a=temporal;
    const bool tiled=!pipe.classicTAA&&s.resolve==1;
    auto& shader=tiled?pipe.temporalTiles:pipe.accumulate;
    if(!tiled)a.history[1-a.read].bind();
    glBindTextureUnit(0,t.hdr.color);glBindTextureUnit(1,t.hdr.depth);
    glBindTextureUnit(2,t.owner.color);glBindTextureUnit(3,a.history[a.read].color);
    glBindTextureUnit(4,t.volume.color);
    bindCamera(shader,frameCamera,t.w,t.h);
    shader.set("uPreviousVP",a.previousVP);
    // Reprojection is a function of the winning primitive, camera, and D24.
    // Compose in double before uploading one float matrix per moving instance.
    // No interpolated previous-clip varying is used for subpixel geometry.
    const auto inverseVP=glm::inverse(glm::dmat4(vp));
    const auto prior=glm::dmat4(a.previousVP);
    shader.set("uFromClip",mat4(prior*inverseVP));
    a.motions.clear();
    for(const auto& item:items){
        if(item.transform==item.previous||!item.model->triangles)continue;
        const Uint last=item.firstTriangle+Uint(item.model->triangles-1);
        const auto map=prior*glm::dmat4(item.previous)*glm::inverse(glm::dmat4(item.transform))*inverseVP;
        a.motions.push_back({{item.firstTriangle,last,0,0},mat4(map)});
    }
    if(!a.motions.empty())updateBuffer(a.motionBuffer,a.motions.size()*sizeof(Temporal::Motion),a.motions.data(),GL_STREAM_DRAW);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,3,a.motionBuffer);
    shader.set("uMoving",int(a.motions.size()));
    const bool stationary=a.age>0&&a.motions.empty()&&a.previousVP==s.camera.proj(float(t.w)/t.h)*s.camera.view();
    shader.set("uStationary",int(stationary));
    shader.set("uResponse",s.resolve);
    shader.set("uPan",a.motionFactor);
    // Restore the full projection radius and sharpening over eight frames.
    // A genuinely cold history still starts with a single sample.
    if(!a.age)a.settled=16;
    else if(!stationary)a.settled=0;
    else a.settled=std::min(16,a.settled+1);
    shader.set("uAge",a.age);shader.set("uHasFog",int(s.fog>0));
    if(tiled){
        glBindImageTexture(0,a.history[1-a.read].color,0,GL_FALSE,0,GL_WRITE_ONLY,GL_RGBA16F);
        glBindImageTexture(1,a.diagnostic,0,GL_FALSE,0,GL_WRITE_ONLY,GL_RGBA8);
        glBindImageTexture(2,a.velocity,0,GL_FALSE,0,GL_WRITE_ONLY,GL_RGBA16F);
        shader.use();glDispatchCompute((t.w+7)/8,(t.h+7)/8,1);
        glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT|GL_SHADER_IMAGE_ACCESS_BARRIER_BIT|
                        GL_FRAMEBUFFER_BARRIER_BIT|GL_TEXTURE_UPDATE_BARRIER_BIT);
        for(int i=0;i<3;++i)glBindImageTexture(i,0,0,GL_FALSE,0,GL_WRITE_ONLY,GL_RGBA16F);
    }else quad(shader);
    for(int i=0;i<5;++i)glBindTextureUnit(i,0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,3,0);
    a.commit(s.camera,t.w,t.h);
}
} // namespace atria
