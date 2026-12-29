#include "effect_tests.hpp"
#include "experiment.hpp"
#include "device.hpp"

namespace atria {
namespace {
// Replay the *measured* adaptive trajectory for pixel comparisons. Rendering
// captures in another process prevents readback and disk I/O biasing timers.
struct LevelSample {
    int level,width,height,gridX,gridY,stride,spp,scale;
    double time;
};
vector<LevelSample> loadLevels(const fs::path& file,int n,int limit){
    if(file.empty())return {};
    std::ifstream stream(file);
    string row;
    require(bool(std::getline(stream,row))&&row.starts_with(
        "index,time_s,serial,epoch,level,input_w,input_h,ray_w,ray_h,stride,spp,scale_mode,"),
        "Expected Atria samples.csv");
    vector<LevelSample> data;
    while(std::getline(stream,row)){
        require(data.size()<size_t(n+16),"Replay has more frames than the requested run");
        std::replace(row.begin(),row.end(),',',' ');
        std::istringstream line(row);
        LevelSample k{};int index;std::uint64_t serial,epoch;
        require(bool(line>>index>>k.time>>serial>>epoch>>k.level>>k.width>>k.height>>k.gridX>>k.gridY
                    >>k.stride>>k.spp>>k.scale)&&index==int(data.size())-16&&serial==data.size()+1&&
                    k.level>=0&&k.level<=limit&&std::isfinite(k.time),"Invalid trajectory");
        data.push_back(k);
    }
    require(data.size()==size_t(n+16),"Replay length does not match --repeats");
    return data;
}
void memoryCheck(Renderer& r,Settings s,const fs::path& out,int displayW,int displayH){
    s.chooseShowcase(2);s.adaptive=false;s.markers=false;
    s.submission=Submission::Indirect;
    std::ofstream csv(out/"memory.csv");
    // Check owner transfer, exact-size subdata, shrinking and release in
    // isolation before measuring scene reuse. No vendor memory counter needed.
    auto base=gpuStorage.total();
    {
        auto first=texture(GL_TEXTURE_2D,GL_RGBA16F,49,37,3);
        const size_t weight=8u*(49*37+24*18+12*9);
        Texture second=std::move(first);
        require(!first.id&&!first.bytes&&second.bytes==weight&&gpuStorage.total()==base+weight,"Texture move");
        Buffer a;
        Uint data[3]={5,6,7};buffer(a,sizeof(data),data);
        auto count=gpuStorage.bufferStores;
        data[0]=31;updateBuffer(a,sizeof(data),data);
        require(count==gpuStorage.bufferStores,"Dynamic update allocated a new store");
        Uint saved=0;glGetNamedBufferSubData(a,0,sizeof(saved),&saved);
        require(saved==31,"Subdata upload");
        updateBuffer(a,sizeof(Uint),data);Buffer b;b=std::move(a);
        require(!a.bytes&&b.bytes==sizeof(Uint)&&gpuStorage.total()==base+weight+sizeof(Uint),"Buffer ownership");
    }
    require(gpuStorage.total()==base,"Resource lifetime mismatch");
    csv<<"step,stride,texture_bytes,buffer_bytes,texture_stores,buffer_stores,buffer_updates,active_grid_bytes,"
          "spare_grid_bytes,reuses,avoided_stores,aliased_bytes\n";
    const int w=389,h=219;
    AllocationStats warm;
    GLuint full=0;
    auto& a=r.rays;
    for(int i=0;i<12;++i){
        s.time+=.05f;s.rtStride=2+i%2;
        r.render(s,w,h,true);
        if(i==0)full=a.light.id;
        if(i==1)warm=gpuStorage;
        require(a.light.id&&a.light.id==full&&!a.glossScratch.id,"Shadow/gloss alias or full target reallocated");
        require(a.age==1&&a.sequence==1,"Old grid history must not survive a stride change");
        require(a.payload()==size_t(a.gridX)*a.gridY*7*8&&a.spare.payload()<=RayEffect::cacheLimit,"Ray grid payload");
        if(i>1){
            require(gpuStorage.textureStores==warm.textureStores&&gpuStorage.textureBytes==warm.textureBytes,
                    "Warm stride change allocated texture storage");
            require(a.hits==size_t(i-1)&&a.savedStores==7*a.hits,"Grid reuse accounting");
        }
        csv<<i<<','<<s.rtStride<<','<<gpuStorage.textureBytes<<','<<gpuStorage.bufferBytes<<','
           <<gpuStorage.textureStores<<','<<gpuStorage.bufferStores<<','<<gpuStorage.bufferUpdates<<','
           <<a.payload()<<','<<a.spare.payload()<<','<<a.hits<<','<<a.savedStores<<','<<a.estimate[1-a.read].bytes<<'\n';
    }
    auto cold=[&](){
        a.invalidate();r.temporal.invalidate();
        r.render(s,w,h,true);
        return readPixels(r.finalSurface());
    };
    auto before=cold();
    s.rtStride=2;r.render(s,w,h,true);s.rtStride=3;
    auto after=cold();
    require(before==after,"Cached storage changed the image");
    s.chooseRays(0);r.render(s,w,h,true);
    require(a.glossScratch.id&&!a.low.id&&!a.light.id&&!a.spare.payload(),"Reflection-only scratch missing");
    s.chooseRays(4);r.render(s,w,h,true);
    require(!a.glossScratch.id&&a.low.id&&a.light.id,"Shared scratch not restored");
    s.rtStride=2;r.render(s,w,h,true);
    require(a.spare.payload()>0,"No spare before resize");
    r.render(s,w+2,h+2,true);
    require(!a.spare.payload()&&a.age==1,"Resize retained stale storage");
    // Change internal size without changing the display. Compare a cold
    // cycle to returning to a previously rendered size. Never reuse history.
    std::ofstream sizes(out/"target-switch.csv");
    sizes<<"cache,index,level,input_w,input_h,stores,cache_hits,cache_bytes,cpu_submit_ms,gpu_ms\n";
    std::array<vector<uint8_t>,2> reference;
    size_t coldStores[2]{};
    s.chooseShowcase(2);r.budget.forced=0;
    r.budget.configure(s,displayW,displayH,false);
    for(bool pooled:{false,true}){
        r.targetPool={};
        r.budget.change(2);
        r.render(s,displayW,displayH,true);
        for(int i=0;i<8;++i){
            if(!pooled)r.targetPool={};
            r.budget.change(3-i%2);
            const size_t start=gpuStorage.textureStores;
            r.render(s,displayW,displayH,true);
            const auto count=gpuStorage.textureStores-start;
            sizes<<pooled<<','<<i<<','<<r.budget.level<<','<<r.targets.w<<','<<r.targets.h<<','<<count<<','
                 <<r.targetPool.hits<<','<<r.targetPool.payload()<<','<<r.cpuSubmitMs<<','<<r.timer.latest.total()<<'\n';
            auto pixels=readPixels(r.finalSurface());
            if(!pooled&&i<2){
                reference[i]=pixels;coldStores[i]=count;
            }else require(pixels==reference[i%2],"Reused framebuffer changed an output pixel");
            if(pooled){
                require(r.targetPool.hits==size_t(i)&&r.targetPool.payload()&&
                        r.targetPool.payload()<=TargetPool::limit,"Alternate target not retained");
                if(i)require(count<coldStores[i%2],"Pool did not avoid stores");
            }
        }
    }
    for(int i=0;i<TargetPool::lifetime;++i)r.targetPool.acquire(r.targets,r.budget,r.targets.w,r.targets.h,1);
    require(!r.targetPool.alternate,"Idle frame cache not released");
    sizes.flush();require(sizes.good(),"Cannot save target switch measurements");
    r.budget.forced=-1;
    s.chooseShowcase(0);r.render(s,w,h,true);
    require(!a.payload()&&!a.spare.payload()&&!a.world.bottom.id&&!a.light.id,"Ray resources not released");
    csv.flush();require(csv.good(),"Cannot save memory test");
    checkGL("Memory sweep");
    info("PASS 10 warm grid switches, 7 resolution reuses, identical images, alias, idle trim and teardown");
}
}
void performanceSweep(Renderer& r,Settings s,const PerformanceOptions& opt,const fs::path& out,int w,int h,int n){
    if(opt.resources){memoryCheck(r,s,out,std::min(w,1280),std::min(h,720));return;}
    require(n>=4&&w<=2560&&h<=1440,"Use 4..500 frames up to 2560x1440");
    r.timer.details=!opt.lightweight;
    r.budget.forced=opt.forced;
    r.budget.configure(s,w,h,false);
    require(opt.forced<=r.budget.maxLevel,"Level exceeds this preset's ladder");
    auto plan=loadLevels(opt.replay,n,r.budget.maxLevel);
    if(!plan.empty()){
        require(!fs::exists(out/"samples.csv")||!fs::equivalent(opt.replay,out/"samples.csv"),
            "Use another directory for replay");
        r.budget.forced=0;
    }
    const auto origin=s.camera;
    const auto right=glm::normalize(glm::cross(origin.look-origin.eye,origin.up));
    const float t0=s.time;
    const string track=opt.track?"moving":"static";
    std::ofstream rows(out/"samples.csv"),csv(out/"summary.csv"),images;
    if(opt.raw)images.open(out/"frames.rgba",std::ios::binary);
    rows<<"index,time_s,serial,epoch,level,input_w,input_h,ray_w,ray_h,stride,spp,scale_mode,texture_bytes,buffer_bytes,"
          "texture_stores,buffer_stores,updates,cpu_submit_ms,host_wait_inclusive_ms,gpu_ms,"
          "shadow_ms,depth_ms,cull_ms,ao_ms,shade_ms,post_ms"<<std::setprecision(11);
    if(r.timer.details)for(auto key:passKeys)rows<<",step_"<<key<<"_ms";
    rows<<'\n';
    r.temporal.invalidate();r.rays.invalidate();
    vector<Record> data,host;
    int over=0,changes=0;
    std::uint64_t last=0;
    for(int i=-16;i<n;++i){
        const float t=opt.track?float(i)/60.f:0.f;
        s.time=t0+t;s.camera=origin;
        const float dx=.072f*glm::length(origin.look-origin.eye)*std::sin(t*3.0f);
        s.camera.eye+=dx*right;s.camera.look+=.15f*dx*right;
        if(!plan.empty()){
            auto& replay=plan[i+16];
            require(std::abs(replay.time-s.time)<1.e-5,"Mismatched time or camera track");
            if(r.budget.level!=replay.level)r.budget.change(replay.level);
        }
        const auto start=std::chrono::steady_clock::now();
        r.render(s,w,h,true);
        const double elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        const auto& stamp=r.timer.latest;
        const auto& frame=stamp.frame;
        const auto total=stamp.total();
        require(std::isfinite(total)&&total>=0.&&frame.serial>last,"Invalid or duplicate GPU timestamp");
        require(r.finalSurface().width==w&&r.finalSurface().height==h&&frame.width==r.targets.w&&frame.height==r.targets.h,
                "Frame extent mismatch");
        if(!plan.empty()){
            auto& replay=plan[i+16];
            require(frame.level==replay.level&&frame.width==replay.width&&frame.height==replay.height&&
                frame.rayWidth==replay.gridX&&frame.rayHeight==replay.gridY&&frame.stride==replay.stride&&
                frame.samples==replay.spp&&frame.scaleMode==replay.scale,"Mismatched adaptive replay");
        }
        if(frame.stride){
            require(frame.rayWidth==(frame.width+frame.stride-1)/frame.stride&&
                    frame.rayHeight==(frame.height+frame.stride-1)/frame.stride,"Ray grid mismatch");
        }
        if(frame.detailed){
            const double sum=std::accumulate(stamp.passes.begin(),stamp.passes.end(),0.);
            require(std::abs(total-sum)<.00001,"GPU breakdown does not match frame total");
        }
        last=frame.serial;
        rows<<i<<','<<s.time<<','<<frame.serial<<','<<frame.epoch<<','<<frame.level<<','<<frame.width<<','<<frame.height
            <<','<<frame.rayWidth<<','<<frame.rayHeight<<','<<frame.stride<<','<<frame.samples<<','<<frame.scaleMode
            <<','<<frame.textures<<','<<frame.buffers<<','<<gpuStorage.textureStores<<','<<gpuStorage.bufferStores<<','
            <<gpuStorage.bufferUpdates<<','<<frame.cpu<<','<<elapsed<<','<<total;
        for(auto ms:stamp.ms)rows<<','<<ms;
        if(frame.detailed)for(auto ms:stamp.passes)rows<<','<<ms;
        rows<<'\n';
        if(i<0)continue;
        if(total>s.gpuBudget)++over;
        if(!data.empty()&&data.back().gpu.frame.level!=frame.level)++changes;
        data.push_back({frame.cpu,stamp});host.push_back({elapsed,{}});
        if(opt.raw){
            auto raw=readPixels(r.finalSurface());
            images.write(reinterpret_cast<const char*>(raw.data()),std::streamsize(raw.size()));
        }
    }
    if(opt.raw){images.flush();require(images.good(),"Cannot save frame sequence");}
    const auto memory=gpuMemory();
    csv<<"scene,track,width,height,frames,detailed,readback,replayed,adaptive,forced,budget_ms,changes,over_budget,"
         "gpu_p50_ms,gpu_p95_ms,cpu_p50_ms,host_p50_ms,host_p95_ms,logical_peak_bytes,local_bytes,nonlocal_bytes\n"
       <<std::setprecision(11)<<s.name<<','<<track<<','<<w<<','<<h<<','<<n<<','<<r.timer.details<<','<<opt.raw<<','<<!plan.empty()<<','
       <<r.budget.enabled()<<','<<opt.forced<<','<<s.gpuBudget<<','<<changes<<','<<over<<','
       <<quantile(data,6,.5)<<','<<quantile(data,6,.95)<<','<<quantile(data,-1,.5)<<','
       <<quantile(host,-1,.5)<<','<<quantile(host,-1,.95)<<','<<gpuStorage.peak<<',';
    if(memory.available)csv<<memory.local;
    csv<<',';if(memory.hasNonlocal)csv<<memory.nonlocal;
    csv<<'\n';csv.flush();rows.flush();
    require(csv.good()&&rows.good(),"Cannot save performance results");
    savePng(out/"frame.png",w,h,readPixels(r.finalSurface()));
    checkGL("Performance sweep");
    info("PASS ",s.name," ",track," | GPU ",fixed(quantile(data,6,.5))," / P95 ",fixed(quantile(data,6,.95)),
         " ms | host P95 ",fixed(quantile(host,-1,.95))," ms | last level ",r.budget.level," | over ",over,"/",n);
}
} // namespace atria
