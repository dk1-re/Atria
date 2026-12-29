#pragma once
#include "renderer.hpp"
namespace atria {
float tourLength(const Renderer& r);
void tourCamera(Settings& s,const Renderer& r,float seconds);
void exportTour(Renderer& r,const fs::path& out,int w,int h,Settings s,int fps,bool framesOnly,int lights=-1,bool hideMarkers=false,int budget=-1);
}
