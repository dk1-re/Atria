#include "editor.hpp"
#include <set>
namespace atria {
using namespace ImGui;
namespace {
constexpr ImVec4 accent{.97f,.73f,.36f,1},quiet{.66f,.73f,.78f,1},cyan{.39f,.87f,.80f,1};
template<class List>
void choose(const char* key,const List& items,int& selected) {
    if(items.empty())return;
    selected=std::clamp(selected,0,int(items.size()-1));
    SetNextItemWidth(-1);
    string text=std::to_string(selected+1)+"   "+items[selected].name;
    if(BeginCombo(key,text.c_str())) {
        for(int i=0;i<int(items.size());++i) {
            string label=std::to_string(i+1)+"   "+items[i].name;
            if(Selectable(label.c_str(),selected==i))selected=i;
            if(i==selected)SetItemDefaultFocus();
        }
        EndCombo();
    }
}
bool drag3(const char* label,vec3& v,float speed,float lo=-100000,float hi=100000) {
    return DragFloat3(label,glm::value_ptr(v),speed,lo,hi,"%.2f",ImGuiSliderFlags_AlwaysClamp);
}
void label(const char* text){TextColored(quiet,"%s",text);}
string shortName(const string& path) {
    if(path=="builtin:ground")return "地面";
    if(path=="builtin:orbit")return "环廊";
    if(path=="builtin:knot")return "扭结雕塑";
    if(path=="builtin:pedestal")return "展台";
    if(path=="builtin:spheres")return "材质球";
    return utf8(pathFromUTF8(path).filename());
}
}
void Editor::duplicate(Settings& s) {
    auto m=s.models.at(selection);
    m.name="副本 "+std::to_string(s.models.size()+1);
    m.position+=glm::normalize(glm::cross(s.camera.look-s.camera.eye,vec3(0,1,0)))*.65f;
    s.models.push_back(m);
    selection=int(s.models.size())-1;
}
void Editor::addLamp(Settings& s) {
    if(s.pointLights.size()>=maxLights)return;
    PointLamp p;
    p.name="新灯 "+std::to_string(s.pointLights.size()+1);
    p.position=s.camera.eye+glm::normalize(s.camera.look-s.camera.eye)*2.f;
    p.radius=4;p.intensity=8;
    light=std::min(s.lights,int(s.pointLights.size()));
    s.pointLights.insert(s.pointLights.begin()+light,p);
    s.lights=std::min(maxLights,s.lights+1);
}
void Editor::models(Settings& s,Renderer& r) {
    choose("##whichObject",s.models,selection);
    {
        Instance& m=s.models.at(selection);
        auto source=shortName(m.source);
        TextColored(cyan,"%s",source.c_str());
        auto shared=std::count_if(s.models.begin(),s.models.end(),[&](auto& other){return m.source==other.source;});
        if(shared>1) {SameLine();TextColored(quiet," / %d 个实例",int(shared));}
        Checkbox("可见",&m.visible); SameLine(147);Checkbox("投射阴影",&m.castsShadow);
        Separator();
        TextColored(quiet,"     X                   Y                  Z");
        if(IsItemHovered())SetTooltip("角度单位为度，角速度为度/秒。Ctrl + 单击可输入数值。");
        PushItemWidth(-68);
        drag3("位置",m.position,.012f);
        drag3("旋转",m.rotation,.5f);
        vec3 lastScale=m.scale;
        if(drag3("缩放",m.scale,.01f,-1000,1000)) {
            for(int i=0;i<3;i++)if(std::abs(m.scale[i])<.0001f)m.scale[i]=lastScale[i];
        }
        float size=glm::max(glm::max(std::abs(m.scale.x),std::abs(m.scale.y)),std::abs(m.scale.z));
        float original=size;
        if(DragFloat("等比",&size,.01f,.01f,1000,"%.3f",ImGuiSliderFlags_AlwaysClamp)) {
            vec3 candidate=m.scale*(size/original);
            if(glm::all(glm::greaterThanEqual(glm::abs(candidate),vec3(.0001f))))m.scale=candidate;
        }
        drag3("角速度",m.spin,.5f,-3600,3600);
        bool motion=m.period>0;
        if(Checkbox("往返运动",&motion))m.period=motion?8.f:0.f;
        if(motion) {
            drag3("行程",m.travel,.01f);
            DragFloat("周期",&m.period,.05f,.1f,3600.f,"%.2f s",ImGuiSliderFlags_AlwaysClamp);
            SliderFloat("相位",&m.phase,0,1,"%.3f",ImGuiSliderFlags_AlwaysClamp);
        }
        ColorEdit3("色调",glm::value_ptr(m.tint),ImGuiColorEditFlags_NoOptions|ImGuiColorEditFlags_Float);
        PopItemWidth();
        if(IsItemHovered())SetTooltip("与原始材质的基础色相乘");
    }
    if(Button("复制实例",{142,28}))duplicate(s);
    SameLine();BeginDisabled(s.models.size()==1);
    if(Button("移除实例",{-1,28})&&s.models.size()>1) {
        s.models.erase(s.models.begin()+selection);
        selection=std::min(selection,int(s.models.size())-1);
    }
    EndDisabled();
    Separator();
    label("从场景库添加模型");
    std::set<string> options={"builtin:ground","builtin:pedestal","builtin:spheres","builtin:orbit","builtin:knot"};
    for(const auto& p:r.presets)for(const auto& obj:p.models)options.insert(obj.source);
    vector<string> sources(options.begin(),options.end());
    asset=std::clamp(asset,0,int(sources.size()-1));
    SetNextItemWidth(-91);
    if(BeginCombo("##asset",shortName(sources.at(asset)).c_str())) {
        for(int i=0;i<int(sources.size());++i) {
            PushID(i);
            if(Selectable(shortName(sources[i]).c_str(),asset==i))asset=i;
            if(IsItemHovered())SetTooltip("%s",sources[i].c_str());
            PopID();
        }
        EndCombo();
    }
    SameLine();
    if(Button("添加",{-1,0})) {
        Instance m;m.source=sources.at(asset);
        m.name="实例 "+std::to_string(s.models.size()+1);
        m.position=s.camera.look;
        try {
            Preset p;p.models.push_back(m);p.environment=s.environment;
            r.cache.ensure(p,r.pipe.ibl);
            selection=int(s.models.size());s.models.push_back(std::move(m));
            error.clear();
        } catch(const std::exception& e) {
            info("Add model: ",e.what());error="加载失败，详见 atria.log";
        }
    }
    if(IsItemHovered())SetTooltip("在当前相机目标位置添加实例");
}
void Editor::lights(Settings& s,Renderer& r) {
    if(!s.pointLights.empty()) {
        choose("##whichLight",s.pointLights,light);
        auto& l=s.pointLights.at(light);
        if(light>=s.lights) {
            TextColored(accent,"该灯超出当前启用数量");SameLine();
            if(SmallButton("启用"))s.lights=light+1;
        }
        PushItemWidth(-78);
        drag3("位置",l.position,.015f);
        ColorEdit3("颜色",glm::value_ptr(l.color),ImGuiColorEditFlags_NoOptions|ImGuiColorEditFlags_Float);
        DragFloat("强度",&l.intensity,.08f,0,10000,"%.2f",ImGuiSliderFlags_AlwaysClamp);
        DragFloat("半径",&l.radius,.025f,.05f,1000,"%.2f m",ImGuiSliderFlags_AlwaysClamp);
        int kind=int(l.marker);
        if(Combo("标记",&kind,"隐藏\0光点\0火焰\0"))l.marker=Marker(kind);
        PopItemWidth();
        Checkbox("投射阴影",&l.castsShadow); SameLine(147);Checkbox("闪烁",&l.flicker);
        if(l.castsShadow) {
            int n=int(std::count_if(s.pointLights.begin(),s.pointLights.begin()+light,[](const auto& p){return p.castsShadow;}));
            if(!s.localShadows)TextColored(accent,"请在设置中开启点光阴影");
            else if(n>=s.shadowBudget)TextColored(accent,"当前阴影预算已满");
            else if(light<s.lights)TextColored(cyan,"阴影槽位 %d",n+1);
        }
    }
    BeginDisabled(s.pointLights.size()>=maxLights);
    if(Button("添加点光",{142,28}))addLamp(s);
    EndDisabled();SameLine();
    BeginDisabled(s.pointLights.empty());
    if(Button("移除点光",{-1,28})&&!s.pointLights.empty()) {
        s.pointLights.erase(s.pointLights.begin()+light);
        if(light<s.lights)--s.lights;
        light=std::max(0,light-1);
    }
    EndDisabled();
    Separator();
    TextColored(quiet,"手动 %zu   /   生成 %d   /   启用 %d",s.pointLights.size(),
                std::max(0,s.lights-int(s.pointLights.size())),s.lights);
    PushItemWidth(-84);
    SliderInt("阴影预算",&s.shadowBudget,0,maxLocalShadows,"%d",ImGuiSliderFlags_AlwaysClamp);
    SliderInt("启用灯数",&s.lights,0,s.lightLimit(),"%d",ImGuiSliderFlags_Logarithmic|ImGuiSliderFlags_AlwaysClamp);
    PopItemWidth();
    Checkbox("显示光源标记",&s.markers);
    TextColored(quiet,"投影 %d 盏   /   本帧重画 %d 面",r.activeCubes,r.redrawnFaces);
    if(IsItemHovered())SetTooltip("投影按列表顺序分配。改变位置或半径会更新阴影，仅改强度会复用深度图。");
}
void Editor::environment(Settings& s,Renderer& r) {
    label("相机");
    auto previous=s.camera;
    PushItemWidth(-82);
    drag3("视点",s.camera.eye,.015f);
    drag3("目标",s.camera.look,.015f);
    if(glm::length(glm::cross(s.camera.look-s.camera.eye,vec3(0,1,0)))<.0001f)s.camera=previous;
    SliderFloat("视场角",&s.camera.fov,6,149,"%.1f",ImGuiSliderFlags_AlwaysClamp);
    DragFloat("移动速度",&s.moveSpeed,.025f,.01f,100,"%.2f",ImGuiSliderFlags_AlwaysClamp);
    DragFloat("近平面",&s.camera.nearClip,.005f,.005f,std::min(s.camera.farClip-.001f,100.f),"%.3f",ImGuiSliderFlags_AlwaysClamp);
    DragFloat("远平面",&s.camera.farClip,.1f,std::max(s.camera.nearClip+.001f,.01f),10000.f,"%.2f",ImGuiSliderFlags_AlwaysClamp);
    Separator();
    if(!s.camera.validSlice(s.camera.firstSlice))s.camera.firstSlice=0;
    label("环境与日光");
    std::set<string> envs;
    for(const auto& p:r.presets)envs.insert(p.environment);
    if(BeginCombo("环境贴图",s.environment.c_str())) {
        for(auto& file:envs)if(Selectable(file.c_str(),file==s.environment)) {
            try {
                Preset p;p.environment=file;
                r.cache.ensure(p,r.pipe.ibl);
                s.environment=file;error.clear();
            }catch(const std::exception& e) {
                info("Environment: ",e.what());error="加载失败，详见 atria.log";
            }
        }
        EndCombo();
    }
    int sky=int(s.sky.style);
    if(Combo("背景",&sky,"环境贴图\0渐变天空\0摄影棚\0"))s.sky.style=SkyMode(sky);
    auto direction=s.sun;
    if(drag3("日光方向",direction,.005f,-1,1)&&glm::length(direction)>.0001f)s.sun=glm::normalize(direction);
    drag3("日光颜色",s.sunColor,.025f,0,1000);
    drag3("阴影中心",s.shadowCenter,.02f);
    DragFloat("阴影半径",&s.shadowExtent,.05f,.05f,1000,"%.2f",ImGuiSliderFlags_AlwaysClamp);
    PopItemWidth();
    Checkbox("原地环视",&s.panorama);
}
void Editor::draw(Settings& s,Renderer& r,float w,float h,ImGuiWindowFlags flags) {
    SetNextWindowPos({w-18,76},{},ImVec2(1,0));
    SetNextWindowSize({366,std::min(632.f,h-165.f)});
    Begin("##inspector",nullptr,flags);
    PushStyleVar(ImGuiStyleVar_ItemSpacing,{7,4});
    PushStyleVar(ImGuiStyleVar_FramePadding,{7,4});
    TextColored(accent,"场景编辑");SameLine(100);
    TextColored(quiet,"%zu 个实例  /  %zu 份资源",r.items.size(),r.sceneResources);
    SameLine(298);if(SmallButton("重置"))requestReset=true;
    const char* pages[]={"模型","点光","环境"};
    for(int i=0;i<3;i++) {
        if(i)SameLine();
        bool selected=(i==tab);
        if(selected) {
            PushStyleColor(ImGuiCol_Button,ImVec4(.18f,.34f,.35f,1));
            PushStyleColor(ImGuiCol_Text,cyan);
        }
        if(Button(pages[i],{i==2?-1.f:107.f,28}))tab=i;
        if(selected)PopStyleColor(2);
    }
    Separator();
    PushID(tab);
    if(BeginChild("##params",{0,-45},ImGuiChildFlags_None)) {
        if(tab==0)models(s,r);
        if(tab==1)lights(s,r);
        if(tab==2)environment(s,r);
        if(!error.empty())TextColored(accent,"%s",error.c_str());
    }
    EndChild();PopID();
    Separator();
    if(Button("导出 JSON   Ctrl+S",{168,30}))requestSave=true;
    SameLine();if(Button("重载配置   F6",{-1,30}))requestReload=true;
    PopStyleVar(2);End();
}
} // namespace atria
