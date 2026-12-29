#pragma once
#include "scene.hpp"
namespace atria {
struct Vertex {
    vec3 p,n;
    vec4 t;
    vec2 uv;
};
// The edge shader reads the existing interleaved vertex buffer as three vec4s.
static_assert(sizeof(Vertex)==48 && offsetof(Vertex,n)==12 && offsetof(Vertex,t)==24 && offsetof(Vertex,uv)==40);
struct Material {
    GLuint base=0,mr=0,normal=0,ao=0,emissive=0;
    vec4 color{1};
    vec3 emit{0};
    float metal=0,rough=1,cutoff=-1,normalScale=1,aoStrength=1,glass=0;
    bool both=false,blend=false;
    bool transparent() const {return glass>0||blend;}
};
struct Batch {
    size_t first;
    GLsizei count;
    Uint mat;
    vec3 lo,hi;
};
struct Box {
    vec3 lo{1e20f},hi{-1e20f};
    Box world(const mat4& transform) const;
    bool touches(vec4 sphere) const;
};
struct Frustum {
    vec4 planes[6];
    explicit Frustum(mat4 vp) {
        auto t=glm::transpose(vp);
        for(int i=0;i<3;i++){ planes[i*2]=t[3]+t[i];planes[i*2+1]=t[3]-t[i]; }
    }
    template<class AABB> bool sees(const AABB& b) const {
        for(auto p:planes) {
            vec3 x{p.x>=0?b.hi.x:b.lo.x,p.y>=0?b.hi.y:b.lo.y,p.z>=0?b.hi.z:b.lo.z};
            if(glm::dot(vec3(p),x)+p.w < -.001f) return false;
        }
        return true;
    }
};
enum class Pass { Shadow, Depth, Shade, Glass };
struct Placement;

// A Model owns only immutable, reusable GPU resources. No scene transforms or
// visibility flags are stored here. The same object can be drawn many times.
struct Model {
    Vao vao;
    Buffer vertices,elements;
    vector<Batch> batches;
    vector<Material> materials;
    vector<Texture> images;
    Box bounds;
    size_t triangles=0;
    bool ground=false;

    void load(const string& key);
    void bindEdgeSource(const Program& shader) const;
    void bindMaterial(const Program& shader,Pass pass,Uint material,vec3 tint) const;
    int draw(const Program& shader,Pass pass,const mat4& vp,const Placement& item,
             const Batch* single=nullptr) const;
private:
    vector<Vertex> verts;
    vector<Uint> indices;
    void addGltf(const string& key);
    void addGround(float size);
    void addSphere(vec3 center,float radius,const Material& mat);
    void addPedestal();
    void addGallery();
    void addBuilding();
    void addAvenue();
    void addOrbit(bool knot);
    void finish(Uint material,size_t first);
};

// Rebuilt once per frame from the scene, then shared by every pass.
struct Placement {
    const Model* model=nullptr;
    Uint firstTriangle=0; // First one-based token in this instance.
    mat4 transform{1},previous{1};
    mat3 normal{1};
    Box bounds;
    vec3 tint{1};
    bool mirrored=false,castsShadow=true;
    Placement(const Instance& src,const Model& geometry,float time);
};
} // namespace atria
