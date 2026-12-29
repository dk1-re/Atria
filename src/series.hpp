#pragma once
#include "experiment.hpp"

namespace atria {
struct Mode {
    const char* label;
    RenderPath path;
    int tile=16;
    Pruning prune=Pruning::Box;
    ShadeProbe diagnostic=ShadeProbe::Full;
    bool packed=false;
    MsaaLighting rate=MsaaLighting::Adaptive;
    void apply(Settings& s) const {
        s.packed=packed;s.rate=rate;s.resolveAll=false;
        s.pruning=prune;s.probe=diagnostic;
        s.path=path;s.tileSize=tile;
    }
};

struct Series {
    std::ofstream raw,summary;
    vector<vector<Record>> all;
    vector<vector<double>> medians;
    int frames=0;
    void open(const fs::path& dir) {
        raw.open(dir/"path-samples.csv");
        summary.open(dir/"path-timings.csv");
        raw<<std::setprecision(11)<<"view,lights,mode,width,height,round,iteration,order,cpu_ms,shadow_ms,depth_ms,cull_ms,ao_fog_ms,shading_ms,post_ms,gpu_ms,sky_ms,geometry_ms,opaque_ms,transparent_ms,resolve_ms,local_shadow_ms\n";
        summary<<std::setprecision(11)<<"view,lights,mode,width,height,frames,cpu_ms,shadow_ms,depth_ms,cull_ms,ao_fog_ms,shading_ms,post_ms,gpu_ms,cpu_p95_ms,shadow_p95_ms,depth_p95_ms,cull_p95_ms,ao_fog_p95_ms,shading_p95_ms,post_p95_ms,gpu_p95_ms,round1_ms,round2_ms,sky_ms,geometry_ms,opaque_ms,transparent_ms,resolve_ms\n";
    }
    void time(Renderer& r,Settings s,const string& view,int w,int h,int repeats,const vector<Mode>& list) {
        const int size=int(list.size());
        all.assign(size,{});medians.assign(size,{});
        for(int turn=0;turn<2;turn++){
            vector<vector<Record>> group(size);
            // Rotate the first path and reverse the full order in round two.
            for(int i=-4;i<repeats;i++)for(int order=0;order<size;order++){
                int k=((i+size*4)+(turn?size-1-order:order))%size;
                list[k].apply(s);
                r.render(s,w,h,true);
                if(i<0)continue;
                require(!r.sunRebuilt&&!r.redrawnFaces&&!r.auditFrame,"Probe or cache refresh inside timed region");
                Record t{r.cpuSubmitMs,r.timer.latest};
                group[k].push_back(t);all[k].push_back(t);
                raw<<view<<','<<s.lights<<','<<list[k].label<<','<<w<<','<<h<<','<<turn+1<<','<<i<<','<<order<<','<<t.cpu;
                for(auto x:t.gpu.ms)raw<<','<<x;
                raw<<','<<t.gpu.total();
                for(auto x:t.gpu.shading)raw<<','<<x;
                raw<<','<<t.gpu.localMs<<'\n';++frames;
            }
            for(int k=0;k<size;k++)medians[k].push_back(quantile(group[k],6,.5));
            raw.flush();
        }
        for(int k=0;k<size;k++) {
            const auto& data=all[k];
            summary<<view<<','<<s.lights<<','<<list[k].label<<','<<w<<','<<h<<','<<data.size();
            for(double q:{.5,.95})for(int col=-1;col<=Timings::stages;++col)summary<<','<<quantile(data,col,q);
            summary<<','<<medians[k][0]<<','<<medians[k][1];
            for(int stage=0;stage<5;stage++){
                vector<double> times;
                for(auto& record:data)times.push_back(record.gpu.shading[stage]);
                std::sort(times.begin(),times.end());
                summary<<','<<times[(times.size()-1)/2];
            }
            summary<<std::endl;
            info(view," ",s.lights," ",list[k].label,"   GPU ",fixed(quantile(data,6,.5),3)," ms | P95 ",fixed(quantile(data,6,.95),3));
        }
        require(raw.good()&&summary.good(),"Unable to save path timings");
    }
};

} // namespace atria
