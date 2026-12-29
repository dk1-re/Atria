#include "interactive.hpp"
#include <imgui.h>

namespace atria {
void shadowPanel(Renderer& r,Settings& s,double pointMs,float w,float h) {
    using namespace ImGui;
    const ImVec4 amber{1,.72f,.32f,1},teal{.34f,.85f,.79f,1},muted{.69f,.75f,.82f,1};
    const auto flags=ImGuiWindowFlags_NoTitleBar|ImGuiWindowFlags_NoResize|ImGuiWindowFlags_NoSavedSettings|
        ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoDocking|ImGuiWindowFlags_NoFocusOnAppearing;
    SetNextWindowPos({w-18,76},{},ImVec2(1,0));
    SetNextWindowSize({354,std::min(h-165,426.f)});
    Begin("##shadowLab",nullptr,flags);
    PushStyleVar(ImGuiStyleVar_ItemSpacing,{7,6});
    TextColored(amber,"局部阴影");SameLine(226);Checkbox("启用",&s.localShadows);
    TextColored(muted,"投影预算");SameLine(88);
    for(int n:{0,2,4}) {
        if(n)SameLine();
        bool on=s.shadowBudget==n;
        if(on)PushStyleColor(ImGuiCol_Button,ImVec4(.13f,.40f,.39f,1));
        string title=std::to_string(n)+" 盏";
        if(Button(title.c_str(),{68,27})) {
            s.shadowBudget=n;s.localShadows=true;
            if(!n&&s.viewMode==9)s.viewMode=0;
        }
        if(on)PopStyleColor();
    }
    if(s.shadowBudget%2) {SameLine(307);TextColored(muted,"%d",s.shadowBudget);}
    if(RadioButton("按面更新",s.faceCache))s.faceCache=true;
    SameLine(169);
    if(RadioButton("整灯更新",!s.faceCache))s.faceCache=false;
    Separator();
    TextColored(muted,"本帧更新");SameLine(119);TextColored(amber,"%d / %d 面",r.redrawnFaces,r.activeCubes*6);
    SameLine(224);Text("%.3f ms",pointMs);
    TextColored(muted,"深度数据");SameLine(119);Text("%.2f MiB",r.shadowPayload()/1048576.);
    SameLine(224);Text("%d 次绘制",r.pointDraws);
    if(IsItemHovered())SetTooltip("仅统计点光阴影绘制，时间不含日光阴影。");
    Separator();
    const char* axes[]={"+X","-X","+Y","-Y","+Z","-Z"};
    float initial=GetCursorPosX();
    TextColored(muted,"投影灯");
    for(int axis=0;axis<6;axis++){SameLine(114+axis*35.f);TextColored(muted,"%s",axes[axis]);}
    for(int i=0;i<maxLocalShadows;i++) {
        PushID(i);
        int index=r.slotToLight[i];
        bool active=index>=0&&index<int(s.pointLights.size());
        bool selected=active&&s.viewMode==9&&std::min(s.shadowProbe,r.activeCubes-1)==i;
        auto p=GetCursorScreenPos();
        if(active) {
            const auto& name=s.pointLights[index].name;
            if(Selectable(name.c_str(),selected,ImGuiSelectableFlags_None,{96,20})) {
                s.viewMode=selected?0:9;s.shadowProbe=i;
            }
            if(IsItemHovered())SetTooltip("%s · 单击查看这盏灯的阴影",name.c_str());
        } else {
            TextDisabled("空槽 %d",i+1);
            SetCursorScreenPos({p.x,p.y+26});
        }
        auto* d=GetWindowDrawList();
        for(int j=0;j<6;j++) {
            const float x=p.x+111.f-initial+35*j;
            bool changed=(r.redrawMask[i]&(1u<<j))!=0;
            ImU32 color=!active?IM_COL32(44,49,57,255):(changed?IM_COL32(251,174,68,255):IM_COL32(46,152,144,255));
            d->AddRectFilled({x,p.y+3},{x+27,p.y+16},color,3.f);
        }
        PopID();
    }
    TextColored(amber,"橙色  重画");SameLine(116);TextColored(teal,"青色  复用");SameLine(223);TextDisabled("灰色  空槽");
    Separator();
    BeginDisabled(!r.activeCubes);
    if(Button(s.viewMode==9?"返回成片":"查看单灯",{150,30}))s.viewMode=s.viewMode==9?0:9;
    SameLine();if(Button("全部重画",{-1,30}))r.invalidatePoints();
    EndDisabled();
    if(s.viewMode==9)TextColored(muted,"单击灯名切换   /   暖色受光，蓝色遮挡");
    else TextColored(muted,"单击灯名查看阴影   /   空格暂停运动");
    if(Button(s.animate?"暂停运动":"恢复运动",{150,28}))s.animate=!s.animate;
    SameLine();if(Button("回到起点",{-1,28})){s.time=0;s.animate=false;}
    PopStyleVar();End();
}
} // namespace atria
