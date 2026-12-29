#include "tracing.hpp"
namespace atria {
namespace {
void expand(Box& b,vec3 v){
    b.lo=glm::min(b.lo,v);b.hi=glm::max(b.hi,v);
}
void expand(Box& b,const Box& v){
    b.lo=glm::min(b.lo,v.lo);b.hi=glm::max(b.hi,v.hi);
}
float area(const Box& b){
    vec3 extent=glm::max(b.hi-b.lo,vec3(0));
    return extent.x*extent.y+extent.y*extent.z+extent.z*extent.x;
}
struct Entry{Box bounds;vec3 middle;Uint index;};
struct Bin{Box bounds;int count=0;};
// Twelve-bin surface-area split. Bound the depth and take an equal-count
// fallback on coincident centroids. No GPU stack depth limit is required.
template<typename T>struct Builder {
    vector<Entry>& order;
    const vector<T>& records;
    vector<T>& out;
    vector<TraceNode>& nodes;
    size_t maxLeaf;
    void build(size_t begin,size_t end,int depth=0){
        const size_t count=end-begin;
        Box bounds,center;
        for(size_t i=begin;i<end;++i){expand(bounds,order[i].bounds);expand(center,order[i].middle);}
        const auto id=nodes.size();
        vec3 pad=glm::max(glm::max(glm::abs(bounds.lo),glm::abs(bounds.hi))*1.e-6f,vec3(1.e-5f));
        nodes.push_back({vec4(bounds.lo-pad,-1),vec4(bounds.hi+pad,0)});
        if(count<=maxLeaf){
            nodes[id].low.w=float(out.size());
            nodes[id].high.w=float(count);
            for(size_t i=begin;i<end;++i)out.push_back(records[order[i].index]);
            return;
        }
        constexpr int n=12;
        vec3 delta=center.hi-center.lo;
        auto binOf=[&](const Entry& item,int axis){
            float u=(item.middle[axis]-center.lo[axis])/delta[axis];
            return std::clamp(int(u*n),0,n-1);
        };
        int bestAxis=-1,cut=0;
        float best=1.e35f;
        if(depth<36)for(int axis=0;axis<3;++axis){
            if(delta[axis]<1.e-7f)continue;
            Bin bins[n];
            for(size_t i=begin;i<end;++i){
                Bin& bin=bins[binOf(order[i],axis)];
                ++bin.count;expand(bin.bounds,order[i].bounds);
            }
            Box right,left;int nr=0,nl=0;
            float costs[n-1]{};
            for(int k=n-1;k>0;--k){
                expand(right,bins[k].bounds);nr+=bins[k].count;
                costs[k-1]=area(right)*nr;
            }
            for(int k=0;k<n-1;++k){
                expand(left,bins[k].bounds);nl+=bins[k].count;
                float score=area(left)*nl+costs[k];
                if(nl&&size_t(nl)<count&&score<best){best=score;bestAxis=axis;cut=k;}
            }
        }
        size_t mid=begin;
        if(bestAxis>=0){
            auto split=std::partition(order.begin()+begin,order.begin()+end,
                [&](const Entry& a){return binOf(a,bestAxis)<=cut;});
            mid=size_t(split-order.begin());
        }
        if(mid==begin||mid==end)mid=begin+count/2;
        build(begin,mid,depth+1);build(mid,end,depth+1);
        nodes[id].high.w=float(nodes.size());
    }
};

template<typename T>vector<T> downloadGeometry(GLuint bufferName){
    GLint64 size=0;glGetNamedBufferParameteri64v(bufferName,GL_BUFFER_SIZE,&size);
    require(size>0&&size%sizeof(T)==0&&size<1024ll*1024*1024,"Invalid ray geometry buffer");
    vector<T> data(size_t(size)/sizeof(T));
    glGetNamedBufferSubData(bufferName,0,size,data.data());return data;
}
template<class T>void upload(Buffer& target,const vector<T>& v,GLenum usage=GL_STATIC_DRAW){
    GLint64 limit=0;glGetInteger64v(GL_MAX_SHADER_STORAGE_BLOCK_SIZE,&limit);
    require(v.size()<16777216&&v.size()*sizeof(T)<=size_t(limit),"Ray scene exceeds SSBO range");
    T zero{};
    updateBuffer(target,std::max(size_t(1),v.size())*sizeof(T),v.empty()?&zero:v.data(),usage);
}
int opacityLayer(RayWorld& w,GLuint textureName,std::map<GLuint,int>& layers){
    auto p=layers.find(textureName);if(p!=layers.end())return p->second;
    constexpr int size=RayWorld::maskWidth;
    GLint width=0,height=0,limit=0,level=0;
    glGetIntegerv(GL_MAX_ARRAY_TEXTURE_LAYERS,&limit);
    require(layers.size()<size_t(limit)&&layers.size()<256,"Too many ray cutout materials");
    glGetTextureLevelParameteriv(textureName,0,GL_TEXTURE_WIDTH,&width);
    glGetTextureLevelParameteriv(textureName,0,GL_TEXTURE_HEIGHT,&height);
    // Take the closest available mip, then resample its alpha at texel centres.
    while(std::max(width,height)>size){
        int hi=0,wi=0;
        glGetTextureLevelParameteriv(textureName,level+1,GL_TEXTURE_WIDTH,&wi);
        glGetTextureLevelParameteriv(textureName,level+1,GL_TEXTURE_HEIGHT,&hi);
        if(!wi||!hi)break;
        width=wi;height=hi;++level;
    }
    require(width>0&&height>0&&size_t(width)*height<=67108864,"Bad opacity dimensions");
    vector<uint8_t> pixels(size_t(width)*height*4);
    glGetTextureImage(textureName,level,GL_RGBA,GL_UNSIGNED_BYTE,GLsizei(pixels.size()),pixels.data());
    int layer=int(layers.size());layers.emplace(textureName,layer);
    w.alpha.resize(size_t(layer+1)*size*size);
    for(int y=0;y<size;++y)for(int x=0;x<size;++x){
        int sx=(2*x+1)*width/(2*size),sy=(2*y+1)*height/(2*size);
        w.alpha[(size_t(layer)*size+y)*size+x]=pixels[(size_t(sy)*width+sx)*4+3];
    }
    return layer;
}
void buildMesh(RayWorld& w,const Model& model,std::map<GLuint,int>& layers){
    const auto verts=downloadGeometry<Vertex>(model.vertices);
    const auto ids=downloadGeometry<Uint>(model.elements);
    vector<TraceTriangle> local;
    vector<Entry> order;
    local.reserve(model.triangles);order.reserve(model.triangles);
    for(const Batch& b:model.batches){
        const auto& m=model.materials.at(b.mat);
        if(m.transparent()||m.color.a<m.cutoff)continue;
        int layer=-1;
        if(m.base&&m.cutoff>0.f)layer=opacityLayer(w,m.base,layers);
        for(size_t j=b.first;j<b.first+b.count;j+=3){
            const auto& a=verts.at(ids.at(j));const auto& u=verts.at(ids.at(j+1));const auto& v=verts.at(ids.at(j+2));
            auto e1=u.p-a.p,e2=v.p-a.p;
            auto n=glm::cross(e1,e2);
            if(glm::dot(n,n)<1.e-24f)continue;
            int cut=-1;
            if(layer>=0){
                cut=int(w.cutouts.size());
                w.cutouts.push_back({vec4(a.uv,u.uv),vec4(v.uv,float(layer),m.cutoff/m.color.a)});
            }
            Box box;expand(box,a.p);expand(box,u.p);expand(box,v.p);
            order.push_back({box,(a.p+u.p+v.p)/3.f,Uint(local.size())});
            local.push_back({vec4(a.p,float(j/3)),vec4(e1,float(cut)),vec4(e2,0)});
        }
    }
    Uint begin=Uint(w.bottomNodes.size());
    // On a packet of incoherent rays a single 4-triangle leaf can force
    // three extra trips through the triangle loop for the entire SIMD group.
    const size_t leaf=w.reference?4u:2u;
    if(!local.empty())Builder<TraceTriangle>{order,local,w.triangles,w.bottomNodes,leaf}.build(0,local.size());
    w.ranges.emplace(&model,RayWorld::Tree{begin,Uint(w.bottomNodes.size())});
}
bool cutoutHit(const RayWorld& w,const TraceCutout& cut,float b,float c){
    constexpr int size=RayWorld::maskWidth;
    auto uv=vec2(cut.uv01)*(1.f-b-c)+vec2(cut.uv01.z,cut.uv01.w)*b+vec2(cut.uv2LayerCutoff)*c;
    auto pos=glm::fract(uv)*float(size)-.5f;
    auto base=ivec2(glm::floor(pos));auto f=glm::fract(pos);
    auto byte=[&](int x,int y){
        int i=(base.x+x+size)%size,j=(base.y+y+size)%size;
        return float(w.alpha[(int(cut.uv2LayerCutoff.z)*size+j)*size+i])/255.f;
    };
    return glm::mix(glm::mix(byte(0,0),byte(1,0),f.x),glm::mix(byte(0,1),byte(1,1),f.x),f.y)>=cut.uv2LayerCutoff.w;
}
}
bool RayWorld::update(const vector<Placement>& items,bool includeReflectors){
    vector<Source> now;
    vector<Stamp> poses;
    now.reserve(items.size());poses.reserve(items.size());
    for(const auto& p:items){
        now.push_back({p.model,p.model->vertices.id,p.model->elements.id,p.castsShadow});
        poses.push_back({p.transform,p.firstTriangle,p.tint});
    }
    bool rebuilt=!bottom.id||sources!=now||bool(bounce)!=includeReflectors;
    if(rebuilt){
        const auto start=std::chrono::steady_clock::now();
        sources.clear();ranges.clear();triangles.clear();cutouts.clear();alpha.clear();bottomNodes.clear();
        std::map<GLuint,int> layers;
        for(const auto& p:items)if((p.castsShadow||includeReflectors)&&!ranges.contains(p.model))buildMesh(*this,*p.model,layers);
        upload(bottom,bottomNodes);upload(geometry,triangles);upload(mask,cutouts);
        opacity.reset();glCreateTextures(GL_TEXTURE_2D_ARRAY,1,&opacity.id);
        glTextureStorage3D(opacity,1,GL_R8,maskWidth,maskWidth,std::max(1,int(layers.size())));
        opacity.storage(texturePayload(GL_R8,maskWidth,maskWidth,std::max(1,int(layers.size()))));
        if(!alpha.empty())glTextureSubImage3D(opacity,0,0,0,0,maskWidth,maskWidth,int(layers.size()),GL_RED,GL_UNSIGNED_BYTE,alpha.data());
        glTextureParameteri(opacity,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glTextureParameteri(opacity,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTextureParameteri(opacity,GL_TEXTURE_WRAP_S,GL_REPEAT);
        glTextureParameteri(opacity,GL_TEXTURE_WRAP_T,GL_REPEAT);
        bounce.reset();
        if(includeReflectors){
            auto data=std::make_unique<BounceResources>();data->build(*this);
            bounce=std::move(data);
        }
        checkGL("Build mesh BVHs");
        sources=std::move(now);++builds;
        info("Ray acceleration | ",ranges.size()," meshes | ",triangles.size()," triangles | ",bottomNodes.size(),
             " nodes | cutout maps ",layers.size()," | ",std::chrono::duration<double,std::milli>(
             std::chrono::steady_clock::now()-start).count()," ms cold build");
    }
    if(!rebuilt&&poses==transforms)return false;
    topNodes.clear();instances.clear();
    vector<Entry> order;vector<TraceInstance> local;
    for(size_t i=0;i<items.size();++i){
        const auto& p=items[i];if(!p.castsShadow&&!includeReflectors)continue;
        Tree tree=ranges.at(p.model);if(tree.begin==tree.end)continue;
        order.push_back({p.bounds,(p.bounds.lo+p.bounds.hi)*.5f,Uint(local.size())});
        local.push_back({glm::inverse(p.transform),{tree.begin,tree.end,p.firstTriangle,Uint(i)|(p.castsShadow?0u:0x80000000u)}});
    }
    if(!local.empty())Builder<TraceInstance>{order,local,instances,topNodes,1}.build(0,order.size());
    upload(top,topNodes,GL_DYNAMIC_DRAW);upload(placement,instances,GL_DYNAMIC_DRAW);
    if(bounce&&(rebuilt||transforms.size()!=poses.size()||
        !std::equal(poses.begin(),poses.end(),transforms.begin(),[](auto& a,auto& b){return a.tint==b.tint;})))
        bounce->uploadTints(items);
    transforms=std::move(poses);++updates;
    bytes=(topNodes.size()+bottomNodes.size())*sizeof(TraceNode)+triangles.size()*sizeof(TraceTriangle)+
          instances.size()*sizeof(TraceInstance)+cutouts.size()*sizeof(TraceCutout)+std::max(alpha.size(),size_t(maskWidth*maskWidth));
    if(bounce)bytes+=bounce->bytes+items.size()*sizeof(vec4);
    checkGL("Build instance BVH");return true;
}
void RayWorld::bind(const Program& shader)const{
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,0,top);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,1,bottom);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,2,geometry);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,3,placement);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,4,mask);
    glBindTextureUnit(2,opacity);shader.set("uTopCount",int(topNodes.size()));
}
// Deliberately skip every box test and all skip links. This independent CPU
// oracle catches bad sorting, missing leaves and unnormalised object rays.
bool RayWorld::bruteForce(vec3 origin,vec3 direction,float limit,Uint owner,float* nearest)const{
    if(nearest)*nearest=-1;
    for(auto& instance:instances){
        if(!nearest&&(instance.range.w&0x80000000u))continue;
        vec3 o=vec3(instance.inverse*vec4(origin,1)),d=vec3(instance.inverse*vec4(direction,0));
        for(Uint j=instance.range.x;j<instance.range.y;++j){
            auto& node=bottomNodes[j];if(node.low.w<0)continue;
            for(int i=0;i<int(node.high.w);++i){
                auto& t=triangles[int(node.low.w)+i];
                if(owner&&owner==instance.range.z+Uint(t.p.w))continue;
                vec3 e1(t.u),e2(t.v),p=glm::cross(d,e2);
                float det=glm::dot(e1,p);if(std::abs(det)<1.e-10f)continue;
                vec3 v=o-vec3(t.p),q=glm::cross(v,e1);
                float b=glm::dot(v,p)/det,c=glm::dot(d,q)/det,r=glm::dot(e2,q)/det;
                if(b<0||c<0||b+c>1||r<=.00005f||r>=limit)continue;
                if(t.u.w<0||cutoutHit(*this,cutouts[int(t.u.w)],b,c)){
                    if(!nearest)return true;
                    limit=r;*nearest=r;
                }
            }
        }
    }
    return nearest&&*nearest>0;
}
} // namespace atria
