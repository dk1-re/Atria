#include "effect_tests.hpp"
#include "experiment.hpp"

namespace atria {
// Every method replays the same deterministic, fixed-step camera and object
// transforms. GPU times cover the instrumented passes. The host interval
// includes preparation, submission and the final timestamp wait, but no swap.
void frameBenchmark(Renderer& r,const fs::path& out,Settings s,int w,int h,int n) {
    require(n>=4&&w<=2560&&h<=1440,"Frame sweep needs at least four frames, up to 2560x1440");
    require(r.pipe.indirect.available&&r.sampleOwnership,"Requires indirect submission and primitive ownership");
    s.path=RenderPath::Deferred;s.packed=true;s.markers=false;s.shadows=true;
    s.submission=Submission::Indirect;s.chooseAA(2);s.resolve=1;
    s.rtSamples=1;s.rtAngle=6.f;s.rtView=0;s.inspect=Inspect::Final;
    struct Preset {const char* label;int visibility;bool bounce;int scale,stride;};
    const Preset presets[]={
        {"raster",0,false,0,0},
        {"shadows",4,false,0,2},
        {"balanced",4,true,0,2},
        {"quality",4,true,0,1},
        {"linear2x",4,true,1,1},
        {"neural2x",4,true,3,1},
    };
    std::ofstream raw(out/"frame-samples.csv"),csv(out/"frames.csv");
    raw<<"track,method,index,time_s,gpu_ms,cpu_submit_ms,host_wait_inclusive_ms,shadow_ms,depth_ms,cull_ms,ao_ms,shade_ms,post_ms\n"<<std::setprecision(10);
    csv<<"scene,track,width,height,method,input_width,input_height,ray_width,ray_height,frames,gpu_ms,p95_ms,cpu_submit_ms,host_wait_inclusive_ms,host_p95_ms,shade_ms,post_ms\n"<<std::setprecision(10);
    auto origin=s.camera;
    float t0=s.time;
    const auto right=glm::normalize(glm::cross(origin.look-origin.eye,origin.up));
    for(bool moving:{false,true}){
        const string track=moving?"moving":"static";
        for(auto m:presets) {
            s.chooseReflections(m.bounce?Reflections::Traced:Reflections::Off);
            s.chooseRays(m.visibility);s.upscale=m.scale;s.rtStride=std::max(1,m.stride);
            r.temporal.invalidate();r.rays.invalidate();
            vector<Record> data,host;
            for(int i=-16;i<n;++i) {
                float t=moving?float(i)/60.f:0.f;
                s.time=t0+t;s.camera=origin;
                float dx=.072f*glm::length(origin.look-origin.eye)*std::sin(t*3.0f);
                s.camera.eye+=dx*right;s.camera.look+=.15f*dx*right;
                auto start=std::chrono::steady_clock::now();
                r.render(s,w,h,true);
                double elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
                if(i<0)continue;
                const auto& stamp=r.timer.latest;
                require(stamp.total()>=0&&std::isfinite(stamp.total()),"Invalid frame timestamp");
                data.push_back({r.cpuSubmitMs,stamp});host.push_back({elapsed,{}});
                raw<<track<<','<<m.label<<','<<i<<','<<s.time<<','<<stamp.total()<<','<<r.cpuSubmitMs<<','<<elapsed;
                for(auto value:stamp.ms)raw<<','<<value;
                raw<<'\n';
            }
            auto& image=r.finalSurface();
            require(image.width==w&&image.height==h,"Incorrect output resolution in frame sweep");
            const bool traced=s.useRays()||s.useBounce();
            if(traced)require(r.rays.gridX==(r.targets.w+m.stride-1)/m.stride&&r.rays.gridY==(r.targets.h+m.stride-1)/m.stride,
                "Incorrect ray dispatch size");
            savePng(out/(track+"-"+m.label+".png"),w,h,readPixels(image));
            csv<<s.name<<','<<track<<','<<w<<','<<h<<','<<m.label<<','<<r.targets.w<<','<<r.targets.h
               <<','<<(traced?r.rays.gridX:0)<<','<<(traced?r.rays.gridY:0)<<','<<n<<','<<quantile(data,6,.5)
               <<','<<quantile(data,6,.95)<<','<<quantile(data,-1,.5)<<','<<quantile(host,-1,.5)<<','<<quantile(host,-1,.95)
               <<','<<quantile(data,4,.5)<<','<<quantile(data,5,.5)<<std::endl;
            info(track," / ",m.label," | median GPU ",quantile(data,6,.5)," ms | P95 ",quantile(data,6,.95),
                 " ms | host incl. wait ",quantile(host,-1,.5)," ms");
        }
    }
    raw.flush();csv.flush();require(raw.good()&&csv.good(),"Cannot save frame results");
    checkGL("Frame sweep");info("PASS static and moving presets");
}
} // namespace atria
