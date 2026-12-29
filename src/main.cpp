#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "effect_tests.hpp"
#include "device.hpp"
#include "interactive.hpp"
namespace atria {
void GLAPIENTRY debugCallback(GLenum, GLenum type, GLuint, GLenum severity, GLsizei, const GLchar* message,const void*) {
    if(type==GL_DEBUG_TYPE_ERROR || severity==GL_DEBUG_SEVERITY_HIGH) { info("GL: ",message);++glErrors; }
}
struct Args {
    PerformanceOptions perf;
    int profileFrames=0;
    bool adaptive=false,profile=false,classicBVH=false,classicML=false,classicTAA=false,hasBudget=false;
    double gpuBudget=33.3;
    RenderPath path=RenderPath::Clustered;
    bool temporalTest=false,aaBench=false,resolveBench=false,trainingPairs=false;
    int resolve=1,upscale=0;
    bool srTest=false,srBench=false,motionFrames=false,play=false;
    bool rtTest=false,rtBench=false,mirrorBench=false,frameBench=false;
    int rtSeries=0;
    int rt=0,rtSamples=1,rtStride=2,rtView=0,rtReference=64;
    float rtAngle=5.f;
    Submission submission=Submission::Cpu;
    bool sunTest=false,sunBench=false,gpuTest=false,gpuBench=false;
    bool reflectionTest=false,reflectionBench=false;
    SunFilter sunFilter=SunFilter::Fixed;
    bool contact=false,showVisibility=false;
    float sunRadius=.9f,contactLength=.38f;
    int cascadeSize=1024;
    Reflections reflections=Reflections::Off;
    int hiLevel=4,raySteps=72;
    bool samplesSet=false,temporalTuning=false,replaySet=false;
    int aa=-1,warmup=16;
    float sharpen=.12f;
    Inspect inspect=Inspect::Final;
    int tileSize=16;
    Pruning pruning=Pruning::Box;
    int slots=clusters;
    MsaaLighting rate=MsaaLighting::Adaptive;
    bool pathSet=false,rateSet=false,msaaCheck=false,msaaBench=false;
    int repeats=25,fps=30,budget=-1,probe=0,motionRuns=1,edgeRuns=0;
    bool whole=false,shadowCheck=false,shadowBench=false;
    bool combined=false,ownerCheck=false,deferredCheck=false,deferredBench=false,packed=false,bufferSet=false;
    bool pathsCheck=false,pathsBench=false,tuneCheck=false,tuneBench=false;
    bool layerCheck=false,layerBench=false,hasFirst=false,noMarkers=false;
    float firstSlice=0;
    string pose;
    bool film=false,shots=false,stabilityTest=false,legacyFaces=false;
    int width=1280,height=720,scene=-1,mode=0,lights=-1,samples=1;
    fs::path dir,config;
    bool list=false,exportJson=false,testScenes=false,instances=false;
    bool gallery=false,validate=false,bench=false,math=false,capture=false,ui=false;
    float time=0;
};
Args parse(int argc,wchar_t** argv) {
    Args a;
    root=fs::absolute(argv[0]).parent_path().parent_path();
    for(int i=1;i<argc;i++) {
        std::wstring key=argv[i];
        auto value=[&]()->std::wstring {require(i+1<argc,"Missing argument");return argv[++i];};
        if(key==L"--root") root=fs::absolute(value());
        else if(key==L"--config")a.config=fs::absolute(value());
        else if(key==L"--list")a.list=true;
        else if(key==L"--test-scenes")a.testScenes=true;
        else if(key==L"--instances")a.instances=true;
        else if(key==L"--export-scene")a.exportJson=true;
        else if(key==L"--out") a.dir=fs::absolute(value());
        else if(key==L"--width")a.width=std::stoi(value());
        else if(key==L"--height")a.height=std::stoi(value());
        else if(key==L"--tour-frames")a.film=true;
        else if(key==L"--shots")a.shots=true;
        else if(key==L"--pose")a.pose=utf8(fs::path(value()));
        else if(key==L"--combined-bench")a.combined=true;
        else if(key==L"--aa-bench")a.aaBench=true;
        else if(key==L"--motion-lab")a.resolveBench=true;
        else if(key==L"--motion-frames")a.motionFrames=true;
        else if(key==L"--play")a.play=true;
        else if(key==L"--training-pairs")a.trainingPairs=true;
        else if(key==L"--mirror-bench")a.mirrorBench=true;
        else if(key==L"--frame-bench")a.frameBench=true;
        else if(key==L"--perf-bench")a.perf.run=true;
        else if(key==L"--perf-lite")a.perf.lightweight=true;
        else if(key==L"--perf-raw")a.perf.raw=true;
        else if(key==L"--perf-replay")a.perf.replay=fs::absolute(value());
        else if(key==L"--memory-check")a.perf.resources=true;
        else if(key==L"--budget-check")a.perf.control=true;
        else if(key==L"--adaptive")a.adaptive=true;
        else if(key==L"--classic-bvh")a.classicBVH=true;
        else if(key==L"--classic-ml")a.classicML=true;
        else if(key==L"--classic-taa")a.classicTAA=true;
        else if(key==L"--profile")a.profile=true;
        else if(key==L"--profile-frames"){
            auto v=value();size_t end=0;a.profileFrames=std::stoi(v,&end);
            require(end==v.size()&&a.profileFrames>=1&&a.profileFrames<=480,"Expected 1..480 profile frames");
            a.ui=true;a.profile=true;
        }
        else if(key==L"--perf-track"){
            auto v=value();require(v==L"moving"||v==L"static","Use static or moving");
            a.perf.trackSet=true;a.perf.track=v==L"moving"?1:0;
        }
        else if(key==L"--perf-level"){
            auto v=value();size_t end=0;
            a.perf.forced=std::stoi(v,&end);
            require(end==v.size()&&a.perf.forced>=0&&a.perf.forced<=8,"Invalid adaptive level (0..8)");
        }
        else if(key==L"--gpu-budget"){
            auto v=value();size_t end=0;
            a.gpuBudget=std::stod(v,&end);a.hasBudget=true;
            require(end==v.size()&&std::isfinite(a.gpuBudget)&&a.gpuBudget>=8.&&a.gpuBudget<=100.,
                    "GPU budget must be 8..100 ms");
        }
        else if(key==L"--rt-check")a.rtTest=true;
        else if(key==L"--rt-bench")a.rtBench=true;
        else if(key==L"--rt-pairs")a.rtSeries=1;
        else if(key==L"--rt-still-pairs")a.rtSeries=2;
        else if(key==L"--rt-track")a.rtSeries=3;
        else if(key==L"--rt"){
            auto v=value();require(v==L"off"||v==L"raw"||v==L"spatial"||v==L"temporal"||
                                   v==L"neural"||v==L"guided","Expected off, raw, spatial, temporal, guided or neural");
            a.rt=v==L"raw"?1:v==L"spatial"?2:v==L"temporal"?3:v==L"neural"?4:v==L"guided"?5:0;
        }
        else if(key==L"--rt-view"){
            auto v=value();require(v==L"final"||v==L"sample"||v==L"filtered"||v==L"history"||v==L"support",
                                   "Use final, sample, filtered, history or support");
            a.rtView=v==L"sample"?1:v==L"filtered"?2:v==L"history"?3:v==L"support"?4:0;
        }
        else if(key==L"--rt-spp"||key==L"--rt-stride"||key==L"--rt-reference"){
            size_t end=0;auto str=value();int v=std::stoi(str,&end);
            require(end==str.size(),"Expected an integer ray budget");
            if(key==L"--rt-spp"){require(v>=1&&v<=8,"1 to 8 samples per pixel");a.rtSamples=v;}
            else if(key==L"--rt-stride"){require(v>=1&&v<=4,"Ray stride between 1 and 4");a.rtStride=v;}
            else {require(v>=8&&v<=512,"Reference between 8 and 512 spp");a.rtReference=v;}
        }
        else if(key==L"--rt-angle"){
            size_t end=0;auto str=value();float v=std::stof(str,&end);
            require(end==str.size()&&v>=.05f&&v<=16.f,"Sun disk radius from .05 to 16 degrees");a.rtAngle=v;
        }
        else if(key==L"--sr-check")a.srTest=true;
        else if(key==L"--sr-bench")a.srBench=true;
        else if(key==L"--upscale"){
            const auto v=value();
            require(v==L"off"||v==L"linear"||v==L"cubic"||v==L"neural","Expected off, linear, cubic or neural");
            a.upscale=v==L"linear"?1:v==L"cubic"?2:v==L"neural"?3:0;
        }
        else if(key==L"--resolve"){
            auto v=value();require(v==L"legacy"||v==L"adaptive","Expected legacy or adaptive");
            a.resolve=v==L"adaptive";
        }
        else if(key==L"--temporal-check")a.temporalTest=true;
        else if(key==L"--msaa-check")a.msaaCheck=true;
        else if(key==L"--msaa-bench")a.msaaBench=true;
        else if(key==L"--owner-check")a.ownerCheck=true;
        else if(key==L"--deferred-check")a.deferredCheck=true;
        else if(key==L"--deferred-bench")a.deferredBench=true;
        else if(key==L"--msaa-lighting") {
            auto name=value();
            if(name==L"adaptive")a.rate=MsaaLighting::Adaptive;
            else if(name==L"full")a.rate=MsaaLighting::Full;
            else if(name==L"shared")a.rate=MsaaLighting::Shared;
            else throw std::runtime_error("Expected adaptive, full or shared");
            a.rateSet=true;
        }
        else if(key==L"--gbuffer") {
            auto name=value();require(name==L"quality"||name==L"compact","Expected quality or compact");
            a.packed=name==L"compact";a.bufferSet=true;
        }
        else if(key==L"--tune-check")a.tuneCheck=true;
        else if(key==L"--tune-bench")a.tuneBench=true;
        else if(key==L"--paths-check")a.pathsCheck=true;
        else if(key==L"--paths-bench")a.pathsBench=true;
        else if(key==L"--layer-check")a.layerCheck=true;
        else if(key==L"--layer-bench")a.layerBench=true;
        else if(key==L"--first-slice") {
            auto token=value();size_t end=0;
            a.firstSlice=std::stof(token,&end);
            require(end==token.size()&&std::isfinite(a.firstSlice)&&a.firstSlice>=0,"Invalid first slice value");
            a.hasFirst=true;
        }
        else if(key==L"--no-markers")a.noMarkers=true;
        else if(key==L"--shadow-check")a.shadowCheck=true;
        else if(key==L"--shadow-bench")a.shadowBench=true;
        else if(key==L"--whole-cube")a.whole=true;
        else if(key==L"--shadow-budget"){a.budget=std::stoi(value());require(a.budget>=0&&a.budget<=maxLocalShadows,"Shadow budget 0 to 4");}
        else if(key==L"--shadow-light"){int slot=std::stoi(value());require(slot>=1&&slot<=maxLocalShadows,"Shadow slot 1 to 4");a.probe=slot-1;}
        else if(key==L"--fps")a.fps=std::stoi(value());
        else if(key==L"--repeats")a.repeats=std::stoi(value());
        else if(key==L"--scene") {
            int number=std::stoi(value());
            require(number>=1,"Scene numbers start at 1");
            a.scene=number-1;
        }
        else if(key==L"--mode")a.mode=std::stoi(value());
        else if(key==L"--lights")a.lights=std::stoi(value());
        else if(key==L"--aa"||key==L"--taa"){
            require(a.aa<0,"Specify one anti-aliasing method");
            auto token=key==L"--taa"?std::wstring(L"taa"):value();
            a.aa=token==L"none"?0:token==L"fxaa"?1:token==L"taa"?2:token==L"msaa"?3:-1;
            require(a.aa>=0,"Expected none, fxaa, taa or msaa");
        }
        else if(key==L"--warmup"){
            a.temporalTuning=true;size_t end=0;auto v=value();a.warmup=std::stoi(v,&end);
            require(end==v.size()&&a.warmup>=1&&a.warmup<=128,"Expected 1..128 history frames");
        }
        else if(key==L"--sharpen"){
            a.temporalTuning=true;size_t end=0;auto v=value();a.sharpen=std::stof(v,&end);
            require(end==v.size()&&a.sharpen>=0&&a.sharpen<=1,"Expected sharpening from 0 to 1");
        }
        else if(key==L"--visibility-map")a.showVisibility=true;
        else if(key==L"--gpu-check")a.gpuTest=true;
        else if(key==L"--motion-runs"||key==L"--edge-runs"){
            a.replaySet=true;
            const auto token=value();size_t end=0;
            int count=std::stoi(token,&end);
            require(end==token.size()&&count>0&&count<=500,"Replay count must be 1..500");
            if(key==L"--motion-runs")a.motionRuns=count;
            else a.edgeRuns=count;
        }
        else if(key==L"--gpu-bench")a.gpuBench=true;
        else if(key==L"--draw"){
            string option=utf8(fs::path(value()));
            auto it=std::find(std::begin(submissionTags),std::end(submissionTags),option);
            require(it!=std::end(submissionTags),"Expected cpu, mdi or hiz");
            a.submission=Submission(it-std::begin(submissionTags));
        }
        else if(key==L"--sun-check")a.sunTest=true;
        else if(key==L"--sun-bench")a.sunBench=true;
        else if(key==L"--sun-shadow"){
            string name=utf8(fs::path(value()));
            auto it=std::find(std::begin(sunFilterTags),std::end(sunFilterTags),name);
            require(it!=std::end(sunFilterTags),"Expected fixed, csm or pcss");
            a.sunFilter=SunFilter(it-std::begin(sunFilterTags));
        }
        else if(key==L"--contact")a.contact=true;
        else if(key==L"--sun-radius"||key==L"--contact-length"){
            auto text=value();size_t end=0;float v=std::stof(text,&end);
            require(end==text.size()&&std::isfinite(v),"Expected a finite number");
            if(key==L"--sun-radius"){require(v>=.05f&&v<=4,"Radius .05 to 4 degrees");a.sunRadius=v;}
            else{require(v>=.05f&&v<=1.5f,"Contact ray .05 to 1.5 metres");a.contactLength=v;a.contact=true;}
        }
        else if(key==L"--cascade-size"){
            auto text=value();
            require(text==L"512"||text==L"1024"||text==L"2048","Expected 512, 1024 or 2048");
            a.cascadeSize=std::stoi(text);
        }
        else if(key==L"--reflection-check")a.reflectionTest=true;
        else if(key==L"--reflection-bench")a.reflectionBench=true;
        else if(key==L"--reflections"){
            string option=utf8(fs::path(value()));
            auto it=std::find(std::begin(reflectionTags),std::end(reflectionTags),option);
            require(it!=std::end(reflectionTags),"Expected off, ssr, probes, hybrid or bvh");
            a.reflections=Reflections(it-std::begin(reflectionTags));
        }
        else if(key==L"--hiz-level"||key==L"--ray-steps"){
            auto token=value();size_t end=0;int n=std::stoi(token,&end);
            require(end==token.size(),"Expected an integer");
            if(key==L"--hiz-level"){require(n>=0&&n<=12,"Depth level 0..12");a.hiLevel=n;}
            else {require(n>=8&&n<=192,"Ray steps 8..192");a.raySteps=n;}
        }
        else if(key==L"--inspect"){
            string tag=utf8(fs::path(value()));
            auto it=std::find(std::begin(inspectTags),std::end(inspectTags),tag);
            require(it!=std::end(inspectTags),"Unknown inspection mode");
            a.inspect=Inspect(it-std::begin(inspectTags));
        }
        else if(key==L"--samples"){
            a.samplesSet=true;
            auto token=value();require(token==L"1"||token==L"4","Expected 1 or 4 samples");a.samples=std::stoi(token);
        }
        else if(key==L"--time")a.time=std::stof(value());
        else if(key==L"--test-math")a.math=true;
        else if(key==L"--gallery")a.gallery=true;
        else if(key==L"--capture")a.capture=true;
        else if(key==L"--stability")a.stabilityTest=true;
        else if(key==L"--legacy-faces")a.legacyFaces=true;
        else if(key==L"--validate")a.validate=true;
        else if(key==L"--benchmark")a.bench=true;
        else if(key==L"--path"||key==L"--reference") {
            require(!a.pathSet,"Choose one render path");
            auto name=key==L"--reference"?std::wstring(L"forward"):value();
            if(name==L"forward")a.path=RenderPath::Forward;
            else if(name==L"tiled")a.path=RenderPath::Tiled;
            else if(name==L"clustered")a.path=RenderPath::Clustered;
            else if(name==L"deferred")a.path=RenderPath::Deferred;
            else throw std::runtime_error("Expected forward, tiled, clustered or deferred");
            a.pathSet=true;
        }
        else if(key==L"--pruning") {
            auto name=value();
            if(name==L"box")a.pruning=Pruning::Box;
            else if(name==L"frustum")a.pruning=Pruning::Frustum;
            else if(name==L"visible")a.pruning=Pruning::Visible;
            else if(name==L"compact")a.pruning=Pruning::Compact;
            else throw std::runtime_error("Expected box, frustum, visible or compact");
        }
        else if(key==L"--slots") {
            auto input=value();size_t end=0;a.slots=std::stoi(input,&end);
            require(end==input.size()&&a.slots>0&&a.slots<=clusters,"Invalid compact slot limit");
        }
        else if(key==L"--tile") {
            auto size=value();
            require(size==L"grid"||size==L"16"||size==L"32","Expected grid, 16 or 32");
            a.tileSize=size==L"grid"?0:std::stoi(size);
        }
        else if(key==L"--ui-test")a.ui=true;
        else throw std::runtime_error("Unknown argument");
    }
    if(argc==1){
        // Double-click opens the 3.1 gallery. Keep historical CLI invocations
        // on their original gallery so older baseline scripts stay reproducible.
        a.config=root/"scenes"/(fs::is_regular_file(root/"assets"/"Sponza"/"Sponza.gltf")?"next.json":"studio-next.json");
        a.path=RenderPath::Deferred;a.packed=true;a.aa=2;a.rt=4;a.rtStride=2;a.rtAngle=6.f;
        a.reflections=Reflections::Traced;a.submission=Submission::Indirect;a.adaptive=true;a.noMarkers=true;
    }
    const int experiments=a.perf.run+a.perf.control+a.perf.resources+a.math+a.testScenes+a.list+a.temporalTest+a.aaBench+a.resolveBench+a.trainingPairs+
        a.srTest+a.srBench+a.rtTest+a.mirrorBench+a.frameBench+(a.rtSeries!=0)+a.rtBench+a.sunTest+a.sunBench+a.gpuTest+a.gpuBench+a.reflectionTest+a.reflectionBench+
        a.msaaCheck+a.msaaBench+a.shadowCheck+a.shadowBench+a.combined+a.ownerCheck+a.deferredCheck+
        a.deferredBench+a.pathsCheck+a.pathsBench+a.tuneCheck+a.tuneBench+a.layerCheck+a.layerBench+
        a.stabilityTest+a.instances+a.validate+a.bench;
    if(a.perf.run||a.perf.control||a.perf.resources)
        require(experiments==1&&!a.capture&&!a.gallery&&!a.film&&!a.shots&&!a.ui&&!a.exportJson,"Choose one performance experiment");
    require(a.perf.run||(!a.perf.raw&&!a.perf.lightweight&&!a.perf.trackSet&&a.perf.forced<0),"Use performance options with --perf-bench");
    require(a.perf.replay.empty()||(a.perf.run&&a.perf.raw&&a.adaptive&&a.perf.forced<0),
            "--perf-replay requires --adaptive --perf-bench --perf-raw and no forced level");
    require(a.perf.forced<0||a.adaptive,"--perf-level requires --adaptive");
    require(!a.hasBudget||a.adaptive,"--gpu-budget requires --adaptive");
    require(!a.adaptive||((!experiments||a.perf.run)&&!a.upscale&&!a.rtView&&a.mode==0&&a.inspect==Inspect::Final&&
            (a.rt||a.reflections==Reflections::Traced)),"Adaptive control needs ray work, native input and a final color view");
    require(!a.profileFrames||(a.width<=1920&&a.height<=1080),"Keep profile captures up to 1920x1080");
    require(!a.profile||(!experiments&&!a.capture&&!a.gallery&&!a.film&&!a.shots&&!a.exportJson),"Use --profile in the viewer");
    require(!a.motionFrames||a.resolveBench,"--motion-frames requires --motion-lab");
    require(!a.play||(!experiments&&!a.capture&&!a.gallery&&!a.film&&!a.shots&&!a.ui&&!a.exportJson),
            "Use --play in the viewer only");
    require(!a.upscale||!experiments||a.perf.run,"--upscale can be used in the viewer, captures, gallery and tour");
    if(a.srTest||a.srBench||a.resolveBench||a.trainingPairs||a.rtTest||a.mirrorBench||a.frameBench||a.rtBench||a.rtSeries)
        require(experiments==1&&!a.capture&&!a.gallery&&!a.film&&!a.shots&&!a.ui,"Choose one reconstruction experiment");
    if(a.aa>=0){
        const int samples=a.aa==3?4:1;
        require(!a.samplesSet||a.samples==samples,"AA and sample count disagree");
        a.samples=samples;
    }
    require(!a.temporalTuning||a.aa==2||a.aaBench||a.rt,"Temporal settings require --taa, --rt or --aa-bench");
    require(!a.rtView||(a.rt&&a.inspect==Inspect::Final&&a.mode==0),"Ray diagnostic requires --rt and the final view");
    if(a.rt||a.rtTest||a.mirrorBench||a.frameBench||a.rtBench||a.rtSeries){
        if(!a.pathSet)a.path=RenderPath::Deferred;
        require(a.path==RenderPath::Deferred&&a.samples==1&&!a.legacyFaces&&(a.mode==0||a.mode==4),
                "Ray shadows require single-sample deferred shading with ownership");
        require(!a.contact&&a.inspect<Inspect::Cascades,"Ray visibility replaces opaque contact and cascade diagnostics");
        require(!a.rt||!experiments||a.perf.run||a.rtSeries||a.rtBench||a.rtTest,"Use --rt with viewer, capture, gallery, tour or ray experiments");
    }
    if(a.frameBench||a.mirrorBench)
        require(a.mode==0&&a.inspect==Inspect::Final&&a.reflections==Reflections::Off&&a.aa<0,
                "Frame and mirror sweeps choose their own reflection and AA presets");
    require(a.aa!=2||a.mode==0,"TAA is available on the final image");
    if(a.inspect==Inspect::Velocity||a.inspect==Inspect::History)
        require(a.aa==2&&a.mode==0,"Velocity and history require --taa and the final view");
    if(a.inspect==Inspect::Cascades)require(a.sunFilter!=SunFilter::Fixed,"Use --sun-shadow csm or pcss");
    if(a.inspect==Inspect::Radius)require(a.sunFilter==SunFilter::Soft,"Use --sun-shadow pcss");
    if(a.inspect==Inspect::Contact)a.contact=true;
    require(a.inspect==Inspect::Final||a.mode==0,"Use one inspection mode");
    if(a.reflections==Reflections::Traced)require(!a.legacyFaces,"BVH reflection needs primitive ownership");
    if(a.reflections!=Reflections::Off){
        if(!a.pathSet)a.path=RenderPath::Deferred;
        require(a.path==RenderPath::Deferred&&a.samples==1&&a.mode==0,
                "Reflections use single-sample deferred lighting in the final view");
        require(!a.aaBench,"AA comparison includes MSAA and requires reflections off");
    }
    if(a.inspect>=Inspect::HiZ&&a.inspect<=Inspect::Traversal)
        require(a.reflections!=Reflections::Off,"Reflection inspection needs --reflections ssr, probes, hybrid or bvh");
    require(!a.showVisibility||a.submission!=Submission::Cpu,"Use --draw mdi or hiz with --visibility-map");
    require(!a.legacyFaces||a.submission==Submission::Cpu,"GPU submission requires per-sample ownership");
    require(!a.replaySet||a.gpuTest,"--motion-runs and --edge-runs require --gpu-check");
    require(!(a.gpuTest||a.gpuBench)||(!(a.gpuTest&&a.gpuBench)&&!a.legacyFaces),
            "Choose --gpu-check or --gpu-bench with primitive ownership");
    if(a.msaaCheck||a.msaaBench){
        require(!(a.msaaCheck&&a.msaaBench)&&!a.legacyFaces&&!a.pathSet&&!a.rateSet&&!a.bufferSet&&!a.deferredCheck&&
                !a.deferredBench&&!a.combined&&!a.ownerCheck,"Use one MSAA experiment without path or legacy overrides");
    }
    require(!a.bufferSet||a.path==RenderPath::Deferred,"--gbuffer requires --path deferred");
    require((!a.combined&&!a.deferredBench&&!a.deferredCheck)||a.samples==1,
            "This experiment uses 1x. Use --msaa-bench for the 4x sweep");
    require(!a.rateSet||(a.path==RenderPath::Deferred&&a.samples==4),
            "--msaa-lighting requires --path deferred --samples 4");
    require(a.mode!=15||a.samples==4,"The coverage view requires 4 samples");
    require(!a.legacyFaces||a.path!=RenderPath::Deferred||a.samples==1,"Deferred 4x requires primitive ownership");
    require(a.mode<10||a.path==RenderPath::Deferred,"G-buffer views require --path deferred");
    require(a.fps>=1&&a.fps<=120&&a.repeats>0&&a.repeats<=500&&a.width>=96&&a.width<=4096&&a.height>=64&&a.height<=4096&&
        a.lights>=-1&&a.lights<=maxLights&&a.mode>=0&&a.mode<=15&&(a.samples==1||a.samples==4)&&
        std::isfinite(a.time),"Invalid scene, view mode, lights, samples, time or window size");
    if(a.dir.empty()) a.dir=root/"captures";
    return a;
}
int run(const Args& args) {
    fs::current_path(root);
    fs::create_directories(args.dir);
    logFile.open(args.dir/"atria.log",std::ios::out|std::ios::trunc);
    info("Atria 3.1.0 | OpenGL 4.5");
    if(args.perf.control){checkBudget(args.dir);return 0;}
    if(args.math){testMath();return 0;}
    if(args.testScenes){testSceneFiles(args.dir);return 0;}
    if(args.list) {
        auto g=loadGallery(args.config.empty()?defaultGallery():args.config);
        for(size_t i=0;i<g.scenes.size();++i) {
            auto& p=g.scenes[i];
            info(i+1," ",p.name," ",p.label," | models ",p.models.size()," lights ",p.lights);
        }
        return 0;
    }
    glfwSetErrorCallback([](int code,const char* e){info("GLFW ",code,": ",e);});
    require(glfwInit()!=0,"Cannot initialize GLFW");
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,4);glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,5);
    glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_DEBUG_CONTEXT,GLFW_TRUE);
    glfwWindowHint(GLFW_SCALE_TO_MONITOR,GLFW_FALSE);
    glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    auto window=glfwCreateWindow(args.width,args.height,"Atria 3.1.0 / Hybrid Rendering",nullptr,nullptr);
    require(window,"OpenGL 4.5 core context required. Check your graphics driver.");
    glfwMakeContextCurrent(window);
    require(gladLoadGL(glfwGetProcAddress)&&GLAD_GL_VERSION_4_5,"OpenGL 4.5 is required");
    info(glGetString(GL_RENDERER)," / ",glGetString(GL_VERSION));
    glEnable(GL_DEBUG_OUTPUT);glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
    glDebugMessageCallback(debugCallback,nullptr);
    glfwSwapInterval(0);
    Renderer renderer;
    auto& pipe=renderer.pipe;
    pipe.classicBVH=args.classicBVH;pipe.classicML=args.classicML;pipe.classicTAA=args.classicTAA;
    renderer.init(args.config);
    renderer.timer.details=args.profile;
    renderer.sampleOwnership=!args.legacyFaces;
    if(args.legacyFaces) info("Diagnostic: legacy masked-face order");
    Settings s;
    auto select=[&](int i) {
        require(i>=0&&i<int(renderer.presets.size()),"Invalid scene number");
        s.select(i,renderer.presets.at(i));s.samples=args.samples;s.time=args.time;
        if(args.aa>=0)s.chooseAA(args.aa);
        s.inspect=args.inspect;s.sharpen=args.sharpen;s.resolve=args.resolve;s.upscale=args.upscale;
        s.adaptive=args.adaptive;s.gpuBudget=args.gpuBudget;
        s.rt=args.rt;s.rtStride=args.rtStride;s.rtSamples=args.rtSamples;s.rtView=args.rtView;s.rtAngle=args.rtAngle;
        s.submission=args.submission;s.showVisibility=args.showVisibility;
        s.sunFilter=args.sunFilter;s.contact=args.contact;s.contactLength=args.contactLength;
        s.sunRadius=args.sunRadius;s.cascadeSize=args.cascadeSize;
        s.reflections=args.reflections;s.hiLevel=args.hiLevel;s.raySteps=args.raySteps;
        s.rate=args.rate;s.packed=args.packed;s.viewMode=args.mode;s.path=args.path;s.tileSize=args.tileSize;s.pruning=args.pruning;s.slots=args.slots;s.faceCache=!args.whole;s.shadowProbe=args.probe;
        if(args.budget>=0)s.shadowBudget=args.budget;
        if(args.noMarkers)s.markers=false;
        if(!args.pose.empty()) {
            const auto& shots=layerViews();
            auto pose=std::find_if(shots.begin(),shots.end(),[&](const auto& shot){return shot.name==args.pose;});
            require(pose!=shots.end(),"Expected default, near, corridor or overhead");
            s.camera.eye=pose->eye;s.camera.look=pose->look;
        }
        if(args.hasFirst) {
            require(s.camera.validSlice(args.firstSlice),"first-slice must be 0 or inside the camera depth range");
            s.camera.firstSlice=args.firstSlice;
        }
        if(args.lights!=-1)s.lights=args.lights;
        require(s.lights<=s.lightLimit(),"Requested light count needs a generator");
    };
    select(args.scene<0?renderer.startup:args.scene);
    auto snap=[&](string path) {
        if(s.useTemporal()||s.useRays()){
            renderer.temporal.invalidate();renderer.rays.invalidate();
            for(int i=1;i<args.warmup;++i)renderer.render(s,args.width,args.height,args.adaptive);
            if(s.useRays())info("Ray visibility | grid ",args.rtStride," | ",args.rtSamples," spp | mode ",args.rt);
            if(s.useTemporal())info("Temporal AA | frames ",args.warmup," | sharpen ",s.sharpen," | view ",inspectTags[int(s.inspect)]);
        }
        renderer.render(s,args.width,args.height,true);
        if(renderer.stream.active){
            if(s.showVisibility){
                Surface map;renderer.paintVisibility(map);
                savePng(args.dir/(path.substr(0,path.size()-4)+"-visibility.png"),map.width,map.height,readPixels(map));
            }
            auto visible=renderer.stream.inspect();
            info("GPU visibility | batches ",visible.candidates," frustum rejected ",visible.culled,
                 " occluded ",visible.occluded," retained ",visible.emitted," triangles ",visible.submittedTriangles,
                 " | MDI depth ",renderer.depthDraws," color ",renderer.opaqueDraws);
        }
        if(s.useCascades())info("Cascades ",s.cascadeSize," | D24 bytes ",renderer.cascades.payload(),
            " | updated mask ",renderer.cascades.changes," | filter ",sunFilterTags[int(s.sunFilter)]," | contacts ",s.contact);
        if(s.useReflections())info("Reflections ",reflectionTags[int(s.reflections)]," | Hi-Z levels ",renderer.hiZ.levels,
             " | depth bytes ",renderer.hiZ.bytes," | ray steps ",s.raySteps," | filtered probes ",renderer.reflections.boxes.size());
        info("Render path: ",pathName(s.path)," | cells: ",s.usesLists()?renderer.cellCount:0);
        if(s.deferred())info("G-buffer ",s.packed?"compact":"quality"," | bytes ",renderer.targets.buffers[int(s.packed)].bytes);
        if(s.deferred()&&s.samples==4)info("MSAA 4x | lighting ",s.viewMode==15?"coverage":rateName(s.rate),
            " | classification bytes ",renderer.targets.edgeBytes);
        savePng(args.dir/path,args.width,args.height,readPixels(renderer.finalSurface()));
        info(path," | ",renderer.drawCalls," draws, ",s.lights," lights | ",renderer.timer.latest.total()," ms");
        info(s.name,": ",renderer.items.size(), " enabled instances, ",renderer.sceneResources," resources, ",
             renderer.textureCount," textures, ",renderer.glassDraws," transparent draws, ",renderer.activeCubes," point shadows");
        auto memory=gpuMemory();
        if(memory.available) info("DXGI local process bytes: ",memory.local);
        info("Redrawn faces ",renderer.redrawnFaces,", draws ",renderer.pointDraws,", D24 bytes ",renderer.shadowPayload());
    };
    if(args.exportJson)exportPreset(s,args.dir/(s.name+".json"));
    if(args.perf.run||args.perf.resources)performanceSweep(renderer,s,args.perf,args.dir,args.width,args.height,args.repeats);
    else if(args.frameBench)frameBenchmark(renderer,args.dir,s,args.width,args.height,args.repeats);
    else if(args.mirrorBench)mirrorBenchmark(renderer,args.dir,s,args.width,args.height,args.repeats);
    else if(args.rtTest||args.rtBench||args.rtSeries)testRays(renderer,args.dir,s,args.rtTest?387:args.width,
        args.rtTest?213:args.height,args.rtTest?0:args.repeats,args.rtReference,args.rtSeries);
    else if(args.srTest||args.srBench)testUpscale(renderer,args.dir,s,args.srTest?391:args.width,
        args.srTest?217:args.height,args.srTest?0:args.repeats);
    else if(args.resolveBench||args.trainingPairs)
        motionLab(renderer,args.dir,s,args.width,args.height,args.repeats,args.trainingPairs,args.motionFrames);
    else if(args.temporalTest)testTemporal(renderer,args.dir);
    else if(args.gpuTest||args.gpuBench)testSubmission(renderer,args.dir,args.gpuTest?387:args.width,
        args.gpuTest?219:args.height,args.gpuTest?0:args.repeats,args.motionRuns,args.edgeRuns);
    else if(args.sunTest||args.sunBench)testSun(renderer,args.dir,args.sunTest?389:args.width,
        args.sunTest?223:args.height,args.sunTest?0:args.repeats);
    else if(args.reflectionTest||args.reflectionBench)testReflections(renderer,args.dir,
        args.reflectionTest?389:args.width,args.reflectionTest?223:args.height,args.reflectionTest?0:args.repeats);
    else if(args.aaBench)profileAA(renderer,args.dir,s,args.width,args.height,args.repeats);
    else if(args.combined)profileCombined(renderer,args.dir,args.width,args.height,args.repeats);
    else if(args.msaaCheck||args.msaaBench)profileMsaa(renderer,args.dir,args.msaaCheck?389:args.width,
        args.msaaCheck?223:args.height,args.msaaCheck?0:args.repeats);
    else if(args.ownerCheck)testOwnership(renderer,args.dir);
    else if(args.deferredCheck||args.deferredBench)profileDeferred(renderer,args.dir,args.deferredCheck?389:args.width,
        args.deferredCheck?223:args.height,args.deferredCheck?0:args.repeats);
    else if(args.tuneCheck||args.tuneBench)profilePaths(renderer,args.dir,args.tuneCheck?389:args.width,
        args.tuneCheck?223:args.height,args.tuneCheck?0:args.repeats,true);
    else if(args.pathsCheck||args.pathsBench)profilePaths(renderer,args.dir,args.pathsCheck?389:args.width,
        args.pathsCheck?223:args.height,args.pathsCheck?0:args.repeats);
    else if(args.layerCheck||args.layerBench)profileLayers(renderer,args.dir,args.layerCheck?384:args.width,
        args.layerCheck?216:args.height,args.layerCheck?0:args.repeats,args.hasFirst?args.firstSlice:1.f);
    else if(args.shadowCheck)testShadows(renderer,args.dir);
    else if(args.shadowBench)benchmarkShadows(renderer,args.dir,args.width,args.height,args.repeats);
    else if(args.instances)testInstances(renderer,args.dir);
    else if(args.validate) {
        // The nine historic checks are a fixed suite. Explicit configurations
        // can be as small as one scene and can be checked without that suite.
        if(s.useReflections())testReflections(renderer,args.dir,389,223,0);
        if(s.taa)testTemporal(renderer,args.dir);
        if(s.deferred())validateDeferred(renderer,args.dir,s,args.width,args.height);
        else if(!s.taa&&s.submission==Submission::Cpu&&!s.contact&&s.sunFilter==SunFilter::Fixed&&args.pruning==Pruning::Box&&!args.pathSet&&args.config.empty()&&args.scene<0&&args.pose.empty()&&!args.hasFirst&&namedPreset(renderer,"Aurelia")>=0&&
           namedPreset(renderer,"Afterglow")>=0&&namedPreset(renderer,"Flight")>=0&&namedPreset(renderer,"Alloy")>=0)
            validate(renderer,args.dir);
        else validateConfigured(renderer,args.dir,s);
    }
    else if(args.stabilityTest)stability(renderer,args.dir);
    else if(args.bench)benchmark(renderer,args.dir,args.width,args.height,args.repeats,args.hasFirst?args.firstSlice:-1.f);
    else if(args.film||args.shots)exportTour(renderer,args.dir,args.width,args.height,s,args.fps,args.shots,args.lights,args.noMarkers,args.budget);
    else if(args.gallery){
        for(int i=0;i<int(renderer.presets.size());++i) { select(i);snap(renderer.presets[i].name+".png");}
    } else if(args.capture) snap("frame.png");
    else if(!args.exportJson)interactive(window,renderer,s,args.dir,args.ui,args.play,args.profileFrames);
    info("GL errors: ",glErrors);return glErrors?2:0;
}
}
int wmain(int argc,wchar_t** argv) {
    int code=1;
    try {code=atria::run(atria::parse(argc,argv));}
    catch(const std::exception& e){
        atria::info("ERROR: ",e.what());
        if(argc==1)MessageBoxA(nullptr,e.what(),"Atria",MB_ICONERROR|MB_OK);
    }
    if(code==0&&atria::gpuStorage.total()){
        atria::info("ERROR: tracked GPU payload remaining after teardown ",atria::gpuStorage.total());
        code=2;
    }
    glfwTerminate();
    return code;
}
