#pragma once
#include "renderer.hpp"
#include <imgui.h>
namespace atria {
struct Editor {
    bool open=false,requestSave=false,requestReload=false,requestReset=false;
    int tab=0,selection=0,light=0,asset=0;
    string error;
    void reset() {selection=light=asset=0;error.clear();}
    void addLamp(Settings& s);
    void duplicate(Settings& s);
    void draw(Settings& s,Renderer& r,float width,float height,ImGuiWindowFlags flags);
private:
    void models(Settings& s,Renderer& r);
    void lights(Settings& s,Renderer& r);
    void environment(Settings& s,Renderer& r);
};
} // namespace atria
