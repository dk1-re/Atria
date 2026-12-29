#include "renderer.hpp"
namespace atria {
namespace {
constexpr GLbitfield visible=GL_SHADER_IMAGE_ACCESS_BARRIER_BIT|GL_TEXTURE_FETCH_BARRIER_BIT|
                             GL_TEXTURE_UPDATE_BARRIER_BIT|GL_BUFFER_UPDATE_BARRIER_BIT|GL_SHADER_STORAGE_BARRIER_BIT;
void writeOnly(GLuint slot,GLuint texture){
    glBindImageTexture(slot,texture,0,GL_FALSE,0,GL_WRITE_ONLY,GL_RGBA16F);
}
void compute(const Program& p,int w,int h){
    p.use();glDispatchCompute((w+7)/8,(h+7)/8,1);
    glMemoryBarrier(visible);
}
}
// At most one alternate grid for stride changes at the same resolution.
// Only storage is reused. History is invalidated on every transition.
void RayEffect::grid(int w,int h,int step,bool shadow,bool bounce){
    const int x=(w+step-1)/step,y=(h+step-1)/step;
    const bool same=w==width&&h==height;
    if(same&&matches(x,y,shadow,bounce))return;
    invalidate();
    const bool cache=same&&bool(low.id)==shadow&&bool(reflected.id)==bounce;
    auto& active=static_cast<RayGrid&>(*this);
    if(cache&&spare.matches(x,y,shadow,bounce)){
        std::swap(active,spare);
        ++hits;savedStores+=size_t(shadow?5:0)+size_t(bounce?(shadow?2:3):0);
        if(spare.payload()>cacheLimit)spare={};
    }else{
        if(cache&&active.payload()<=cacheLimit)spare=std::move(active);
        else spare={};
        active={};
        gridX=x;gridY=y;
        auto make=[&](){return texture(GL_TEXTURE_2D,GL_RGBA16F,x,y);};
        if(shadow){
            for(auto* pair:{&guide,&estimate})for(auto& t:*pair)t=make();
            low=make();
        }
        if(bounce){
            reflected=make();surfaceInfo=make();
            if(!shadow)glossScratch=make();
        }
    }
    if(shadow){
        if(!same||!light.id)light=texture(GL_TEXTURE_2D,GL_RGBA16F,w,h);
        const float zero[4]{};
        for(auto* pair:{&guide,&estimate})for(auto& t:*pair)glClearTexImage(t,0,GL_RGBA,GL_FLOAT,zero);
    }else light.reset();
    read=0;width=w;height=h;
}
void RayEffect::prepare(const Settings& s,const vector<Placement>& items,int w,int h,vec3 sunlight){
    require(s.rtStride>=1&&s.rtStride<=4&&s.rtSamples>=1&&s.rtSamples<=8,"Invalid ray budget");
    const bool resize=width!=w||height!=h||stride!=s.rtStride;
    const Uint builds=world.builds;
    motion.clear();
    if(age&&items.size()==world.transforms.size())for(size_t i=0;i<items.size();++i){
        auto& t=items[i];auto& old=world.transforms[i];
        if(t.transform==old.pose||!t.model->triangles)continue;
        Box prior=t.model->bounds.world(old.pose);
        auto lower=glm::min(prior.lo,t.bounds.lo),high=glm::max(prior.hi,t.bounds.hi);
        auto mapping=glm::dmat4(old.pose)*glm::inverse(glm::dmat4(t.transform));
        motion.push_back({{t.firstTriangle,t.firstTriangle+Uint(t.model->triangles-1),t.castsShadow?1u:0u,0u},
                          mat4(mapping),vec4((lower+high)*.5f,.5f*glm::length(high-lower))});
    }
    moved=world.update(items,s.useBounce());
    const auto& c=s.camera;
    if(resize||world.builds!=builds||s.scene!=scene||mode!=s.rt||samples!=s.rtSamples||
       angle!=s.rtAngle||s.time<time||s.time-time>.35f||glm::distance(c.eye,previous.eye)>1.5f||
       std::abs(c.fov-previous.fov)>6.f||previous.nearClip!=c.nearClip||previous.farClip!=c.farClip||
       glm::dot(sun,sunlight)<.9999f||glm::dot(c.up,previous.up)<.96f||
       glm::dot(glm::normalize(c.look-c.eye),glm::normalize(previous.look-previous.eye))<.94f)invalidate();
    mode=s.rt;time=s.time;angle=s.rtAngle;sun=sunlight;scene=s.scene;stride=s.rtStride;samples=s.rtSamples;
    grid(w,h,stride,s.useRays(),s.useBounce());
    if(!s.useRays())invalidate();
    if(!age){++resetCount;motion.clear();}
    if(!motion.empty())updateBuffer(receiverMotion,motion.size()*sizeof(MovingReceiver),motion.data(),GL_STREAM_DRAW);
    if(mode!=4&&s.useRays()&&!network.gpu.id)buffer(network.gpu,105*sizeof(vec4));
    if(mode==4&&network.parameters.empty())network.load(root/"models"/"visibility.mlp","visibility-residual",{16,16,8,1});
    if(captureFeatures){
        const size_t needed=size_t(gridX)*gridY*16*sizeof(float);
        if(needed>featureBytes){
            GLint64 limit=0;glGetInteger64v(GL_MAX_SHADER_STORAGE_BLOCK_SIZE,&limit);
            require(needed<=size_t(limit),"Feature dump exceeds SSBO size");
            buffer(features,needed,nullptr,GL_STREAM_READ);featureBytes=needed;
        }
    }
    if(collect&&!marks[0].id)for(auto& counter:marks)glGenQueries(1,&counter.id);
    checkGL("Ray target allocation");
}
void RayEffect::mark(int index){if(collect)glQueryCounter(marks[index],GL_TIMESTAMP);}
std::array<double,3> RayEffect::times()const{
    std::array<double,3> values{};
    require(collect&&marks.front().id,"Enable ray timers before measuring");
    GLuint64 previousTick=0;
    for(int i=0;i<4;++i){
        GLuint64 tick=0;glGetQueryObjectui64v(marks[i],GL_QUERY_RESULT,&tick);
        if(i)values[i-1]=double(tick-previousTick)*1.e-6;
        previousTick=tick;
    }
    return values;
}

void Renderer::setupTrace(const Settings& s,const Program& program)const{
    const auto& a=rays;
    bindCamera(program,frameCamera,targets.w,targets.h);
    program.set("uPacked",int(s.packed));program.set("uStride",a.stride);program.set("uSun",sun);
    program.set("uSpread",std::tan(glm::radians(a.angle)));
    program.set("uDistance",std::max(32.f,s.camera.farClip*2.f));
    glBindTextureUnit(0,targets.hdr.depth);glBindTextureUnit(1,targets.buffers[int(s.packed)].attributes[3]);
    glBindTextureUnit(3,targets.owner.color);
    glBindTextureUnit(4,a.estimate[a.read]);glBindTextureUnit(5,a.guide[a.read]);
    a.world.bind(program);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,5,a.receiverMotion);
    program.set("uReceivers",int(a.motion.size()));
}
void Renderer::unbindTrace(){
    writeOnly(0,0);writeOnly(1,0);
    for(int i=0;i<=5;++i)glBindTextureUnit(i,0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,0,lights);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,1,counts);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,2,indices);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,3,0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,4,tiled()?tileDepth.id:0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,5,framePruning==Pruning::Visible?occupied.id:0);
}
void Renderer::traceShadow(const Settings& s){
    auto& a=rays;
    auto& p=pipe.trace;
    a.mark(0);setupTrace(s,p);
    p.set("uOldVP",a.oldVP);p.set("uSampleCount",a.samples);p.set("uBase",0);
    p.set("uRefCount",0);p.set("uTimeIndex",(a.sequence+a.seed)%8192);p.set("uAge",a.age);
    const bool moving=s.camera.view()!=a.previous.view()||s.camera.fov!=a.previous.fov;
    p.set("uCap",moving?8:16);
    const int next=1-a.read;
    writeOnly(0,a.estimate[next]);writeOnly(1,a.guide[next]);
    compute(p,a.gridX,a.gridY);
    a.mark(1);timer.split(GpuBreak::Visibility);
    a.read=next;a.age=std::min(1000000,a.age+1);a.sequence=(a.sequence+1)%8192;
    a.oldVP=vp;a.previous=s.camera;
    auto& filter=pipe.traceFilter;
    glBindTextureUnit(0,a.estimate[next]);glBindTextureUnit(1,a.guide[next]);
    writeOnly(0,a.low);writeOnly(1,0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,3,a.network.gpu);
    glBindBufferBase(GL_UNIFORM_BUFFER,3,a.network.gpu);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,4,a.features);
    filter.set("uCapture",int(a.captureFeatures));filter.set("uFilter",a.mode);
    filter.set("uSpread",std::tan(glm::radians(a.angle)));filter.set("uSun",sun);
    compute(filter,a.gridX,a.gridY);
    glBindBufferBase(GL_UNIFORM_BUFFER,3,0);
    a.mark(2);timer.split(GpuBreak::Denoise);
    auto& up=pipe.traceResolve;
    bindCamera(up,frameCamera,targets.w,targets.h);
    up.set("uStride",a.stride);up.set("uPacked",int(s.packed));
    glBindTextureUnit(0,targets.hdr.depth);glBindTextureUnit(1,targets.buffers[int(s.packed)].attributes[3]);
    glBindTextureUnit(2,a.low);glBindTextureUnit(3,a.guide[a.read]);
    writeOnly(0,a.light);compute(up,a.width,a.height);
    a.mark(3);timer.split(GpuBreak::Upsample);unbindTrace();checkGL("Ray visibility");
}
vector<vec4> Renderer::referenceShadow(const Settings& s,int count){
    // Independent stratification, accumulated in small batches. The count
    // is an exact FP16 integer for these reference sizes.
    auto& a=rays;auto& p=pipe.trace;
    require(a.age&&s.useRays()&&count>=8&&count<=512,"Render a ray frame before the reference");
    auto image=texture(GL_TEXTURE_2D,GL_RGBA16F,a.gridX,a.gridY);
    setupTrace(s,p);
    glBindImageTexture(0,image,0,GL_FALSE,0,GL_READ_WRITE,GL_RGBA16F);
    writeOnly(1,0);p.set("uRefCount",count);p.set("uAge",0);
    int block=a.gridX*a.gridY>300000?2:8;
    for(int base=0;base<count;base+=block){
        p.set("uBase",base);p.set("uSampleCount",std::min(block,count-base));
        compute(p,a.gridX,a.gridY);
    }
    unbindTrace();
    vector<vec4> result(size_t(a.gridX)*a.gridY);
    glGetTextureImage(image,0,GL_RGBA,GL_FLOAT,GLsizei(result.size()*sizeof(vec4)),result.data());
    for(auto& pixel:result){
        pixel.x/=count;
        require(pixel.x>=0&&pixel.x<=1,"Invalid reference visibility");
    }
    checkGL("High sample reference");
    return result;
}
} // namespace atria
