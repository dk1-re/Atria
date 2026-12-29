#pragma once
#include "renderer.hpp"
namespace atria {
struct SampleRecord {
    Uint owner,depth,rg,blue;
    bool colorEquals(const SampleRecord& b) const {return rg==b.rg&&blue==b.blue;}
    bool surfaceEquals(const SampleRecord& b) const {return owner==b.owner&&depth==b.depth;}
};
static_assert(sizeof(SampleRecord)==16);
using Pixel4=std::array<SampleRecord,4>;
void saveSampleDifferences(const fs::path& out,int w,int h,const char* stage,const string& view,const string& mode,const Settings& s,
                  const vector<Pixel4>& list,const vector<Pixel4>& full);
// No readback shader or buffer is built on the interactive or timing paths.
struct SampleReader {
    Program gather;
    Buffer scratch;
    int previousWidth=0;
    SampleReader(){gather.build("msaa_audit.comp");}
    vector<Pixel4> read(const Renderer& r,const Settings& s);
};
} // namespace atria
