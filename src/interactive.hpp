#pragma once
#include "tour.hpp"
namespace atria {
void shadowPanel(Renderer& r,Settings& s,double pointMs,float w,float h);
void interactive(GLFWwindow* window,Renderer& r,Settings& s,const fs::path& out,bool smoke,bool play,int profileFrames=0);
}
