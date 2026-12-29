#pragma once
#include "performance.hpp"
#include "device.hpp"
struct ImFont;
namespace atria {
struct PerformancePanel {
    static constexpr int capacity=120;
    std::array<Timings,capacity> frames;
    Budget::Key config{};
    GpuMemory memory{};
    int head=0,size=0;
    bool visible=false,all=false;
    std::uint64_t accepted=0;
    double nextSample=0.;
    fs::path directory;
    void clear(){size=head=0;nextSample=0.;}
    const Timings& sample(int i)const{return frames[(capacity+head-size+i)%capacity];}
    void observe(const Renderer&,double time);
    void save(const fs::path&)const;
    string draw(Renderer&,Settings&,float width,float height,ImFont* font);
};
} // namespace atria
