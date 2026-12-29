#include "renderer.hpp"
#include <stb_image.h>
#include <set>
namespace atria {
Program& Pipelines::edgeProgram(EdgeMode mode,bool indirectDraw) {
    auto& shader=edges[indirectDraw][mode];
    if(!shader.obj.id){
        const string switches=string("#define EDGE_MATERIAL\n")+(indirectDraw?"#define INDIRECT\n":"");
        shader.build("scene.vert",mode==Geometry?"gbuffer.frag":"forward.frag",switches+edgeDefines[mode]);
        shader.edgeIndexSlot=mode==Tiles?5:4;
    }
    return shader;
}
void Pipelines::compile() {
    const string grid="#define GRID_X "+std::to_string(gridX)+"\n#define GRID_Y "+std::to_string(gridY)+
        "\n#define GRID_Z "+std::to_string(gridZ)+"\n#define LIST_CAPACITY "+std::to_string(capacity)+"\n";
    geometry.build("scene.vert","gbuffer.frag");
    classify.build("screen.vert","classify.frag","#define SHADOW_SLOTS "+std::to_string(maxLocalShadows)+"\n");
    resolve.build(grid);
    cull.build("cluster.comp","",grid);
    cullPlanes.build("cluster.comp","",grid+"#define PLANES\n");
    const string fine="#define COMPACT\n#define GRID_X "+std::to_string(fineX)+"\n#define GRID_Y "+std::to_string(fineY)+
        "\n#define GRID_Z "+std::to_string(fineZ)+"\n#define LIST_CAPACITY "+std::to_string(capacity)+"\n";
    resolveCompact.build(fine);
    markCells.build("active.comp","",fine);
    markCellsMS.build("active.comp","",fine+"#define MULTISAMPLE\n");
    compactCull.build("cluster.comp","",fine+"#define PLANES\n");
    compactPbr.build("scene.vert","forward.frag",fine);
    compactProbe.build("scene.vert","forward.frag",fine+"#define COVERAGE\n");
    const string visible=grid+"#define OCCUPIED\n";
    resolveVisible.build(visible);
    cullVisible.build("cluster.comp","",visible+"#define PLANES\n");
    bounds.build("bounds.comp","",visible);
    boundsMS.build("bounds.comp","",visible+"#define MULTISAMPLE\n");
    visiblePbr.build("scene.vert","forward.frag",visible);
    visibleProbe.build("scene.vert","forward.frag",visible+"#define COVERAGE\n");
    baseOnly.build("scene.vert","forward.frag",grid+"#define BASE_ONLY\n");
    const string tiled=grid+"#define TILED\n#define MAX_LIGHTS "+std::to_string(maxLights)+"\n";
    tile.build("tile.comp","",tiled);
    tileMS.build("tile.comp","",tiled+"#define MULTISAMPLE\n");
    tilePbr.build("scene.vert","forward.frag",tiled);
    tileProbe.build("scene.vert","forward.frag",tiled+"#define COVERAGE\n");
    pbr.build("scene.vert","forward.frag",grid);
    pbrCoverage.build("scene.vert","forward.frag",grid+"#define COVERAGE\n");
    dots.build("marker.vert","marker.frag",grid);
    sky.build("screen.vert","sky.frag");
    depth.build("scene.vert","depth.frag");
    ownership.build("scene.vert","depth.frag","#define OWNER_PASS\n");
    accumulate.build("screen.vert","temporal.frag");
    if(!classicTAA)temporalTiles.build("temporal.frag","","#define TEMPORAL_TILES");
    radial.build("scene.vert","depth.frag","#define RADIAL\n");
    ao.build("screen.vert","ssao.frag");
    blur.build("screen.vert","blur.frag");
    volume.build("screen.vert","volume.frag");
    bloom.build("screen.vert","bloom.frag");
    grade.build("screen.vert","grade.frag");
    ibl.build("ibl.comp");
    const string ml=classicML?"#define REFERENCE_MLP":"";
    const string bvh=classicBVH?"#define REFERENCE_BVH":"";
    upsample.build("upscale.comp","",ml);
    traceBounce.build("ray_bounce.comp","",bvh);traceGloss.build("ray_gloss.comp");
    trace.build("ray_trace.comp","",bvh);traceFilter.build("ray_filter.comp","",ml);
    traceResolve.build("ray_resolve.comp");traceQuery.build("ray_query.comp","",bvh);
    probeFilter.build("ibl.comp","","#define LOCAL_SOURCE\n");
    indirect.compile(grid,tiled,visible,fine);
    edgeDefines={"",grid,tiled,visible,fine,grid+"#define BASE_ONLY\n"};
    reduceDepth.build("reduce_depth.comp");
    reduceDepthMS.build("reduce_depth.comp","","#define MULTISAMPLE\n");
    contact.build("screen.vert","contact.frag");
    reflections.build("screen.vert","reflections.frag");
    if(!classicBVH)traceComposite.build("screen.vert","reflections.frag","#define TRACE_COMPOSITE");
}
void Lighting::bake(const Program& prog,const string& hdri) {
    auto bytes=readFile(assetPath(hdri));
    int w=0,h=0,n=0;
    float* px=stbi_loadf_from_memory(reinterpret_cast<const stbi_uc*>(bytes.data()),int(bytes.size()),&w,&h,&n,3);
    require(px!=nullptr,"Cannot decode "+hdri);
    int levels=1+int(std::floor(std::log2(std::max(w,h))));
    auto panorama=texture(GL_TEXTURE_2D,GL_RGB16F,w,h,levels);
    glTextureSubImage2D(panorama,0,0,0,w,h,GL_RGB,GL_FLOAT,px);
    stbi_image_free(px);glTextureParameteri(panorama,GL_TEXTURE_WRAP_S,GL_REPEAT);
    glGenerateTextureMipmap(panorama);
    glBindTextureUnit(0,panorama);
    env=texture(GL_TEXTURE_CUBE_MAP,GL_RGBA16F,256,256,8);
    diffuse=texture(GL_TEXTURE_CUBE_MAP,GL_RGBA16F,32,32);
    brdf=texture(GL_TEXTURE_2D,GL_RG16F,128,128);
    prog.use();glBindImageTexture(1,brdf,0,GL_FALSE,0,GL_WRITE_ONLY,GL_RG16F);
    auto dispatch=[&](GLuint dest,int mode,int mip,int sz,int samples) {
        glBindImageTexture(0,dest,mip,GL_TRUE,0,GL_WRITE_ONLY,GL_RGBA16F);
        prog.set("uSize",sz);prog.set("uMode",mode);
        prog.set("uSamples",samples);prog.set("uRough",float(mip)/7.f);
        glDispatchCompute((sz+7)/8,(sz+7)/8,mode==2?1:6);
    };
    for(int mip=0;mip<8;mip++) dispatch(env,0,mip,256>>mip,mip<3?96:192);
    dispatch(diffuse,1,0,32,384);
    dispatch(diffuse,2,0,128,256);
    glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT|GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
    glBindImageTexture(0,0,0,GL_FALSE,0,GL_READ_ONLY,GL_RGBA16F);
    glBindImageTexture(1,0,0,GL_FALSE,0,GL_READ_ONLY,GL_RG16F);
    checkGL("Environment integration");
    info("IBL prefiltered: ",hdri);
}
void FrameTargets::resize(int width,int height,int n) {
    if(width==w&&height==h&&samples==n) return;
    int hw=(width+1)/2,hh=(height+1)/2;
    require(n==1||n==4,"Expected 1 or 4 samples");
    releaseStencil();
    owner=Surface{};
    buffers={}; // The FBOs reference both textures of the old HDR target.
    hdr.init(width,height,GL_RGBA16F,true);
    if(n>1) multi.init(width,height,GL_RGBA16F,true,n); else multi=Surface{};
    if(n==4) {
        // Fixed locations may differ between GPUs. Never bake a vendor pattern into GLSL.
        multi.bind();
        centroid=vec2(0);
        for(int i=0;i<n;++i){
            float xy[2]={};glGetMultisamplefv(GL_SAMPLE_POSITION,i,xy);
            sampleXY[i]={xy[0],xy[1]};
            centroid+=sampleXY[i]*.25f;
        }
        glBindFramebuffer(GL_FRAMEBUFFER,0);
    }
    owner.init(width,height,GL_R32UI,false,n);
    if(n==1) {
        glTextureParameteri(owner.color,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
        glTextureParameteri(owner.color,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    }
    attach(owner.fbo,owner.color,n>1?multi.depth.id:hdr.depth.id,true);
    ao.init(hw,hh,GL_RG16F);
    aoScratch.init(hw,hh,GL_RG16F);
    volume.init(hw,hh);
    for(auto& t:pyramid) {
        t.init(hw,hh);
        hw=std::max(1,hw/2);hh=std::max(1,hh/2);
    }
    output.init(width,height,GL_RGBA8);
    w=width;h=height;samples=n;
    checkGL("Render targets");
    info("Render target ",w,"x",h," samples=",samples);
}
void Renderer::init(const fs::path& file) {
    configPath=file.empty()?defaultGallery():file;
    auto gallery=loadGallery(configPath);
    presets=std::move(gallery.scenes);startup=gallery.start;
    info("Gallery: ",presets.size()," scenes; startup ",presets.at(startup).name);
    pipe.compile();timer.init();
    glCreateVertexArrays(1,&triangle.id);
    glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
    buffer(lights,maxLights*sizeof(Light));
    buffer(counts,clusters*sizeof(Uint));
    buffer(indices,clusters*capacity*sizeof(Uint));
    buffer(tileDepth,clusters*sizeof(vec2));
    sunShadow.init(sunSize,sunSize,0,true);
    setShadowFilter(sunShadow.depth);
    glCreateFramebuffers(1,&pointFbo.id);
    glNamedFramebufferDrawBuffer(pointFbo,GL_NONE);
    glNamedFramebufferReadBuffer(pointFbo,GL_NONE);
    checkGL("Renderer init");
}
void Renderer::invalidateShadows() {
    sunlight=ShadowState{};cascades.valid=false;
    invalidatePoints();
}
void Renderer::reload() {
    Pipelines pending;
    pending.classicML=pipe.classicML;pending.classicBVH=pipe.classicBVH;pending.classicTAA=pipe.classicTAA;
    pending.compile();
    // Revalidate any material variants compiled on demand before swapping.
    for(size_t mode=0;mode<Pipelines::EdgeModes;++mode)
        for(size_t indirect=0;indirect<pipe.edges.size();++indirect)
            if(pipe.edges[indirect][mode].obj.id)
                pending.edgeProgram(Pipelines::EdgeMode(mode),indirect!=0);
    pipe=std::move(pending);budget.key={};targetPool={};temporal.invalidate();rays.invalidate();reflections.dirty=true;
    invalidateShadows();
    cache.environments.clear();
}
void ResourceCache::ensure(const Preset& s,const Program& ibl) {
    for(const auto& item:s.models) {
        if(models.contains(item.source))continue;
        Model pending;
        pending.load(item.source);
        models.emplace(item.source,std::move(pending));
    }
    if(!environments.contains(s.environment)) {
        Lighting env;
        env.bake(ibl,s.environment);
        environments.emplace(s.environment,std::move(env));
    }
}
void Renderer::reloadScenes(Settings& s,const fs::path& file) {
    // Stage the entire new gallery, including GPU uploads, before replacing any
    // live resource. A malformed file or missing image keeps the current frame.
    fs::path candidate=file.empty()?configPath:file;
    auto incoming=loadGallery(candidate);
    int next=incoming.start;
    ResourceCache pending;
    for(int i=0;i<int(incoming.scenes.size());++i) {
        auto& def=incoming.scenes[i];
        pending.ensure(def,pipe.ibl);
        if(file.empty()&&def.name==s.name)next=i;
    }
    Settings updated=s;
    updated.select(next,incoming.scenes.at(next));
    items.clear();transparent.clear();invalidateShadows();temporal.invalidate();reflections.dirty=true;stream.reset();
    configPath=std::move(candidate);
    rays=RayEffect{};budget.key={};targetPool={};
    cache=std::move(pending);
    presets=std::move(incoming.scenes);startup=incoming.start;
    s=std::move(updated);
    info("Gallery reloaded: ",presets.size()," scenes");
}
void Renderer::selectScene(Settings& s,int index) {
    require(index>=0&&index<int(presets.size()),"Scene index out of range");
    const auto& target=presets.at(index);
    cache.ensure(target,pipe.ibl);
    s.select(index,target);
}
void Renderer::prepare(const Settings& s) {
    cache.ensure(s,pipe.ibl);
    items.clear();transparent.clear();
    items.reserve(s.models.size());
    triangles=sceneResources=textureCount=0;
    for(const auto& spec:s.models) {
        if(!spec.visible)continue;
        const auto& model=cache.models.at(spec.source);
        items.emplace_back(spec,model,s.time);
        require(model.triangles<=0xffffffffull-triangles,"Scene exceeds the primitive ID space");
        items.back().firstTriangle=Uint(triangles+1);
        triangles+=model.triangles;
    }
    auto view=s.camera.view();
    std::set<const Model*> used;
    for(const auto& item:items) {
        if(used.insert(item.model).second) {
            ++sceneResources;
            textureCount+=item.model->images.size();
        }
        for(const auto& b:item.model->batches) {
            if(!item.model->materials[b.mat].transparent())continue;
            float z=-(view*item.transform*vec4((b.lo+b.hi)*.5f,1)).z;
            transparent.push_back({&item,&b,z});
        }
    }
    std::stable_sort(transparent.begin(),transparent.end(),[](const auto& a,const auto& b){
        return a.depth>b.depth;
    });
}
int Renderer::drawScene(const Program& p,Pass pass,const mat4& pv,const vec4* light) const {
    int calls=0;
    for(const auto& item:items) {
        if(pass==Pass::Shadow&&(!item.castsShadow||(light&&!item.bounds.touches(*light))))continue;
        calls+=item.model->draw(p,pass,pv,item);
    }
    return calls;
}
void Renderer::quad(const Program& p){
    p.use();glBindVertexArray(triangle);glDrawArrays(GL_TRIANGLES,0,3);
}
void Renderer::updateLights(const Settings& s) {
    framePath=s.path;
    framePruning=(s.usesLists()&&!tiled())?s.pruning:Pruning::Box;
    if(framePruning==Pruning::Visible) {
        if(!occupied.id)buffer(occupied,clusters*sizeof(OccupiedBounds));
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER,5,occupied);
    }
    if(compact()) {
        if(!dispatchList.id) {
            buffer(dispatchList,(clusters+1)*sizeof(Uint));
            buffer(lookup,fineCells*sizeof(Uint));
        }
        slotLimit=std::clamp(s.slots,1,clusters);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER,6,dispatchList);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER,7,lookup);
    }
    pixelsPerTile=s.tileSize;
    tilesX=pixelsPerTile?(targets.w+pixelsPerTile-1)/pixelsPerTile:gridX;
    tilesY=pixelsPerTile?(targets.h+pixelsPerTile-1)/pixelsPerTile:gridY;
    cellCount=tiled()?tilesX*tilesY:clusters;
    if(cellCount>cellCapacity) {
        const size_t bytes=size_t(cellCount)*capacity*sizeof(Uint);
        GLint64 limit=0;glGetInteger64v(GL_MAX_SHADER_STORAGE_BLOCK_SIZE,&limit);
        require(bytes<=size_t(limit),"Tile list exceeds SSBO limit");
        buffer(counts,cellCount*sizeof(Uint));buffer(indices,bytes);
        buffer(tileDepth,cellCount*sizeof(vec2));cellCapacity=cellCount;
    }
    if(tiled())glBindBufferBase(GL_SHADER_STORAGE_BUFFER,4,tileDepth);
    lightData=makeLights(s);
    if(!lightData.empty()) glNamedBufferSubData(lights,0,GLsizeiptr(sizeof(Light)*lightData.size()),lightData.data());
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,0,lights);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,1,counts);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,2,indices);
    sun=vec3(glm::rotate(mat4(1),glm::radians(s.sunTurn+(s.cycleSun?32.f*std::sin(s.time*.38f):0.f)),vec3(0,1,0))*vec4(s.sun,0));
    sunColor=s.sunColor*s.sunGain;
}
void Renderer::depthPass(const Settings& s) {
    auto& t=targets;
    auto& target=t.samples>1?t.multi:t.hdr;
    target.bind(); glClearColor(0,0,0,1);
    glClearStencil(0);glStencilMask(0xff);
    glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT|GL_STENCIL_BUFFER_BIT);
    // GL_LESS selects one winner per sample, after the opacity test. Stencil
    // marks covered samples. The integer target carries their exact primitive.
    t.owner.bind();
    const Uint zeros[4]={};
    glClearBufferuiv(GL_COLOR,0,zeros);
    glEnable(GL_STENCIL_TEST);glStencilFunc(GL_ALWAYS,1,0xff);
    glStencilOp(GL_KEEP,GL_KEEP,GL_REPLACE);
    auto& indirect=pipe.indirect;
    auto& ownership=stream.active?indirect.prepass:pipe.ownership;
    if(stream.active)stream.dispatch(indirect.visibility,vp,0,0,false);
    ownership.use();ownership.set("uVP",vp);
    depthDraws=stream.active?stream.issue(ownership,Pass::Depth):drawScene(ownership,Pass::Depth,vp);
    glDisable(GL_STENCIL_TEST);glStencilOp(GL_KEEP,GL_KEEP,GL_KEEP);
    if(s.samples>1) glBlitNamedFramebuffer(target.fbo,t.hdr.fbo,0,0,t.w,t.h,0,0,t.w,t.h,GL_DEPTH_BUFFER_BIT,GL_NEAREST);
    glDepthMask(GL_FALSE);glDisable(GL_DEPTH_TEST);
}
void Renderer::cull(const Settings& s) {
    if(!s.usesLists()) return;
    if(compact()){
        auto& mark=s.samples==1?pipe.markCells:pipe.markCellsMS;
        const Uint zero=0;
        glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
        glClearNamedBufferSubData(dispatchList,GL_R32UI,0,sizeof(Uint),GL_RED_INTEGER,GL_UNSIGNED_INT,&zero);
        glClearNamedBufferSubData(counts,GL_R32UI,0,clusters*sizeof(Uint),GL_RED_INTEGER,GL_UNSIGNED_INT,&zero);
        mark.use();bindCamera(mark,frameCamera,targets.w,targets.h);mark.set("uSlots",slotLimit);
        glBindTextureUnit(0,s.samples==1?targets.hdr.depth:targets.multi.depth);
        glDispatchCompute(fineX,fineY,1);
        glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
        glBindTextureUnit(0,0);
        auto& p=pipe.compactCull;
        p.use();bindCamera(p,frameCamera,targets.w,targets.h);
        p.set("uLightCount",s.lights);p.set("uSlots",slotLimit);
        glDispatchCompute((slotLimit+63)/64,1,1);
        glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
        return;
    }
    if(tiled()) {
        auto& p=s.samples==1?pipe.tile:pipe.tileMS;
        p.use();bindCamera(p,frameCamera,targets.w,targets.h);
        p.set("uLightCount",s.lights);p.set("uTileSize",pixelsPerTile);
        glBindTextureUnit(0,s.samples==1?targets.hdr.depth:targets.multi.depth);
        glDispatchCompute(tilesX,tilesY,1);
        glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
        glBindTextureUnit(0,0);
        return;
    }
    if(framePruning==Pruning::Visible) {
        auto& reduce=s.samples==1?pipe.bounds:pipe.boundsMS;
        reduce.use();bindCamera(reduce,frameCamera,targets.w,targets.h);
        glBindTextureUnit(0,s.samples==1?targets.hdr.depth:targets.multi.depth);
        glDispatchCompute(gridX,gridY,1);
        glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
        glBindTextureUnit(0,0);
    }
    auto& p=framePruning==Pruning::Visible?pipe.cullVisible:framePruning==Pruning::Frustum?pipe.cullPlanes:pipe.cull;
    p.use();
    bindCamera(p,frameCamera,targets.w,targets.h);
    p.set("uLightCount",s.lights);
    glDispatchCompute((gridX+3)/4,(gridY+2)/3,(gridZ+3)/4);
    // SSBO writes by cluster.comp become visible to all subsequent shader reads.
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
}
void Renderer::atmosphere(const Settings& s) {
    auto& t=targets;
    if(s.ssao) {
        t.ao.bind();glBindTextureUnit(0,t.hdr.depth);
        bindCamera(pipe.ao,frameCamera,t.w,t.h);
        pipe.ao.set("uRadius",s.aoRadius);quad(pipe.ao);
        t.aoScratch.bind();glBindTextureUnit(0,t.ao.color);
        pipe.blur.set("delta",vec2(1.f/t.ao.width,0));quad(pipe.blur);
        t.ao.bind();glBindTextureUnit(0,t.aoScratch.color);
        pipe.blur.set("delta",vec2(0,1.f/t.ao.height));quad(pipe.blur);
    }
    if(s.useContact())contactPass(s);
    else if(contacts.color.id)contacts=Surface{};
    if(s.fog>0&&s.viewMode==0&&!s.sunView()) {
        auto& p=pipe.volume;
        t.volume.bind();glBindTextureUnit(0,t.hdr.depth);glBindTextureUnit(8,sunShadow.depth);
        bindCamera(p,frameCamera,t.w,t.h);
        p.set("uSun",sun);p.set("uSunColor",sunColor);p.set("uSunVP",lightVP);
        bindSun(p,s);
        p.set("uShadows",int(s.shadows));p.set("uFog",s.fog);quad(p);
    }
}
void Renderer::shade(const Settings& s,bool reuseGBuffer) {
    if(reuseGBuffer)require(s.deferred()&&s.samples==4&&s.resolveAll&&!temporal.active,
                            "Lighting replay needs a deferred 4x full light scan");
    auto& t=targets;
    auto& target=t.samples>1?t.multi:t.hdr;
    auto& e=cache.environments.at(s.environment);
    auto& p=compact()?(auditFrame?pipe.compactProbe:pipe.compactPbr):
        tiled()?(auditFrame?pipe.tileProbe:pipe.tilePbr):
        framePruning==Pruning::Visible?(auditFrame?pipe.visibleProbe:pipe.visiblePbr):
        s.probe==ShadeProbe::BaseOnly?pipe.baseOnly:(auditFrame?pipe.pbrCoverage:pipe.pbr);
    target.bind();
    glEnable(GL_DEPTH_TEST);glDepthFunc(GL_EQUAL);
    glBindTextureUnit(5,e.env);glBindTextureUnit(6,e.diffuse);glBindTextureUnit(7,e.brdf);
    glBindTextureUnit(8,sunShadow.depth);glBindTextureUnit(9,pointShadow);
    glBindTextureUnit(10,t.ao.color);
    if(!s.viewMode&&!s.sunView()) {
        bindCamera(pipe.sky,frameCamera,t.w,t.h);
        pipe.sky.set("uSun",sun);pipe.sky.set("uSky",int(s.sky.style));pipe.sky.set("uIBL",s.ambient);
        pipe.sky.set("uHorizon",s.sky.horizon);pipe.sky.set("uZenith",s.sky.zenith);
        pipe.sky.set("uSunDisc",s.sky.sunDisc);pipe.sky.set("uMix",s.sky.mix);
        quad(pipe.sky);
    }
    timer.part(0);
    auto configure=[&](const Program& shader) {
        shader.use();bindCamera(shader,frameCamera,t.w,t.h);
        shader.set("uSun",sun);shader.set("uSunColor",sunColor);shader.set("uSunVP",lightVP);
        shader.set("uLightCount",s.probe==ShadeProbe::NoPoint?0:s.lights);shader.set("uMode",s.viewMode);
        if(tiled())shader.set("uTileSize",pixelsPerTile);
        bindSun(shader,s);
        bool filter=s.probe!=ShadeProbe::NoShadowFilter;
        shader.set("uClustered",int(s.usesLists()&&s.probe!=ShadeProbe::NoPoint));shader.set("uShadows",int(s.shadows&&filter));
        shader.set("uLocalShadows",int(activeCubes>0&&filter));shader.set("uProbe",std::min(s.shadowProbe,std::max(0,activeCubes-1)));shader.set("uAO",int(s.ssao));
        shader.set("uNormal",int(s.normalMap));shader.set("uAOScale",s.aoGain);
        shader.set("uAmbient",s.ibl?s.ambient:0.f);
        shader.set("uIndirect",s.indirect);
    };
    auto& g=t.buffers[int(s.packed)];
    const bool edges=sampleOwnership&&(s.samples==4||temporal.active);
    if(!reuseGBuffer) {
        auto& mdi=pipe.indirect;
        const auto mode=s.deferred()?Pipelines::Geometry:compact()?Pipelines::Compact:tiled()?Pipelines::Tiles:
                        framePruning==Pruning::Visible?Pipelines::Visible:
                        s.probe==ShadeProbe::BaseOnly?Pipelines::BaseColor:Pipelines::Basic;
        auto& raster=edges?pipe.edgeProgram(mode,stream.active):stream.active?
            (s.deferred()?mdi.geometry:compact()?mdi.compact:tiled()?mdi.tiled:
             framePruning==Pruning::Visible?mdi.visible:mdi.pbr):(s.deferred()?pipe.geometry:p);
        if(s.deferred()) {
            glBindFramebuffer(GL_FRAMEBUFFER,g.mrt);
            raster.use();raster.set("uVP",vp);raster.set("uNormal",int(s.normalMap));
            raster.set("uPacked",int(s.packed));
            // The depth prepass already clipped masked materials. Zeroing also
            // makes the unused sky texels deterministic for offline inspection.
            glClear(GL_COLOR_BUFFER_BIT);
        } else {
            timer.part(1);
            configure(raster);
        }
        // A depth tie is insufficient when two folded cutouts share a sample.
        // The same token is read for forward lighting and G-buffer generation.
        const int unit=s.samples==1?11:12;
        glBindTextureUnit(unit,t.owner.color);
        raster.set("uOwnerSamples",sampleOwnership?s.samples:0);
        if(edges){
            raster.set("uEdgeViewport",vec2(t.w,t.h));
            static_assert(sizeof(vec2)==sizeof(float)*2);
            glProgramUniform2fv(raster.obj,raster.loc("uSampleXY[0]"),4,glm::value_ptr(t.sampleXY[0]));
        }
        opaqueDraws=stream.active?stream.issue(raster,Pass::Shade):drawScene(raster,Pass::Shade,vp);
        drawCalls=opaqueDraws;
        glBindTextureUnit(unit,0);
        if(edges){
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER,raster.edgeIndexSlot,0);
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER,6,compact()?dispatchList.id:0);
        }
    } else {
        drawCalls=opaqueDraws=0;
    }
    if(s.deferred()) {
        timer.part(1);
        glDisable(GL_DEPTH_TEST);
        if(s.useRays()){
            traceShadow(s);
            glBindTextureUnit(5,e.env);
        }
        const bool inspect=s.viewMode==15;
        const bool split=s.samples==4&&s.splitLighting()&&!inspect;
        glBindFramebuffer(GL_FRAMEBUFFER,split?t.adaptiveTarget:g.colorOnly);
        if(split||inspect) {
            if(split){
                glEnable(GL_STENCIL_TEST);glStencilMask(0xff);
                glClearStencil(0);glClear(GL_STENCIL_BUFFER_BIT);
                glStencilFunc(GL_ALWAYS,1,0xff);
                glStencilOp(GL_KEEP,GL_KEEP,GL_REPLACE);
                glColorMask(GL_FALSE,GL_FALSE,GL_FALSE,GL_FALSE);
            }
            glBindTextureUnit(12,t.owner.color);
            glBindTextureUnit(4,target.depth);
            auto& mask=pipe.classify;
            bindCamera(mask,frameCamera,t.w,t.h);
            mask.set("uInspect",int(inspect));
            bool protect=s.rate==MsaaLighting::Adaptive&&s.probe!=ShadeProbe::NoShadowFilter;
            mask.set("uShadowCount",protect?activeCubes:0);
            mask.set("uFaceSize",float(pointSize));
            if(protect&&activeCubes){
                std::array<vec4,maxLocalShadows> sphere{};
                for(int i=0;i<activeCubes;++i){
                    const auto& light=lightData.at(slotToLight[i]);
                    sphere[i]=vec4(vec3(light.view),light.sphere.w);
                }
                glProgramUniform4fv(mask.obj,mask.loc("uShadow[0]"),activeCubes,glm::value_ptr(sphere.front()));
            }
            quad(mask);++drawCalls;
            glBindTextureUnit(4,0);glBindTextureUnit(12,0);
            if(split){
                glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
                glStencilOp(GL_KEEP,GL_KEEP,GL_KEEP);glStencilMask(0);
            }
        }
        if(!inspect){
            for(unsigned i=0;i<4;++i)glBindTextureUnit(i,g.attributes[i]);
            glBindTextureUnit(4,target.depth);
            const auto& lighting=compact()?pipe.resolveCompact:
                framePruning==Pruning::Visible?pipe.resolveVisible:pipe.resolve;
            auto illuminate=[&](const Program& shader) {
                configure(shader);shader.set("uPacked",int(s.packed));
                shader.set("uRayShadow",int(s.useRays()));
                if(s.useRays())glBindTextureUnit(15,rays.light);
                quad(shader);++drawCalls;
            };
            if(split) {
                glStencilFunc(GL_EQUAL,0,0xff);
                lighting.uniform4.set("uCentroid",t.centroid);
                illuminate(lighting.uniform4);
                glStencilFunc(GL_EQUAL,1,0xff);
            }
            illuminate(s.samples==1?lighting.single:lighting.sample4);
            for(unsigned i=0;i<=4;++i)glBindTextureUnit(i,0);
        }
        if(split){
            glStencilMask(0xff);glDisable(GL_STENCIL_TEST);
        }
        timer.split(GpuBreak::Lighting);
        if(s.useReflections())reflect(s);
        target.bind();glEnable(GL_DEPTH_TEST);
    }
    timer.part(2);
    glDepthFunc(GL_LEQUAL);
    glassDraws=0;
    if(!transparent.empty()&&s.viewMode<10&&!s.sunView()){
        if(s.deferred()||stream.active||edges)configure(p);
        p.set("uOwnerSamples",0);
        glEnable(GL_BLEND);
        if(temporal.active)glBlendFuncSeparate(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA,GL_ZERO,GL_ONE_MINUS_SRC_ALPHA);
        else glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
        for(const auto& glass:transparent) {
            const auto& placement=*glass.placement;
            glassDraws+=placement.model->draw(p,Pass::Glass,vp,placement,glass.batch);
        }
        drawCalls+=glassDraws;
        glDisable(GL_BLEND);
    }
    timer.part(3);
    if(s.markers&&!s.sunView()&&(s.viewMode==0||s.viewMode==7)) {
        glBindVertexArray(triangle);pipe.dots.use();bindCamera(pipe.dots,frameCamera,t.w,t.h);pipe.dots.set("uTime",s.time);
        pipe.dots.set("uTemporal",int(temporal.active));
        glEnable(GL_BLEND);
        if(temporal.active)glBlendFuncSeparate(GL_ONE,GL_ONE,GL_ZERO,GL_ONE_MINUS_SRC_ALPHA);
        else glBlendFunc(GL_ONE,GL_ONE);
        glDrawArraysInstanced(GL_TRIANGLES,0,3,s.lights);
        glDisable(GL_BLEND);
    }
    glDisable(GL_DEPTH_TEST);glDepthMask(GL_TRUE);
    if(t.samples>1) glBlitNamedFramebuffer(target.fbo,t.hdr.fbo,0,0,t.w,t.h,0,0,t.w,t.h,GL_COLOR_BUFFER_BIT,GL_NEAREST);
}
void Renderer::process(const Settings& s) {
    auto& t=targets;
    if(temporal.active){accumulate(s);timer.split(GpuBreak::Temporal);}
    GLuint source=temporal.active?temporal.history[temporal.read].color.id:t.hdr.color.id;
    if(s.bloom>0&&!s.sunView() && (s.viewMode==0||s.viewMode==7)) {
        GLuint src=source;
        for(auto& mip:t.pyramid) {
            mip.bind();glBindTextureUnit(0,src);
            pipe.bloom.set("stage",int(src!=source));quad(pipe.bloom);src=mip.color;
        }
        glEnable(GL_BLEND);glBlendFunc(GL_ONE,GL_ONE);
        pipe.bloom.set("stage",2);
        for(int i=int(t.pyramid.size())-2;i>=0;i--){
            t.pyramid[i].bind();glBindTextureUnit(0,t.pyramid[i+1].color);quad(pipe.bloom);
        }
        glDisable(GL_BLEND);
    }
    t.output.bind();glBindTextureUnit(0,source);glBindTextureUnit(1,t.pyramid[0].color);glBindTextureUnit(2,t.volume.color);
    auto& p=pipe.grade;
    p.set("uExposure",s.exposure);p.set("uFog",temporal.active?0.f:s.fog);p.set("uBloom",s.bloom);
    const bool showReflection=s.useReflections()&&s.reflectionView();
    const bool rayDiagnostic=s.useRays()&&s.rtView&&s.inspect==Inspect::Final;
    glBindTextureUnit(3,rayDiagnostic?rays.light:(showReflection?reflections.debug:temporal.diagnostic));
    p.set("uRayView",rayDiagnostic?s.rtView:0);
    const float recovery=s.resolve?glm::smoothstep(0.f,8.f,float(temporal.settled)):1.f;
    p.set("uSharpen",temporal.active?s.sharpen*(1.f-temporal.motionFactor)*recovery:0.f);
    bool showHistory=temporal.active&&(s.inspect==Inspect::Velocity||s.inspect==Inspect::History);
    p.set("uInspect",(showReflection||showHistory)?int(s.inspect):0);
    p.set("uMode",s.sunView()?16:s.viewMode);p.set("uViewport",vec2(t.w,t.h));p.set("uFXAA",int(s.fxaa&&t.samples==1&&!temporal.active));
    quad(p);
}
void Renderer::render(const Settings& s,int width,int height,bool wait,bool probe) {
    if(!wait)timer.poll();
    budget.configure(s,width,height,probe);
    if(budget.enabled()){
        budget.update(timer.latest);
        Settings effective=s;
        int w=width,h=height;
        budget.apply(effective,w,h);
        renderSized(effective,w,h,width,height,wait,probe);
    }else renderSized(s,width,height,width,height,wait,probe);
}
void Renderer::renderSized(const Settings& s,int width,int height,int outputW,int outputH,bool wait,bool probe) {
    const auto begin=std::chrono::steady_clock::now();
    require(s.camera.validSlice(s.camera.firstSlice),"Invalid first slice");
    require(s.viewMode>=0&&s.viewMode<s.viewCount(),"Unsupported view for sample count or path");
    require(sampleOwnership||!s.deferred()||s.samples==1,"Deferred 4x requires primitive ownership");
    if(s.upscale&&s.upscale!=4){
        require(!probe,"Coverage validation needs native resolution");
        width=(width+1)/2;height=(height+1)/2;
    }else if(!s.upscale&&sr.active)sr.release();
    auditFrame=probe;
    if(probe) {
        require(s.samples==1 && sampleOwnership&&!s.deferred(),"Coverage probe requires single-sample forward shading");
        const size_t bytes=size_t(width)*height*2*sizeof(Uint);
        if(coverageCapacity<bytes) {
            GLint64 limit=0;glGetInteger64v(GL_MAX_SHADER_STORAGE_BLOCK_SIZE,&limit);
            require(bytes<=size_t(limit),"Image exceeds pixel audit buffer limit");
            coverage.reset();buffer(coverage,bytes);coverageCapacity=bytes;
        }
        const Uint zero=0;
        glClearNamedBufferData(coverage,GL_R32UI,GL_RED_INTEGER,GL_UNSIGNED_INT,&zero);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER,3,coverage);
    }
    frameCamera=s.camera;
    prepare(s);targetPool.acquire(targets,budget,width,height,s.samples);
    targets.selectBuffer(s,retainBuffers);
    temporal.begin(s,targets,frameCamera,items);
    if(s.submission!=Submission::Cpu&&!probe&&s.probe!=ShadeProbe::BaseOnly){
        require(pipe.indirect.available,"Indirect drawing requires vertex storage buffers");
        require(sampleOwnership,"Indirect material sorting requires the ownership prepass");
        stream.prepare(items);
    }else if(stream.active)stream.reset();
    vp=frameCamera.proj(float(width)/height)*frameCamera.view();
    glDisable(GL_SCISSOR_TEST);glDisable(GL_BLEND);glDisable(GL_FRAMEBUFFER_SRGB);
    glEnable(GL_MULTISAMPLE);glDisable(GL_DITHER);
    updateLights(s);
    rays.world.reference=pipe.classicBVH;
    if(s.useRays()||s.useBounce())rays.prepare(s,items,width,height,sun);
    else if(rays.world.bottom.id)rays=RayEffect{};
    FrameInfo frame;
    frame.epoch=budget.epoch;frame.level=budget.level;frame.automatic=budget.enabled();
    frame.width=width;frame.height=height;frame.scene=s.scene;frame.bounce=s.useBounce();
    frame.outputWidth=outputW;frame.outputHeight=outputH;frame.scaleMode=s.upscale;
    if(s.useRays()||s.useBounce()){
        frame.stride=s.rtStride;frame.samples=s.useRays()?s.rtSamples:0;
        frame.rayWidth=rays.gridX;frame.rayHeight=rays.gridY;
    }
    timer.begin(wait,frame);
    shadows(s);timer.markLocalEnd();
    if(s.useProbes())bakeProbes(s);
    if(!s.useReflections()&&reflections.scene.id)reflections.release();
    timer.mark(1);
    depthPass(s);
    const bool occlusion=stream.active&&s.submission==Submission::HiZ;
    if(occlusion||s.useSSR()||s.useContact()||(s.useReflections()&&s.inspect==Inspect::HiZ)){
        const bool ms=s.samples==4;
        hiZ.update(ms?pipe.reduceDepthMS:pipe.reduceDepth,ms?targets.multi.depth.id:targets.hdr.depth.id,width,height);
    }else if(hiZ.range.id)hiZ.release();
    if(stream.active){
        stream.dispatch(pipe.indirect.visibility,vp,occlusion?hiZ.range.id:0,occlusion?hiZ.levels:0,true);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER,1,counts);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER,2,indices);
    }
    timer.mark(2);
    cull(s);timer.mark(3);
    atmosphere(s);timer.mark(4);
    shade(s);timer.mark(5);
    process(s);
    timer.split(GpuBreak::Grade);
    if(s.upscale)sr.execute(pipe.upsample,targets.output,s.upscale,outputW,outputH);
    // Include scene preparation and all render passes. Exclude the explicit
    // timer wait, validation reads, UI, post-frame logging and swap.
    cpuSubmitMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();
    timer.end(wait,cpuSubmitMs);
    checkGL("Frame");
}
void Renderer::present(int w,int h) const {
    glBindFramebuffer(GL_FRAMEBUFFER,0);glViewport(0,0,w,h);
    const auto& screen=finalSurface();
    glBlitNamedFramebuffer(screen.fbo,0,0,0,screen.width,screen.height,0,0,w,h,GL_COLOR_BUFFER_BIT,GL_LINEAR);
}
} // namespace atria
