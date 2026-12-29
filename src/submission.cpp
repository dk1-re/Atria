#include "submission.hpp"
#include <tuple>
namespace atria {
void IndirectPipelines::compile(const string& grid,const string& tileGrid,const string& occupied,const string& fine){
    GLint blocks=0;
    glGetIntegerv(GL_MAX_VERTEX_SHADER_STORAGE_BLOCKS,&blocks);
    if(!blocks||!glMultiDrawElementsIndirect){info("Indirect rendering unavailable");return;}
    const string define="#define INDIRECT\n";
    visibility.build("visibility.comp");
    overview.build("overview.vert","overview.frag");
    prepass.build("scene.vert","depth.frag",define+"#define OWNER_PASS\n");
    geometry.build("scene.vert","gbuffer.frag",define);
    pbr.build("scene.vert","forward.frag",define+grid);
    tiled.build("scene.vert","forward.frag",define+tileGrid);
    visible.build("scene.vert","forward.frag",define+occupied);
    compact.build("scene.vert","forward.frag",define+fine);
    available=true;
}
namespace {
void fillPose(DrawPacket& d,const Placement& item){
    d.world=item.transform;
    d.normalX=vec4(item.normal[0],item.mirrored?-1.f:1.f);
    d.normalY=vec4(item.normal[1],0);d.normalZ=vec4(item.normal[2],0);
    d.tint=vec4(item.tint,1);
}
bool sameDepthState(const DrawGroup& group,const Placement& item,const Batch& b){
    if(group.model!=item.model||group.mirrored!=item.mirrored)return false;
    const auto& last=group.model->materials[group.material];
    const auto& next=group.model->materials[b.mat];
    return group.material==b.mat||(last.cutoff<0&&next.cutoff<0&&last.both==next.both);
}
}
void GeometryStream::rebuild(const vector<Placement>& items){
    layout.clear();records.clear();prepass.clear();shading.clear();
    ++rebuilds;
    GLint64 maxBlock=0;glGetInteger64v(GL_MAX_SHADER_STORAGE_BLOCK_SIZE,&maxBlock);
    auto limit=std::min<size_t>(size_t(maxBlock)/sizeof(DrawPacket),65535u*64u);
    using Key=std::tuple<const Model*,Uint,bool>;
    std::map<Key,size_t> lookup;
    vector<vector<Uint>> perMaterial;
    for(const auto& item:items){
        const auto& model=*item.model;
        Uint begin=Uint(records.size());
        for(const auto& b:model.batches){
            if(model.materials[b.mat].transparent())continue;
            require(records.size()<limit&&b.first<=0xffffffffull,"Indirect command stream exceeds the device limit");
            const Uint id=Uint(records.size());
            // The prepass preserves the source order, including exact depth ties.
            if(prepass.empty()||!sameDepthState(prepass.back(),item,b))
                prepass.push_back({item.model,b.mat,id,0,item.mirrored});
            ++prepass.back().count;
            auto [it,inserted]=lookup.try_emplace(Key{item.model,b.mat,item.mirrored},shading.size());
            if(inserted){
                shading.push_back({item.model,b.mat,0,0,item.mirrored});
                perMaterial.emplace_back();
            }
            perMaterial[it->second].push_back(id);
            DrawPacket d{};fillPose(d,item);d.low=vec4(b.lo,0);d.high=vec4(b.hi,0);
            d.draw={Uint(b.count),Uint(b.first),item.firstTriangle+Uint(b.first/3),0};
            records.push_back(d);
        }
        layout.push_back({item.model,item.mirrored,begin,Uint(records.size())});
    }
    // Once ownership is fixed, color commands can be regrouped by material.
    Uint position=0;
    for(size_t i=0;i<shading.size();++i){
        auto& g=shading[i];
        g.first=position;g.count=Uint(perMaterial[i].size());
        for(Uint id:perMaterial[i])records[id].draw.w=position++;
    }
    require(position==records.size(),"Indirect command permutation");
    // Do not resize a live indirect stream in place. Commands, packet IDs
    // and SSBO ranges must belong to a single generation. In particular a
    // 44 -> 103 batch transition on UHD 770 otherwise rejects a legal MDI
    // offset despite GL_BUFFER_SIZE reporting the new capacity.
    commands.reset();packets.reset();drawIDs.reset();states.reset();
    if(records.empty())return;
    vector<Uint> ids(records.size());std::iota(ids.begin(),ids.end(),0u);
    buffer(drawIDs,ids.size()*sizeof(Uint),ids.data(),GL_STATIC_DRAW);
    buffer(commands,2*records.size()*sizeof(DrawCommand),nullptr,GL_DYNAMIC_COPY);
    buffer(states,records.size()*sizeof(Uint),nullptr,GL_DYNAMIC_COPY);
}
void GeometryStream::prepare(const vector<Placement>& items){
    active=true;
    bool topology=layout.size()!=items.size();
    if(!topology)for(size_t i=0;i<items.size();++i)
        if(items[i].model!=layout[i].model||items[i].mirrored!=layout[i].mirrored){topology=true;break;}
    if(topology)rebuild(items);
    bool changed=topology;
    if(!topology)for(size_t i=0;i<items.size();++i){
        auto& range=layout[i];auto& item=items[i];if(range.first==range.end)continue;
        const auto& old=records[range.first];
        if(old.world==item.transform&&vec3(old.tint)==item.tint)continue;
        for(Uint j=range.first;j<range.end;++j)fillPose(records[j],item);
        changed=true;
    }
    if(changed&&!records.empty()){
        updateBuffer(packets,records.size()*sizeof(DrawPacket),records.data(),GL_STREAM_DRAW);
        ++uploads;
    }
}
void GeometryStream::dispatch(const Program& p,const mat4& vp,GLuint hierarchy,int levels,bool color){
    if(records.empty())return;
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,1,commands);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,2,states);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,3,packets);
    glBindTextureUnit(0,hierarchy);
    p.use();p.set("uVP",vp);p.set("uCount",int(records.size()));
    p.set("uColor",int(color));p.set("uLevels",levels);
    glDispatchCompute(GLuint((records.size()+63)/64),1,1);
    // Commands and per-candidate status are consumed by different pipeline stages.
    glMemoryBarrier(GL_COMMAND_BARRIER_BIT|GL_SHADER_STORAGE_BARRIER_BIT);
    glBindTextureUnit(0,0);
}
int GeometryStream::issue(const Program& p,Pass pass) const {
    if(records.empty())return 0;
    p.use();
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,3,packets);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER,commands);
    const auto& groups=pass==Pass::Depth?prepass:shading;
    const size_t start=pass==Pass::Depth?0:records.size();
    const Model* bound=nullptr;
    auto detach=[&]{
        if(!bound)return;
        glDisableVertexArrayAttrib(bound->vao,4);
        glVertexArrayVertexBuffer(bound->vao,1,0,0,sizeof(Uint));
    };
    for(const auto& group:groups){
        auto& m=*group.model;
        if(bound!=group.model){
            detach();
            bound=group.model;glBindVertexArray(m.vao);
            if(p.edgeIndexSlot)m.bindEdgeSource(p);
            // baseInstance indexes this integer attribute. No GL 4.6 draw-ID
            // extension or command-count readback is necessary.
            glVertexArrayVertexBuffer(m.vao,1,drawIDs,0,sizeof(Uint));
            glVertexArrayBindingDivisor(m.vao,1,1);
            glVertexArrayAttribIFormat(m.vao,4,1,GL_UNSIGNED_INT,0);
            glVertexArrayAttribBinding(m.vao,4,1);glEnableVertexArrayAttrib(m.vao,4);
            if(pass==Pass::Shade)p.set("uFloor",int(m.ground));
        }
        glFrontFace(group.mirrored?GL_CW:GL_CCW);
        m.bindMaterial(p,pass,group.material,vec3(1));
        auto offset=(start+group.first)*sizeof(DrawCommand);
        glMultiDrawElementsIndirect(GL_TRIANGLES,GL_UNSIGNED_INT,reinterpret_cast<const void*>(offset),
                                    GLsizei(group.count),sizeof(DrawCommand));
        if(glErrors){
            GLint bytes=0;glGetNamedBufferParameteriv(commands,GL_BUFFER_SIZE,&bytes);
            info("Failed indirect range: pass ",int(pass)," offset ",offset," count ",group.count,
                " bytes ",bytes," candidates ",records.size());
            checkGL("Indirect group issue");
        }
    }
    detach();
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER,0);
    glFrontFace(GL_CCW);glDisable(GL_CULL_FACE);
    return int(groups.size());
}
Visibility GeometryStream::inspect(vector<Uint>* result) const {
    Visibility stats;
    if(result)result->clear();
    if(!active||records.empty())return stats;
    stats.candidates=records.size();
    vector<Uint> flags(stats.candidates);
    glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
    glGetNamedBufferSubData(states,0,GLsizeiptr(flags.size()*sizeof(Uint)),flags.data());
    for(size_t i=0;i<flags.size();i++){
        switch(flags[i]){
        case 0:++stats.culled;break;
        case 1:++stats.emitted;stats.submittedTriangles+=records[i].draw.x/3;break;
        case 2:++stats.occluded;break;
        default:throw std::runtime_error("Invalid GPU draw state");
        }
    }
    if(result)*result=std::move(flags);
    return stats;
}
} // namespace atria
