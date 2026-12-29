#include "series.hpp"

namespace atria {
// A small 3x2 cross-check. Keep the material representation fixed within
// each pair and change only cluster allocation. Repeat at both load extremes.
void profileCombined(Renderer& r,const fs::path& out,int w,int h,int repeats) {
    const vector<Mode> modes={
        {"forward_box",RenderPath::Clustered},
        {"forward_fine",RenderPath::Clustered,16,Pruning::Compact},
        {"quality_box",RenderPath::Deferred},
        {"quality_fine",RenderPath::Deferred,16,Pruning::Compact},
        {"packed_box",RenderPath::Deferred,16,Pruning::Box,ShadeProbe::Full,true},
        {"packed_fine",RenderPath::Deferred,16,Pruning::Compact,ShadeProbe::Full,true}
    };
    require(r.sampleOwnership,"Combined comparison requires sample ownership");
    auto night=loadGallery(root/"scenes"/"night.json").scenes.at(0);
    Series series;series.open(out);
    std::ofstream pairs(out/"combined.csv");
    pairs<<std::setprecision(11)<<"view,lights,base,fine,width,height,active,overflow,changed,max_srgb_delta,mean_srgb_delta,max_hdr_delta\n";
    r.retainBuffers=true;
    for(int shotIndex:{0,3})for(int lights:{128,1024}) {
        auto& shot=layerViews()[shotIndex];
        Settings s;s.select(0,night);s.camera.eye=shot.eye;s.camera.look=shot.look;
        s.lights=lights;s.samples=1;s.time=1.25f;s.fxaa=true;s.markers=false;
        for(int pair=0;pair<3;++pair) {
            auto& base=modes[pair*2];auto& fine=modes[pair*2+1];
            base.apply(s);r.render(s,w,h,true);auto ref=capture(r);
            fine.apply(s);r.render(s,w,h,true);
            auto test=capture(r);auto d=compare(ref,test);
            auto stats=readGrid(r,true);
            pairs<<shot.name<<','<<lights<<','<<base.label<<','<<fine.label<<','<<w<<','<<h
                 <<','<<stats.active<<','<<stats.overflow<<','<<d.changed<<','<<d.peak<<','<<d.mean<<','<<d.hdr<<std::endl;
            require(exactEnough(d),"Pruning changed a matched-precision pair "+string(shot.name)+" "+base.label);
        }
        series.time(r,s,shot.name,w,h,repeats,modes);
    }
    r.retainBuffers=false;
    checkGL("Combined measurements");
    require(pairs.good()&&!glErrors,"Combined output or GL error");
    info("PASS 12 matched-precision pairs, ",series.frames," timed frames");
}
} // namespace atria
