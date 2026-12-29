#include "effect_tests.hpp"
#include "experiment.hpp"
namespace atria {
namespace {
void auditPyramid(const DepthChain& z,const vector<float>& initial,std::ofstream& csv){
    int w=z.width,h=z.height;
    require(initial.size()==size_t(w)*h,"Incorrect depth input");
    vector<vec2> expected;
    for(float v:initial)expected.emplace_back(v);
    size_t count=0;
    for(int level=0;level<z.levels;++level){
        auto gpu=download<vec2>(z.range,w,h,GL_RG,GL_FLOAT,level);
        float peak=0;
        for(size_t i=0;i<expected.size();++i){
            vec2 d=glm::abs(expected[i]-gpu[i]);
            require(gpu[i].x>=0&&gpu[i].y<=1&&gpu[i].x<=gpu[i].y,"Invalid depth range");
            peak=std::max({peak,d.x,d.y});
        }
        count+=gpu.size();
        csv<<z.width<<','<<z.height<<','<<level<<','<<w<<','<<h<<','<<gpu.size()<<','<<peak<<'\n';
        require(peak<2.e-7f,"Hierarchical depth lost an extreme");
        if(w==1&&h==1)break;
        const int nx=std::max(1,w/2),ny=std::max(1,h/2);
        vector<vec2> next(size_t(nx)*ny,vec2(1,0));
        // CPU oracle scatters child intervals into intersected parents. The
        // GPU implementation gathers child intervals in the other direction.
        for(int y=0;y<h;++y)for(int x=0;x<w;++x){
            vec2 range=expected[size_t(y)*w+x];
            for(int j=y*ny/h;j<=((y+1)*ny-1)/h;j++)
            for(int i=x*nx/w;i<=((x+1)*nx-1)/w;i++){
                auto& value=next[size_t(j)*nx+i];
                value.x=std::min(value.x,range.x);value.y=std::max(value.y,range.y);
            }
        }
        expected=std::move(next);w=nx;h=ny;
    }
    require(w==1&&h==1&&count*8==z.bytes,"Pyramid shape or payload");
    info("Hi-Z ",z.width,"x",z.height," | ",count," depth intervals checked");
}
void auditCubes(const ReflectionState& state,std::ofstream& csv){
    require(state.boxes.size()==2,"Both reflection boxes must be present");
    vector<vec4> first;
    for(int k=0;k<2;++k)for(int l=0;l<8;++l){
        int size=ReflectionState::size>>l;
        auto data=download<vec4>(state.cubes[k],size,6*size,GL_RGBA,GL_FLOAT,l);
        if(!l&&k==0)first=data;
        if(!l&&k==1)require(data!=first,"Probe origins were ignored");
        for(int face=0;face<6;++face){
            double sum=0;
            for(int j=0;j<size*size;++j){
                auto v=data[size_t(face)*size*size+j];
                require(v.w==1&&glm::all(glm::lessThanEqual(vec3(v),vec3(501)))&&glm::all(glm::greaterThanEqual(vec3(v),vec3(0))),
                        "Nonfinite radiance or incomplete probe face");
                sum+=v.x+v.y+v.z;
            }
            require(sum>0,"Black probe face");
            csv<<k<<','<<face<<','<<l<<','<<size<<','<<sum/(size*size*3.)<<'\n';
        }
    }
}
struct Coverage {
    size_t hits=0,fallback=0,overlap=0,active=0;
    double steps=0;
    Coverage(const vector<vec4>& data,int budget){
        for(auto p:data){
            require(glm::all(glm::greaterThanEqual(p,vec4(0)))&&glm::all(glm::lessThanEqual(p,vec4(1.001f))),"Invalid SSR diagnostics");
            hits+=p.w>.25f;fallback+=p.w<=.25f&&(p.x+p.y>.1f);overlap+=p.x>.1f&&p.y>.1f;
            steps+=p.z*budget;active+=p.z>0;
        }
        steps/=double(std::max<size_t>(active,1));
    }
};
void testTraversal(Renderer& r,const fs::path& out,Settings s){
    constexpr int w=389,h=223;
    std::ofstream z(out/"depth.csv"),cubes(out/"probes.csv");
    z<<"width,height,level,mip_width,mip_height,intervals,max_error\n";
    cubes<<"probe,face,mip,side,rgb_mean\n";
    for(auto size:{ivec2(1,1),ivec2(1,31),ivec2(37,1),ivec2(16,16),ivec2(63,39),ivec2(513,257)}){
        auto source=texture(GL_TEXTURE_2D,GL_R32F,size.x,size.y);
        vector<float> data(size_t(size.x)*size.y);
        for(size_t i=0;i<data.size();++i)data[i]=.1f+(i*271%817)*.0009f;
        if(data.size()>1)data[data.size()-2]=0;
        data.back()=1;
        glTextureSubImage2D(source,0,0,0,size.x,size.y,GL_RED,GL_FLOAT,data.data());
        r.hiZ.update(r.pipe.reduceDepth,source,size.x,size.y);
        auditPyramid(r.hiZ,data,z);
    }
    s.chooseAA(0);s.chooseReflections(Reflections::Hybrid);s.raySteps=1400;
    // Preset export never overwrites a file. A previous test run or an authored
    // roundtrip.json must not prevent CTest or verify.cmd from running again.
    auto stamp=std::chrono::steady_clock::now().time_since_epoch().count();
    const auto preset=out/("probe-roundtrip-"+std::to_string(stamp)+".json");
    exportPreset(s,preset);
    const auto restored=loadGallery(preset);
    require(restored.scenes.at(0).probes==s.probes,"Probe serialization");
    fs::remove(preset);
    int start=r.reflections.bakes;
    r.render(s,w,h,true);
    auditCubes(r.reflections,cubes);
    auditPyramid(r.hiZ,download<float>(r.targets.hdr.depth,w,h,GL_DEPTH_COMPONENT),z);
    auto fast=download<vec4>(r.reflections.debug,w,h);
    auto image=readPixels(r.targets.output);
    Coverage a(fast,s.raySteps);
    require(a.hits>1500&&a.overlap>900&&a.fallback>1500,"Insufficient SSR hits or probe coverage");
    r.traceEachPixel=true;r.render(s,w,h,true);r.traceEachPixel=false;
    auto slow=download<vec4>(r.reflections.debug,w,h);
    Coverage b(slow,s.raySteps);
    double mae=errorRGB(image,readPixels(r.targets.output));
    size_t lost=0,changed=0;
    for(size_t i=0;i<fast.size();++i){
        lost+=slow[i].w>.8f&&fast[i].w<.1f;
        changed+=std::abs(slow[i].w-fast[i].w)>.1f;
    }
    info("SSR hierarchical vs level 0 | hits ",a.hits," / ",b.hits," | steps ",a.steps," / ",b.steps,
         " | lost ",lost," changed ",changed," RGB MAE ",mae);
    std::ofstream checks(out/"traversal.csv");
    checks<<"hits,reference,steps,linear_steps,lost,changed,mae\n"<<a.hits<<','<<b.hits<<','<<a.steps<<','<<b.steps<<','
          <<lost<<','<<changed<<','<<mae<<'\n';
    require(a.steps<b.steps&&mae<.13&&lost*100<b.hits,"Hierarchical traversal disagrees with level zero");
    s.raySteps=72;r.render(s,w,h,true);
    auto limited=download<vec4>(r.reflections.debug,w,h);
    Coverage budget(limited,s.raySteps);
    size_t exhausted=0;
    for(auto p:limited)exhausted+=p.z>=.999f&&p.w==0;
    info("72-step cap | hits ",budget.hits," / ",a.hits," | reached cap without hit ",exhausted);
    require(budget.hits*10>a.hits*8,"Insufficient ray budget");
    for(int layer=3;layer<=7;++layer){
        s.inspect=Inspect(layer);r.render(s,w,h,true);
        savePng(out/(string(inspectTags[layer])+".png"),w,h,readPixels(r.targets.output));
    }
    s.inspect=Inspect::Final;s.camera.eye.z+=.04f;
    r.render(s,w+2,h+4,true);
    require(r.reflections.bakes==start+1,"Probe rebaked during camera move");
    r.reflections.dirty=true;r.render(s,w,h,true);
    require(r.reflections.bakes==start+2,"Explicit probe refresh did not run");
    s.reflectGain=0;r.render(s,w,h,true);auto zero=readPixels(r.targets.output);
    s.chooseReflections(Reflections::Off);r.render(s,w,h,true);
    require(zero==readPixels(r.targets.output),"Zero reflection strength changed lighting");
    require(!r.hiZ.range.id&&!r.reflections.cubes[0].id&&!r.reflections.debug.id,"Dormant reflections hold GPU targets");
    z.flush();cubes.flush();checks.flush();
    require(z.good()&&cubes.good()&&checks.good(),"Cannot write reflection audits");
}
}
void testReflections(Renderer& r,const fs::path& out,int w,int h,int repeats){
    auto gallery=loadGallery(root/"scenes"/"aurora.json");
    Settings s;s.select(0,gallery.scenes[0]);s.path=RenderPath::Deferred;s.packed=true;
    if(!repeats)testTraversal(r,out,s);
    const int n=repeats?repeats:2;
    std::ofstream csv(out/"reflections.csv"),raw(out/"reflection-samples.csv");
    csv<<"width,height,layout,mode,frames,cpu_ms,gpu_ms,gpu_p95_ms,depth_ms,shade_ms,hiz_bytes,hits,local,overlap,mean_steps,delta\n";
    raw<<"layout,mode,frame,cpu_ms,gpu_ms,depth_ms,shading_ms\n";
    for(bool packed:{false,true}){
        s.packed=packed;s.chooseAA(2);
        string layout=packed?"compact":"quality";
        vector<uint8_t> baseline;
        for(int mode=0;mode<4;++mode){
            s.chooseReflections(Reflections(mode));r.temporal.invalidate();
            string name=reflectionTags[mode];
            vector<Record> data;
            for(int i=repeats?-16:-3;i<n;++i){
                r.render(s,w,h,true);
                if(i<0)continue;
                data.push_back({r.cpuSubmitMs,r.timer.latest});
                raw<<layout<<','<<name<<','<<i<<','<<r.cpuSubmitMs<<','<<r.timer.latest.total()<<','
                   <<r.timer.latest.ms[1]<<','<<r.timer.latest.ms[4]<<'\n';
            }
            auto px=readPixels(r.targets.output);
            savePng(out/(layout+"-"+name+".png"),w,h,px);
            if(!mode)baseline=px;
            double delta=errorRGB(baseline,px);
            Coverage count(mode?download<vec4>(r.reflections.debug,w,h):vector<vec4>{},s.raySteps);
            require((count.hits>0)==s.useSSR()&&(count.fallback>0)==s.useProbes(),"Missing reflection layer");
            require((mode==0||delta>.02)&&r.glassDraws>=2,"No lighting change or missing glass");
            csv<<w<<','<<h<<','<<layout<<','<<name<<','<<n<<','<<quantile(data,-1,.5)<<','<<quantile(data,6,.5)
               <<','<<quantile(data,6,.95)<<','<<quantile(data,1,.5)<<','<<quantile(data,4,.5)<<','<<r.hiZ.bytes
               <<','<<count.hits<<','<<count.fallback<<','<<count.overlap<<','<<count.steps<<','<<delta<<'\n';
            info(layout," ",name," | hits ",count.hits," fallback ",count.fallback," RGB delta ",delta," GPU ",quantile(data,6,.5)," ms");
        }
    }
    csv.flush();raw.flush();require(csv.good()&&raw.good(),"Cannot save reflection measurements");
    checkGL("Reflection validation");info("PASS local probes + screen reflections");
}
}
