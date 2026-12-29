#include "experiment.hpp"

namespace atria {
CoverageStats surfaceStats(const Renderer& r,vector<Uint>* accepted) {
    require(r.auditFrame&&r.targets.samples==1,"No single-sample probe was rendered");
    CoverageStats s;
    const bool direct=r.framePath==RenderPath::Forward;
    vector<Uint> counts(r.cellCount,Uint(r.lightData.size()));
    const size_t pixels=size_t(r.targets.w)*r.targets.h;
    vector<std::array<Uint,2>> trace(pixels);
    glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT|GL_SHADER_STORAGE_BARRIER_BIT);
    if(!direct)glGetNamedBufferSubData(r.counts,0,GLsizeiptr(counts.size()*sizeof(Uint)),counts.data());
    glGetNamedBufferSubData(r.coverage,0,GLsizeiptr(pixels*2*sizeof(Uint)),trace.data());
    vector<Uint> winners(pixels);
    glGetTextureImage(r.targets.owner.color,0,GL_RED_INTEGER,GL_UNSIGNED_INT,
                      GLsizei(pixels*sizeof(Uint)),winners.data());
    checkGL("Pixel probe");
    if(accepted)accepted->assign(pixels,0xffffffffu);
    vector<size_t> hist(r.lightData.size()+1);
    if(!direct)for(Uint n:counts){
        require(n<=r.lightData.size(),"Invalid cell length");
        s.occupied+=n!=0;s.overflowCells+=n>capacity;s.stored+=std::min(n,Uint(capacity));
    }
    for(size_t i=0;i<pixels;++i) {
        auto [key,value]=trace[i];
        require((key!=0)==(winners[i]!=0)&&winners[i]<=r.triangles,"Depth owner and coverage differ");
        if(!key)continue;
        const Uint cell=(key&0x3fffffffu)-1u;
        require(cell<counts.size(),"Invalid cell in fragment probe");
        const Uint n=counts[cell];
        // A cell above capacity falls back to the complete list. This is the
        // loop length actually paid by an opaque fragment, not the stored count.
        const bool missed=(key&0x40000000u)!=0;
        s.guardPixels+=missed;
        const Uint tested=(missed||n>capacity)?Uint(r.lightData.size()):n;
        const Uint inside=value&0xffffu,oriented=value>>16;
        require(oriented<=inside&&inside<=tested,"Invalid radius or orientation count");
        s.histogram[r.tiled()||r.compact()?0:cell/(gridX*gridY)]++;s.visible++;s.underMeter+=key>>31;
        s.overflowPixels+=!direct&&!missed&&n>capacity;s.peak=std::max(s.peak,tested);
        s.sum+=tested;s.inRange+=inside;s.oriented+=oriented;
        ++hist[tested];
        if(accepted)(*accepted)[i]=value;
    }
    size_t cumulative=0;
    for(size_t i=0;i<hist.size();++i) {
        cumulative+=hist[i];
        if(cumulative*100>=s.visible*95){s.p95=Uint(i);break;}
    }
    return s;
}
const std::array<LayerView,4>& layerViews() {
    static const std::array<LayerView,4> views={{
        {"default","默认",{7.44f,1.09f,-.32f},{-1.7f,2.77f,.28f}},
        {"near","近景",{4.62f,1.5f,-1.39f},{3.68f,1.22f,-1.86f}},
        {"corridor","走廊",{-7.4f,1.55f,-.42f},{2.9f,2.45f,.25f}},
        {"overhead","俯视",{1.2f,5.5f,.7f},{-3.5f,1.1f,-.6f}}
    }};
    return views;
}
namespace {
const char* policies[]={"log","first"};
} // namespace
void profileLayers(Renderer& r,const fs::path& out,int w,int h,int repeats,float first) {
    require(r.sampleOwnership,"Layer audit requires depth ownership");
    const auto def=loadGallery(root/"scenes"/"night.json").scenes.at(0);
    require(first>0&&def.camera.validSlice(first),"Benchmark requires a first plane inside the viewing range");
    std::ofstream checks(out/"layers-checks.csv"),coverage(out/"coverage.csv"),summary,rows;
    checks<<std::setprecision(10)<<"camera,lights,samples,policy,first_slice,changed_pixels,max_srgb_delta,mean_srgb_delta,max_hdr_delta\n";
    coverage<<std::setprecision(10)<<"camera,lights,policy,first_slice,width,height,surface_pixels,near_pixels,mean_candidates,p95_candidates,peak_candidates,candidate_sum,in_radius_sum,oriented_sum,overflow_cells,overflow_pixels,occupied_cells,stored_indices";
    for(int i=0;i<gridZ;i++)coverage<<",slice_"<<i;
    coverage<<'\n';
    if(repeats) {
        summary.open(out/"layers.csv");rows.open(out/"layer-samples.csv");
        summary<<std::setprecision(10)<<"camera,lights,policy,first_slice,samples,cpu_ms,cpu_p95_ms,shadow_ms,depth_ms,cluster_ms,ao_fog_ms,shading_ms,post_ms,gpu_ms,gpu_p95_ms,run1_ms,run2_ms,shadow_p95_ms,depth_p95_ms,cluster_p95_ms,ao_fog_p95_ms,shading_p95_ms,post_p95_ms\n";
        rows<<std::setprecision(10)<<"camera,lights,policy,first_slice,run,iteration,order,cpu_ms,shadow_ms,depth_ms,cluster_ms,ao_fog_ms,shading_ms,post_ms,gpu_ms\n";
    }
    int comparisons=0,trajectories=0;
    info("Layer experiment: ",w,"x",h," time 1.25 s, no markers, first plane ",first);
    const auto& views=layerViews();
    auto sweep=[&](const LayerView& shot,int count,int aa) {
        Settings s;s.select(0,def);s.samples=aa;s.lights=count;s.markers=false;s.time=1.25f;
        s.camera.eye=shot.eye;s.camera.look=shot.look;
        s.path=RenderPath::Forward;r.render(s,w,h,true);
        auto ref=capture(r);
        vector<Uint> baseline;
        for(int k:{0,1}) {
            s.path=RenderPath::Clustered;s.camera.firstSlice=k?first:0;
            r.render(s,w,h,true);
            const auto gridStats=readGrid(r,true);
            auto current=capture(r);auto d=compare(ref,current);
            checks<<shot.name<<','<<count<<','<<aa<<','<<policies[k]<<','<<s.camera.firstSlice<<','
                  <<d.changed<<','<<d.peak<<','<<d.mean<<','<<d.hdr<<std::endl;
            ++comparisons;
            if(!exactEnough(d)) {
                savePng(out/"failed-layer.png",w,h,current.rgb);savePng(out/"failed-reference.png",w,h,ref.rgb);
                throw std::runtime_error("Layer culling differs from all lights");
            }
            if(aa!=1)continue;
            r.render(s,w,h,true,true);
            vector<Uint> hits;
            auto p=surfaceStats(r,&hits);
            require(p.visible>0&&p.overflowCells==gridStats.overflow,"Empty or invalid coverage");
            if(count==2048)require(p.overflowCells>0,"No overflow cells exercised");
            if(!k)baseline=std::move(hits);
            else require(baseline==hits,"Radius/normal counts or coverage changed for a visible pixel");
            coverage<<shot.name<<','<<count<<','<<policies[k]<<','<<s.camera.firstSlice<<','<<w<<','<<h<<','
                    <<p.visible<<','<<p.underMeter<<','<<p.mean()<<','<<p.p95<<','<<p.peak<<','<<p.sum<<','
                    <<p.inRange<<','<<p.oriented<<','<<p.overflowCells<<','<<p.overflowPixels<<','<<p.occupied<<','<<p.stored;
            for(auto n:p.histogram)coverage<<','<<n;
            coverage<<std::endl;
            info(shot.name," ",count," ",policies[k]," | ",p.visible," surfaces, near ",p.underMeter,
                 " | candidates ",fixed(p.mean())," p95 ",p.p95," | overflow ",p.overflowCells);
            if(repeats) {
                string name=string(shot.name)+"-"+std::to_string(count);
                if(!k)savePng(out/(name+".png"),w,h,current.rgb);
                s.viewMode=1;r.render(s,w,h,true);
                savePng(out/(name+"-"+policies[k]+".png"),w,h,readPixels(r.targets.output));
                s.viewMode=0;
            }
        }
        if(!repeats||aa!=1)return;
        vector<Record> combined[2];double medians[2][2]{};
        for(int run=0;run<2;run++) {
            vector<Record> round[2];
            for(int i=-6;i<repeats;i++)for(int order=0;order<2;order++) {
                int k=order^run^((i+6)&1);
                s.camera.firstSlice=k?first:0;
                r.render(s,w,h,true);
                if(i<0)continue;
                require(!r.sunRebuilt&&r.redrawnFaces==0&&!r.auditFrame,"Unexpected cost in timed path");
                Record t{r.cpuSubmitMs,r.timer.latest};
                combined[k].push_back(t);round[k].push_back(t);
                rows<<shot.name<<','<<count<<','<<policies[k]<<','<<s.camera.firstSlice<<','<<run+1<<','<<i<<','<<order
                    <<','<<t.cpu;
                for(auto ms:t.gpu.ms)rows<<','<<ms;
                rows<<','<<t.gpu.total()<<'\n';
            }
            for(int k:{0,1})medians[run][k]=quantile(round[k],6,.5);
        }
        rows.flush();
        for(int k:{0,1}) {
            auto& data=combined[k];
            require(int(data.size())==repeats*2,"Missing timing samples");
            summary<<shot.name<<','<<count<<','<<policies[k]<<','<<(k?first:0)<<','<<data.size()
                   <<','<<quantile(data,-1,.5)<<','<<quantile(data,-1,.95);
            for(int stage=0;stage<=Timings::stages;stage++)summary<<','<<quantile(data,stage,.5);
            summary<<','<<quantile(data,6,.95)<<','<<medians[0][k]<<','<<medians[1][k];
            for(int stage=0;stage<Timings::stages;stage++)summary<<','<<quantile(data,stage,.95);
            summary<<std::endl;
        }
        ++trajectories;
    };
    for(const auto& shot:views) {
        for(int n:{128,512,1024})sweep(shot,n,1);
        sweep(shot,512,4);
    }
    if(!repeats)sweep(views[0],2048,1);
    require(checks.good()&&coverage.good()&&(!repeats||(rows.good()&&summary.good())),"Cannot write layer results");
    checkGL("Layer profile");require(!glErrors,"GL error during layer experiment");
    info("PASS ",comparisons," image comparisons, ",trajectories*repeats*4," timed frames");
}
} // namespace atria
