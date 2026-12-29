#pragma once
#include "model.hpp"
namespace atria {
struct IndirectPipelines {
    Program prepass,geometry,pbr,tiled,visible,compact,visibility,overview;
    bool available=false;
    void compile(const string& grid,const string& tileGrid,const string& occupied,const string& fine);
};
// Both the compute producer and vertex fetch read these std430 columns.
struct alignas(16) DrawPacket {
    mat4 world;
    vec4 normalX,normalY,normalZ,tint;
    vec4 low,high;
    glm::uvec4 draw; // index count, index offset, ownership base, color slot
};
static_assert(sizeof(DrawPacket)==176&&offsetof(DrawPacket,draw)==160);
struct DrawCommand {
    Uint count,instances,first;
    int baseVertex;
    Uint baseInstance;
};
static_assert(sizeof(DrawCommand)==20&&offsetof(DrawCommand,baseInstance)==16);
struct DrawGroup {
    const Model* model;
    Uint material,first,count;
    bool mirrored;
};
struct Visibility {
    size_t candidates=0,culled=0,occluded=0,emitted=0;
    size_t submittedTriangles=0;
};
struct GeometryStream {
    struct Entry {
        const Model* model;
        bool mirrored;
        Uint first,end;
    };
    vector<Entry> layout;
    vector<DrawPacket> records;
    vector<DrawGroup> prepass,shading;
    Buffer packets,commands,states,drawIDs;
    bool active=false;
    int rebuilds=0,uploads=0;
    void prepare(const vector<Placement>& items);
    void dispatch(const Program& p,const mat4& vp,GLuint hierarchy,int levels,bool color);
    int issue(const Program& p,Pass pass) const;
    Visibility inspect(vector<Uint>* result=nullptr) const;
    void reset(){*this=GeometryStream{};}
private:
    void rebuild(const vector<Placement>& items);
};
}
