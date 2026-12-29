#include "effect_tests.hpp"
#include "experiment.hpp"
namespace atria {
namespace {
Settings fixture(){
    auto a=studioPair();a.models.clear();
    a.camera.eye={3.2f,3.75f,5.6f};a.camera.look={-.35f,0,0};a.camera.fov=40;
    a.shadowCenter={0,1,0};a.shadowExtent=7.f;
    a.sun=glm::normalize(vec3(.85f,1,.13f));
    a.sunColor={4.f,3.8f,3.2f};a.lights=0;a.ambient=.15f;
    a.ssao=false;a.bloom=0;a.chooseAA(0);a.lightMode(SunFilter::Soft,false);
    Instance ground;ground.source="builtin:ground";ground.name="receiver";ground.tint=vec3(6.5f);
    Instance cover;cover.source="builtin:pedestal";cover.name="disc";
    cover.scale={1.28f,.055f,1.28f};cover.position={0,.17f,0};
    a.models={ground,cover};a.cascadeSize=1024;a.sunRadius=1.25f;
    return a;
}
void checkFit(const Renderer& r,const Settings& s,std::ofstream& csv){
    const auto& c=r.cascades;
    const float aspect=float(r.targets.w)/r.targets.h;
    const auto inv=glm::inverse(s.camera.view());
    for(int i=0;i<c.count;++i){
        const float near=i==0?s.camera.nearClip:c.blendStart[i-1];
        const float half=std::tan(glm::radians(s.camera.fov)*.5f);
        float maximum=0;
        for(float z:{near,c.farEnds[i]})for(float x:{-1.f,1.f})for(float y:{-1.f,1.f}){
            vec4 corner=inv*vec4(x*z*aspect*half,y*z*half,-z,1);
            vec3 ndc=glm::abs(vec3(c.vp[i]*corner));
            maximum=std::max({maximum,ndc.x,ndc.y,ndc.z});
        }
        require(maximum<1&&near<c.blendStart[i]&&c.blendStart[i]<c.farEnds[i],"Uncovered slice corners");
        if(i>0)require(c.texel[i]>c.texel[i-1]&&c.blendStart[i-1]<c.farEnds[i-1],"Cascades lack overlap");
        csv<<c.size<<','<<i<<','<<near<<','<<c.blendStart[i]<<','<<c.farEnds[i]<<','<<c.texel[i]<<','<<maximum<<'\n';
    }
}
void validateSun(Renderer& r,const fs::path& out){
    auto s=fixture();
    constexpr int w=513,h=289;
    auto draw=[&]{r.render(s,w,h,true);};
    std::ofstream fit(out/"cascade-fit.csv"),radius(out/"penumbra-test.csv");
    fit<<"side,layer,near,fade_start,far,world_texel,max_abs_ndc\n";
    radius<<"blocker_height_m,angular_radius_deg,receiver_pixels,mean_radius_m\n";
    draw();require(r.cascades.changes==15,"Missing initial cascade");
    checkFit(r,s,fit);
    const auto base=readPixels(r.targets.output);draw();
    require(!r.cascades.changes&&base==readPixels(r.targets.output),"Stationary cascade instability");
    auto cam=s.camera;
    s.camera.eye.x+=.00001f;s.camera.look.x+=.00001f;draw();
    require(!r.cascades.changes,"Sub-texel move invalidated stable cascades");
    s.camera=cam;s.chooseAA(2);
    for(int i=0;i<8;i++){draw();require(!r.cascades.changes,"TAA jitter moved cascade");}
    s.chooseAA(0);
    s.camera.eye.z+=.28f;s.camera.look.z+=.28f;draw();
    require(r.cascades.changes!=0,"Camera move left stale cascades");
    s.camera=cam;s.sunTurn=13;draw();require(r.cascades.changes==15,"Stale sun direction");
    s.sunTurn=0;draw();
    auto auditRadius=[&](float height,float angle){
        s.models[1].position.y=height;s.sunRadius=angle;s.inspect=Inspect::Radius;
        draw();
        auto color=download<vec4>(r.targets.hdr.color,w,h);
        auto owners=download<Uint>(r.targets.owner.color,w,h,GL_RED_INTEGER,GL_UNSIGNED_INT);
        double sum=0;size_t pixels=0;
        for(size_t i=0;i<color.size();++i)if(owners[i]&&owners[i]<=2&&color[i].x>.009f){
            sum+=std::max(0.,(color[i].x-.007)*.1/.993);pixels++;
        }
        require(pixels>350,"Insufficient receivers behind blocker");
        double mean=sum/pixels;
        radius<<height<<','<<angle<<','<<pixels<<','<<mean<<'\n';
        info("PCSS at ",height," m, ",angle," deg | ",pixels," receiver px | radius ",mean*1000," mm");
        return mean;
    };
    double low=auditRadius(.17f,1.25f);
    double high=auditRadius(1.45f,1.25f);
    require(r.cascades.changes==15&&high>low*3,"Penumbra did not grow with separation");
    double small=auditRadius(1.45f,.45f);
    require(!r.cascades.changes&&small<high*.65,"Changing emitter size did not narrow PCSS");
    s.inspect=Inspect::Final;
    s.cascadeSize=512;draw();checkFit(r,s,fit);
    require(r.cascades.size==512&&r.cascades.changes==15,"Resize did not invalidate cascades");
    s.cascadeSize=2048;draw();checkFit(r,s,fit);
    require(r.cascades.payload()==50331648,"Unexpected cascade depth size");
    s=studioPair();s.chooseAA(0);s.lightMode(SunFilter::Soft,true);
    s.sun=glm::normalize(vec3(1,.62f,.31f));s.contactLength=.58f;
    draw();
    auto contact=download<vec2>(r.contacts.color,w,h,GL_RG);
    size_t touched=0;
    for(auto v:contact){
        require(v.x>=0&&v.x<=1&&v.y>=0&&std::isfinite(v.y),"Contact visibility range");
        touched+=v.x>.05f;
    }
    info("Contact pixels ",touched);require(touched>45,"No useful contact rays");
    s.sunGain=0;s.fog=0;draw();auto off=readPixels(r.targets.output);
    s.contact=false;draw();
    require(!r.contacts.color.id&&off==readPixels(r.targets.output),"Contact shadows modified indirect or point lighting");
    s.sunGain=1;s.contact=true;
    for(auto path:{RenderPath::Forward,RenderPath::Tiled,RenderPath::Clustered,RenderPath::Deferred})
    for(int count:{1,4}){
        s.path=path;s.setSamples(count);s.pruning=Pruning::Compact;draw();
        auto values=download<vec4>(r.targets.hdr.color,w,h);
        for(auto v:values)require(std::isfinite(v.x+v.y+v.z),"Nonfinite lit pixel");
        require(r.glassDraws>=2,"Sun mode lost sorted transparent draws");
    }
    s.lightMode(SunFilter::Fixed,false);draw();
    require(!r.cascades.valid&&!r.cascades.map.id&&!r.contacts.color.id&&!r.hiZ.range.id,"Sun resources retained");
    fit.flush();radius.flush();require(fit.good()&&radius.good(),"Cannot save sun tests");
}
}
void testSun(Renderer& r,const fs::path& out,int w,int h,int repeats){
    if(!repeats)validateSun(r,out);
    const bool full=fs::is_regular_file(root/"assets"/"Sponza"/"Sponza.gltf");
    auto gallery=loadGallery(root/"scenes"/(full?"day.json":"aurora.json"));
    Settings s;s.select(0,gallery.scenes[0]);s.path=RenderPath::Deferred;s.packed=true;
    s.markers=false;s.time=1.25f;s.chooseAA(2);
    auto camera=s.camera;
    std::ofstream csv(out/"sun.csv"),raw(out/"sun-samples.csv");
    csv<<"scene,width,height,track,filter,contact,frames,cpu_ms,gpu_ms,gpu_p95_ms,shadow_ms,ao_fog_ms,shading_ms,redrawn_layers,changed_rgb\n";
    raw<<"track,filter,contact,frame,cpu_ms,gpu_ms,shadow_ms,ao_fog_ms,shading_ms,mask\n";
    int n=repeats?repeats:3;
    for(int moving=0;moving<2;++moving){
        vector<uint8_t> base;
        for(int mode=0;mode<4;++mode){
            s.lightMode(SunFilter(std::min(mode,2)),mode==3);
            const string name=sunFilterTags[int(s.sunFilter)];
            vector<Record> data;
            r.temporal.invalidate();double redraw=0;
            for(int i=repeats?-16:-3;i<n;i++){
                s.camera=camera;
                if(moving){
                    float d=.36f*std::sin(.06f*float(i+1-n));
                    s.camera.eye.z+=d;s.camera.look.z+=d*.35f;
                }
                r.render(s,w,h,true);
                if(i<0)continue;
                auto gpu=r.timer.latest;
                data.push_back({r.cpuSubmitMs,gpu});
                for(int k=0;k<4;++k)redraw+=double((r.cascades.changes>>k)&1u);
                raw<<moving<<','<<name<<','<<s.contact<<','<<i<<','<<r.cpuSubmitMs<<','<<gpu.total()<<','<<gpu.ms[0]<<','
                   <<gpu.ms[3]<<','<<gpu.ms[4]<<','<<r.cascades.changes<<'\n';
            }
            auto px=readPixels(r.targets.output);
            if(!mode)base=px;
            double delta=errorRGB(base,px);
            if(!moving)savePng(out/(name+(s.contact?"-contact.png":".png")),w,h,px);
            if(!moving)require(redraw==0,"Static shadow updates");
            if(mode)require(delta>.002,"Cascade configuration has no image effect");
            if(moving&&mode)require(redraw>0,"Moving shot reuses every cascade");
            csv<<s.name<<','<<w<<','<<h<<','<<moving<<','<<name<<','<<s.contact<<','<<n<<','<<quantile(data,-1,.5)
               <<','<<quantile(data,6,.5)<<','<<quantile(data,6,.95)<<','<<quantile(data,0,.5)<<','<<quantile(data,3,.5)
               <<','<<quantile(data,4,.5)<<','<<redraw/n<<','<<delta<<'\n';
            info("Sun ",name," contact ",s.contact," | moving ",moving," GPU ",quantile(data,6,.5),
                 " ms | average refreshed layers ",redraw/n," | delta ",delta);
        }
    }
    for(auto view:{Inspect::Cascades,Inspect::Radius,Inspect::Contact}){
        s.inspect=view;r.render(s,w,h,true);
        savePng(out/(string(inspectTags[int(view)])+".png"),w,h,readPixels(r.targets.output));
    }
    csv.flush();raw.flush();require(csv.good()&&raw.good(),"Cannot save lighting metrics");
    checkGL("Sun checks");info("PASS stabilized cascades, PCSS + contact shadows");
}
}
