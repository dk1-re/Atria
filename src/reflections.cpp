#include "renderer.hpp"
namespace atria {
namespace {
int levels(int w,int h){
    int n=1;
    while(w>1||h>1){w=std::max(w/2,1);h=std::max(h/2,1);++n;}
    return n;
}
}
void DepthChain::update(const Program& p,GLuint depth,int w,int h){
    if(w!=width||h!=height){
        width=w;height=h;
        levels=atria::levels(w,h);
        range=texture(GL_TEXTURE_2D,GL_RG32F,w,h,levels);
        glTextureParameteri(range,GL_TEXTURE_MIN_FILTER,GL_NEAREST_MIPMAP_NEAREST);
        glTextureParameteri(range,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        bytes=0;
        for(int i=0;i<levels;i++)bytes+=size_t(std::max(w>>i,1))*std::max(h>>i,1)*8;
    }
    p.use();glBindTextureUnit(0,depth);
    for(int level=0;level<levels;++level){
        p.set("uLevel",level);
        if(level)glBindImageTexture(0,range,level-1,GL_FALSE,0,GL_READ_ONLY,GL_RG32F);
        glBindImageTexture(1,range,level,GL_FALSE,0,GL_WRITE_ONLY,GL_RG32F);
        glDispatchCompute((std::max(1,w>>level)+7)/8,(std::max(1,h>>level)+7)/8,1);
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
    }
    glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT|GL_TEXTURE_UPDATE_BARRIER_BIT);
    glBindImageTexture(0,0,0,GL_FALSE,0,GL_READ_ONLY,GL_RG32F);
    glBindImageTexture(1,0,0,GL_FALSE,0,GL_WRITE_ONLY,GL_RG32F);
    glBindTextureUnit(0,0);
}
void ReflectionState::resize(const Surface& image){
    if(width==image.width&&height==image.height)return;
    width=image.width;height=image.height;
    scene=texture(GL_TEXTURE_2D,GL_RGBA16F,width,height,std::min(levels(width,height),7));
    debug=texture(GL_TEXTURE_2D,GL_RGBA16F,width,height);
    composite.reset();attach(composite,image.color);
    glNamedFramebufferTexture(composite,GL_COLOR_ATTACHMENT1,debug,0);
    constexpr GLenum outputs[]{GL_COLOR_ATTACHMENT0,GL_COLOR_ATTACHMENT1};
    glNamedFramebufferDrawBuffers(composite,2,outputs);
    require(glCheckNamedFramebufferStatus(composite,GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE,"Reflection target");
}
void Renderer::bakeProbes(const Settings& s){
    auto& state=reflections;
    vector<ReflectionBox> boxes=s.probes;
    if(boxes.empty()){
        float radius=std::max(.25f,s.shadowExtent);
        boxes.push_back({s.shadowCenter+vec3(.12f,.15f,.08f)*radius,s.shadowCenter,vec3(radius)});
    }
    if(!state.dirty&&state.boxes==boxes&&state.sceneName==s.name&&state.environment==s.environment&&state.sceneIndex==s.scene)return;
    state.boxes=boxes;state.sceneName=s.name;state.sceneIndex=s.scene;state.environment=s.environment;
    constexpr int side=ReflectionState::size;
    const vec3 directions[]={{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
    const vec3 ups[]={{0,-1,0},{0,-1,0},{0,0,1},{0,0,-1},{0,-1,0},{0,-1,0}};
    // Capture opaque radiance before fog, lens effects or screen-space passes.
    // The same owner test keeps cutout depth correct for all six cube faces.
    auto raw=texture(GL_TEXTURE_CUBE_MAP,GL_RGBA16F,side,side,8);
    Surface color,owner;
    color.init(side,side,GL_RGBA16F,true);owner.init(side,side,GL_R32UI);
    glTextureParameteri(owner.color,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
    glTextureParameteri(owner.color,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    attach(owner.fbo,owner.color,color.depth.id,true);
    auto& ibl=cache.environments.at(s.environment);
    glBindTextureUnit(5,ibl.env);glBindTextureUnit(6,ibl.diffuse);glBindTextureUnit(7,ibl.brdf);
    glBindTextureUnit(8,sunShadow.depth);glBindTextureUnit(9,pointShadow);
    auto& p=pipe.pbr;
    p.set("uClustered",0);p.set("uLightCount",s.lights);p.set("uMode",0);p.set("uNormal",int(s.normalMap));
    p.set("uSun",sun);p.set("uSunColor",sunColor);p.set("uSunVP",lightVP);
    p.set("uAmbient",s.ibl?s.ambient:0.f);p.set("uIndirect",s.indirect);
    p.set("uAO",0);p.set("uLocalShadows",int(activeCubes>0));p.set("uShadows",int(s.shadows));
    bindSun(p,s,true);
    p.set("uOwnerSamples",1);
    auto& sky=pipe.sky;
    sky.set("uSun",sun);sky.set("uSky",int(s.sky.style));sky.set("uIBL",s.ambient);
    sky.set("uHorizon",s.sky.horizon);sky.set("uZenith",s.sky.zenith);
    sky.set("uSunDisc",s.sky.sunDisc);sky.set("uMix",s.sky.mix);
    glDisable(GL_STENCIL_TEST);glDisable(GL_BLEND);glEnable(GL_DEPTH_TEST);
    for(size_t index=0;index<boxes.size();++index){
        Camera c;c.eye=boxes[index].point;c.fov=90;c.nearClip=.035f;c.farClip=s.camera.farClip;
        for(int face=0;face<6;++face){
            c.look=c.eye+directions[face];c.up=ups[face];
            const mat4 matrix=c.proj(1)*c.view();
            glDepthMask(GL_TRUE);glDepthFunc(GL_LESS);
            color.bind();glClearColor(0,0,0,1);glClear(GL_DEPTH_BUFFER_BIT|GL_COLOR_BUFFER_BIT);
            owner.bind();const Uint zero[4]{};glClearBufferuiv(GL_COLOR,0,zero);
            pipe.ownership.use();pipe.ownership.set("uVP",matrix);
            drawScene(pipe.ownership,Pass::Depth,matrix);
            color.bind();glDepthFunc(GL_EQUAL);glDepthMask(GL_FALSE);
            bindCamera(sky,c,side,side);quad(sky);
            p.use();bindCamera(p,c,side,side);glBindTextureUnit(11,owner.color);
            drawScene(p,Pass::Shade,matrix);
            glBindTextureUnit(11,0);
            glCopyImageSubData(color.color,GL_TEXTURE_2D,0,0,0,0,raw,GL_TEXTURE_CUBE_MAP,0,0,0,face,side,side,1);
        }
        glGenerateTextureMipmap(raw);
        auto& filtered=state.cubes[index];
        filtered=texture(GL_TEXTURE_CUBE_MAP,GL_RGBA16F,side,side,8);
        auto& filter=pipe.probeFilter;
        filter.use();glBindTextureUnit(0,raw);
        for(int level=0;level<8;++level){
            int extent=side>>level;
            glBindImageTexture(0,filtered,level,GL_TRUE,0,GL_WRITE_ONLY,GL_RGBA16F);
            filter.set("uSize",extent);filter.set("uMode",0);filter.set("uSamples",level<3?64:128);
            filter.set("uRough",level/7.f);
            glDispatchCompute((extent+7)/8,(extent+7)/8,6);
        }
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT|GL_TEXTURE_FETCH_BARRIER_BIT|GL_TEXTURE_UPDATE_BARRIER_BIT);
        glBindImageTexture(0,0,0,GL_FALSE,0,GL_READ_ONLY,GL_RGBA16F);
        glBindTextureUnit(0,0);
    }
    for(size_t i=boxes.size();i<state.cubes.size();++i)state.cubes[i].reset();
    glDepthMask(GL_TRUE);glDepthFunc(GL_LESS);
    checkGL("Probe bake");
    ++state.bakes;state.dirty=false;
    info("Local probes ",boxes.size()," | faces ",boxes.size()*6," | size ",side," | bake ",state.bakes);
}
void Renderer::reflect(const Settings& s){
    auto& t=targets;auto& state=reflections;
    state.resize(t.hdr);
    const auto& g=t.buffers[int(s.packed)];
    const auto& env=cache.environments.at(s.environment);
    // Isolate the pre-reflection scene so that hits never read their own writes.
    glCopyImageSubData(t.hdr.color,GL_TEXTURE_2D,0,0,0,0,state.scene,GL_TEXTURE_2D,0,0,0,0,t.w,t.h,1);
    if(s.useSSR()||s.useBounce())glGenerateTextureMipmap(state.scene);
    timer.split(GpuBreak::Copy);
    if(s.useBounce())traceReflection(s);
    glBindFramebuffer(GL_FRAMEBUFFER,state.composite);
    for(int i=0;i<4;i++)glBindTextureUnit(i,g.attributes[i]);
    glBindTextureUnit(4,t.hdr.depth);glBindTextureUnit(5,env.env);glBindTextureUnit(6,env.brdf);
    glBindTextureUnit(7,t.ao.color);glBindTextureUnit(8,hiZ.range);
    glBindTextureUnit(9,state.cubes[0]);glBindTextureUnit(10,state.cubes[1]);
    glBindTextureUnit(11,state.scene);
    const bool specialized=s.useBounce()&&!pipe.classicBVH&&s.inspect==Inspect::Final;
    auto& shader=specialized?pipe.traceComposite:pipe.reflections;
    bindCamera(shader,frameCamera,t.w,t.h);
    shader.set("uPacked",int(s.packed));shader.set("uAmbient",s.ibl?s.ambient:0.f);
    shader.set("uIndirect",s.indirect);shader.set("uHasAO",int(s.ssao));shader.set("uAOScale",s.aoGain);
    shader.set("uSteps",s.raySteps);shader.set("uGain",s.reflectGain);
    shader.set("uTraced",int(s.useBounce()));shader.set("uRayStride",s.rtStride);
    if(s.useBounce()){
        glBindTextureUnit(12,rays.reflected);
        glBindTextureUnit(15,rays.surfaceInfo);
    }
    shader.set("uHasSSR",int(s.useSSR()));shader.set("uLastLevel",traceEachPixel?0:hiZ.levels-1);
    shader.set("uHiLevel",std::clamp(s.hiLevel,0,std::max(0,hiZ.levels-1)));
    shader.set("uInspect",int(s.inspect));
    int count=s.useProbes()?int(state.boxes.size()):0;
    shader.set("uCount",count);
    for(int i=0;i<count;++i){
        auto& box=state.boxes[i];string suffix="["+std::to_string(i)+"]";
        shader.set(("uPoint"+suffix).c_str(),box.point);
        shader.set(("uCenter"+suffix).c_str(),box.center);
        shader.set(("uHalfSize"+suffix).c_str(),box.halfSize);
    }
    quad(shader);
    for(int i=0;i<12;++i)glBindTextureUnit(i,0);
    if(s.useBounce()){
        glBindTextureUnit(12,0);glBindTextureUnit(15,0);
    }
    // Restore the material-independent bindings used by glass.
    glBindTextureUnit(5,env.env);glBindTextureUnit(6,env.diffuse);glBindTextureUnit(7,env.brdf);
    glBindTextureUnit(8,sunShadow.depth);glBindTextureUnit(9,pointShadow);
    glBindTextureUnit(10,t.ao.color);
    ++drawCalls;
}
} // namespace atria
