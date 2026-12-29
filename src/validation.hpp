#pragma once
#include "renderer.hpp"
namespace atria {
struct LayerView {
    const char* name;
    const char* label;
    vec3 eye,look;
};
const std::array<LayerView,4>& layerViews();
struct CoverageStats {
    size_t visible=0,guardPixels=0,underMeter=0,overflowPixels=0;
    Uint peak=0,p95=0,occupied=0,overflowCells=0;
    uint64_t sum=0,inRange=0,oriented=0,stored=0;
    std::array<Uint,gridZ> histogram{};
    double mean() const {return visible?double(sum)/double(visible):0;}
};
CoverageStats surfaceStats(const Renderer& r,vector<Uint>* accepted=nullptr);
void profileCombined(Renderer& r,const fs::path& out,int width,int height,int repeats);
void profileMsaa(Renderer& r,const fs::path& out,int width,int height,int repeats);
void profileDeferred(Renderer& r,const fs::path& out,int width,int height,int repeats);
void validateDeferred(Renderer& r,const fs::path& out,Settings s,int width,int height);
void profilePaths(Renderer& r,const fs::path& out,int w,int h,int repeats,bool tune=false);
void profileLayers(Renderer& r,const fs::path& out,int w,int h,int repeats,float first);
void verifyTiles(const Renderer& r,const vector<Uint>& counts,const vector<Uint>& ids);
void testMath();
void testOwnership(Renderer& r,const fs::path& out);
void testShadows(Renderer& r,const fs::path& out);
void benchmarkShadows(Renderer& r,const fs::path& out,int width,int height,int repeats);
void testInstances(Renderer& r,const fs::path& out);
void validateConfigured(Renderer& r,const fs::path& out,const Settings& scene);
int namedPreset(const Renderer& r,const string& name);
void stability(Renderer& r,const fs::path& out);
void validate(Renderer& r, const fs::path& out);
void benchmark(Renderer& r, const fs::path& out, int width, int height, int repeats, float first=-1);
struct GridStats {Uint peak=0, overflow=0,nonempty=0,active=0; double mean=0;};
GridStats readGrid(const Renderer& r,bool verify=false);
}
