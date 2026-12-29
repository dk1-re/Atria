#include "model.hpp"
#include <cgltf.h>
#include <stb_image.h>
#include <cstdlib>
namespace atria {
namespace {
// cgltf supplies a decoded, model-relative buffer path. Use filesystem paths so
// non-ASCII Windows folders work, and keep external files inside assets/.
cgltf_result readBuffer(const cgltf_memory_options*,const cgltf_file_options*,
                        const char* path,cgltf_size* size,void** data) {
    try {
        auto file=assetPath(path);
        auto bytes=fs::file_size(file);
        if(*size>bytes)return cgltf_result_data_too_short;
        if(!*size)*size=static_cast<cgltf_size>(bytes);
        std::ifstream stream(file,std::ios::binary);
        auto buffer=std::make_unique<char[]>(*size);
        if(!stream.read(buffer.get(),static_cast<std::streamsize>(*size)))return cgltf_result_io_error;
        *data=buffer.release();
        return cgltf_result_success;
    } catch(...) {return cgltf_result_io_error;}
}
void freeBuffer(const cgltf_memory_options*,const cgltf_file_options*,void* data) {
    delete[] static_cast<char*>(data);
}
string imageBytes(const string& modelKey,const char* uri) {
    string name=uri;
    if(name.starts_with("data:")) {
        auto at=name.find(";base64,");
        require(at!=string::npos,"Expected a base64 image");
        string value=name.substr(at+8);
        require(value.size()>=4 && value.size()%4==0,"Invalid base64 size");
        auto length=value.size()/4*3-(value.back()=='=')-(value[value.size()-2]=='=');
        void* ptr=nullptr;
        cgltf_options options{};
        require(cgltf_load_buffer_base64(&options,length,value.c_str(),&ptr)==cgltf_result_success,
                "Cannot decode embedded image");
        std::unique_ptr<void,decltype(&std::free)> guard(ptr,std::free);
        return string(static_cast<char*>(ptr),length);
    }
    name.resize(cgltf_decode_uri(name.data()));
    return readFile(assetPath(utf8(pathFromUTF8(modelKey).parent_path()/pathFromUTF8(name))));
}
bool inDefaultScene(const cgltf_data& d,const cgltf_node& node) {
    if(!d.scenes_count)return true;
    auto* scene=d.scene?d.scene:d.scenes;
    auto* ancestor=&node;
    while(ancestor->parent)ancestor=ancestor->parent;
    for(size_t i=0;i<scene->nodes_count;++i) if(scene->nodes[i]==ancestor)return true;
    return false;
}
Texture upload(const stbi_uc* src, int bytes, bool srgb) {
    int w=0,h=0,n=0;
    stbi_uc* data=stbi_load_from_memory(src,bytes,&w,&h,&n,4);
    require(data!=nullptr,"Could not decode a glTF image");
    int levels=1+int(std::floor(std::log2(std::max(w,h))));
    Texture result=texture(GL_TEXTURE_2D,srgb?GL_SRGB8_ALPHA8:GL_RGBA8,w,h,levels);
    glTextureSubImage2D(result,0,0,0,w,h,GL_RGBA,GL_UNSIGNED_BYTE,data);
    stbi_image_free(data);
    glTextureParameteri(result,GL_TEXTURE_WRAP_S,GL_REPEAT);
    glTextureParameteri(result,GL_TEXTURE_WRAP_T,GL_REPEAT);
    if(GLAD_GL_EXT_texture_filter_anisotropic) glTextureParameterf(result,GL_TEXTURE_MAX_ANISOTROPY_EXT,4.f);
    glGenerateTextureMipmap(result);
    return result;
}
}
void Model::finish(Uint material, size_t first) {
    Batch b{first,GLsizei(indices.size()-first),material,vec3(1e20f),vec3(-1e20f)};
    for(size_t k=first;k<indices.size();++k) {
        vec3 p=verts.at(indices[k]).p;
        b.lo=glm::min(b.lo,p); b.hi=glm::max(b.hi,p);
    }
    bounds.lo=glm::min(bounds.lo,b.lo);bounds.hi=glm::max(bounds.hi,b.hi);
    batches.push_back(b);
}
void Model::addGltf(const string& key) {
    auto content=readFile(assetPath(key));
    cgltf_options opts{};
    opts.file.read=readBuffer;opts.file.release=freeBuffer;
    cgltf_data* doc=nullptr;
    require(cgltf_parse(&opts,content.data(),content.size(),&doc)==cgltf_result_success,"Invalid glTF");
    std::unique_ptr<cgltf_data,decltype(&cgltf_free)> guard(doc,cgltf_free);
    require(cgltf_load_buffers(&opts,doc,key.c_str())==cgltf_result_success,"Missing buffer for "+key);
    require(cgltf_validate(doc)==cgltf_result_success,"Invalid glTF: "+key);
    std::map<std::pair<const cgltf_image*,bool>,GLuint> cache;
    auto loadMap=[&](const cgltf_texture_view& v,bool srgb)->GLuint {
        if(!v.texture || !v.texture->image) return 0;
        auto im=v.texture->image;
        auto cacheKey=std::make_pair(im,srgb);
        if(cache.contains(cacheKey)) return cache[cacheKey];
        if(im->buffer_view) {
            auto bv=im->buffer_view;
            images.push_back(upload(cgltf_buffer_view_data(bv),int(bv->size),srgb));
        } else {
            require(im->uri,"Missing texture URI");
            string bytes=imageBytes(key,im->uri);
            images.push_back(upload(reinterpret_cast<const stbi_uc*>(bytes.data()),int(bytes.size()),srgb));
        }
        return cache[cacheKey]=images.back().id;
    };
    Uint baseMat=Uint(materials.size());
    for(size_t i=0;i<doc->materials_count;i++) {
        const auto& a=doc->materials[i];
        const auto& p=a.pbr_metallic_roughness;
        Material m;
        m.color=glm::make_vec4(p.base_color_factor);
        m.metal=p.metallic_factor; m.rough=p.roughness_factor;
        m.emit=glm::make_vec3(a.emissive_factor);
        m.base=loadMap(p.base_color_texture,true);
        m.mr=loadMap(p.metallic_roughness_texture,false);
        m.normal=loadMap(a.normal_texture,false);
        m.ao=loadMap(a.occlusion_texture,false);
        m.emissive=loadMap(a.emissive_texture,true);
        m.normalScale=a.normal_texture.scale;
        m.aoStrength=a.occlusion_texture.scale;
        m.cutoff=a.alpha_mode==cgltf_alpha_mode_mask?a.alpha_cutoff:-1.f;
        m.both=a.double_sided!=0;
        m.blend=a.alpha_mode==cgltf_alpha_mode_blend;
        m.glass=a.has_transmission?a.transmission.transmission_factor:0.f;
        materials.push_back(m);
    }
    materials.emplace_back();
    for(size_t k=0;k<doc->nodes_count;k++) {
        cgltf_node* node=&doc->nodes[k];
        if(!node->mesh || !inDefaultScene(*doc,*node)) continue;
        mat4 world(1);
        cgltf_node_transform_world(node,glm::value_ptr(world));
        float handedness=glm::determinant(mat3(world));
        if(std::abs(handedness)<1.e-20f)continue;
        const mat3 normalMatrix=glm::transpose(glm::inverse(mat3(world)));
        for(size_t j=0;j<node->mesh->primitives_count;j++) {
            const auto& mesh=node->mesh->primitives[j];
            if(mesh.type!=cgltf_primitive_type_triangles) continue;
            auto pos=cgltf_find_accessor(&mesh,cgltf_attribute_type_position,0);
            auto nor=cgltf_find_accessor(&mesh,cgltf_attribute_type_normal,0);
            auto tan=cgltf_find_accessor(&mesh,cgltf_attribute_type_tangent,0);
            auto uv=cgltf_find_accessor(&mesh,cgltf_attribute_type_texcoord,0);
            require(pos!=nullptr,"Mesh without positions");
            require(!nor||nor->count==pos->count,"Invalid normal attribute size");
            Uint base=Uint(verts.size());
            for(size_t i=0;i<pos->count;i++) {
                Vertex a{{},{},{1,0,0,1},{}};
                cgltf_accessor_read_float(pos,i,&a.p.x,3);
                if(nor)cgltf_accessor_read_float(nor,i,&a.n.x,3);
                if(tan) cgltf_accessor_read_float(tan,i,&a.t.x,4);
                if(uv) cgltf_accessor_read_float(uv,i,&a.uv.x,2);
                a.p=vec3(world*vec4(a.p,1));
                if(nor)a.n=glm::normalize(normalMatrix*a.n);
                a.t=vec4(glm::normalize(mat3(world)*vec3(a.t)),a.t.w*(handedness<0?-1.f:1.f));
                verts.push_back(a);
            }
            size_t first=indices.size(),count=mesh.indices?mesh.indices->count:pos->count;
            require(count%3==0,"Unaligned triangle count");
            for(size_t i=0;i<count;++i) {
                auto at=mesh.indices?cgltf_accessor_read_index(mesh.indices,i):i;
                require(at<pos->count,"glTF index outside vertex range");
                indices.push_back(base+Uint(at));
            }
            for(size_t i=first;i<indices.size();i+=3) {
                if(handedness<0)std::swap(indices[i+1],indices[i+2]);
                if(nor)continue;
                auto& v0=verts[indices[i]];auto& v1=verts[indices[i+1]];auto& v2=verts[indices[i+2]];
                vec3 n=glm::cross(v1.p-v0.p,v2.p-v0.p);
                v0.n+=n;v1.n+=n;v2.n+=n;
            }
            if(!nor) for(size_t i=base;i<verts.size();++i) {
                auto& n=verts[i].n;
                n=glm::dot(n,n)>1.e-18f?glm::normalize(n):vec3(0,1,0);
            }
            finish(baseMat+Uint(mesh.material?mesh.material-doc->materials:doc->materials_count),first);
        }
    }
}
void Model::addGround(float size) {
    float y=-.004f;
    Uint b=Uint(verts.size());
    auto corner=[&](float x,float z) {
        verts.push_back({{x,y,z},{0,1,0},{1,0,0,1},{x,z}});
    };
    corner(-size,-size);corner(-size,size);corner(size,size);corner(size,-size);
    size_t first=indices.size();
    indices.insert(indices.end(),{b,b+1,b+2,b,b+2,b+3});
    Material floor; floor.color={.038f,.048f,.065f,1};floor.rough=.64f;floor.metal=.15f;
    materials.push_back(floor);finish(Uint(materials.size()-1),first);
}
void Model::addSphere(vec3 center,float radius,const Material& m) {
    Uint base=Uint(verts.size()); size_t first=indices.size();
    constexpr int rows=36,cols=64;
    for(int y=0;y<=rows;y++) for(int x=0;x<=cols;x++) {
        float u=float(x)/cols,v=float(y)/rows;
        float theta=v*glm::pi<float>(), phi=u*glm::two_pi<float>();
        vec3 n(std::sin(theta)*std::cos(phi),std::cos(theta),std::sin(theta)*std::sin(phi));
        verts.push_back({center+n*radius,n,{-std::sin(phi),0,std::cos(phi),1},{u,v}});
        if(y<rows&&x<cols) {
            Uint a=base+y*(cols+1)+x,b=a+cols+1;
            indices.insert(indices.end(),{a,a+1,b,a+1,b+1,b});
        }
    }
    materials.push_back(m);finish(Uint(materials.size()-1),first);
}
void Model::load(const string& geometry) {
    if(geometry=="builtin:ground"||geometry=="builtin:polished") {
        ground=true;addGround(55);
        if(geometry=="builtin:polished"){
            auto& m=materials.back();m.rough=.135f;m.metal=.72f;
            m.color={.075f,.085f,.1f,1};
        }
    } else if(geometry=="builtin:avenue") {
        addAvenue();
    } else if(geometry=="builtin:building") {
        addBuilding();
    } else if(geometry=="builtin:gallery") {
        addGallery();
    } else if(geometry=="builtin:orbit"||geometry=="builtin:knot") {
        addOrbit(geometry=="builtin:knot");
    } else if(geometry=="builtin:pedestal") {
        addPedestal();
    } else if(geometry=="builtin:spheres") {
        std::array<vec3,5> colors={vec3(.88f,.27f,.09f),vec3(.92f,.61f,.21f),vec3(.82f,.85f,.9f),
                                  vec3(.028f,.24f,.31f),vec3(.39f,.025f,.014f)};
        for(int y=0;y<5;y++) for(int x=0;x<7;x++) {
            Material m; m.color=vec4(colors[y],1);
            m.metal=y<3?1.f:0.f; m.rough=.065f+x*.149f;
            addSphere({(x-3)*.92f,.411f,(y-2)*.97f},.41f,m);
        }
    } else {
        addGltf(geometry);
    }
    triangles=indices.size()/3;
    require(triangles>0,"Empty scene");
    info(geometry,": ",verts.size()," vertices, ",triangles," triangles, ",images.size()," maps");
    buffer(vertices,verts.size()*sizeof(Vertex),verts.data(),GL_STATIC_DRAW);
    buffer(elements,indices.size()*sizeof(Uint),indices.data(),GL_STATIC_DRAW);
    glCreateVertexArrays(1,&vao.id);
    glVertexArrayVertexBuffer(vao,0,vertices,0,sizeof(Vertex));
    glVertexArrayElementBuffer(vao,elements);
    auto attribute=[&](GLuint i,int n,GLuint offset) {
        glEnableVertexArrayAttrib(vao,i);
        glVertexArrayAttribFormat(vao,i,n,GL_FLOAT,GL_FALSE,offset);
        glVertexArrayAttribBinding(vao,i,0);
    };
    attribute(0,3,offsetof(Vertex,p));attribute(1,3,offsetof(Vertex,n));
    attribute(2,4,offsetof(Vertex,t));attribute(3,2,offsetof(Vertex,uv));
    vector<Vertex>().swap(verts);vector<Uint>().swap(indices);
    std::stable_sort(batches.begin(),batches.end(),[](const auto& a,const auto& b){return a.mat<b.mat;});
    checkGL("Geometry upload");
}

void Model::addPedestal() {
    // Lathed, bevelled display base. Unit height, unit diameter at its widest.
    Material slate,brass,light,top;
    slate.color={.037f,.055f,.078f,1};slate.metal=.58f;slate.rough=.31f;
    brass.color={.76f,.43f,.17f,1};brass.metal=.97f;brass.rough=.27f;
    light=brass;light.emit={3.4f,1.34f,.42f};
    top=slate;top.color={.085f,.095f,.104f,1};top.rough=.56f;
    materials={slate,brass,light,top};
    auto band=[&](float r,float y,float r2,float y2,Uint mat) {
        constexpr Uint segments=96;
        size_t first=indices.size();
        Uint start=Uint(verts.size());
        for(Uint i=0;i<=segments;++i) {
            float u=float(i)/segments,angle=glm::two_pi<float>()*u;
            float x=std::sin(angle),z=std::cos(angle);
            vec3 normal=glm::normalize(vec3((y2-y)*x,r-r2,(y2-y)*z));
            vec4 tangent{z,0,-x,1};
            verts.push_back({{r*x,y,r*z},normal,tangent,{u,0}});
            verts.push_back({{r2*x,y2,r2*z},normal,tangent,{u,1}});
            if(i==segments)continue;
            Uint a=start+i*2;
            if(r>0)indices.insert(indices.end(),{a,a+2,a+1});
            if(r2>0)indices.insert(indices.end(),{a+1,a+2,a+3});
        }
        finish(mat,first);
    };
    band(0,0,.457f,0,0);band(.457f,0,.50f,.047f,0);
    band(.50f,.047f,.50f,.081f,1);band(.50f,.081f,.474f,.109f,1);
    band(.474f,.109f,.455f,.109f,0);band(.455f,.109f,.455f,.82f,0);
    band(.455f,.82f,.455f,.834f,1);band(.455f,.834f,.455f,.91f,0);
    band(.455f,.91f,.48f,.932f,0);band(.48f,.932f,.48f,.952f,2);
    band(.48f,.952f,.48f,.98f,0);band(.48f,.98f,.466f,1,1);
    band(.466f,1,0,1,3);
}
Box Box::world(const mat4& transform) const {
    // Exact enclosure of a transformed local AABB, including negative scale.
    vec3 center=vec3(transform*vec4((lo+hi)*.5f,1));
    vec3 r=(hi-lo)*.5f;
    vec3 extent=glm::abs(vec3(transform[0]))*r.x+glm::abs(vec3(transform[1]))*r.y+
                glm::abs(vec3(transform[2]))*r.z;
    return {center-extent,center+extent};
}
bool Box::touches(vec4 sphere) const {
    vec3 delta=vec3(sphere)-glm::clamp(vec3(sphere),lo,hi);
    return glm::dot(delta,delta)<=sphere.w*sphere.w+.0001f;
}
Placement::Placement(const Instance& src,const Model& geometry,float time) {
    model=&geometry;
    transform=src.transform(time);
    normal=glm::transpose(glm::inverse(mat3(transform)));
    mirrored=glm::determinant(mat3(transform))<0;
    bounds=model->bounds.world(transform);
    castsShadow=src.castsShadow;tint=src.tint;
}
void Model::bindEdgeSource(const Program& shader) const {
    // Slot 6 holds the compact dispatch queue during culling only.
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,6,vertices);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER,shader.edgeIndexSlot,elements);
}
void Model::bindMaterial(const Program& prog,Pass pass,Uint material,vec3 tint) const {
    const auto& m=materials[material];
    if(m.both||pass==Pass::Shadow)glDisable(GL_CULL_FACE);else glEnable(GL_CULL_FACE);
    prog.set("uCutoff",m.cutoff);
    glBindTextureUnit(0,m.base);
    if(pass==Pass::Shade||pass==Pass::Glass) {
        glBindTextureUnit(1,m.mr);glBindTextureUnit(2,m.normal);
        glBindTextureUnit(3,m.ao);glBindTextureUnit(4,m.emissive);
        prog.set("uBase",m.color*vec4(tint,1));prog.set("uEmit",m.emit*tint);
        prog.set("uFactors",vec4(m.metal,m.rough,m.normalScale,m.aoStrength));
        prog.set("uMaps",(m.base?1:0)|(m.mr?2:0)|(m.normal?4:0)|(m.ao?8:0)|(m.emissive?16:0));
        prog.set("uGlass",m.glass);prog.set("uBlend",int(m.blend));
    } else {
        prog.set("uHasBase",int(m.base!=0));prog.set("uBaseAlpha",m.color.a);
    }
}
int Model::draw(const Program& prog,Pass pass,const mat4& vp,const Placement& item,const Batch* single) const {
    // Transform the six frustum planes into model space. The batch boxes and
    // vertex buffers stay immutable, even for moving or mirrored instances.
    Frustum frustum(vp*item.transform);
    glBindVertexArray(vao);
    prog.set("uModel",item.transform);
    if(prog.edgeIndexSlot) {
        bindEdgeSource(prog);
        glProgramUniform1ui(prog.obj,prog.loc("uInstanceBase"),item.firstTriangle);
    }
    if(pass==Pass::Shade||pass==Pass::Glass) {
        prog.set("uNormalMatrix",item.normal);
        prog.set("uOrientation",item.mirrored?-1.f:1.f);
        prog.set("uFloor",int(ground));
        prog.set("uFloorCenter",vec3(item.transform[3]));
    }
    if(item.mirrored)glFrontFace(GL_CW);
    Uint last=~0u;int calls=0;
    auto emit=[&](const Batch& batch) {
        const auto& m=materials[batch.mat];
        if(m.transparent()!=(pass==Pass::Glass)||!frustum.sees(batch))return;
        if(batch.mat!=last) {
            last=batch.mat;
            bindMaterial(prog,pass,batch.mat,item.tint);
        }
        if(pass==Pass::Depth||pass==Pass::Shade)
            glProgramUniform1ui(prog.obj,prog.loc("uFirstTriangle"),item.firstTriangle+Uint(batch.first/3));
        glDrawElements(GL_TRIANGLES,batch.count,GL_UNSIGNED_INT,reinterpret_cast<const void*>(batch.first*sizeof(Uint)));
        ++calls;
    };
    if(single)emit(*single);
    else for(const auto& batch:batches)emit(batch);
    if(item.mirrored)glFrontFace(GL_CCW);
    glDisable(GL_CULL_FACE);
    return calls;
}
} // namespace atria
