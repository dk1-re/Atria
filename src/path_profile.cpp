#include "series.hpp"

namespace atria {
namespace {
const vector<Mode> modes={
    {"forward",RenderPath::Forward}, {"grid",RenderPath::Tiled,0},
    {"tile16",RenderPath::Tiled,16}, {"clustered",RenderPath::Clustered}
};
} // namespace

void profilePaths(Renderer& r,const fs::path& out,int w,int h,int repeats,bool tune) {
    const vector<Mode> optimizations={
        {"box",RenderPath::Clustered}, {"frustum",RenderPath::Clustered,16,Pruning::Frustum},
        {"visible",RenderPath::Clustered,16,Pruning::Visible},
        {"compact",RenderPath::Clustered,16,Pruning::Compact}
    };
    require(r.sampleOwnership,"Path comparison requires sample ownership");
    auto night=loadGallery(root/"scenes"/"night.json").scenes.at(0);
    std::ofstream checks(out/"path-checks.csv"),pixels(out/"path-coverage.csv");
    checks<<std::setprecision(11)<<"view,lights,mode,width,height,aa,cells,overflow,peak,glass_draws,changed_pixels,max_srgb_delta,mean_srgb_delta,max_hdr_delta\n";
    pixels<<std::setprecision(11)<<"view,lights,mode,width,height,visible,mean_candidates,p95_candidates,peak_candidates,candidate_sum,inside_sum,oriented_sum,overflow_pixels,guard_pixels,occupied_cells,stored_indices\n";
    Series samples;if(repeats)samples.open(out);
    int checked=0,probes=0;
    auto run=[&](const Preset& preset,const LayerView& shot,const string& view,int lights,int aa,bool bench) {
        Settings s;s.select(0,preset);s.samples=aa;
        if(view=="limited")s.slots=3;s.lights=lights;s.markers=false;s.time=1.25f;
        s.camera.eye=shot.eye;s.camera.look=shot.look;
        s.path=RenderPath::Forward;r.render(s,w,h,true);
        auto ref=capture(r);
        vector<Uint> baseline;
        auto list=tune?optimizations:modes;
        if(tune)list.insert(list.begin(),{"forward",RenderPath::Forward});
        if(!tune&&!repeats&&!bench)list.push_back({"tile32",RenderPath::Tiled,32});
        for(const auto& mode:list) {
            mode.apply(s);s.viewMode=0;
            r.render(s,w,h,true);
            auto image=capture(r);
            auto d=compare(ref,image);
            auto grid=s.usesLists()?readGrid(r,true):GridStats{};
            if(view=="glass")require(r.glassDraws>=2,"Missing glass in path comparison");
            // Only Tiled builds its lists from occupied depth samples. The full 3D
            // grid can contain lit cells even when the scene has no visible surfaces.
            if(view=="sky"&&s.tiled())require(!grid.nonempty,"Sky-only tile should be empty");
            checks<<view<<','<<lights<<','<<mode.label<<','<<w<<','<<h<<','<<aa<<','<<(s.usesLists()?r.cellCount:0)
                  <<','<<grid.overflow<<','<<grid.peak<<','<<r.glassDraws<<','<<d.changed<<','<<d.peak<<','<<d.mean<<','<<d.hdr<<std::endl;
            checked++;
            if(!exactEnough(d)) {
                savePng(out/"failed-path.png",w,h,image.rgb);savePng(out/"failed-reference.png",w,h,ref.rgb);
                throw std::runtime_error("Mismatch: "+view+" "+mode.label+" "+std::to_string(aa)+"x");
            }
            if(aa!=1)continue;
            r.render(s,w,h,true,true);
            vector<Uint> hits;
            auto p=surfaceStats(r,&hits);
            if(baseline.empty())baseline=std::move(hits);
            else require(hits==baseline,"Light tests per pixel changed: "+view+" "+mode.label);
            require((view=="sky"?p.visible==0:p.visible>0)&&p.overflowCells==grid.overflow,"Coverage or grid mismatch");
            if(view=="stress"&&s.tiled())require(p.overflowPixels>0,"Tile fallback not exercised");
            if(view=="limited"&&r.compact())require(p.guardPixels>0,"Partial storage must fall back");
            pixels<<view<<','<<lights<<','<<mode.label<<','<<w<<','<<h<<','<<p.visible<<','<<p.mean()<<','<<p.p95<<','<<p.peak
                  <<','<<p.sum<<','<<p.inRange<<','<<p.oriented<<','<<p.overflowPixels<<','<<p.guardPixels<<','<<p.occupied<<','<<p.stored<<std::endl;
            probes++;
            if(bench&&repeats&&lights==512) {
                if(s.usesLists()) {
                    s.viewMode=1;r.render(s,w,h,true);
                    savePng(out/(view+"-"+mode.label+".png"),w,h,readPixels(r.targets.output));
                    s.viewMode=0;
                }else savePng(out/(view+"-photo.png"),w,h,image.rgb);
            }
        }
        info("Checked ",view," ",lights," ",aa,"x");
        if(bench&&repeats)samples.time(r,s,view,w,h,repeats,tune?optimizations:modes);
    };
    for(const auto& shot:layerViews()) {
        for(int n:{128,512,1024})run(night,shot,shot.name,n,1,true);
        run(night,shot,shot.name,512,4,false);
    }
    if(!repeats) {
        auto& shot=layerViews()[0];
        run(night,shot,"stress",2048,1,false);
        if(tune)run(night,shot,"limited",512,1,false);
        run(night,shot,"unlit",0,1,false);
        auto empty=night;empty.models.clear();run(empty,shot,"sky",128,1,false);
        auto duet=loadGallery(root/"scenes"/"duet.json").scenes.at(0);
        LayerView glass{"glass","",duet.camera.eye,duet.camera.look};
        for(int aa:{1,4})run(duet,glass,"glass",duet.lights,aa,false);
    }
    if(tune&&repeats) {
        const vector<Mode> diagnostics={
            {"full",RenderPath::Clustered},
            {"no_point",RenderPath::Clustered,16,Pruning::Box,ShadeProbe::NoPoint},
            {"no_pcf",RenderPath::Clustered,16,Pruning::Box,ShadeProbe::NoShadowFilter},
            {"base_only",RenderPath::Clustered,16,Pruning::Box,ShadeProbe::BaseOnly}
        };
        auto target=out/"diagnostic";
        fs::create_directories(target);
        Series breakdown;breakdown.open(target);
        for(int i:{0,1,2}) {
            Settings s;
            auto preset=i==2?loadGallery(root/"scenes"/"duet.json").scenes.at(0):night;
            s.select(0,preset);s.lights=512;s.time=1.25f;s.markers=false;
            if(i==1) {s.camera.eye=layerViews()[1].eye;s.camera.look=layerViews()[1].look;}
            breakdown.time(r,s,i==2?"glass":layerViews()[i].name,w,h,repeats,diagnostics);
        }
        info("Diagnostic frames excluded from speedups: ",breakdown.frames);
    }
    require(checks.good()&&pixels.good(),"Cannot write path results");
    checkGL("Path comparisons");require(!glErrors,"GL debug error during paths");
    info("PASS ",checked," image tests, ",probes," pixel probes, ",samples.frames," timed frames");
}
} // namespace atria
