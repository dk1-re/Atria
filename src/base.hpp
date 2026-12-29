#pragma once
#include <glad/gl.h>
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <map>
#include <memory>
#include <numeric>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace atria {
namespace fs = std::filesystem;
using glm::vec2;
using glm::vec3;
using glm::vec4;
using glm::ivec2;
using glm::ivec3;
using glm::mat3;
using glm::mat4;
using Uint = std::uint32_t;
using std::string;
using std::vector;
inline std::ofstream logFile;
inline fs::path root;
inline int glErrors = 0;
template<class... Ts> void info(const Ts&... parts) {
    (logFile << ... << parts) << std::endl;
}
inline void require(bool ok, const string& why) { if (!ok) throw std::runtime_error(why); }
string utf8(const fs::path& path);
inline string readFile(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    require(in.good(), "Cannot read " + utf8(path.filename()));
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
inline string fixed(double v, int n=2) {
    std::ostringstream s; s << std::fixed << std::setprecision(n) << v; return s.str();
}
inline void checkGL(const string& stage) {
    GLenum e=glGetError();
    require(!e, stage+" GL error "+std::to_string(e));
}

// Count Atria-owned GL storage from its creation until the owning name is
// released. Payload is logical texels / buffer capacity, not driver residency.
// Moves transfer ownership and must never change the counters.
struct AllocationStats {
    size_t textureBytes=0,bufferBytes=0,peak=0;
    size_t textureStores=0,bufferStores=0,bufferUpdates=0;
    size_t total()const{return textureBytes+bufferBytes;}
    void replace(bool tex,size_t before,size_t after){
        (tex?textureBytes:bufferBytes)+=after;
        (tex?textureBytes:bufferBytes)-=before;
        if(after)++(tex?textureStores:bufferStores);
        peak=std::max(peak,total());
    }
};
inline AllocationStats gpuStorage;
inline size_t texturePayload(GLenum format,int width,int height,int layers=1,int levels=1,int samples=1){
    size_t n=0;
    switch(format){
        case GL_R8:case GL_STENCIL_INDEX8:n=1;break;
        case GL_R16F:case GL_RG8:n=2;break;
        case GL_RGB8:case GL_SRGB8:case GL_DEPTH_COMPONENT24:n=3;break;
        case GL_RGBA8:case GL_SRGB8_ALPHA8:case GL_RGBA8_SNORM:case GL_R11F_G11F_B10F:
        case GL_RGB10_A2:case GL_DEPTH24_STENCIL8:case GL_RG16F:case GL_RG16:
        case GL_R32F:case GL_R32UI:n=4;break;
        case GL_RGB16F:n=6;break;
        case GL_RGBA16F:case GL_RG32F:case GL_RGBA16:n=8;break;
        case GL_RGBA32F:n=16;break;
        default:throw std::runtime_error("Untracked storage format "+std::to_string(format));
    }
    size_t bytes=0;
    for(int i=0;i<levels;++i){
        bytes+=size_t(width)*height*layers*samples*n;
        width=std::max(1,width/2);height=std::max(1,height/2);
    }
    return bytes;
}

// Own the GL name. Resources are destroyed before the window and context.
enum class Kind { Texture, Fbo, Buffer, Vao, Program, Query, Sampler };
template<Kind K> struct Handle {
    GLuint id = 0;
    size_t bytes=0;
    void storage(size_t next)noexcept{
        if constexpr(K==Kind::Buffer||K==Kind::Texture){
            gpuStorage.replace(K==Kind::Texture,bytes,next);bytes=next;
        }
    }
    Handle() = default;
    ~Handle() { reset(); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    Handle(Handle&& a) noexcept : id(std::exchange(a.id,0)),bytes(std::exchange(a.bytes,0)) {}
    Handle& operator=(Handle&& a) noexcept {
        if (this != &a) { reset(); id=std::exchange(a.id,0);bytes=std::exchange(a.bytes,0); }
        return *this;
    }
    void reset(GLuint n=0) {
        if(id) {
            storage(0);
            if constexpr(K==Kind::Texture) glDeleteTextures(1,&id);
            if constexpr(K==Kind::Fbo) glDeleteFramebuffers(1,&id);
            if constexpr(K==Kind::Buffer) glDeleteBuffers(1,&id);
            if constexpr(K==Kind::Vao) glDeleteVertexArrays(1,&id);
            if constexpr(K==Kind::Program) glDeleteProgram(id);
            if constexpr(K==Kind::Query) glDeleteQueries(1,&id);
            if constexpr(K==Kind::Sampler) glDeleteSamplers(1,&id);
        }
        id=n;
    }
    operator GLuint() const { return id; }
};
using Texture=Handle<Kind::Texture>;
using Buffer=Handle<Kind::Buffer>;
using Fbo=Handle<Kind::Fbo>;
using Vao=Handle<Kind::Vao>;
using Query=Handle<Kind::Query>;
using Sampler=Handle<Kind::Sampler>;
inline void buffer(Buffer& b, size_t size, const void* data=nullptr, GLenum usage=GL_DYNAMIC_DRAW) {
    if(!b.id) glCreateBuffers(1,&b.id);
    glNamedBufferData(b,GLsizeiptr(size),data,usage);
    b.storage(size);
}
inline Texture texture(GLenum target, GLenum format, int w, int h, int levels=1, int samples=1) {
    Texture t;
    glCreateTextures(target,1,&t.id);
    if(samples>1) {
        glTextureStorage2DMultisample(t,samples,format,w,h,GL_TRUE);
    } else {
        glTextureStorage2D(t,levels,format,w,h);
        glTextureParameteri(t,GL_TEXTURE_MIN_FILTER,levels>1?GL_LINEAR_MIPMAP_LINEAR:GL_LINEAR);
        glTextureParameteri(t,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTextureParameteri(t,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTextureParameteri(t,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        if(target==GL_TEXTURE_CUBE_MAP) glTextureParameteri(t,GL_TEXTURE_WRAP_R,GL_CLAMP_TO_EDGE);
    }
    t.storage(texturePayload(format,w,h,target==GL_TEXTURE_CUBE_MAP?6:1,levels,samples));
    return t;
}
// Preserve the store for small dynamic tables of identical shape. Buffer
// capacity is exact so legacy shaders using .length() keep their semantics.
inline void updateBuffer(Buffer& b,size_t size,const void* data,GLenum usage=GL_DYNAMIC_DRAW){
    if(b.id&&b.bytes==size&&size&&data){
        glNamedBufferSubData(b,0,GLsizeiptr(size),data);++gpuStorage.bufferUpdates;
    }else buffer(b,size,data,usage);
}
inline void attach(Fbo& f, GLuint color, GLuint depth=0, bool stencil=false) {
    if(!f.id) glCreateFramebuffers(1,&f.id);
    glNamedFramebufferTexture(f,GL_COLOR_ATTACHMENT0,color,0);
    glNamedFramebufferTexture(f,stencil?GL_DEPTH_STENCIL_ATTACHMENT:GL_DEPTH_ATTACHMENT,depth,0);
    glNamedFramebufferDrawBuffer(f,color?GL_COLOR_ATTACHMENT0:GL_NONE);
    glNamedFramebufferReadBuffer(f,color?GL_COLOR_ATTACHMENT0:GL_NONE);
    require(glCheckNamedFramebufferStatus(f,GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE,"Incomplete framebuffer");
}
struct Surface {
    Texture color,depth;
    Fbo fbo;
    int width=0,height=0;
    void init(int w,int h,GLenum format=GL_RGBA16F,bool z=false,int samples=1) {
        width=w; height=h;
        GLenum target=samples>1?GL_TEXTURE_2D_MULTISAMPLE:GL_TEXTURE_2D;
        if(format) color=texture(target,format,w,h,1,samples); else color.reset();
        if(z) {
            depth=texture(target,format?GL_DEPTH24_STENCIL8:GL_DEPTH_COMPONENT24,w,h,1,samples);
            if(samples==1) {
                glTextureParameteri(depth,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
                glTextureParameteri(depth,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
            }
        } else depth.reset();
        attach(fbo,color,depth,z && format!=0);
    }
    void bind() const { glBindFramebuffer(GL_FRAMEBUFFER,fbo); glViewport(0,0,width,height); }
};

struct Program {
    Handle<Kind::Program> obj;
    // Nonzero only for opaque programs that fetch mesh data at edges.
    GLuint edgeIndexSlot=0;
    mutable std::unordered_map<string,GLint> uniforms;
    void build(const string& a,const string& b="",const string& defines="");
    void use() const { glUseProgram(obj); }
    GLint loc(const char* n) const {
        auto [it,created]=uniforms.try_emplace(n);
        if(created) it->second=glGetUniformLocation(obj,n);
        return it->second;
    }
    void set(const char* n,int v) const {glProgramUniform1i(obj,loc(n),v);}
    void set(const char* n,float v) const {glProgramUniform1f(obj,loc(n),v);}
    void set(const char* n,vec2 v) const {glProgramUniform2fv(obj,loc(n),1,glm::value_ptr(v));}
    void set(const char* n,vec3 v) const {glProgramUniform3fv(obj,loc(n),1,glm::value_ptr(v));}
    void set(const char* n,vec4 v) const {glProgramUniform4fv(obj,loc(n),1,glm::value_ptr(v));}
    void set(const char* n,mat3 v) const {glProgramUniformMatrix3fv(obj,loc(n),1,GL_FALSE,glm::value_ptr(v));}
    void set(const char* n,mat4 v) const {glProgramUniformMatrix4fv(obj,loc(n),1,GL_FALSE,glm::value_ptr(v));}
};
inline constexpr int gridX=24,gridY=15,gridZ=36;
inline constexpr int clusters=gridX*gridY*gridZ, capacity=256, maxLights=2048;
inline constexpr int fineX=48,fineY=30,fineZ=64,fineCells=fineX*fineY*fineZ;
static_assert(clusters<65535&&capacity<65535&&maxLights<=2048&&fineZ==64);
inline constexpr float nearZ=.08f,farZ=64.f;
struct alignas(16) Light {
    vec4 sphere;   // World position and finite influence radius.
    vec4 energy;   // Linear intensity and optional shadow cube ID (-1 = none).
    vec4 view;     // View-space position and marker type.
};
static_assert(sizeof(Light)==48);
struct Camera {
    vec3 eye{8,1.5f,0}, look{0,2,0};
    float fov=60,nearClip=nearZ,farClip=farZ,firstSlice=0;
    bool validSlice(float split) const {
        return split==0||(split>nearClip&&split<farClip&&std::isfinite(split));
    }
    // An optional first band coalesces the very-near cells. The remaining
    // slices keep a geometric progression over [firstSlice, farClip].
    int sliceAt(float z,int layers=gridZ) const {
        if(firstSlice>0&&z<firstSlice)return 0;
        const float start=firstSlice>0?firstSlice:nearClip;
        const int offset=firstSlice>0?1:0;
        const float f=std::log(std::max(z,start)/start)/std::log(farClip/start);
        return std::clamp(offset+int(f*(layers-offset)),0,layers-1);
    }
    double boundary(int plane,int layers=gridZ) const {
        if(plane<=0)return nearClip;
        if(plane>=layers)return farClip;
        const int offset=firstSlice>0?1:0;
        const double begin=offset?firstSlice:nearClip;
        return begin*std::pow(farClip/begin,double(plane-offset)/(layers-offset));
    }
    vec2 jitter{0}; // Texture-space offset added to the projected scene, bottom left origin.
    vec3 up{0,1,0};
    mat4 view() const {return glm::lookAt(eye,look,up);}
    mat4 proj(float aspect) const {
        mat4 p=glm::perspective(glm::radians(fov),aspect,nearClip,farClip);
        p[2][0]-=2*jitter.x;p[2][1]-=2*jitter.y;
        return p;
    }
};
void bindCamera(const Program& prog,const Camera& cam,int w,int h);
void savePng(const fs::path& path,int w,int h,const vector<uint8_t>& pixels);
vector<uint8_t> readPixels(const Surface& s);
} // namespace atria
