#pragma once
#include "base.hpp"
namespace atria {
// The scene holds lightweight instances. Meshes, VAOs, textures and IBL maps
// live in the renderer and are addressed by canonical paths relative to assets/.
struct Instance {
    string name,source;
    vec3 position{0},rotation{0},scale{1},tint{1},spin{0};
    vec3 travel{0};
    float period=0,phase=0;
    bool visible=true,castsShadow=true;
    mat4 transform(float seconds) const;
};
enum class Marker { Hidden=0, Dot=1, Flame=2 };
struct PointLamp {
    string name;
    vec3 position{0},color{1};
    float intensity=1,radius=3;
    bool castsShadow=false,flicker=false;
    Marker marker=Marker::Dot;
};
inline constexpr int maxLocalShadows=4;
enum class Fill { None, Swarm, Orbit };
struct Generator {
    Fill style=Fill::None;
    vec3 offset{0};
    float power=1;
    Uint seed=0;
};
enum class SkyMode { Environment=0, Gradient=1, Studio=2 };
struct Sky {
    SkyMode style=SkyMode::Environment;
    vec3 zenith{.28f,.59f,.94f},horizon{2.45f,2.19f,1.91f},sunDisc{5.f,3.f,1.f};
    float mix=.43f;
};
struct CameraKey {
    float at;
    Camera camera;
};
struct ReflectionBox {
    vec3 point{0},center{0},halfSize{1};
    bool operator==(const ReflectionBox&) const=default;
};
struct Preset {
    vector<ReflectionBox> probes;
    string name,label,environment;
    Camera camera;
    Sky sky;
    vector<Instance> models;
    vector<PointLamp> pointLights;
    Generator generator;
    vector<CameraKey> keys;
    float duration=5,moveSpeed=2;
    bool panorama=false,markers=false;
    vec3 sun{-.5f,1,.3f}, sunColor{3.f,3.f,3.f}, indirect{1};
    vec3 shadowCenter{0,1,0};
    float shadowExtent=10,shadowDistance=24;
    float ambient=1,exposure=0,bloom=.06f,fog=0,aoRadius=.4f;
    int lights=0,shadowBudget=2;
    int lightLimit() const {return generator.style==Fill::None?int(pointLights.size()):maxLights;}
};
struct Gallery {
    vector<Preset> scenes;
    int start=0;
};
enum class RenderPath { Forward, Tiled, Clustered, Deferred };
inline const char* pathName(RenderPath path) {
    switch(path) {
    case RenderPath::Forward:return "forward";
    case RenderPath::Tiled:return "tiled";
    case RenderPath::Clustered:return "clustered";
    case RenderPath::Deferred:return "deferred";
    }
    return "unknown";
}
enum class Pruning { Box, Frustum, Visible, Compact };
enum class MsaaLighting { Adaptive, Full, Shared };
inline const char* rateName(MsaaLighting rate) {
    switch(rate) {
    case MsaaLighting::Adaptive:return "adaptive";
    case MsaaLighting::Full:return "full";
    case MsaaLighting::Shared:return "shared";
    }
    return "unknown";
}
enum class ShadeProbe { Full, NoPoint, NoShadowFilter, BaseOnly };
inline const char* pruningName(Pruning option) {
    switch(option) {
    case Pruning::Box:return "box";
    case Pruning::Frustum:return "frustum";
    case Pruning::Visible:return "visible";
    case Pruning::Compact:return "compact";
    }
    return "unknown";
}
enum class Submission { Cpu, Indirect, HiZ };
inline constexpr const char* submissionTags[]{"cpu","mdi","hiz"};
inline constexpr const char* submissionLabels[]{"CPU 逐批","GPU 视锥","GPU 遮挡"};
enum class SunFilter { Fixed, Cascaded, Soft };
inline constexpr const char* sunFilterTags[]{"fixed","csm","pcss"};
inline constexpr const char* sunFilterLabels[]{"原始阴影","四级阴影","可变软阴影"};
enum class Reflections { Off, Screen, Local, Hybrid, Traced };
inline constexpr const char* reflectionTags[]{"off","ssr","probes","hybrid","bvh"};
inline constexpr const char* reflectionLabels[]{"关闭","屏幕空间","局部探针","屏幕与探针","三角形光追"};
enum class Inspect { Final, Velocity, History, HiZ, Radiance, Hits, ProbeMix, Traversal, Cascades, Radius, Contact };
inline constexpr const char* inspectTags[]{"final","velocity","history","hiz","radiance","hits","probes","steps","cascades","penumbra","contact"};
inline constexpr const char* inspectLabels[]{"合成画面","运动矢量","历史权重","层级深度","镜面入射光","反射命中","探针混合","反射步数","级联范围","半影宽度","接触阴影"};
struct Settings : Preset {
    Submission submission=Submission::Cpu;
    bool showVisibility=false;
    SunFilter sunFilter=SunFilter::Fixed;
    bool contact=false;
    float sunRadius=.9f,contactLength=.38f;
    int cascadeSize=1024;
    bool sunView() const {return !viewMode&&inspect>=Inspect::Cascades&&inspect<=Inspect::Contact;}
    bool useCascades() const {return shadows&&sunFilter!=SunFilter::Fixed;}
    bool useContact() const {return shadows&&contact&&!useRays()&&(viewMode==0||viewMode==4);}
    void lightMode(SunFilter mode,bool nearShadows){
        shadows=true;sunFilter=mode;contact=nearShadows;
        viewMode=0;
        if(sunView())inspect=Inspect::Final;
    }
    Reflections reflections=Reflections::Off;
    int hiLevel=4,raySteps=72;
    float reflectGain=1;
    bool useReflections() const {return reflections!=Reflections::Off&&deferred()&&samples==1&&!viewMode&&!sunView();}
    bool useBounce() const {return useReflections()&&reflections==Reflections::Traced;}
    bool useProbes() const {return useReflections()&&(reflections==Reflections::Local||reflections==Reflections::Hybrid);}
    bool useSSR() const {return useReflections()&&(reflections==Reflections::Screen||reflections==Reflections::Hybrid);}
    bool reflectionView() const {return inspect>=Inspect::HiZ&&inspect<=Inspect::Traversal;}
    void chooseReflections(Reflections option){
        reflections=option;
        if(option!=Reflections::Off){
            path=RenderPath::Deferred;viewMode=0;
            if(samples>1)chooseAA(2);
        }else if(reflectionView())inspect=Inspect::Final;
    }
    bool adaptive=false;
    double gpuBudget=33.3;
    void chooseShowcase(int preset) {
        adaptive=preset==2;
        // 0 = raster, 1 = shadows, 2 = balanced, 3 = quality, 4 = neural 2x.
        path=RenderPath::Deferred;packed=true;scale=1;shadows=true;contact=false;
        sunFilter=SunFilter::Fixed;viewMode=0;inspect=Inspect::Final;showVisibility=false;
        chooseAA(2);resolve=1;
        chooseRays(preset?4:0);rtAngle=6;rtSamples=1;rtStride=preset>=3?1:2;
        chooseReflections(preset>=2?Reflections::Traced:Reflections::Off);
        upscale=preset==4?3:0;
    }
    bool taa=false;
    int resolve=1;   // 0 = original eight-phase resolve, 1 = motion adaptive
    int rt=0,rtStride=2,rtSamples=1,rtView=0;
    float rtAngle=5.f;
    bool useRays() const {return rt>0&&shadows&&deferred()&&samples==1&&!sunView()&&(viewMode==0||viewMode==4);}
    void chooseRays(int filter){
        rt=filter;rtView=0;
        if(rt){
            path=RenderPath::Deferred;shadows=true;contact=false;
            viewMode=0;inspect=Inspect::Final;
            if(samples!=1)chooseAA(2);
        }
    }
    int upscale=0;   // 0 = native, 1 = linear, 2 = cubic, 3 = learned 2x
    float sharpen=.12f;
    Inspect inspect=Inspect::Final;
    bool useTemporal() const {return taa&&samples==1&&viewMode==0&&!sunView();}
    int aaMode() const {return samples==4?3:taa?2:fxaa?1:0;}
    void chooseAA(int method){
        setSamples(method==3?4:1);taa=method==2;fxaa=method==1;
        if(!taa&&(inspect==Inspect::Velocity||inspect==Inspect::History))inspect=Inspect::Final;
    }
    Pruning pruning=Pruning::Box;
    int slots=clusters;
    ShadeProbe probe=ShadeProbe::Full;
    RenderPath path=RenderPath::Clustered;
    int tileSize=16; // 0 uses the same screen-space partition as the 3D grid.
    bool packed=false; // 16 B/sample G-buffer. Otherwise four RGBA16F targets.
    MsaaLighting rate=MsaaLighting::Adaptive;
    bool splitLighting() const {return rate!=MsaaLighting::Full;}
    int viewCount() const {return deferred()?(samples==4?16:15):10;}
    void setSamples(int n) {
        samples=n;
        if(n>1) {
            taa=false;reflections=Reflections::Off;
            if(reflectionView())inspect=Inspect::Final;
            if(inspect==Inspect::Velocity||inspect==Inspect::History)inspect=Inspect::Final;
        }
        if(viewMode>=viewCount())viewMode=0;
    }
    bool resolveAll=false; // Validation: keep the identical MRT pass but scan all lights.
    bool deferred() const {return path==RenderPath::Deferred;}
    bool usesLists() const {return path!=RenderPath::Forward&&!(deferred()&&resolveAll);}
    bool tiled() const {return path==RenderPath::Tiled;}
    int scene=-1,viewMode=0,samples=1;
    float lightGain=1,scale=1,sunTurn=0,sunGain=1,aoGain=1;
    bool shadows=true,localShadows=true,ibl=true,ssao=true;
    bool animate=true,cycleSun=false,fxaa=true,normalMap=true;
    bool faceCache=true;
    int shadowProbe=0;
    float time=0;
    void select(int index,const Preset& p) {
        static_cast<Preset&>(*this)=p;
        scene=index; time=0; sunTurn=0; sunGain=lightGain=aoGain=1;
        viewMode=0; cycleSun=false;
    }
};
inline fs::path pathFromUTF8(const string& s) {
    std::u8string chars(s.begin(),s.end());
    return fs::path(chars);
}
fs::path assetPath(const string& key);
string assetKey(const string& key);
inline fs::path defaultGallery() {
    return root/"scenes"/(fs::is_regular_file(root/"assets"/"Sponza"/"Sponza.gltf")?"gallery.json":"studio.json");
}
Gallery loadGallery(const fs::path& path);
void exportPreset(const Settings& s,const fs::path& path);
vector<Light> makeLights(const Settings& s);
void testSceneFiles(const fs::path& out);
} // namespace atria
