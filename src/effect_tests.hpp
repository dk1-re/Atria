#pragma once
#include "validation.hpp"
namespace atria {
vector<uint8_t> referenceAA(Renderer&,Settings,int,int);
void frameBenchmark(Renderer&,const fs::path&,Settings,int,int,int);
void mirrorBenchmark(Renderer&,const fs::path&,Settings,int,int,int);
void testRays(Renderer&,const fs::path&,Settings,int,int,int,int,int);
void testUpscale(Renderer&,const fs::path&,Settings,int,int,int);
void motionLab(Renderer&,const fs::path&,Settings,int,int,int,bool,bool);
template<typename T>
vector<T> download(GLuint texture,int width,int height,GLenum channels=GL_RGBA,
                   GLenum type=GL_FLOAT,int level=0) {
    vector<T> result(size_t(width)*height);
    require(result.size()*sizeof(T)<=0x7fffffffu,"Texture readback too large");
    glGetTextureImage(texture,level,channels,type,GLsizei(result.size()*sizeof(T)),result.data());
    checkGL("Texture readback");
    return result;
}
inline Settings studioPair(){
    auto gallery=loadGallery(root/"scenes"/"studio-duet.json");
    Settings s;s.select(0,gallery.scenes.at(0));
    s.path=RenderPath::Deferred;s.packed=true;
    return s;
}
inline double errorRGB(const vector<uint8_t>& a,const vector<uint8_t>& b) {
    require(a.size()==b.size()&&!a.empty(),"Expected matching RGBA frames");
    double sum=0;
    for(size_t i=0;i<a.size();i+=4)for(int k=0;k<3;k++)sum+=std::abs(int(a[i+k])-int(b[i+k]));
    return sum/(a.size()/4*3.);
}
void checkSubmission(Renderer& r,const fs::path& out,int w,int h,int motionRuns,int edgeRuns);
void testSubmission(Renderer& r,const fs::path& out,int w,int h,int repeats,int motionRuns,int edgeRuns);
void testSun(Renderer& r,const fs::path& out,int w,int h,int repeats);
void testTemporal(Renderer& r,const fs::path& out);
void testReflections(Renderer& r,const fs::path& out,int w,int h,int repeats);
void profileAA(Renderer& r,const fs::path& out,Settings s,int w,int h,int repeats);
}
