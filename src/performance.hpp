#pragma once
#include "scene.hpp"
namespace atria {
// Details partition the same six intervals as the 3.0 timer, never nested totals.
enum class GpuBreak : unsigned {
    Visibility, Denoise, Upsample, Lighting, Copy, Bounce, Gloss, Temporal, Grade, Count
};
constexpr int detailCount=int(GpuBreak::Count);
inline constexpr const char* passKeys[]={
    "maps","depth","lists","atmosphere","sky","gbuffer","sun_ray","denoise","sun_resolve",
    "lighting","copy_mips","mirror_ray","gloss","composite","glass","resolve","taa","grade","upscale"
};
inline constexpr const char* passLabels[]={
    "阴影贴图","深度与可见性","光源列表","环境遮蔽与雾","天空","G-buffer","日光求交","可见度滤波","日影上采样",
    "不透明光照","反射输入","镜面求交","粗糙度滤波","镜面合成","透明","标记与解析","时间抗锯齿","泛光与调色","输出重建"
};
constexpr int passCount=int(std::size(passKeys));
static_assert(passCount==19&&std::size(passLabels)==passCount);
struct FrameInfo {
    std::uint64_t serial=0,epoch=0;
    int scene=-1,width=0,height=0,outputWidth=0,outputHeight=0,rayWidth=0,rayHeight=0;
    int stride=0,samples=0,level=0,scaleMode=0;
    double cpu=0;
    bool bounce=false,detailed=false,automatic=false;
    size_t textures=0,buffers=0;
};
struct Timings {
    static constexpr int stages=6;
    std::array<double,stages> ms{};
    // Sky, opaque geometry, lighting, transparent geometry, resolve/markers.
    std::array<double,5> shading{};
    std::array<double,passCount> passes{};
    FrameInfo frame{};
    double localMs=0;
    double total() const {return std::accumulate(ms.begin(),ms.end(),0.);}
};
// Delay timestamp reads until the entire frame is ready. Never block a viewer
// to update statistics. Synchronous capture explicitly requests a fresh sample.
struct GpuTimer {
    struct Sample {
        std::array<Query,Timings::stages+1> marks;
        Query localBegin,localEnd;
        std::array<Query,4> sub;
        std::array<Query,detailCount> detail;
        std::array<bool,detailCount> issued{};
        FrameInfo frame;
        bool pending=false;
    };
    std::array<Sample,6> ring;
    size_t cursor=0;
    std::uint64_t serial=0,dropped=0;
    Timings latest;
    bool active=false,details=false;
    void init();
    void poll();
    void begin(bool wait,FrameInfo frame={});
    void mark(int index);
    void part(int i){if(active)glQueryCounter(ring[cursor].sub[i],GL_TIMESTAMP);}
    void markLocal(){if(active)glQueryCounter(ring[cursor].localBegin,GL_TIMESTAMP);}
    void markLocalEnd(){if(active)glQueryCounter(ring[cursor].localEnd,GL_TIMESTAMP);}
    void split(GpuBreak where){
        if(!active||!details)return;
        auto& q=ring[cursor];
        auto i=unsigned(where);
        q.issued[i]=true;glQueryCounter(q.detail[i],GL_TIMESTAMP);
    }
    void end(bool wait,double cpu=0.);
    void resolve(Sample& q);
};
struct Budget {
    struct Key {
        int width,height,scene,mode,stride,spp,reconstruct;
        bool traced,temporal,shadow,automatic;
        double target;
        bool operator==(const Key&)const=default;
    } key{};
    std::uint64_t epoch=0,consumed=0;
    int level=0,maxLevel=0,rayLevels=0,sampleLevels=0,forced=-1;
    int dwell=0,hot=0,cool=0,severe=0,spare=0,switches=0;
    double filtered=0.,recent=0.;
    std::array<double,24> window{};
    int count=0;
    void configure(const Settings&,int width,int height,bool probe);
    bool enabled()const{return key.automatic;}
    void update(const Timings&);
    void apply(Settings& s,int& w,int& h)const;
    void change(int next);
};
struct PerformanceOptions {
    bool run=false,lightweight=false,raw=false,resources=false,control=false,trackSet=false;
    int track=1,forced=-1;
    fs::path replay;
};
struct Renderer;
void performanceSweep(Renderer&,Settings,const PerformanceOptions&,const fs::path&,int,int,int);
void checkBudget(const fs::path&);
} // namespace atria
