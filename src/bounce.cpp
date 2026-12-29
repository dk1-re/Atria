#include "renderer.hpp"
#include <glm/gtc/packing.hpp>
#include <cstring>
namespace atria {
namespace {
// These records are allocated only for reflection rays. The any-hit shadow
// kernel remains independent of material albedo and interpolated normals.
struct alignas(16) Metadata {glm::uvec4 texcoord,normal;};
struct alignas(16) SurfaceInfo {vec4 baseMetal,emitRough;glm::uvec4 maps;};
static_assert(sizeof(Metadata)==32&&sizeof(SurfaceInfo)==48);

Uint octahedral(vec3 n){
    n/=std::max(1.e-12f,std::abs(n.x)+std::abs(n.y)+std::abs(n.z));
    vec2 v(n);
    if(n.z<0)v=(vec2(1)-glm::abs(vec2(v.y,v.x)))*vec2(v.x<0?-1:1,v.y<0?-1:1);
    return glm::packSnorm2x16(v);
}
struct AtlasBuilder {
    std::map<GLuint,Uint> layers;
    GLuint array;
    vector<uint8_t> original,resampled;
    static constexpr int edge=BounceResources::size;
    Uint append(GLuint input){
        if(!input)return 0xffffffffu;
        if(layers.contains(input))return layers.at(input);
        Uint layer=Uint(layers.size());
        int w=0,h=0,mip=0,format=0;
        glGetTextureLevelParameteriv(input,0,GL_TEXTURE_WIDTH,&w);
        glGetTextureLevelParameteriv(input,0,GL_TEXTURE_HEIGHT,&h);
        glGetTextureLevelParameteriv(input,0,GL_TEXTURE_INTERNAL_FORMAT,&format);
        while(std::max(w,h)>edge){
            int x=0,y=0;
            glGetTextureLevelParameteriv(input,mip+1,GL_TEXTURE_WIDTH,&x);
            glGetTextureLevelParameteriv(input,mip+1,GL_TEXTURE_HEIGHT,&y);
            if(!x||!y)break;
            w=x;h=y;++mip;
        }
        require(w>0&&h>0&&size_t(w)*h<67108864,"Invalid reflected texture");
        original.resize(size_t(w)*h*4);
        glGetTextureImage(input,mip,GL_RGBA,GL_UNSIGNED_BYTE,GLsizei(original.size()),original.data());
        resampled.resize(edge*edge*4);
        for(int y=0;y<edge;y++)for(int x=0;x<edge;x++){
            int sx=(2*x+1)*w/(2*edge),sy=(2*y+1)*h/(2*edge);
            std::memcpy(&resampled[(y*edge+x)*4],&original[(sy*w+sx)*4],4);
        }
        glTextureSubImage3D(array,0,0,0,layer,edge,edge,1,GL_RGBA,GL_UNSIGNED_BYTE,resampled.data());
        if(format==GL_SRGB8_ALPHA8||format==GL_SRGB8)layer|=0x80000000u;
        layers.emplace(input,layer);return layer;
    }
};
template<typename T>vector<T> data(GLuint bufferId){
    GLint64 bytes=0;
    glGetNamedBufferParameteri64v(bufferId,GL_BUFFER_SIZE,&bytes);
    require(bytes>0&&bytes%sizeof(T)==0&&bytes<(1ll<<30),"Invalid reflection mesh");
    vector<T> values(size_t(bytes)/sizeof(T));
    glGetNamedBufferSubData(bufferId,0,bytes,values.data());return values;
}
}
void BounceResources::build(const RayWorld& w){
    GLint maxLayers=0;
    glGetIntegerv(GL_MAX_ARRAY_TEXTURE_LAYERS,&maxLayers);
    std::map<GLuint,bool> maps;
    for(auto& [model,tree]:w.ranges)for(auto& m:model->materials)if(!m.transparent())
        for(GLuint id:{m.base,m.emissive,m.mr})if(id)maps[id]=true;
    const size_t layers=std::max(size_t(1),maps.size());
    require(layers<=size_t(maxLayers)&&layers<=512,"Reflection texture array too large");
    glCreateTextures(GL_TEXTURE_2D_ARRAY,1,&atlas.id);
    glTextureStorage3D(atlas,9,GL_RGBA8,size,size,GLsizei(layers));
    atlas.storage(texturePayload(GL_RGBA8,size,size,int(layers),9));
    glTextureParameteri(atlas,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
    glTextureParameteri(atlas,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTextureParameteri(atlas,GL_TEXTURE_WRAP_S,GL_REPEAT);
    glTextureParameteri(atlas,GL_TEXTURE_WRAP_T,GL_REPEAT);
    AtlasBuilder builder;builder.array=atlas.id;
    vector<Metadata> entries(std::max(size_t(1),w.triangles.size()));
    vector<SurfaceInfo> props;
    for(auto& [model,tree]:w.ranges){
        if(tree.begin==tree.end)continue;
        auto vertices=data<Vertex>(model->vertices);
        auto indices=data<Uint>(model->elements);
        vector<Uint> slots(model->triangles,0);
        std::map<Uint,Uint> materialIDs;
        for(auto& batch:model->batches){
            auto& m=model->materials.at(batch.mat);
            if(m.transparent())continue;
            if(!materialIDs.contains(batch.mat)){
                materialIDs[batch.mat]=Uint(props.size());
                props.push_back({vec4(vec3(m.color),m.metal),vec4(m.emit,m.rough),
                                {builder.append(m.base),builder.append(m.emissive),builder.append(m.mr),0}});
            }
            std::fill_n(slots.begin()+batch.first/3,batch.count/3,materialIDs.at(batch.mat));
        }
        for(Uint i=tree.begin;i<tree.end;i++){
            auto& node=w.bottomNodes[i];
            if(node.low.w<0)continue;
            for(int j=0;j<int(node.high.w);j++){
                size_t at=size_t(node.low.w)+j;
                size_t index=size_t(w.triangles.at(at).p.w);
                auto& meta=entries[at];
                for(int k=0;k<3;++k){
                    const auto& v=vertices.at(indices.at(3*index+k));
                    meta.texcoord[k]=glm::packHalf2x16(glm::clamp(v.uv,vec2(-65504),vec2(65504)));
                    meta.normal[k]=octahedral(v.n);
                }
                meta.texcoord.w=slots.at(index);meta.normal.w=0;
            }
        }
    }
    if(props.empty())props.emplace_back();
    if(!maps.empty())glGenerateTextureMipmap(atlas);
    buffer(surface,sizeof(Metadata)*entries.size(),entries.data(),GL_STATIC_DRAW);
    buffer(materials,sizeof(SurfaceInfo)*props.size(),props.data(),GL_STATIC_DRAW);
    bytes=layers*size*size*4*4/3+sizeof(Metadata)*entries.size()+sizeof(SurfaceInfo)*props.size();
    info("Reflected materials | ",props.size()," surfaces | ",maps.size()," texture layers | ",bytes," bytes");
    checkGL("Reflection metadata");
}
void BounceResources::uploadTints(const vector<Placement>& items){
    vector<vec4> colors;
    for(auto& p:items)colors.emplace_back(p.tint,1.f);
    if(colors.empty())colors.emplace_back(1.f);
    updateBuffer(tints,sizeof(vec4)*colors.size(),colors.data(),GL_DYNAMIC_DRAW);
}
void BounceResources::bind()const{
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,5,surface);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,6,materials);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,7,tints);
    glBindTextureUnit(7,atlas);
}
void Renderer::traceReflection(const Settings& s){
    auto& a=rays;
    auto& p=pipe.traceBounce;
    auto& g=targets.buffers[int(s.packed)];
    auto& env=cache.environments.at(s.environment);
    bindCamera(p,frameCamera,targets.w,targets.h);
    p.set("uPacked",int(s.packed));p.set("uStride",a.stride);
    p.set("uSun",sun);p.set("uSunColor",sunColor);p.set("uSunVP",lightVP);
    p.set("uAmbient",s.ibl?s.ambient:0.f);p.set("uShadows",int(s.shadows));
    p.set("uIndirect",s.indirect);
    glBindTextureUnit(0,targets.hdr.depth);glBindTextureUnit(1,g.attributes[3]);
    glBindTextureUnit(3,targets.owner.color);glBindTextureUnit(4,g.attributes[0]);
    glBindTextureUnit(5,env.env);glBindTextureUnit(6,env.diffuse);glBindTextureUnit(8,sunShadow.depth);
    glBindTextureUnit(9,g.attributes[1]);glBindTextureUnit(10,g.attributes[2]);glBindTextureUnit(11,reflections.scene);
    a.world.bind(p);a.world.bounce->bind();
    glBindImageTexture(0,a.reflected,0,GL_FALSE,0,GL_WRITE_ONLY,GL_RGBA16F);
    glBindImageTexture(1,a.surfaceInfo,0,GL_FALSE,0,GL_WRITE_ONLY,GL_RGBA16F);
    p.use();glDispatchCompute((a.gridX+7)/8,(a.gridY+7)/8,1);
    glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT|GL_SHADER_IMAGE_ACCESS_BARRIER_BIT|GL_TEXTURE_UPDATE_BARRIER_BIT);
    timer.split(GpuBreak::Bounce);
    // No feedback during either pass. The alpha channel carries signed hit
    // distance at the centre and is never averaged with adjacent geometry.
    auto& gloss=pipe.traceGloss;
    glBindImageTexture(1,0,0,GL_FALSE,0,GL_WRITE_ONLY,GL_RGBA16F);
    bindCamera(gloss,frameCamera,targets.w,targets.h);
    gloss.set("uStride",a.stride);gloss.set("uPacked",int(s.packed));
    glBindTextureUnit(1,a.surfaceInfo);glBindTextureUnit(2,g.attributes[1]);
    // Shadow history has already been consumed. The *other* estimate will
    // be fully overwritten by next frame's visibility pass, so it is dead now.
    auto& scratch=s.useRays()?a.estimate[1-a.read]:a.glossScratch;
    for(int axis=0;axis<2;axis++){
        glBindTextureUnit(0,axis?scratch:a.reflected);
        glBindImageTexture(0,axis?a.reflected:scratch,0,GL_FALSE,0,GL_WRITE_ONLY,GL_RGBA16F);
        gloss.set("uAxis",axis);gloss.use();
        glDispatchCompute((a.gridX+7)/8,(a.gridY+7)/8,1);
        glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT|GL_SHADER_IMAGE_ACCESS_BARRIER_BIT|GL_TEXTURE_UPDATE_BARRIER_BIT);
    }
    timer.split(GpuBreak::Gloss);
    unbindTrace();
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,6,compact()?dispatchList.id:0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,7,compact()?lookup.id:0);
    checkGL("Ray-traced reflection");
}
} // namespace atria
