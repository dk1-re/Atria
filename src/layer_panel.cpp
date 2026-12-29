#include "layer_panel.hpp"
#include <imgui.h>

namespace atria {
using namespace ImGui;
void LayerPanel::sync(const Camera& camera) {
    if(camera.firstSlice>0)split=camera.firstSlice;
    if(!camera.validSlice(split)||split<=0)
        split=camera.validSlice(1.f)?1.f:std::sqrt(camera.nearClip*camera.farClip);
}
void LayerPanel::toggle(Settings& s) {
    open=!open;
    if(open) {s.chooseReflections(Reflections::Off);s.inspect=Inspect::Final;s.path=RenderPath::Clustered;s.pruning=Pruning::Box;sync(s.camera);request=true;ready=false;error.clear();}
}
void LayerPanel::flip(Settings& s) {
    sync(s.camera);
    s.camera.firstSlice=s.camera.firstSlice>0?0:split;
    if(!s.deferred())s.path=RenderPath::Clustered;
}
void LayerPanel::measure(Renderer& r,const Settings& current,int w,int h) {
    request=false;ready=false;error.clear();
    sync(current.camera);
    if(current.samples>1)return;
    if(!r.sampleOwnership){error="当前模式不支持采样";return;}
    try {
        // Two un-timed single-sample probe passes, frozen on one CPU snapshot.
        Settings copy=current;
        copy.chooseAA(0);copy.inspect=Inspect::Final;copy.rt=copy.rtView=copy.upscale=0;
        copy.path=RenderPath::Clustered;copy.pruning=Pruning::Box;copy.viewMode=0;
        vector<Uint> baseline;
        glFinish();
        for(int k:{0,1}) {
            copy.camera.firstSlice=k?split:0;
            r.render(copy,w,h,true,true);
            vector<Uint> accepted;
            saved[k]=surfaceStats(r,&accepted);
            if(!k)baseline=std::move(accepted);
            else require(accepted==baseline,"Per-pixel counts changed");
        }
        measured=split;sampleTime=current.time;lights=current.lights;scene=current.name;ready=true;
    } catch(const std::exception& ex) {
        info("Layer probe: ",ex.what());error="采样失败，详见 atria.log";
    }
}
void LayerPanel::draw(Settings& s,float w,float h) {
    const ImVec4 muted{.7f,.76f,.83f,1},amber{1,.74f,.37f,1},teal{.35f,.87f,.79f,1};
    auto& cam=s.camera;
    sync(cam);
    if(scene!=s.name)ready=false;
    SetNextWindowPos({w-18,76},{},ImVec2(1,0));
    const bool presets=s.name=="Afterglow", counts=s.lightLimit()>=1024;
    const float fullHeight=(ready&&s.samples==1?436.f:204.f)+(counts?32:0);
    SetNextWindowSize({362,std::min(fullHeight,h-165)});
    auto flags=ImGuiWindowFlags_NoTitleBar|ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoResize|
        ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoDocking|ImGuiWindowFlags_NoFocusOnAppearing;
    Begin("##layerLab",nullptr,flags);
    PushStyleVar(ImGuiStyleVar_ItemSpacing,{7,5});
    TextColored(amber,"深度分层");SameLine(161);TextColored(muted,"%d x %d x %d   /   Z",gridX,gridY,gridZ);
    if(RadioButton("全程对数",cam.firstSlice==0)){cam.firstSlice=0;s.path=RenderPath::Clustered;}
    SameLine(159);
    if(RadioButton("合并首层",cam.firstSlice>0)){cam.firstSlice=split;s.path=RenderPath::Clustered;}
    SetNextItemWidth(206);
    float input=split;
    const float low=std::nextafter(cam.nearClip,cam.farClip), high=std::nextafter(cam.farClip,cam.nearClip);
    if(DragFloat("首层终点",&input,.005f,low,high,"%.3f m",ImGuiSliderFlags_AlwaysClamp)&&cam.validSlice(input)&&input>0) {
        split=input;cam.firstSlice=split;s.path=RenderPath::Clustered;ready=false;
    }
    if(IsItemHovered())SetTooltip("按住 Ctrl 单击输入数值。下方报告为点击采样时的静止帧。");
    if(IsItemDeactivatedAfterEdit())request=true;
    if(presets) {
        for(size_t i=0;i<layerViews().size();i++) {
            auto& view=layerViews()[i];if(i)SameLine();
            if(Button(view.label,{74,26})) {
                cam.eye=view.eye;cam.look=view.look;ready=false;request=true;
            }
        }
    } else TextColored(muted,"夜幕中庭可选用四个测试机位");
    if(counts) {
        for(int n:{128,512,1024}) {
            if(n!=128)SameLine();
            string name=std::to_string(n)+" 灯";
            if(n==s.lights)PushStyleColor(ImGuiCol_Text,amber);
            bool hit=Button(name.c_str(),{74,26});
            if(n==s.lights)PopStyleColor();
            if(hit) {s.lights=n;ready=false;request=true;}
        }
        SameLine();
        if(Button("定格",{74,26})) {
            s.animate=s.markers=s.cycleSun=false;s.time=1.25f;s.samples=1;
            ready=false;request=true;
        }
        if(IsItemHovered())SetTooltip("固定在 1.25 秒，关闭标记，使用单采样");
    }
    Separator();
    if(Button("热力图",{97,29})){s.viewMode=s.viewMode==1?0:1;s.path=RenderPath::Clustered;}
    SameLine();if(Button("深度层",{97,29})){s.viewMode=s.viewMode==2?0:2;s.path=RenderPath::Clustered;}
    SameLine();BeginDisabled(s.samples>1);
    if(Button("同帧对照",{-1,29}))request=true;
    EndDisabled();
    if(s.samples>1)TextColored(amber,"按 M 切换单采样后可测量"); 
    else if(!error.empty())TextColored(amber,"%s",error.c_str());
    else if(!ready)TextColored(muted,"点击同帧对照，比较两种分层");
    else {
        TextColored(muted,"采样  %.2f s   /   %d 灯   /   %zu 像素",sampleTime,lights,saved[0].visible);
        TextColored(muted,"不透明表面");SameLine(145);TextColored(amber,"全程对数");
        SameLine(240);TextColored(teal,"%.2f m",measured);
        auto pair=[&](const char* label,auto value,const char* format) {
            TextUnformatted(label);SameLine(145);TextColored(amber,format,double(value(saved[0])));
            SameLine(240);TextColored(teal,format,double(value(saved[1])));
        };
        pair("平均候选灯",[](const auto& p){return p.mean();},"%.2f");
        pair("P95 候选灯",[](const auto& p){return p.p95;},"%.0f");
        pair("回退像素",[](const auto& p){return p.overflowPixels;},"%.0f");
        pair("有效索引 MiB",[](const auto& p){return p.stored*4./1048576.;},"%.2f");
        Separator();
        TextColored(muted,"各层覆盖像素    /    由近至远");
        auto* d=GetWindowDrawList();const auto p=GetCursorScreenPos();
        const float width=GetContentRegionAvail().x;
        auto largest=1u;
        for(auto& audit:saved)for(auto x:audit.histogram)largest=std::max(x,largest);
        for(int k:{0,1}) {
            auto color=GetColorU32(k?teal:amber);
            for(int z=0;z<gridZ;z++) {
                float x=p.x+width*z/gridZ;
                float bottom=p.y+33.f+37*k;
                auto n=saved[k].histogram[z];
                float size=n?std::max(1.f,31.f*float(n)/largest):0.f;
                d->AddRectFilled({x,bottom-33},{x+width/gridZ-1,bottom},IM_COL32(39,47,57,230));
                if(n)d->AddRectFilled({x,bottom-size},{x+width/gridZ-1,bottom},color);
            }
        }
        Dummy({width,72});
        if(saved[0].visible) {
            TextColored(muted,"1 米内 %.1f%%   /   半径与朝向计数一致",100.*saved[0].underMeter/saved[0].visible);
        }else TextDisabled("画面没有不透明表面");
    }
    PopStyleVar();End();
}
} // namespace atria
