#include "base.hpp"
#include <stb_image_write.h>
namespace atria {
static string shaderSource(const string& file,int nesting=0) {
    require(nesting<8,"Recursive shader include: "+file);
    std::istringstream in(readFile(root/"shaders"/file));
    string line,source;
    while(std::getline(in,line)) {
        if(line.rfind("#include \"",0)==0) {
            auto end=line.find('"',10);
            source+=shaderSource(line.substr(10,end-10),nesting+1);
        } else source+=line+"\n";
    }
    return source;
}
void Program::build(const string& a,const string& b,const string& defines) {
    Handle<Kind::Program> pending;
    pending.id=glCreateProgram();
    auto compile=[&](GLenum stage,const string& name) {
        string text="#version 450 core\n"+defines+"\n"+shaderSource(name);
        auto src=text.c_str();
        GLuint shader=glCreateShader(stage);
        glShaderSource(shader,1,&src,nullptr); glCompileShader(shader);
        GLint ok; glGetShaderiv(shader,GL_COMPILE_STATUS,&ok);
        if(!ok) {
            char log[8192]={};
            glGetShaderInfoLog(shader,sizeof log,nullptr,log);
            glDeleteShader(shader);
            throw std::runtime_error(name+"\n"+log);
        }
        glAttachShader(pending,shader); glDeleteShader(shader);
    };
    if(b.empty()) compile(GL_COMPUTE_SHADER,a);
    else {compile(GL_VERTEX_SHADER,a); compile(GL_FRAGMENT_SHADER,b);}
    glLinkProgram(pending);
    GLint ok=0; glGetProgramiv(pending,GL_LINK_STATUS,&ok);
    if(!ok) {
        char log[8192]={}; glGetProgramInfoLog(pending,sizeof log,nullptr,log);
        throw std::runtime_error(a+"/"+b+" linking: "+log);
    }
    obj=std::move(pending); uniforms.clear();
}
void bindCamera(const Program& prog,const Camera& cam,int w,int h) {
    const auto proj=cam.proj(float(w)/h);
    auto view=cam.view();
    prog.set("uVP",proj*view); prog.set("uView",view);
    prog.set("uInvVP",glm::inverse(proj*view));
    prog.set("uEye",cam.eye);
    prog.set("uViewport",vec2(w,h));prog.set("uJitter",cam.jitter);
    prog.set("uTanHalf",vec2(1/proj[0][0],1/proj[1][1]));
    prog.set("uClip",vec2(cam.nearClip,cam.farClip));
    prog.set("uFirstSlice",cam.firstSlice);
}
void savePng(const fs::path& path,int w,int h,const vector<uint8_t>& pixels) {
    require(pixels.size()==size_t(w)*h*4,"Incorrect pixel buffer size");
    if(path.has_parent_path()) fs::create_directories(path.parent_path());
    std::ofstream f(path,std::ios::binary);
    auto emit=[](void* ctx,void* data,int n) {
        static_cast<std::ofstream*>(ctx)->write(static_cast<const char*>(data),n);
    };
    int ok=stbi_write_png_to_func(emit,&f,w,h,4,pixels.data()+size_t(h-1)*w*4,-w*4);
    require(ok&&f.good(),"Writing capture failed");
}
vector<uint8_t> readPixels(const Surface& s) {
    vector<uint8_t> p(size_t(s.width)*s.height*4);
    glGetTextureImage(s.color,0,GL_RGBA,GL_UNSIGNED_BYTE,GLsizei(p.size()),p.data());
    return p;
}
} // namespace atria
