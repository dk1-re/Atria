#pragma once
#include "validation.hpp"
namespace atria {
struct Record {double cpu;Timings gpu;};
struct Picture {vector<uint8_t> rgb;vector<float> hdr;};
struct Delta {int peak=0;size_t changed=0;double mean=0;float hdr=0;};
Picture capture(const Renderer& r);
Delta compare(const Picture& a,const Picture& b);
double quantile(const vector<Record>& data,int column,double q);
inline bool exactEnough(const Delta& d) {return d.peak<=1&&d.mean<=.0001&&d.hdr<=.005f;}
} // namespace atria
