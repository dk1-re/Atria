#include "series.hpp"
#include "distribution.hpp"
#include "msaa_read.hpp"
namespace atria {
namespace {
const vector<Mode> paths={
    {"forward",RenderPath::Forward},
    {"tile16",RenderPath::Tiled},
    {"clustered",RenderPath::Clustered},
    {"quality",RenderPath::Deferred},
    {"compact",RenderPath::Deferred,16,Pruning::Box,ShadeProbe::Full,true}
};
vector<Uint> depthCopy(const Surface& hdr){
    vector<Uint> data(size_t(hdr.width)*hdr.height);
    glGetTextureImage(hdr.depth,0,GL_DEPTH_STENCIL,GL_UNSIGNED_INT_24_8,
                      GLsizei(data.size()*sizeof(Uint)),data.data());
    return data;
}
// Decode the native MRT channels on the CPU. The two independent paths catch
// packing regressions hidden by tone mapping, including tint and floor sentinels.
vec3 fromOct(vec2 uv) {
    vec2 p=uv*2.f-1.f;
    vec3 n{p,1.f-std::abs(p.x)-std::abs(p.y)};
    if(n.z<0) {
        n.x=std::copysign(1.f-std::abs(p.y),p.x);
        n.y=std::copysign(1.f-std::abs(p.x),p.y);
    }
    return glm::normalize(n);
}
float angleDegrees(vec3 a,vec3 b) {
    require(glm::length(a)>.99f&&glm::length(b)>.99f,"Invalid stored normal");
    return glm::degrees(std::acos(std::clamp(glm::dot(glm::normalize(a),glm::normalize(b)),-1.f,1.f)));
}
void inspectFormats(Renderer& r,const fs::path& out,Settings s,const Settings& night,const Settings& lenses,int w,int h) {
    std::ofstream csv(out/"attributes.csv");
    csv<<"scene,covered,amplified,floor,max_base,max_normal_deg,max_geo_deg,max_metal,max_rough,max_ao,max_fade,max_emission_rel\n";
    s.models.at(0).tint=vec3(9.75f,3.1f,2.3f);
    for(auto scene:{s,night,lenses}) {
        scene.path=RenderPath::Deferred;scene.samples=1;scene.pruning=Pruning::Box;
        std::array<std::array<vector<vec4>,4>,2> src;
        for(int p=0;p<2;++p) {
            scene.packed=p!=0;r.render(scene,w,h,true);
            for(int layer=0;layer<4;layer++) {
                auto& data=src[p][layer];data.resize(size_t(w)*h);
                glGetTextureImage(r.targets.buffers[p].attributes[layer],0,GL_RGBA,GL_FLOAT,
                                  GLsizei(data.size()*sizeof(vec4)),data.data());
            }
        }
        auto z=depthCopy(r.targets.hdr);
        size_t covered=0,boost=0,floorCount=0;
        float base=0,normal=0,geo=0,metal=0,rough=0,ao=0,fade=0,emit=0;
        for(size_t i=0;i<z.size();++i){
            if((z[i]>>8u)==0xffffffu)continue;
            require((z[i]&255u)==1u,"Opaque ownership mismatch");
            ++covered;
            const vec4 a=src[1][0][i],b=src[1][1][i],c=src[1][2][i],d=src[1][3][i];
            const vec4 a0=src[0][0][i],b0=src[0][1][i],c0=src[0][2][i],d0=src[0][3][i];
            unsigned x=unsigned(std::lround(b.x*65535)),y=unsigned(std::lround(b.y*65535));
            float aux=std::round(d.z*255),gain=aux<16?1+aux:1;
            bool ground=aux>=16;
            if(ground!=(d0.w>=0)||glm::length(vec3(b0))<.99f) {
                info("Ownership mismatch xy=",i%w,",",i/w," z=",z[i]," normal=",b0.x,",",b0.y,",",b0.z,
                     " high geo / floor=",d0.x,",",d0.y,",",d0.z,",",d0.w," aux=",aux," packed=",d.x,",",d.y,",",d.z,",",d.w);
                throw std::runtime_error("Invalid material or ground code");
            }
            boost+=gain>1;floorCount+=ground;
            if(ground)fade=std::max(fade,std::abs(d0.w-(aux-16)/239.f));
            for(int j=0;j<3;++j) {
                base=std::max(base,std::abs(a[j]*a[j]*gain-a0[j]));
                emit=std::max(emit,std::abs(c[j]-c0[j])/std::max(1.f,std::abs(c0[j])));
            }
            normal=std::max(normal,angleDegrees(vec3(b0),fromOct(vec2(x/16,y/16)/4095.f)));
            geo=std::max(geo,angleDegrees(vec3(d0),fromOct(vec2(d))));
            metal=std::max(metal,std::abs(a.w-a0.w));
            rough=std::max(rough,std::abs(b0.w-float((x%16)*16+y%16)/255.f));
            ao=std::max(ao,std::abs(d.w-c0.w));
        }
        csv<<scene.name<<','<<covered<<','<<boost<<','<<floorCount<<','<<base<<','<<normal<<','<<geo
           <<','<<metal<<','<<rough<<','<<ao<<','<<fade<<','<<emit<<std::endl;
        require(covered>0&&(scene.name!=s.name||(boost&&floorCount)),"Tint/floor coverage missing");
        require(base<=.05f&&normal<=.17f&&geo<=1.25f&&metal<=.0026f&&rough<=.0026f&&
                ao<=.0026f&&fade<=.0026f&&emit<=.035f,"Stored format precision: "+scene.name);
    }
    require(csv.good(),"Cannot save attachment audit");
}
struct Audit {
    Renderer& r;
    fs::path out;
    std::ofstream csv,hist;
    int count=0;
    Audit(Renderer& renderer,const fs::path& directory):
        r(renderer),out(directory),csv(out/"deferred.csv"),hist(out/"errors.csv") {
        csv<<std::setprecision(12)<<"view,lights,mode,pruning,width,height,samples,color_bytes,depth_bytes,material_bytes_per_pixel,covered,glass_draws,overflow,changed_pixels,mean_srgb_delta,p95_srgb,p99_srgb,max_srgb_delta,pixels_over4,hdr_rmse,max_hdr_delta,light_changed,light_srgb_peak,light_srgb_mean,light_hdr_peak\n";
        hist<<"view,lights,mode,pruning,peak_srgb,pixels\n";
    }
    void compareView(Settings s,const string& view,int w,int h,bool both,bool photos) {
        s.viewMode=0;s.resolveAll=false;
        // Keep the same pruning mode, early Z, surface owner, camera, and transparent pass.
        s.path=RenderPath::Clustered;
        r.render(s,w,h,true);
        auto baseline=capture(r);
        std::unique_ptr<SampleReader> reader;
        vector<Pixel4> lanes;
        if(s.samples==4){
            reader=std::make_unique<SampleReader>();
            lanes=reader->read(r,s);
        }
        auto z=depthCopy(r.targets.hdr);
        size_t covered=std::count_if(z.begin(),z.end(),[](Uint d){return (d>>8u)!=0xffffffu;});
        int glass=r.glassDraws;
        if(view=="glass")require(glass>=2,"Glass was not drawn");
        if(view=="sky")require(covered==0,"Sky should not write depth");
        if(view!="custom"&&view!="sky")require(covered>0,"Missing scene geometry");
        if(photos)savePng(out/(view+"-clustered.png"),w,h,baseline.rgb);
        bool selected=s.packed;
        for(int layout=0;layout<(both?2:1);++layout) {
            s.path=RenderPath::Deferred;s.packed=both?layout!=0:selected;s.resolveAll=false;
            s.viewMode=0;r.render(s,w,h,true);
            auto test=capture(r);
            size_t surfaceErrors=0,coverage4=0;
            if(reader){
                auto current=reader->read(r,s);
                for(size_t i=0;i<lanes.size();++i)for(int k=0;k<4;++k){
                    surfaceErrors+=!current[i][k].surfaceEquals(lanes[i][k]);
                    coverage4+=current[i][k].owner!=0;
                }
                lanes.swap(current);
            }
            auto grid=readGrid(r,true);
            auto& g=r.targets.buffers[int(s.packed)];
            require(g.bytes==GBuffer::payload(w,h,s.packed,s.samples),"Unexpected MRT size");
            require(depthCopy(r.targets.hdr)==z,"Different depth or stencil ownership");
            require(glass==r.glassDraws,"Missing transparent geometry in deferred mode");
            string name=s.packed?"compact":"quality";
            string key=view+","+std::to_string(s.lights)+","+name+","+pruningName(s.pruning);
            vector<uint8_t> heat;
            Distribution dist(baseline,test,photos?&heat:nullptr);
            const auto& d=dist.delta;
            // This independent reference executes exactly the same material quantization and
            // position reconstruction but does not use a light list, including on glass.
            s.resolveAll=true;r.temporal.invalidate();r.render(s,w,h,true);
            auto full=capture(r);
            auto light=compare(full,test);
            if(reader){
                auto reference=reader->read(r,s);
                size_t differences=0;
                for(size_t i=0;i<lanes.size();++i)for(int k=0;k<4;++k){
                    surfaceErrors+=!reference[i][k].surfaceEquals(lanes[i][k]);
                    differences+=!reference[i][k].colorEquals(lanes[i][k]);
                }
                std::ofstream raw(out/"sample-check.csv");
                raw<<"width,height,layout,lighting,pruning,lights,samples_checked,covered_samples,surface_errors,light_errors\n"
                   <<w<<','<<h<<','<<name<<','<<rateName(s.rate)<<','<<pruningName(s.pruning)<<','<<s.lights
                   <<','<<lanes.size()*4<<','<<coverage4<<','<<surfaceErrors<<','<<differences<<std::endl;
                require(raw.good()&&!surfaceErrors&&!differences,"4x sample-level light list or coverage mismatch");
                info("PASS ",lanes.size()*4," sample comparisons, ",coverage4," opaque");
            }
            s.resolveAll=false;
            require(depthCopy(r.targets.hdr)==z,"Unstable depth or stencil");
            csv<<key<<','<<w<<','<<h<<','<<s.samples<<','<<g.bytes<<','<<z.size()*4*s.samples<<','<<g.bytes/z.size()<<','<<covered<<','<<glass
               <<','<<grid.overflow<<','<<d.changed<<','<<d.mean<<','<<dist.rank(.95)<<','<<dist.rank(.99)
               <<','<<d.peak<<','<<dist.over4<<','<<dist.rmse<<','<<d.hdr<<','<<light.changed<<','<<light.peak
               <<','<<light.mean<<','<<light.hdr<<std::endl;
            for(int i=0;i<256;i++)if(dist.histogram[i])hist<<key<<','<<i<<','<<dist.histogram[i]<<'\n';
            ++count;
            info(key," RGB mean ",fixed(d.mean,4)," p99 ",dist.rank(.99)," peak ",d.peak,
                 " HDR RMS ",fixed(dist.rmse,5)," | list peak ",light.peak);
            if(!exactEnough(light)){
                savePng(out/"failed-deferred.png",w,h,test.rgb);
                savePng(out/"failed-unpruned.png",w,h,full.rgb);
                throw std::runtime_error("Deferred light-list error "+key);
            }
            if(view!="custom"){
                require(d.mean<=(s.packed?.45:.08)&&dist.rank(.99)<=(s.packed?4:2),
                        "Material precision regression: "+key);
                if(view=="sky")require(!d.changed&&d.hdr==0,"Sky must be preserved");
            }
            if(photos) {
                savePng(out/(view+"-"+name+".png"),w,h,test.rgb);
                savePng(out/(view+"-"+name+"-error.png"),w,h,heat);
                if(view=="default"||view=="glass")for(int i=10;i<=14;++i) {
                    s.viewMode=i;r.render(s,w,h,true);
                    require(!r.glassDraws,"Transparent draw inside attribute view");
                    savePng(out/(view+"-"+name+"-"+std::to_string(i)+".png"),w,h,readPixels(r.targets.output));
                }
            }
        }
        hist.flush();require(csv.good()&&hist.good(),"Could not save deferred data");
    }
};
} // namespace
void validateDeferred(Renderer& r,const fs::path& out,Settings s,int w,int h) {
    r.temporal.invalidate();Audit check(r,out);check.compareView(s,"custom",w,h,false,false);
    checkGL("Deferred scene");info("PASS deferred light list against full resolve");
}
void profileDeferred(Renderer& r,const fs::path& out,int w,int h,int repeats) {
    require(r.sampleOwnership,"Deferred comparison requires depth ownership");
    Audit check(r,out);
    Series series;if(repeats)series.open(out);
    r.retainBuffers=repeats!=0;
    auto preset=loadGallery(root/"scenes"/"night.json").scenes.at(0);
    auto setup=[](const Preset& p){
        Settings s;s.select(0,p);s.samples=1;s.time=1.25f;s.markers=false;s.fxaa=true;return s;
    };
    auto glass=setup(loadGallery(root/"scenes"/"duet.json").scenes.at(0));
    if(!repeats) {
        auto base=setup(loadGallery(root/"scenes"/"alloy.json").scenes.at(0));
        inspectFormats(r,out,base,setup(preset),glass,w,h);
    }
    for(const auto& shot:layerViews()){
        auto s=setup(preset);s.camera.eye=shot.eye;s.camera.look=shot.look;
        for(int lights:{128,512,1024}){
            s.lights=lights;
            check.compareView(s,shot.name,w,h,true,repeats&&lights==512);
            if(repeats)series.time(r,s,shot.name,w,h,repeats,paths);
        }
    }
    check.compareView(glass,"glass",w,h,true,repeats!=0);
    if(!repeats) {
        auto s=setup(preset);s.lights=2048;check.compareView(s,"stress",w,h,true,false);
        s.lights=0;check.compareView(s,"unlit",w,h,true,false);
        s.models.clear();s.lights=128;check.compareView(s,"sky",w,h,true,false);
        auto alloy=setup(loadGallery(root/"scenes"/"alloy.json").scenes.at(0));
        check.compareView(alloy,"alloy",w,h,true,false);
        auto fire=setup(loadGallery(root/"scenes"/"embers.json").scenes.at(0));
        check.compareView(fire,"embers",w,h,true,false);
        for(auto pruning:{Pruning::Frustum,Pruning::Visible,Pruning::Compact}){
            auto shot=setup(preset);shot.lights=512;shot.pruning=pruning;
            check.compareView(shot,"variant",w,h,true,false);
            glass.pruning=pruning;check.compareView(glass,"lens",w,h,true,false);
        }
        auto limited=setup(preset);limited.pruning=Pruning::Compact;limited.slots=3;
        check.compareView(limited,"limited",w,h,true,false);
        fire.path=RenderPath::Deferred;
        r.render(fire,w+2,h+6,true);
        require(!r.targets.buffers[1].bytes,"Stale packed G-buffer after resize");
        fire.path=RenderPath::Clustered;fire.samples=4;r.render(fire,w,h,true);
        require(!r.targets.buffers[0].bytes&&!r.targets.buffers[1].bytes,"MRT still allocated");
    }
    r.retainBuffers=false;
    checkGL("Deferred path comparisons");require(!glErrors,"GL debug error during deferred tests");
    info("PASS ",check.count," material pairs and light-list references, ",series.frames," timed frames");
}
} // namespace atria
