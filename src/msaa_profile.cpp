#include "series.hpp"
#include <bit>
#include "distribution.hpp"
#include "msaa_read.hpp"
namespace atria {
namespace {
const vector<Mode> paths={
    {"clustered",RenderPath::Clustered},
    {"quality_full",RenderPath::Deferred,16,Pruning::Box,ShadeProbe::Full,false,MsaaLighting::Full},
    {"quality_shared",RenderPath::Deferred,16,Pruning::Box,ShadeProbe::Full,false,MsaaLighting::Shared},
    {"quality_adaptive",RenderPath::Deferred,16,Pruning::Box,ShadeProbe::Full,false,MsaaLighting::Adaptive},
    {"compact_full",RenderPath::Deferred,16,Pruning::Box,ShadeProbe::Full,true,MsaaLighting::Full},
    {"compact_shared",RenderPath::Deferred,16,Pruning::Box,ShadeProbe::Full,true,MsaaLighting::Shared},
    {"compact_adaptive",RenderPath::Deferred,16,Pruning::Box,ShadeProbe::Full,true,MsaaLighting::Adaptive}
};
bool sameOwner(const Pixel4& p){
    return p[0].owner==p[1].owner&&p[0].owner==p[2].owner&&p[0].owner==p[3].owner;
}
struct Coverage {
    size_t empty=0,uniform=0,contour=0,intersections=0,covered=0;
    explicit Coverage(const vector<Pixel4>& data) {
        for(const auto& p:data){
            int count=0;
            for(auto& sample:p)count+=sample.owner!=0;
            covered+=count;
            if(!count)++empty;
            else if(count<4)++contour;
            else if(sameOwner(p))++uniform;
            else ++intersections;
        }
        require(empty+uniform+contour+intersections==data.size()&&covered>=4*uniform,"Invalid coverage totals");
    }
};
struct Difference {
    size_t depth=0,changed=0,mixed=0,sky=0,guarded=0;
    Difference(const vector<Pixel4>& a,const vector<Pixel4>& b,const vector<uint8_t>* guard=nullptr) {
        require(a.size()==b.size(),"Sample count mismatch");
        for(size_t i=0;i<a.size();++i){
            bool edge=!sameOwner(a[i]);
            for(int k=0;k<4;k++){
                auto& p=a[i][k];
                auto& q=b[i][k];
                depth+=!p.surfaceEquals(q);
                if(!p.colorEquals(q)){
                    ++changed;mixed+=edge;sky+=!p.owner;guarded+=guard&&(*guard)[i];
                }
            }
        }
    }
};
void writeDistribution(std::ostream& out,const Distribution& d) {
    out<<','<<d.delta.changed<<','<<d.delta.mean<<','<<d.rank(.95)<<','<<d.rank(.99)
       <<','<<d.delta.peak<<','<<d.over4<<','<<d.rmse<<','<<d.delta.hdr;
}
struct Audit4 {
    Renderer& r;
    fs::path out;
    int w,h;
    SampleReader samples;
    std::ofstream csv,coverage,replay;
    int cases=0,checks=0;
    bool timing;
    Audit4(Renderer& instance,const fs::path& dir,int width,int height,bool bench):
        r(instance),out(dir),w(width),h(height),csv(dir/"msaa.csv"),coverage(dir/"coverage.csv"),timing(bench){
        if(!bench){
            replay.open(dir/"lighting-replay.csv");
            replay<<std::setprecision(12)<<"view,lights,mode,pruning,width,height,locations,depth_id_errors,changed_samples,changed_pixels,rgb_peak,hdr_peak\n";
            require(replay.good(),"Cannot open 4x lighting replay table");
        }
        csv<<std::setprecision(12)<<"view,lights,mode,pruning,width,height,samples,material_bytes,stencil_bytes,glass_draws,overflow,active,slots,"
            "depth_id_errors,forward_changed,forward_mean,forward_p95,forward_p99,forward_peak,forward_over4,forward_rmse,forward_hdr,"
            "full_changed,full_mean,full_p95,full_p99,full_peak,full_over4,full_rmse,full_hdr,changed_samples,mixed_changed,sky_changed,guarded_changed,"
            "list_changed_samples,list_changed_pixels,list_rgb_peak,list_hdr_peak\n";
        coverage<<"view,lights,pruning,width,height,pixels,sky,uniform,silhouettes,intersections,covered_samples,guarded,shared_evaluations,adaptive_evaluations,glass_draws\n";
    }
    vector<uint8_t> checkMask(Settings s,const vector<Pixel4>& surface,const string& id,bool photos) {
        s.viewMode=15;s.path=RenderPath::Deferred;s.rate=MsaaLighting::Adaptive;
        r.render(s,w,h,true);
        require(!r.glassDraws,"Coverage overlay must show opaque geometry only");
        auto overlay=readPixels(r.targets.output);
        if(photos)savePng(out/(id+"-coverage.png"),w,h,overlay);
        vector<uint8_t> guarded(surface.size());
        auto proj=s.camera.proj(float(w)/h);
        vec2 tangent{1/proj[0][0],1/proj[1][1]};
        float zn=s.camera.nearClip,zf=s.camera.farClip;
        for(size_t i=0;i<surface.size();++i){
            const auto& p=surface[i];
            bool empty=std::any_of(p.begin(),p.end(),[](const SampleRecord& v){return !v.owner;});
            int expected=sameOwner(p)?(empty?0:1):(empty?2:3);
            int red=overlay[4*i],green=overlay[4*i+1];
            int type=red<100?(green<50?0:green>180?4:1):(green<140?2:3);
            if((type==4?1:type)!=expected)throw std::runtime_error("Incorrect coverage overlay");
            if(expected!=1)continue;
            // Independent distance test. Permit a small CPU/GPU rounding interval at the sphere boundary.
            double invD=0;
            for(auto& v:p)invD+=(1.-std::bit_cast<float>(v.depth))*.25;
            float z=float(zn/(invD+(1.-invD)*zn/zf));
            vec2 xy=vec2(float(i%w)+.5f,float(i/w)+.5f);
            vec3 view((2.f*xy/vec2(w,h)-1.f)*tangent*z,-z);
            float margin=-1.e9f;
            for(int slot=0;slot<r.activeCubes;++slot){
                const auto& light=r.lightData.at(r.slotToLight[slot]);
                float radius=std::min(light.sphere.w,z*tangent.y*Renderer::pointSize/float(h));
                margin=std::max(margin,radius-glm::length(vec3(light.view)-view));
            }
            guarded[i]=type==4;
            if((type==4)!=(margin>0)&&std::abs(margin)>.0001f)
                throw std::runtime_error("Incorrect local shadow coverage");
        }
        return guarded;
    }
    // This probe deliberately skips the geometry pass. It isolates list errors
    // from variations in a second rasterization of subpixel triangles.
    void checkLights(const Settings& s,const string& view,const string& mode,
                     const Picture& frame,const vector<Pixel4>& data) {
        const auto prior=r.framePruning;
        const bool timingActive=r.timer.active;
        const int geometry=r.opaqueDraws,draws=r.drawCalls,glass=r.glassDraws;
        r.framePruning=Pruning::Box;r.timer.active=false;
        glDisable(GL_BLEND);glDisable(GL_STENCIL_TEST);glDepthMask(GL_FALSE);
        r.targets.multi.bind();
        glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT);
        r.shade(s,true);r.process(s);
        r.framePruning=prior;r.timer.active=timingActive;
        r.opaqueDraws=geometry;r.drawCalls=draws;
        require(r.glassDraws==glass,"Lighting replay changed transparent draw count");
        checkGL("4x lighting replay");
        auto ref=capture(r);
        auto reference=samples.read(r,s);
        Difference cmp(data,reference);
        auto d=compare(frame,ref);
        replay<<view<<','<<s.lights<<','<<mode<<','<<pruningName(s.pruning)<<','<<w<<','<<h<<','<<data.size()*4
              <<','<<cmp.depth<<','<<cmp.changed<<','<<d.changed<<','<<d.peak<<','<<d.hdr<<std::endl;
        require(replay.good(),"Cannot write 4x lighting replay");
        if(cmp.depth||cmp.changed||d.changed||d.hdr!=0){
            saveSampleDifferences(out,w,h,"replay",view,mode,s,data,reference);
            info("Reused G-buffer: sample differences=",cmp.changed," pixel differences=",d.changed," peak=",d.peak);
            savePng(out/"failed-list.png",w,h,frame.rgb);
            savePng(out/"failed-replay.png",w,h,ref.rgb);
            throw std::runtime_error("4x light list differs on identical geometry");
        }
    }
    void run(Settings s,const string& view,bool photos=false) {
        s.samples=4;s.resolveAll=false;s.viewMode=0;s.path=RenderPath::Clustered;
        string policy=pruningName(s.pruning);
        string id=view+"-"+std::to_string(s.lights);
        r.render(s,w,h,true);
        auto forward=capture(r);
        auto surface=samples.read(r,s);
        Coverage counts(surface);
        int glass=r.glassDraws;
        if(view=="glass"||view=="studio"||view=="lens")require(glass>=2,"Missing transparent lenses");
        if(view=="sky")require(counts.empty==surface.size(),"Geometry in sky fixture");
        else require(counts.covered&&counts.uniform&&(counts.contour||counts.intersections),"No mixed or interior samples");
        auto guarded=checkMask(s,surface,id,photos);
        size_t protectedCount=std::count(guarded.begin(),guarded.end(),uint8_t(1));
        coverage<<view<<','<<s.lights<<','<<policy<<','<<w<<','<<h<<','<<surface.size()<<','<<counts.empty
                <<','<<counts.uniform<<','<<counts.contour<<','<<counts.intersections<<','<<counts.covered
                <<','<<protectedCount<<','<<counts.covered-3*counts.uniform
                <<','<<counts.covered-3*(counts.uniform-protectedCount)<<','<<glass<<std::endl;
        if(photos)savePng(out/(id+"-clustered.png"),w,h,forward.rgb);
        Picture full;
        vector<Pixel4> fullSamples;
        for(size_t k=1;k<paths.size();++k) {
            const auto& path=paths[k];
            s.path=path.path;s.packed=path.packed;s.rate=path.rate;
            const bool split=s.splitLighting();
            s.resolveAll=false;
            r.render(s,w,h,true);
            auto frame=capture(r);
            auto data=samples.read(r,s);
            auto grid=readGrid(r,true);
            auto bytes=r.targets.buffers[int(s.packed)].bytes;
            auto extra=split?r.targets.edgeBytes:0;
            require(bytes==GBuffer::payload(w,h,s.packed,4),"Wrong 4x allocation size");
            require(!split||extra>=4*surface.size(),"Missing stencil");
            require(r.glassDraws==glass,"Transparent draw count changed");
            if(view=="limited")require(grid.active>Uint(s.slots),"Missing compact fallback");
            if(view=="stress")require(grid.overflow>0,"Missing overflow fallback");
            Difference fromForward(surface,data);
            require(!fromForward.depth,"Depth or primitive differs from 4x forward");
            vector<uint8_t> heat;
            Distribution fd(forward,frame,nullptr);
            Distribution nd(split?full:frame,frame,photos&&split?&heat:nullptr);
            Difference lanes(split?fullSamples:data,data,s.rate==MsaaLighting::Adaptive?&guarded:nullptr);
            csv<<view<<','<<s.lights<<','<<path.label<<','<<policy<<','<<w<<','<<h<<",4,"<<bytes<<','<<extra<<','<<glass
               <<','<<grid.overflow<<','<<grid.active<<','<<s.slots<<','<<fromForward.depth;
            writeDistribution(csv,fd);writeDistribution(csv,nd);
            csv<<','<<lanes.changed<<','<<lanes.mixed<<','<<lanes.sky<<','<<lanes.guarded;
            info(id," ",policy," ",path.label," | forward p99 ",fd.rank(.99)," full p99 ",nd.rank(.99),
                 " | changed mixed ",lanes.mixed,", sky ",lanes.sky);
            if(!timing) {
                s.resolveAll=true;
                checkLights(s,view,path.label,frame,data);
                // Keep the independent full-frame check as a second, strict requirement.
                r.render(s,w,h,true);
                auto ref=capture(r);
                auto reference=samples.read(r,s);
                Difference light(data,reference);
                auto d=compare(frame,ref);
                csv<<','<<light.changed<<','<<d.changed<<','<<d.peak<<','<<d.hdr<<std::endl;
                s.resolveAll=false;
                if(light.depth||light.changed||d.changed||d.hdr!=0){
                    saveSampleDifferences(out,w,h,"rerender",view,path.label,s,data,reference);
                    info("Lighting reference: sample differences=",light.changed," pixel differences=",d.changed," peak=",d.peak);
                    savePng(out/"failed-list.png",w,h,frame.rgb);
                    savePng(out/"failed-guide.png",w,h,ref.rgb);
                    throw std::runtime_error("4x light list differs from full scan");
                }
                ++checks;
            } else csv<<",,,,"<<std::endl;
            ++cases;
            require(!lanes.mixed&&!lanes.sky&&!lanes.guarded,"Adaptive lighting changed a protected sample");
            if(view=="sky")require(!fd.delta.changed&&fd.delta.hdr==0,"Sky changed");
            if(photos){
                savePng(out/(id+"-"+path.label+".png"),w,h,frame.rgb);
                if(split)savePng(out/(id+"-"+path.label+"-delta.png"),w,h,heat);
            }
            if(!split){
                full=std::move(frame);fullSamples=std::move(data);
            }
        }
        require(csv.good()&&coverage.good(),"Cannot write 4x audit");
    }
};
} // namespace
void profileMsaa(Renderer& r,const fs::path& out,int w,int h,int repeats) {
    require(r.sampleOwnership,"MSAA audit requires primitive IDs");
    bool bench=repeats>0;
    Audit4 audit(r,out,w,h,bench);
    Series series;
    if(bench)series.open(out);
    auto setup=[](const string& file){
        Settings s;s.select(0,loadGallery(root/"scenes"/(file+".json")).scenes.at(0));
        s.samples=4;s.markers=false;s.time=1.25f;
        return s;
    };
    auto run=[&](Settings s,const string& name,bool photos=false){
        r.retainBuffers=bench;
        audit.run(s,name,photos&&bench);
        if(bench)series.time(r,s,name,w,h,repeats,paths);
    };
    auto studio=setup("studio-duet");
    run(studio,"studio",true);
    if(fs::is_regular_file(root/"assets"/"Sponza"/"Sponza.gltf")) {
        auto night=setup("night");
        for(const auto& shot:layerViews()){
            auto s=night;s.camera.eye=shot.eye;s.camera.look=shot.look;
            for(int lights:{128,1024}){
                s.lights=lights;
                run(s,shot.name,string(shot.name)=="default"&&lights==1024);
            }
        }
        auto glass=setup("duet");glass.lights=128;run(glass,"glass",true);
        if(!bench){
            auto x=night;x.lights=2048;run(x,"stress");
            x.lights=0;run(x,"unlit");
            x=setup("embers");x.markers=true;run(x,"embers");
            for(auto p:{Pruning::Frustum,Pruning::Visible,Pruning::Compact}){
                auto y=night;y.lights=512;y.pruning=p;run(y,"variant");
                glass.pruning=p;run(glass,"lens");
            }
            x=night;x.lights=128;x.slots=3;x.pruning=Pruning::Compact;run(x,"limited");
        }
    }
    r.retainBuffers=false;
    if(!bench){
        auto empty=studio;empty.models.clear();empty.lights=0;run(empty,"sky");
        auto x=studio;x.path=RenderPath::Deferred;
        // Exercise odd-size changes, sample count switches and lazy lifetime.
        r.render(x,w+2,h+6,true);
        require(r.targets.edgeBytes&&r.targets.buffers[0].bytes&&!r.targets.buffers[1].bytes,"4x adaptive resize");
        auto primary=capture(r);
        auto native=audit.samples.read(r,x);
        r.targets.releaseStencil();
        r.targets.prepareStencil(true); // Also exercise the separate D24S8 fallback on S8-capable devices.
        r.render(x,w+2,h+6,true);
        auto fallback=compare(primary,capture(r));
        Difference switched(native,audit.samples.read(r,x));
        require(r.targets.edgeBytes==size_t(w+2)*(h+6)*16&&!fallback.changed&&!fallback.hdr&&
                !switched.changed&&!switched.depth,"D24S8 fallback changed an MSAA sample");
        info("PASS D24S8 classification fallback, identical surface and HDR samples");
        x.rate=MsaaLighting::Full;x.packed=true;r.render(x,w+2,h+6,true);
        require(!r.targets.edgeBytes&&r.targets.buffers[1].bytes&&!r.targets.buffers[0].bytes,"4x full switch");
        x.setSamples(1);r.render(x,w,h,true);
        require(!r.targets.edgeBytes&&r.targets.buffers[1].bytes==size_t(w)*h*16,"1x resource switch");
        x.path=RenderPath::Clustered;x.setSamples(4);r.render(x,w,h,true);
        require(!r.targets.edgeBytes&&!r.targets.buffers[0].bytes&&!r.targets.buffers[1].bytes,"Forward resource switch");
    }
    if(!bench)info("PASS ",audit.checks," full light scans on reused G-buffers");
    checkGL("MSAA run");require(!glErrors,"MSAA OpenGL error");
    info("PASS ",audit.cases," MSAA comparisons, ",audit.checks," all-light references, ",series.frames," timed frames");
}
} // namespace atria
