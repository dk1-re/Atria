#pragma once
#include "submission.hpp"
#include "tracing.hpp"
#include "performance.hpp"
namespace atria {
struct Pipelines {
    // Choose reference shaders before linking, outside every timed pass.
    bool classicBVH=false,classicML=false,classicTAA=false;
    struct Resolve {
        Program single,uniform4,sample4;
        void build(const string& defines);
    };
    // Compile the TAA and 4x variants on first use. FXAA and transparency
    // keep the original vertex and fragment interfaces.
    enum EdgeMode { Geometry, Basic, Tiles, Visible, Compact, BaseColor, EdgeModes };
    std::array<string,EdgeModes> edgeDefines;
    std::array<std::array<Program,EdgeModes>,2> edges;
    Program& edgeProgram(EdgeMode mode,bool indirectDraw);
    Resolve resolve,resolveCompact,resolveVisible;
    Program trace,traceQuery,traceFilter,traceResolve,traceBounce,traceGloss;
    Program upsample;
    Program ownership,accumulate,temporalTiles,geometry,classify;
    IndirectPipelines indirect;
    Program reduceDepth,reduceDepthMS,reflections,traceComposite,probeFilter,contact;
    Program markCells,markCellsMS,compactCull,compactPbr,compactProbe;
    Program cullPlanes,cullVisible,bounds,boundsMS,visiblePbr,visibleProbe,baseOnly;
    Program tile,tileMS,tilePbr,tileProbe;
    Program cull,sky,depth,radial,pbr,pbrCoverage,dots,ao,blur,volume,bloom,grade,ibl;
    void compile();
};
struct Lighting {
    Texture env, diffuse, brdf;
    void bake(const Program& prog,const string& hdri);
};
struct GBuffer {
    std::array<Texture,4> attributes;
    Fbo mrt,colorOnly;
    size_t bytes=0;
    static size_t payload(int width,int height,bool packed,int samples=1) {
        return size_t(width)*height*(packed?16:32)*samples;
    }
    void init(const Surface& hdr,bool packed,int samples);
};
struct FrameTargets {
    std::array<GBuffer,2> buffers;
    // Independent of the sampled D24S8 texture. Shared by both material layouts.
    Texture edgeStencil;
    Fbo adaptiveTarget;
    size_t edgeBytes=0;
    vec2 centroid{.5f};
    std::array<vec2,4> sampleXY{};
    void prepareStencil(bool forceCombined=false);
    void releaseStencil() {adaptiveTarget.reset();edgeStencil.reset();edgeBytes=0;}
    void selectBuffer(const Settings& s,bool retain);
    Surface hdr, multi, ao, aoScratch,volume, output, owner;
    std::array<Surface,5> pyramid;
    int w=0,h=0, samples=0;
    void resize(int width,int height,int n);
};
// One recently used size during automatic resolution changes. Keep textures
// with their FBOs. Never pool history, scene objects, probes or ray geometry.
struct TargetPool {
    static constexpr size_t limit=48ull*1024*1024;
    static constexpr int lifetime=120;
    Budget::Key config{};
    std::unique_ptr<FrameTargets> alternate;
    int idle=0;
    size_t hits=0;
    size_t payload()const;
    void acquire(FrameTargets&,const Budget&,int w,int h,int samples);
};
struct ResourceCache {
    std::map<string,Model> models;
    std::map<string,Lighting> environments;
    void ensure(const Preset& scene,const Program& ibl);
};
// Comparing exact caster snapshots catches movement into AND out of a point
// light, without tying a shadow map to camera visibility, color, or intensity.
struct CasterStamp {
    const Model* model;
    mat4 transform;
    bool operator==(const CasterStamp&) const = default;
};
struct ShadowState {
    bool valid=false;
    vec4 source{0};
    vector<CasterStamp> casters;
};
struct TransparentDraw {
    const Placement* placement;
    const Batch* batch;
    float depth;
};
struct OccupiedBounds {vec4 low,high;};
static_assert(sizeof(OccupiedBounds)==32);
struct Temporal {
    struct Key {
        int scene,lights,features,budget;
        RenderPath path;
        string name,environment;
        bool operator==(const Key&) const=default;
    } key{};
    struct Pose {const Model* model;string name;mat4 world;};
    vector<Pose> poses;
    Camera previousCamera;
    mat4 previousVP{1};
    float previousTime=0;
    int width=0,height=0,read=0,phase=0,age=0,resets=0,settled=0;
    bool active=false;
    float cameraSpeed=0.f,motionFactor=0.f;
    Texture velocity,diagnostic;
    // Only moving rigid instances need their own transform. Their one-based
    // primitive ranges are disjoint and ordered, just like the depth tokens.
    struct alignas(16) Motion {
        glm::uvec4 range;
        mat4 fromClip;
    };
    static_assert(sizeof(Motion)==80&&offsetof(Motion,fromClip)==16);
    vector<Motion> motions;
    Buffer motionBuffer;
    std::array<Surface,2> history;
    void invalidate(){age=phase=0;}
    void begin(const Settings& s,FrameTargets& targets,Camera& camera,vector<Placement>& items);
    void commit(const Camera& camera,int w,int h);
    static vec2 offset(int phase);
};
struct DepthChain {
    Texture range;
    int width=0,height=0,levels=0;
    size_t bytes=0;
    void update(const Program& p,GLuint depth,int w,int h);
    void release(){range.reset();width=height=levels=0;bytes=0;}
};
struct ReflectionState {
    static constexpr int size=128;
    Texture scene,debug;
    Fbo composite;
    std::array<Texture,2> cubes;
    vector<ReflectionBox> boxes;
    string sceneName,environment;
    int width=0,height=0,bakes=0,sceneIndex=-1;
    bool dirty=true;
    void resize(const Surface& image);
    void release(){
        composite.reset();scene.reset();debug.reset();width=height=0;
        cubes={};boxes.clear();dirty=true;
    }
};
struct SunCascades {
    static constexpr int count=4;
    std::array<mat4,count> vp{};
    vec4 farEnds{0},blendStart{0},span{0},texel{0};
    Texture map;
    Sampler compare;
    Fbo fbo;
    int size=0;
    Uint changes=0;
    bool valid=false;
    void allocate(int side);
    void release(){fbo.reset();map.reset();compare.reset();size=0;valid=false;changes=0;}
    size_t payload() const {return size_t(size)*size*count*3;}
};
struct Renderer {
    GeometryStream stream;
    int depthDraws=0,opaqueDraws=0;
    SunCascades cascades;
    Surface contacts;
    void sunCascades(const Settings& s);
    void bindSun(const Program& p,const Settings& s,bool capture=false) const;
    void contactPass(const Settings& s);
    DepthChain hiZ;
    ReflectionState reflections;
    bool traceEachPixel=false; // Independent level-zero traversal for validation.
    void bakeProbes(const Settings& s);
    void reflect(const Settings& s);
    Temporal temporal;
    void accumulate(const Settings& s);
    Pipelines pipe;
    Upscale sr;
    RayEffect rays;
    void traceShadow(const Settings&);
    void traceReflection(const Settings&);
    vector<vec4> referenceShadow(const Settings&,int samples);
    void setupTrace(const Settings&,const Program&)const;
    void unbindTrace();
    const Surface& finalSurface() const{return sr.active?sr.screen:targets.output;}
    vector<Preset> presets;
    fs::path configPath;
    int startup=0;
    ResourceCache cache;
    vector<Placement> items;
    vector<TransparentDraw> transparent;
    size_t triangles=0,sceneResources=0,textureCount=0;
    int glassDraws=0;
    Vao triangle;
    Buffer lights,counts,indices,coverage;
    Buffer tileDepth,occupied;
    Buffer dispatchList,lookup;
    int slotLimit=clusters;
    bool compact() const {return framePruning==Pruning::Compact;}
    Pruning framePruning=Pruning::Box;
    int cellCapacity=clusters,cellCount=clusters;
    int tilesX=0,tilesY=0,pixelsPerTile=0;
    RenderPath framePath=RenderPath::Clustered;
    bool tiled() const {return framePath==RenderPath::Tiled;}
    int tileIndex(int x,int y) const {
        int tx=pixelsPerTile?x/pixelsPerTile:((2*x+1)*tilesX)/(2*targets.w);
        int ty=pixelsPerTile?y/pixelsPerTile:((2*y+1)*tilesY)/(2*targets.h);
        return tx+ty*tilesX;
    }
    size_t coverageCapacity=0;
    bool auditFrame=false;
    double cpuSubmitMs=0;
    Surface sunShadow;
    Fbo pointFbo;
    Texture pointShadow;
    FrameTargets targets;
    TargetPool targetPool;
    bool retainBuffers=false; // Interleaved timings only. Do not measure allocations as draw work.
    GpuTimer timer;
    Budget budget;
    void renderSized(const Settings& s,int width,int height,int outputW,int outputH,bool wait,bool probe);
    vector<Light> lightData;
    mat4 lightVP{1},vp{1};
    vec3 sun{0,1,0},sunColor{};
    Camera frameCamera;
    mat4 cachedLightVP{1};
    ShadowState sunlight;
    std::array<std::array<ShadowState,6>,maxLocalShadows> pointCache;
    std::array<unsigned,maxLocalShadows> redrawMask{};
    std::array<int,maxLocalShadows> slotToLight{};
    int allocatedCubes=0;
    size_t shadowPayload() const {return size_t(pointSize)*pointSize*6*allocatedCubes*3;}
    int pointDraws=0;
    Uint sunUpdates=0,pointUpdates=0;
    int drawCalls=0,redrawnFaces=0,activeCubes=0;
    bool sunRebuilt=false;
    bool sampleOwnership=true;
    static constexpr int sunSize=2048, pointSize=384;
    void init(const fs::path& file={});
    void reload();
    void reloadScenes(Settings& s,const fs::path& file={});
    void invalidateShadows();
    void invalidatePoints();
    void resizePointMaps(int requested);
    static void setShadowFilter(GLuint map);
    void selectScene(Settings& s,int index);
    void prepare(const Settings& s);
    int drawScene(const Program& p,Pass pass,const mat4& pv,const vec4* light=nullptr) const;
    void render(const Settings& s,int w,int h,bool wait=false,bool probe=false);
    void updateLights(const Settings& s);
    void shadows(const Settings& s);
    void depthPass(const Settings& s);
    void cull(const Settings& s);
    void atmosphere(const Settings& s);
    void shade(const Settings& s,bool reuseGBuffer=false);
    void process(const Settings& s);
    void quad(const Program& p);
    void paintVisibility(Surface& output) const;
    void present(int w,int h) const;
};
} // namespace atria
