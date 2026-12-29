#include "profiler.hpp"
#include "renderer.hpp"
#include <imgui.h>
namespace atria {
namespace {
using namespace ImGui;
constexpr ImVec4 dim{.65f,.72f,.79f,1},amber{.99f,.74f,.37f,1},mint{.40f,.87f,.77f,1},red{1,.53f,.40f,1};
constexpr ImU32 track=IM_COL32(54,65,78,190),pale=IM_COL32(103,226,199,255),warm=IM_COL32(247,182,94,255);
double mib(std::uint64_t n){return double(n)/1048576.;}
void plot(const PerformancePanel& stats,float width,float height,double budget){
    auto at=GetCursorScreenPos();
    auto d=GetWindowDrawList();
    d->AddRectFilled(at,{at.x+width,at.y+height},IM_COL32(31,41,52,213),6.f);
    const double ceiling=std::max(budget*1.48,16.);
    auto y=[&](double ms){return at.y+height-4-float(std::min(ms/ceiling,1.))*(height-8);};
    d->AddLine({at.x+4,y(budget)},{at.x+width-4,y(budget)},IM_COL32(255,181,80,142));
    for(int i=1;i<stats.size;++i){
        float dx=(width-8)/float(stats.capacity-1);
        float x=at.x+4+(stats.capacity-stats.size+i)*dx;
        auto value=stats.sample(i).total();
        d->AddLine({x-dx,y(stats.sample(i-1).total())},{x,y(value)},value>budget?warm:pale,1.65f);
    }
    Dummy({width,height});
    if(IsItemHovered()&&stats.size){
        int id=std::clamp(int((GetIO().MousePos.x-at.x-4)/(width-8)*(stats.capacity-1)+.5f)-
                         (stats.capacity-stats.size),0,stats.size-1);
        auto& t=stats.sample(id);
        SetTooltip("#%llu   GPU %.2f ms   CPU %.2f ms\n%d x %d   /   L%d",
            (unsigned long long)t.frame.serial,t.total(),t.frame.cpu,t.frame.width,t.frame.height,t.frame.level);
    }
}
}
void PerformancePanel::observe(const Renderer& r,double time){
    if(!visible)return;
    if(config!=r.budget.key){clear();config=r.budget.key;}
    if(time>=nextSample){memory=gpuMemory();nextSample=time+1.;}
    auto& t=r.timer.latest;
    // A query can be several frames old. It may belong to another scene,
    // resolution or diagnostic, or have no detail cuts at all.
    if(!t.frame.detailed||t.frame.epoch!=r.budget.epoch||t.frame.serial<=accepted)return;
    accepted=t.frame.serial;
    frames[head]=t;head=(head+1)%capacity;size=std::min(size+1,capacity);
}
void PerformancePanel::save(const fs::path& file)const{
    require(size>0,"No completed samples");
    std::ofstream csv(file);
    csv<<"serial,scene,epoch,level,adaptive,input_width,input_height,width,height,stride,spp,ray_width,ray_height,"
         "texture_bytes,buffer_bytes,cpu_submit_ms,gpu_ms";
    for(auto k:passKeys)csv<<','<<k<<"_ms";
    csv<<'\n'<<std::setprecision(11);
    for(int i=0;i<size;++i){
        const auto& t=sample(i);
        const auto& f=t.frame;
        csv<<f.serial<<','<<f.scene+1<<','<<f.epoch<<','<<f.level<<','<<f.automatic<<','<<f.width<<','<<f.height
           <<','<<f.outputWidth<<','<<f.outputHeight<<','<<f.stride<<','<<f.samples<<','<<f.rayWidth<<','<<f.rayHeight
           <<','<<f.textures<<','<<f.buffers<<','<<f.cpu<<','<<t.total();
        for(auto ms:t.passes)csv<<','<<ms;
        csv<<'\n';
    }
    csv.flush();require(csv.good(),"Cannot save profile");
}
string PerformancePanel::draw(Renderer& r,Settings& s,float w,float h,ImFont* font){
    using namespace ImGui;
    string notice;
    const float width=std::min(386.f,w-32.f),height=std::min(all?806.f:531.f,std::max(180.f,h-164.f));
    SetNextWindowPos({w-18,78},{},ImVec2(1,0));SetNextWindowSize({width,height});
    PushStyleVar(ImGuiStyleVar_WindowPadding,{16,13});
    PushStyleVar(ImGuiStyleVar_ItemSpacing,{7,5});
    PushStyleVar(ImGuiStyleVar_FramePadding,{7,3});
    Begin("##performance",nullptr,ImGuiWindowFlags_NoTitleBar|ImGuiWindowFlags_NoResize|ImGuiWindowFlags_NoMove|
        ImGuiWindowFlags_NoDocking|ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoFocusOnAppearing);
    const float available=GetContentRegionAvail().x;
    TextColored(amber,"帧分析   /   F12");SameLine(147);
    TextColored(dim,"最近 %d 帧",size);SameLine(width-105);
    if(SmallButton("导出 CSV")&&size){
        try{
            auto file=directory/("profile-"+std::to_string(
                std::chrono::system_clock::now().time_since_epoch().count())+".csv");
            save(file);info("Profiler CSV ",utf8(file));notice="性能记录已保存";
        }catch(const std::exception& e){info(e.what());notice="无法保存性能记录";}
    }
    if(!size){
        TextColored(dim,"等候完整的 GPU 时间戳");
        End();PopStyleVar(3);return notice;
    }
    const auto& last=sample(size-1).frame;
    std::array<double,capacity> totals{};
    std::array<double,passCount> avg{};
    std::array<double,capacity> cpus{};
    for(int j=0;j<size;++j){
        const auto& t=sample(j);
        totals[j]=t.total();cpus[j]=t.frame.cpu;
        for(int i=0;i<passCount;++i)avg[i]+=t.passes[i]/size;
    }
    std::sort(totals.begin(),totals.begin()+size);
    std::sort(cpus.begin(),cpus.begin()+size);
    const double cpu=cpus[(size-1)/2];
    const double p50=totals[(size-1)/2],p95=totals[(95*size+99)/100-1];
    Separator();
    TextColored(dim,"GPU P50");SameLine(141);TextColored(dim,"GPU P95");SameLine(259);TextColored(dim,"CPU P50");
    PushFont(font);
    TextColored(mint,"%.2f",p50);SameLine(141);TextColored(p95>s.gpuBudget?red:mint,"%.2f",p95);
    SameLine(259);Text("%.2f",cpu);PopFont();
    plot(*this,available,54,s.gpuBudget);
    TextColored(dim,"单位 ms    /    GPU 不含界面与显示等待");
    bool eligible=!s.upscale&&!s.rtView&&!s.viewMode&&s.inspect==Inspect::Final&&(s.useRays()||s.useBounce());
    BeginDisabled(!eligible);
    Checkbox("自适应",&s.adaptive);
    SameLine(122);SetNextItemWidth(available-107);
    float budget=float(s.gpuBudget);
    if(SliderFloat("##budget",&budget,8.f,100.f,"预算  %.1f ms",ImGuiSliderFlags_AlwaysClamp))
        s.gpuBudget=std::round(budget*10.)/10.;
    if(Button("16.7 ms",{(available-14)/3,23}))s.gpuBudget=16.7;
    SameLine();if(Button("25.0 ms",{(available-14)/3,23}))s.gpuBudget=25.;
    SameLine();if(Button("33.3 ms",{(available-14)/3,23}))s.gpuBudget=33.3;
    EndDisabled();
    if(!eligible)TextColored(dim,"自适应需要原分辨率和光追最终画面");
    else TextColored(last.automatic?mint:dim,"%s    %d x %d  ->  %d x %d",
        last.automatic?"自动":"固定",last.width,last.height,last.outputWidth,last.outputHeight);
    if(last.stride)TextColored(dim,"射线 %d x %d    /    1:%d    /    %d spp    /    L%d",
        last.rayWidth,last.rayHeight,last.stride,last.samples,last.level);
    Separator();
    TextColored(amber,"GPU 阶段均值   /   ms");SameLine(width-112);
    if(SmallButton(all?"最慢 6 项":"全部 19 项"))all=!all;
    std::array<int,passCount> order{};std::iota(order.begin(),order.end(),0);
    if(!all)std::stable_sort(order.begin(),order.end(),[&](int a,int b){return avg[a]>avg[b];});
    auto max=*std::max_element(avg.begin(),avg.end());
    const double sum=std::accumulate(avg.begin(),avg.end(),0.);
    PushStyleVar(ImGuiStyleVar_ItemSpacing,{6,3});
    for(int j=0;j<(all?passCount:6);++j){
        const int i=order[j];
        auto p=GetCursorScreenPos();
        auto d=GetWindowDrawList();
        TextUnformatted(passLabels[i]);
        float x=p.x+119,b=available-183;
        d->AddRectFilled({x,p.y+6},{x+b,p.y+11},track,3);
        if(avg[i]>.0001)d->AddRectFilled({x,p.y+6},{x+b*float(avg[i]/max),p.y+11},
            avg[i]==max?warm:pale,3);
        string label=fixed(avg[i]);
        SameLine(16+available-CalcTextSize(label.c_str()).x);TextUnformatted(label.c_str());
        if(IsMouseHoveringRect(p,{p.x+available,p.y+17}))
            SetTooltip("%s    %.1f%%",passKeys[i],sum>0.?100.*avg[i]/sum:0.);
    }
    PopStyleVar();Separator();
    TextColored(amber,"资源   /   MiB");SameLine(width-198);TextColored(dim,"逻辑峰值  %.1f",mib(gpuStorage.peak));
    Text("纹理 %.1f    缓冲 %.1f    备用 %.1f",mib(gpuStorage.textureBytes),mib(gpuStorage.bufferBytes),mib(r.rays.spare.payload()+r.targetPool.payload()));
    auto local=memory.available?fixed(mib(memory.local),1):"--";
    auto other=memory.hasNonlocal?fixed(mib(memory.nonlocal),1):"--";
    TextColored(dim,"DXGI 本地 %s    非本地 %s",local.c_str(),other.c_str());
    if(IsItemHovered())SetTooltip("驱动报告的进程用量，可能包含额外开销");
    TextColored(dim,"复用  网格 %zu   目标 %zu   /   跳过 %llu 帧",r.rays.hits,r.targetPool.hits,(unsigned long long)r.timer.dropped);
    End();PopStyleVar(3);return notice;
}
} // namespace atria
