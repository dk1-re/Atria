#pragma once
#include "base.hpp"
namespace atria {
struct GpuMemory {
    // Same-process DXGI usage includes all renderer and driver allocations.
    // A blank measurement is distinct from a reported zero.
    bool available=false,hasNonlocal=false;
    std::uint64_t local=0,nonlocal=0;
};
GpuMemory gpuMemory();
} // namespace atria
