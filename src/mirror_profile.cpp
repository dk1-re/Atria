#include "effect_tests.hpp"
#include "experiment.hpp"
namespace atria {
void mirrorBenchmark(Renderer& r,const fs::path& out,Settings s,int width,int height,int repeats){
    require(repeats>=4&&width<=2560&&height<=1440,"Use at least four frames at up to 2560x1440");
    s.chooseAA(0);s.rt=0;s.inspect=Inspect::Final;s.viewMode=0;s.markers=false;
    std::ofstream f(out/"mirrors.csv"),raw(out/"mirror-samples.csv");
    f<<"scene,width,height,method,frames,gpu_ms,p95_ms,shade_ms,cpu_ms,delta_off,ray_width,ray_height,hit_rays,offscreen_hits,bvh_bytes\n"<<std::setprecision(10);
    raw<<"method,index,gpu_ms,shade_ms,cpu_ms\n"<<std::setprecision(10);
    struct Option{const char* label;Reflections method;int stride;};
    const Option modes[]={{"off",Reflections::Off,0},{"ssr",Reflections::Screen,0},
                          {"hybrid",Reflections::Hybrid,0},{"bvh-4",Reflections::Traced,4},
                          {"bvh-2",Reflections::Traced,2},{"bvh-1",Reflections::Traced,1}};
    vector<uint8_t> original;
    for(auto& option:modes){
        s.chooseReflections(option.method);s.rtStride=std::max(1,option.stride);
        vector<Record> data;
        for(int i=-8;i<repeats;++i){
            r.render(s,width,height,true);if(i<0)continue;
            auto& stamp=r.timer.latest;
            raw<<option.label<<','<<i<<','<<stamp.total()<<','<<stamp.shading[2]<<','<<r.cpuSubmitMs<<'\n';
            data.push_back({r.cpuSubmitMs,stamp});
        }
        auto image=readPixels(r.finalSurface());
        if(original.empty())original=image;
        savePng(out/(string(option.label)+".png"),width,height,image);
        size_t hits=0,outside=0;
        auto& ray=r.rays;
        if(option.stride){
            auto cache=download<vec4>(ray.reflected,ray.gridX,ray.gridY);
            for(auto v:cache){
                for(int j=0;j<4;++j)require(std::isfinite(v[j]),"Invalid reflected sample");
                hits+=v.w!=0;outside+=v.w<0;
            }
            s.inspect=Inspect::Hits;r.render(s,width,height,true);
            savePng(out/(string(option.label)+"-hits.png"),width,height,readPixels(r.finalSurface()));
            s.inspect=Inspect::Final;
        }
        auto ms=quantile(data,6,.5);
        vector<double> shade;
        for(auto& d:data)shade.push_back(d.gpu.shading[2]);
        std::sort(shade.begin(),shade.end());
        auto median=.5*(shade[repeats/2]+shade[(repeats-1)/2]);
        f<<s.name<<','<<width<<','<<height<<','<<option.label<<','<<repeats<<','<<ms<<','<<quantile(data,6,.95)
         <<','<<median<<','<<quantile(data,-1,.5)<<','<<errorRGB(original,image)<<','<<ray.gridX<<','<<ray.gridY
         <<','<<hits<<','<<outside<<','<<ray.world.bytes<<std::endl;
        info(option.label," | GPU ",ms," ms | ",hits," ray hits | outside ",outside);
    }
    f.flush();raw.flush();require(f.good()&&raw.good(),"Cannot write reflection benchmark");
    checkGL("Mirror profile");info("PASS mirror benchmark");
}
} // namespace atria
