#pragma once
#include "base.hpp"
namespace atria {
// Small fixed-layout networks. Weights are parsed as numbers only and checked
// against the exact shape expected by the corresponding compute shader.
struct Network {
    std::array<int,4> shape{};
    vector<float> parameters;
    Buffer gpu;
    void load(const fs::path& path,const string& task,std::array<int,4> expected);
    vec4 predict(const float* features) const;
};
struct Upscale {
    Surface screen;
    Network model;
    bool active=false;
    void execute(const Program& shader,const Surface& input,int mode,int width,int height);
    void release(){active=false;screen={};}
};
} // namespace atria
