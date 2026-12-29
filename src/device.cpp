#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include "device.hpp"
namespace atria {
namespace {
using Microsoft::WRL::ComPtr;
using Adapters=vector<ComPtr<IDXGIAdapter3>>;
Adapters matchingAdapters() {
    ComPtr<IDXGIFactory1> factory;
    HRESULT hr=CreateDXGIFactory1(IID_PPV_ARGS(&factory));
    if(FAILED(hr)){info("DXGI factory unavailable ",hr);return {};}
    string vendor(reinterpret_cast<const char*>(glGetString(GL_VENDOR)));
    UINT id=vendor.find("Intel")!=string::npos?0x8086u:
            vendor.find("NVIDIA")!=string::npos?0x10deu:
            (vendor.find("ATI")!=string::npos||vendor.find("AMD")!=string::npos)?0x1002u:0u;
    info("OpenGL vendor: ",vendor);
    if(!id)return {};
    const string renderer(reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
    std::map<std::pair<LONG,DWORD>,ComPtr<IDXGIAdapter3>> candidates,exact;
    for(UINT i=0;;++i) {
        ComPtr<IDXGIAdapter1> candidate;
        if(FAILED(factory->EnumAdapters1(i,&candidate)))break;
        DXGI_ADAPTER_DESC1 desc{};
        if(FAILED(candidate->GetDesc1(&desc))||desc.VendorId!=id||(desc.Flags&DXGI_ADAPTER_FLAG_SOFTWARE))continue;
        ComPtr<IDXGIAdapter3> current;
        if(FAILED(candidate.As(&current)))continue;
        const auto name=utf8(fs::path(desc.Description));
        const auto key=std::make_pair(desc.AdapterLuid.HighPart,desc.AdapterLuid.LowPart);
        candidates[key]=current;
        DXGI_QUERY_VIDEO_MEMORY_INFO m{};
        auto result=current->QueryVideoMemoryInfo(0,DXGI_MEMORY_SEGMENT_GROUP_LOCAL,&m);
        info("DXGI candidate: ",name," | ",desc.AdapterLuid.HighPart,":",desc.AdapterLuid.LowPart,
             " usage ",m.CurrentUsage," status ",result);
        if(name==renderer)exact[key]=current;
    }
    Adapters result;
    for(auto& pair:(exact.empty()?candidates:exact))result.push_back(pair.second);
    info("Memory sample requires agreement from ",result.size()," matching adapter(s)");
    return result;
}
}
GpuMemory gpuMemory() {
    // Indirect displays can enumerate the same renderer through multiple
    // LUIDs. Record a segment exactly once, and only when every query agrees.
    static const auto adapters=matchingAdapters();
    if(adapters.empty())return {};
    GpuMemory result{};
    bool first=true;
    for(auto& adapter:adapters) {
        DXGI_QUERY_VIDEO_MEMORY_INFO a{},b{};
        HRESULT local=adapter->QueryVideoMemoryInfo(0,DXGI_MEMORY_SEGMENT_GROUP_LOCAL,&a);
        HRESULT other=adapter->QueryVideoMemoryInfo(0,DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL,&b);
        if(first) {
            result={SUCCEEDED(local),SUCCEEDED(other),a.CurrentUsage,b.CurrentUsage};
            first=false;
        } else {
            if(FAILED(local)||a.CurrentUsage!=result.local)result.available=false;
            if(FAILED(other)||b.CurrentUsage!=result.nonlocal)result.hasNonlocal=false;
        }
    }
    return result;
}
} // namespace atria
