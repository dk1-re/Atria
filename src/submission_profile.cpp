#include "effect_tests.hpp"
#include "experiment.hpp"
namespace atria {
namespace {
using Clock=std::chrono::steady_clock;
double elapsed(Clock::time_point t){
    return std::chrono::duration<double,std::milli>(Clock::now()-t).count();
}
Settings shot(const char* file){
    auto gallery=loadGallery(root/"scenes"/file);
    Settings s;s.select(0,gallery.scenes.at(0));
    s.chooseAA(2);s.packed=true;s.path=RenderPath::Deferred;
    s.markers=false;s.time=1.25f;
    return s;
}
struct Sweep {
    vector<Record> data,wall;
    Visibility last;
    int depth=0,color=0;
    size_t bytes=0;
    double queued=0;
    Picture image;
};
struct Run {
    Renderer& r;
    const fs::path& dir;
    int w,h,repeats;
    std::ofstream report,raw;
    Run(Renderer& renderer,const fs::path& out,int width,int height,int count)
     :r(renderer),dir(out),w(width),h(height),repeats(count),report(out/"submission.csv"),raw(out/"submission-samples.csv"){
        report<<std::setprecision(10)
          <<"scene,width,height,lights,track,preset,mode,frames,cpu_ms,gpu_ms,gpu_p95_ms,sync_ms,queued_ms,shadow_ms,depth_ms,shade_ms,post_ms,candidates,frustum,occluded,retained,triangles,depth_calls,color_calls,depth_chain_bytes,changed_pixels\n";
        raw<<std::setprecision(10)
           <<"scene,track,preset,mode,frame,cpu_ms,gpu_ms,sync_ms,shadow_ms,depth_ms,cull_ms,atmosphere_ms,shade_ms,post_ms,depth_calls,color_calls\n";
    }
    Sweep measure(Settings s,bool moving,const string& preset){
        const string mode=submissionTags[int(s.submission)];
        const auto camera=s.camera;const bool street=s.name=="Harbor";
        const int n=repeats?repeats:3,warm=repeats?16:3;
        auto pose=[&](int i){
            s.camera=camera;
            if(moving){
                float shift=std::sin(.0625f*float(i+1-n));
                vec3 d=street?vec3(.57f,.25f,1.8f):vec3(0,0,.36f);
                s.camera.eye+=shift*d;s.camera.look+=shift*d*.35f;
            }
        };
        Sweep sample;
        r.temporal.invalidate();
        for(int i=-warm;i<n;++i){
            pose(i);
            auto start=Clock::now();
            r.render(s,w,h,true);
            double dt=elapsed(start);
            if(i<0)continue;
            const auto gpu=r.timer.latest;
            sample.data.push_back({r.cpuSubmitMs,gpu});
            sample.wall.push_back({dt,{}});
            raw<<s.name<<','<<moving<<','<<preset<<','<<mode<<','<<i<<','<<r.cpuSubmitMs<<','<<gpu.total()<<','<<dt;
            for(double v:gpu.ms)raw<<','<<v;
            raw<<','<<r.depthDraws<<','<<r.opaqueDraws<<'\n';
        }
        sample.image=capture(r);
        sample.depth=r.depthDraws;sample.color=r.opaqueDraws;
        sample.last=r.stream.inspect();sample.bytes=r.hiZ.bytes;
        if(s.submission==Submission::Cpu){
            auto& v=sample.last;
            for(const auto& item:r.items){
                Frustum view(r.vp*item.transform);
                for(const auto& b:item.model->batches){
                    if(item.model->materials[b.mat].transparent())continue;
                    ++v.candidates;
                    if(!view.sees(b)){++v.culled;continue;}
                    ++v.emitted;v.submittedTriangles+=b.count/3;
                }
            }
            require(v.emitted==size_t(r.opaqueDraws),"Host draw accounting");
        }
        if(street&&!moving&&s.submission!=Submission::Cpu){
            Surface map;r.paintVisibility(map);
            auto image=readPixels(map);
            savePng(dir/("map-"+mode+".png"),map.width,map.height,image);
            size_t drawn=0,occluded=0,outside=0;
            for(size_t i=0;i<image.size();i+=4){
                drawn+=image[i+1]>145&&image[i]<115;
                occluded+=image[i]>180&&image[i+2]<110;
                outside+=image[i+2]>70&&image[i+2]<128&&image[i]<75;
            }
            require(drawn>100&&outside>100&&((occluded>0)==(sample.last.occluded>0)),"Visibility map colors");
        }
        // Second pass. Keep the interactive query ring, drain the queue only
        // twice, and keep the swap chain, user interface and ALL reads out.
        r.temporal.invalidate();
        for(int i=-warm;i<0;++i){pose(i);r.render(s,w,h);}
        glFinish();auto start=Clock::now();
        for(int i=0;i<n;++i){pose(i);r.render(s,w,h);}
        glFinish();sample.queued=elapsed(start)/n;
        require(exactEnough(compare(sample.image,capture(r))),"Asynchronous replay changed the image");
        return sample;
    }
    void write(const Settings& s,bool moving,const string& preset,const Sweep& sample,const Picture* reference){
        auto& data=sample.data;auto& v=sample.last;
        auto delta=reference?compare(*reference,sample.image):Delta{};
        const string mode=submissionTags[int(s.submission)];
        require(exactEnough(delta),"Indirect image disagrees with CPU at benchmark resolution");
        const auto cpu=quantile(data,-1,.5),gpu=quantile(data,6,.5);
        report<<s.name<<','<<w<<','<<h<<','<<s.lights<<','<<moving<<','<<preset<<','<<mode<<','<<data.size()
              <<','<<cpu<<','<<gpu<<','<<quantile(data,6,.95)<<','<<quantile(sample.wall,-1,.5)<<','<<sample.queued
              <<','<<quantile(data,0,.5)<<','<<quantile(data,1,.5)<<','<<quantile(data,4,.5)<<','<<quantile(data,5,.5)
              <<','<<v.candidates<<','<<v.culled<<','<<v.occluded<<','<<v.emitted<<','<<v.submittedTriangles
              <<','<<sample.depth<<','<<sample.color<<','<<sample.bytes<<','<<delta.changed<<std::endl;
        info(s.name," ",preset," ",mode," | track ",moving," | depth + color ",sample.depth," + ",sample.color,
             " | CPU ",cpu," GPU ",gpu," queued ",sample.queued," ms | retained ",v.emitted,"/",v.candidates);
        if(preset!="street"||!moving)savePng(dir/(s.name+"-"+preset+"-"+mode+".png"),w,h,sample.image.rgb);
    }
    void street(){
        auto s=shot("harbor.json");
        for(int track:{0,1}){
            // Reverse mode order on the second trajectory to limit ordering bias.
            std::array<Sweep,3> readings;
            for(int order=0;order<3;++order){
                int k=track?2-order:order;
                s.submission=Submission(k);
                readings[k]=measure(s,track!=0,"street");
            }
            const auto& mdi=readings[1].last;const auto& hiz=readings[2].last;
            require(size_t(readings[0].color)==mdi.emitted&&!mdi.occluded&&mdi.culled==hiz.culled&&
                    hiz.occluded+hiz.emitted==mdi.emitted,"Inconsistent visibility totals");
            for(int k=0;k<3;++k){
                s.submission=Submission(k);write(s,track!=0,"street",readings[k],&readings[0].image);
            }
        }
    }
    void quality(const char* file){
        for(int level=0;level<3;++level){
            auto s=shot(file);
            string preset=level==0?"base":level==1?"balanced":"high";
            s.submission=level==2?Submission::HiZ:Submission::Indirect;
            if(level==1)s.chooseReflections(Reflections::Local);
            if(level==2){s.chooseReflections(Reflections::Hybrid);s.lightMode(SunFilter::Soft,true);}
            Sweep result=measure(s,true,preset);
            write(s,true,preset,result,nullptr);
        }
    }
};
}
void testSubmission(Renderer& r,const fs::path& out,int w,int h,int repeats,int motionRuns,int edgeRuns){
    require(r.pipe.indirect.available&&r.sampleOwnership,"GPU submission is not available on this device");
    if(!repeats)checkSubmission(r,out,w,h,motionRuns,edgeRuns);
    Run bench(r,out,w,h,repeats);
    bench.street();
    if(repeats){
        bench.quality("aurora.json");
        if(fs::is_regular_file(root/"assets"/"Sponza"/"Sponza.gltf"))bench.quality("day.json");
    }
    bench.report.flush();bench.raw.flush();require(bench.report.good()&&bench.raw.good(),"Cannot write submission metrics");
    checkGL("Submission checks");
    info("PASS GPU frustum, indirect commands and Hi-Z");
}
} // namespace atria
