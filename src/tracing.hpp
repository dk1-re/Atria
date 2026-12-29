#pragma once
#include "model.hpp"
#include "learning.hpp"
namespace atria {
// All arrays are serialized in std430. Depth-first nodes contain a skip link
// instead of a per-invocation stack. Leaves refer to consecutive records.
struct alignas(16) TraceNode {
    vec4 low,high;  // low.w = -1 for a branch, otherwise first record
                    // high.w = absolute skip index or leaf size
};
struct alignas(16) TraceTriangle {
    vec4 p,u,v;     // p.w local triangle, u.w cutout record or -1
};
struct alignas(16) TraceInstance {
    mat4 inverse;
    glm::uvec4 range; // BLAS [begin,end), first primitive token, instance index
};
struct alignas(16) TraceCutout {
    vec4 uv01,uv2LayerCutoff;
};
static_assert(sizeof(TraceNode)==32&&sizeof(TraceTriangle)==48&&sizeof(TraceInstance)==80&&sizeof(TraceCutout)==32);
struct RayWorld;
struct BounceResources {
    static constexpr int size=256;
    Buffer surface,materials,tints;
    Texture atlas;
    size_t bytes=0;
    void build(const RayWorld&);
    void uploadTints(const vector<Placement>&);
    void bind()const;
};
struct RayWorld {
    struct Source {
        const Model* model;
        GLuint vertices,elements;
        bool cast;
        bool operator==(const Source&)const=default;
    };
    struct Tree {Uint begin,end;};
    struct Stamp {
        mat4 pose;
        Uint first;
        vec3 tint;
        bool operator==(const Stamp&)const=default;
    };
    vector<Source> sources;
    vector<Stamp> transforms;
    std::map<const Model*,Tree> ranges;
    vector<TraceInstance> instances;
    vector<TraceNode> topNodes,bottomNodes;
    vector<TraceTriangle> triangles;
    vector<TraceCutout> cutouts;
    vector<uint8_t> alpha;
    static constexpr int maskWidth=512;
    Buffer top,bottom,geometry,placement,mask;
    Texture opacity;
    // The reference pipeline keeps the original four-triangle layout.
    bool reference=false;
    Uint builds=0,updates=0;
    size_t bytes=0;
    std::unique_ptr<BounceResources> bounce;
    bool update(const vector<Placement>& items,bool includeReflectors);
    void bind(const Program& shader)const;
    bool bruteForce(vec3 origin,vec3 direction,float limit,Uint owner=0,float* nearest=nullptr)const;
};
struct RayGrid {
    int gridX=0,gridY=0;
    std::array<Texture,2> estimate,guide;
    Texture low,reflected,surfaceInfo,glossScratch;
    size_t payload()const{
        return estimate[0].bytes+estimate[1].bytes+guide[0].bytes+guide[1].bytes+low.bytes+
               reflected.bytes+surfaceInfo.bytes+glossScratch.bytes;
    }
    bool matches(int x,int y,bool shadow,bool bounce)const{
        return x==gridX&&y==gridY&&bool(low.id)==shadow&&bool(reflected.id)==bounce;
    }
};
struct RayEffect : RayGrid {
    static constexpr size_t cacheLimit=16u*1024*1024;
    RayGrid spare;
    size_t hits=0,savedStores=0;
    Texture light;
    void grid(int w,int h,int step,bool shadow,bool bounce);
    RayWorld world;
    bool moved=false,captureFeatures=false,collect=false;
    int width=0,height=0,read=0,age=0,scene=-1,sequence=0,seed=0;
    int stride=0,samples=0,mode=0,resetCount=0;
    float angle=0,time=0;
    vec3 sun{0};
    Camera previous;
    mat4 oldVP{1};
    struct alignas(16) MovingReceiver {
        glm::uvec4 range;
        mat4 toOldWorld;
        vec4 sphere;
    };
    static_assert(sizeof(MovingReceiver)==96);
    vector<MovingReceiver> motion;
    Buffer features,receiverMotion;
    size_t featureBytes=0;
    Network network;
    std::array<Query,4> marks;
    void invalidate(){age=sequence=0;}
    void prepare(const Settings& s,const vector<Placement>& items,int w,int h,vec3 sunlight);
    void mark(int index);
    std::array<double,3> times()const;
};
} // namespace atria
