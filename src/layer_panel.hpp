#pragma once
#include "validation.hpp"
namespace atria {
struct LayerPanel {
    bool open=false,request=false,ready=false;
    float split=1,measured=1,sampleTime=0;
    int lights=0;
    string error,scene;
    CoverageStats saved[2];
    void sync(const Camera& camera);
    void toggle(Settings& s);
    void flip(Settings& s);
    void measure(Renderer& r,const Settings& current,int w,int h);
    void draw(Settings& s,float w,float h);
};
}
