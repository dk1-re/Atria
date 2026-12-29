#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "interactive.hpp"
#include "validation.hpp"
#include "editor.hpp"
#include "layer_panel.hpp"
#include "profiler.hpp"
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

namespace atria {
namespace {
using namespace ImGui;
constexpr ImVec4 accent{.97f,.73f,.36f,1}, quiet{.66f,.73f,.78f,1};
const char* pruningLabels[]={"包围盒","视锥侧面","可见范围","紧凑分簇"};
const char* rateLabels[]={"自适应 · 近灯保护","逐采样光照","仅按归属共享"};
const char* pathLabels[]={"逐灯","分块","分簇","延迟"};
const char* views[]={"最终画面","光源热力图","深度分层","世界法线","日光阴影","环境光遮蔽","基础色","点光贡献","金属度与粗糙度","点光阴影",
    "G · 基础色","G · 法线","G · 材质","G · 深度","G · 自发光","4x · 覆盖类型"};
const char* stages[]={"阴影","深度","筛灯","遮蔽与雾","着色","后处理"};
const ImU32 colors[]={
    IM_COL32(100,136,210,255),IM_COL32(180,157,236,255),IM_COL32(98,230,210,255),
    IM_COL32(102,193,225,255),IM_COL32(245,179,85,255),IM_COL32(246,121,90,255)};
constexpr ImGuiWindowFlags floating=ImGuiWindowFlags_NoTitleBar|ImGuiWindowFlags_NoResize|
   ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoDocking|ImGuiWindowFlags_NoFocusOnAppearing;

struct Panel {
    bool lab=false;
    PerformancePanel perf;
    void togglePerformance(Settings& s){
        perf.visible=!perf.visible;perf.clear();show=true;
        settings=help=editor.open=lab=layers.open=stats=s.showVisibility=false;
    }
    LayerPanel layers;
    bool show=true,settings=false,help=false,spin=false,touring=false,stats=false;
    int probeCount=-1,probeSlice=-1;
    double nextProbe=0;
    bool right=false,fullscreen=false,needsPhoto=false;
    int px=0,py=0,pw=0,ph=0;
    float tourTime=0;
    double noticeUntil=0, nextStats=0, nextVisibility=0;
    Visibility visibility;
    Surface overview;
    int observedLights=-1;
    string notice;
    GridStats grid;
    Timings smooth;
    ImFont* regular=nullptr;
    ImFont* title=nullptr;
    ImVector<ImWchar> glyphs;
    fs::path dropped,lastSaved;
    bool refreshFonts=false;
    void queueDrop(int files,const char** paths) {
        show=true;
        if(files!=1) {toast("请拖入一份 JSON 配置");return;}
        auto path=pathFromUTF8(paths[0]);
        if(_wcsicmp(path.extension().c_str(),L".json")!=0) {toast("请拖入一份 JSON 配置");return;}
        dropped=path;editor.requestReload=true;
    }
    void fonts(const Renderer& renderer) {
        auto& io=GetIO();
        regular=title=nullptr;glyphs.clear();
        ImFontGlyphRangesBuilder ranges;
        ranges.AddRanges(io.Fonts->GetGlyphRangesChineseSimplifiedCommon());

        for(const auto& p:renderer.presets) {
            ranges.AddText(p.label.c_str());
            for(const auto& obj:p.models)ranges.AddText(obj.name.c_str());
            for(const auto& l:p.pointLights)ranges.AddText(l.name.c_str());
        }
        ranges.AddText("原分辨率输出重建双线性三次神经超分光追日影关闭原始采样空间滤波时间累积降噪时空双边单采样延迟渲染阴影步幅每像素射线日光角半径诊断完整画面结果历史长度置信度随镜头运动调节采样环形展廊扭结雕塑");
        ranges.AddText("延迟切换前向与单采样材质附件高精度紧凑布局几何透明仅支持已回到光照写入");
        ranges.AddText("共享光照仅按归属近灯保护邻域自适应边缘逐采样光照同一三角形天空轮廓几何交界分类模板额外每点材质");
        for(auto v:views)ranges.AddText(v);
        for(auto v:inspectLabels)ranges.AddText(v);
        for(auto v:reflectionLabels)ranges.AddText(v);
        for(auto v:sunFilterLabels)ranges.AddText(v);
        for(auto v:submissionLabels)ranges.AddText(v);
        ranges.AddText("提交方式视锥剔除候选批次进入着色遮挡保留切换绘制深度不支持当前硬件俯视图视野外几何相机显示绘制区域示意");
        ranges.AddText("半影角度光源半径范围距离接触阴影日光色调级联层级宽度分辨率原始地图叠加暖色越大远近柔软软化片区更新");
        ranges.AddText("镜面反射深度层级探针重拍合成着色器混合诊断步数追踪高光强度单采样切至进阶基础");
        ranges.AddText("抗锯齿时域锐化诊断拒绝旧帧青复用橙色红背景水平竖直移动越亮速度快运动矢量历史权重");

        ranges.AddText("地面展台材质球副本新灯个实例可见投射阴影变换位置旋转缩放等比角速度色调与原始的基础相乘复制移除从场景库添加模型载失败详单为秒。击数值直接输入该超出当前启用量颜强半径标记隐藏光点火焰闪烁请在设中开预算已满槽手动生成显示源盏帧重画按列表顺序分配改或会更仅深图机视目近平远环境日贴背渐天空摄棚方向心编辑份资导最终热力层世界法线遮蔽贡献金属粗糙筛雾着后处理全屏幕像素键极试回退候选鼠采样均悬停读取间柱状容监测诊断率清晰洋红簇霓渲剔烘焙锯齿眩晕辉暗曝顶滤抖锥截耗时漫游窗格盘镜头眺望感焦距体积剖析网局部飞行盔廊夜溢透暂冻结览几何浮叠染器切亮俯仰航凝固圆留存性能销关闭帮助右板操作说明恢参考逐路增轮廓整省略文件准错误绘凉穿情补充字形和保次三峰计每片元检查泛照内辨止张指南住降低升高拖滚绕继续磁无有运至");
        ranges.AddText("拖入请份览磁盘预重载成功展台草稿放弃弹窗文件撤销恢复直接");
        ranges.AddText("局部阴影启用投预算盏按面更新整灯本帧深度数据次绘制仅统计点光时间不含日单击查看这的空槽橙色重画青复用灰返回成片全部名切换暖受蓝遮挡格暂停运动恢复起滑行程周期相位往返");
        ranges.AddText("采样失败，详见深度分层全程对数合并首终点按住单击输入值。下方报告为时的静止帧夜幕中庭可选用四个测试机位热力图同照切换后量比较两种灯像素不透明表面平均候回退有效索引各覆盖由近至远米内半径与朝向计一致画没默认景走廊俯视或当前模式支持");
        ranges.AddText("定格固定在秒关闭标记使用单采样当前模式不支持恢");
        ranges.AddText("逐灯分块簇切换管线同网格像素自动回退紫色使用光源热力图位置");
        ranges.AddText("包围盒视锥侧面可见范围紧凑分簇筛选模式活动槽回退像素透明不透明天空切换列表紫色深度");
        ranges.AddText("晷软影旋结日光追绘制超分神经降噪重建原始采样循环档位均衡质量双网络预设仅光栅切换诊断屏内外命中屏幕反射滤波结果恢复返回最终画面时空双边完整");
        for(auto label:passLabels)ranges.AddText(label);
        ranges.AddText("帧分析最近导出性能记录已保存无法等候完整时间戳提交均值自适应预算需要原分辨率光追最终画面固定自动射线阶段最慢项全部资源逻辑峰值纹理缓冲备用本地非驱动报告进程用量可能包含额外开销网格复用次跳过计时帧");
        ranges.AddText("不含界面与显示等待滑动窗口剩余时间恢复默认档内部刷新实时暂停目标");
        ranges.BuildRanges(&glyphs);
        ImFontConfig cfg;cfg.OversampleH=2;cfg.OversampleV=1;
        const char* font="C:/Windows/Fonts/msyh.ttc";
        if(!fs::exists(font))font="C:/Windows/Fonts/simhei.ttf";
        if(fs::exists(font)) regular=io.Fonts->AddFontFromFileTTF(font,16.f,&cfg,glyphs.Data);
        if(!regular) regular=io.Fonts->AddFontDefault();
        if(fs::exists("C:/Windows/Fonts/segoeuib.ttf"))
            title=io.Fonts->AddFontFromFileTTF("C:/Windows/Fonts/segoeuib.ttf",19.f);
        if(!title)title=regular;
    }
    void init(GLFWwindow* w,const Renderer& renderer) {
        IMGUI_CHECKVERSION();CreateContext();
        auto& io=GetIO();io.IniFilename=nullptr;io.LogFilename=nullptr;
        auto& st=GetStyle();StyleColorsDark();
        st.WindowRounding=14;st.ChildRounding=10;st.FrameRounding=7;st.GrabRounding=5;
        st.PopupRounding=9;st.ScrollbarSize=8;st.WindowBorderSize=1;
        st.WindowPadding={15,13};st.ItemSpacing={8,8};st.FramePadding={8,5};
        st.Colors[ImGuiCol_WindowBg]={.041f,.055f,.077f,.94f};
        st.Colors[ImGuiCol_PopupBg]={.053f,.069f,.095f,.99f};
        st.Colors[ImGuiCol_Text]={.94f,.96f,.98f,1};
        st.Colors[ImGuiCol_Border]={.8f,.87f,.94f,.16f};
        st.Colors[ImGuiCol_FrameBg]={.15f,.18f,.22f,.8f};
        st.Colors[ImGuiCol_FrameBgHovered]={.22f,.26f,.30f,.88f};
        st.Colors[ImGuiCol_FrameBgActive]={.24f,.28f,.33f,.9f};
        st.Colors[ImGuiCol_Button]={.13f,.16f,.20f,.85f};
        st.Colors[ImGuiCol_ButtonHovered]={.25f,.3f,.34f,.95f};
        st.Colors[ImGuiCol_ButtonActive]={.32f,.35f,.39f,1};
        st.Colors[ImGuiCol_Header]={.27f,.22f,.16f,1};
        st.Colors[ImGuiCol_HeaderHovered]={.24f,.26f,.28f,1};
        st.Colors[ImGuiCol_CheckMark]=accent;
        st.Colors[ImGuiCol_SliderGrab]={.72f,.46f,.18f,.73f};
        st.Colors[ImGuiCol_SliderGrabActive]={.78f,.42f,.15f,.91f};
        fonts(renderer);
        glfwSetWindowUserPointer(w,this);
        glfwSetDropCallback(w,[](GLFWwindow* win,int files,const char** paths){
            static_cast<Panel*>(glfwGetWindowUserPointer(win))->queueDrop(files,paths);
        });
        require(ImGui_ImplGlfw_InitForOpenGL(w,true),"ImGui GLFW initialization");
        require(ImGui_ImplOpenGL3_Init("#version 450 core"),"ImGui OpenGL initialization");
    }
    void shutdown(){
        ImGui_ImplOpenGL3_Shutdown();ImGui_ImplGlfw_Shutdown();DestroyContext();
    }
    void toast(string s,double sec=2.){notice=std::move(s);noticeUntil=glfwGetTime()+sec;}
    std::map<int,Settings> drafts;
    Editor editor;
    void scene(Settings& s,Renderer& r,int i) {
        try {
            if(!touring && s.scene>=0)drafts[s.scene]=s;
            const auto saved=drafts.find(i);
            const Preset& def=saved!=drafts.end()?static_cast<const Preset&>(saved->second):r.presets.at(i);
            r.cache.ensure(def,r.pipe.ibl);
            s.select(i,def);spin=false;touring=false;
            if(saved!=drafts.end()) {
                const auto& draft=saved->second;
                s.lightGain=draft.lightGain;s.sunGain=draft.sunGain;
                s.sunTurn=draft.sunTurn;s.aoGain=draft.aoGain;
            }
            editor.reset();nextStats=nextProbe=0;
            layers.ready=false;layers.request=layers.open;
        } catch(const std::exception& ex) {
            info("Scene selection: ",ex.what());toast("场景加载失败，详见 atria.log",4.);
        }
    }
    void beginTour(Settings& s,Renderer& r) {
        if(touring) {
            scene(s,r,s.scene);
            return;
        }
        if(s.scene>=0)drafts[s.scene]=s;
        touring=true;spin=false;editor.open=false;layers.open=false;
        tourTime=0;s.select(0,r.presets[0]);s.animate=true;
        if(s.reflections==Reflections::Off&&!s.rt)s.path=RenderPath::Clustered;
        s.shadows=true;s.ibl=true;s.ssao=true;s.normalMap=true;
        s.localShadows=true;
    }
    void toggleEditor(Settings& s,Renderer& r) {
        if(touring)beginTour(s,r);
        show=true;editor.open=!editor.open;settings=false;help=false;lab=layers.open=false;
    }
    void toggleLab() {
        lab=!lab;show=true;layers.open=settings=help=stats=editor.open=false;
    }
    void toggleLayers(Settings& s,Renderer& r) {
        if(touring)beginTour(s,r);
        show=true;lab=settings=help=stats=editor.open=false;
        layers.toggle(s);if(layers.open){spin=false;if(s.viewMode>=10)s.viewMode=0;}
    }
    void actions(Settings& s,Renderer& r,const fs::path& out) {
        if(editor.requestSave) {
            editor.requestSave=false;
            try {
                auto stamp=std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::system_clock::now().time_since_epoch()).count();
                const string filename=s.name+"-"+std::to_string(stamp)+".json";
                exportPreset(s,out/filename);lastSaved=out/filename;
                info("Saved config: ",utf8(out/filename));
                toast("已导出 "+filename,3);
            } catch(const std::exception& ex) {
                info("Export: ",ex.what());toast("导出失败，详见 atria.log",4);
            }
        }
        if(editor.requestReset) {
            editor.requestReset=false;
            int i=s.scene;
            drafts.erase(i);s=Settings{};
            s.select(i,r.presets.at(i));editor.reset();
            touring=spin=false;toast("已重置当前场景");
        }
        if(editor.requestReload) {
            editor.requestReload=false;
            try {
                fs::path source;source.swap(dropped);
                r.reloadScenes(s,source);drafts.clear();editor.reset();refreshFonts=true;
                touring=spin=false;nextStats=nextProbe=0;
                layers.ready=false;layers.request=layers.open;
                toast("已重载场景和资源");
            } catch(const std::exception& ex) {
                info("Scene reload: ",ex.what());
                toast("重载失败，保留当前场景。详见 atria.log",4.);
            }
        }
    }
    void choosePath(Settings& s,RenderPath path) {
        if(path!=RenderPath::Deferred)s.chooseReflections(Reflections::Off);
        s.path=path;nextStats=nextProbe=0;layers.open=false;
        if(!s.usesLists()&&s.viewMode==1)s.viewMode=0;
        if(!s.deferred()&&s.viewMode>=10)s.viewMode=0;
        toast(pathLabels[int(path)]);
    }
    void showcase(Settings& s,Renderer& r,int preset) {
        if(!r.sampleOwnership&&preset){toast("当前模式不支持光追");return;}
        layers.open=lab=false;
        if(r.sampleOwnership&&r.pipe.indirect.available)s.submission=Submission::Indirect;
        s.chooseShowcase(preset);
        nextStats=nextProbe=0;
        r.temporal.invalidate();r.rays.invalidate();
    }
    void nextView(Settings& s,int mode) {
        s.viewMode=mode;s.inspect=Inspect::Final;s.rtView=0;
        if(mode==1&&!s.usesLists())s.path=RenderPath::Clustered;
        if(mode==5) s.ssao=true;
        if(mode==4) s.shadows=true;
        if(mode==9)s.localShadows=true;
    }
    bool button(const char* label,bool active,float size=0) {
        if(active) {
            PushStyleColor(ImGuiCol_Button,accent);
            PushStyleColor(ImGuiCol_ButtonHovered,ImVec4(1,.82f,.49f,1));
            PushStyleColor(ImGuiCol_ButtonActive,ImVec4(.88f,.64f,.31f,1));
            PushStyleColor(ImGuiCol_Text,ImVec4(.09f,.075f,.04f,1));
        }
        bool hit=Button(label,{size,30});
        if(active)PopStyleColor(4);
        return hit;
    }
    void timings(Renderer& r,const Settings& s) {
        auto& t=r.targets;
        TextColored(quiet,"%d x %d    /    %d 次绘制",t.w,t.h,r.drawCalls);
        TextColored(quiet,"%zu 个三角形    /    %s",r.triangles,t.samples>1?"4x MSAA":s.useTemporal()?"TAA":s.fxaa?"FXAA":"1x");
        auto d=GetWindowDrawList();auto p=GetCursorScreenPos();
        float width=282, offset=0;
        for(int i=0;i<6;i++) {
            float amount=float(smooth.ms[i]/std::max(.0001,smooth.total()))*width;
            d->AddRectFilled({p.x+offset,p.y+2},{p.x+offset+amount,p.y+9},colors[i]);
            offset+=amount;
        }
        Dummy({width,11});
        if(BeginTable("pass",2,ImGuiTableFlags_SizingStretchSame,{282,0})) {
            for(int i=0;i<6;i++) {
                TableNextColumn();auto pos=GetCursorScreenPos();
                GetWindowDrawList()->AddCircleFilled({pos.x+4,pos.y+8},3.4f,colors[i],12);
                SetCursorPosX(GetCursorPosX()+13);TextUnformatted(stages[i]);
                SameLine();TextColored(quiet,"%.2f",smooth.ms[i]);
            }
            EndTable();
        }
        if(s.deferred()) {
            TextColored(quiet,"G-buffer  %.2f MiB    /    %d B/px",double(GBuffer::payload(t.w,t.h,s.packed,s.samples))/1048576.,s.samples*(s.packed?16:32));
            if(s.samples==4&&s.viewMode!=15) {
                if(s.splitLighting())Text("%s  /  + %.2f MiB",rateLabels[int(s.rate)],double(t.edgeBytes)/1048576.);
                else TextUnformatted("逐采样光照  /  4x");
            }
            Text("写入 %.2f    光照 %.2f    透明 %.2f",smooth.shading[1],smooth.shading[2],smooth.shading[3]);
        }
        if(s.usesLists()) {
            if(r.tiled())TextColored(quiet,"分块 %d x %d    /    容量 %d",r.tilesX,r.tilesY,capacity);
            else if(r.compact())TextColored(quiet,"紧凑 %d x %d x %d    /    活动 %u",fineX,fineY,fineZ,grid.active);
            else TextColored(quiet,"分簇 %d x %d x %d    /    容量 %d",gridX,gridY,gridZ,capacity);
            Text("平均 %.1f   峰值 %u   回退 %u",grid.mean,grid.peak,grid.overflow);
        } else TextColored(quiet,"逐灯计算    每个片元检查 %d 盏灯",s.lights);
    }
    bool advanced=false;
    bool showsMap(const Settings& s)const {
        return show&&s.showVisibility&&s.submission!=Submission::Cpu
            &&!editor.open&&!lab&&!layers.open&&s.inspect==Inspect::Final&&s.viewMode==0;
    }
    void mapWindow(float w,float h,ImGuiWindowFlags flags){
        if(!overview.color.id)return;
        float side=std::clamp(std::min(h-282.f,w*.25f),145.f,290.f);
        SetNextWindowPos({18,h-87},{},ImVec2(0,1));
        Begin("##overview",nullptr,flags|ImGuiWindowFlags_NoInputs);
        TextColored(accent,"GPU  /  俯视图    F4");Separator();
        Image(ImTextureID(overview.color.id),{side,side},{0,1},{1,0});
        TextColored({.3f,.92f,.79f,1},"着色  %zu",visibility.emitted);SameLine();
        TextColored({1,.6f,.3f,1},"遮挡  %zu",visibility.occluded);
        if(side>220)SameLine();
        TextColored(quiet,"视野外  %zu",visibility.culled);
        End();
    }
    void sliders(Renderer& r,Settings& s,float W,float H) {
        SetNextWindowPos({W-18,78},{},ImVec2(1,0));
        float h=std::min(630.f,H-166);
        SetNextWindowSize({336,std::min(std::max(h,198.f),550.f)});
        Begin("##panel",nullptr,floating);
        if(button("基础",!advanced,78))advanced=false;SameLine();
        if(button("进阶  F3",advanced,104))advanced=true;SameLine(238);
        if(SmallButton("重置")) {
            editor.requestReset=true;
        }
        Separator();
        PushStyleVar(ImGuiStyleVar_ItemSpacing,{8,5});
        if(!advanced){
        for(int i=0;i<IM_ARRAYSIZE(pathLabels);++i){
            if(i)SameLine();
            if(button(pathLabels[i],s.path==RenderPath(i),65))choosePath(s,RenderPath(i));
        }
        PushItemWidth(183);
        if(s.tiled()) {
            int size=s.tileSize==0?0:s.tileSize==16?1:2;
            if(Combo("分块尺寸",&size,"24 x 15 同网格\0" "16 x 16 像素\0" "32 x 32 像素\0")){
                s.tileSize=size==0?0:size==1?16:32;nextStats=nextProbe=0;
            }
        }
        if(s.deferred()) {
            int layout=s.packed?1:0;
            if(Combo("材质布局",&layout,"高精度  32 B/点\0" "紧凑  16 B/点\0"))s.packed=layout!=0;
            if(s.samples==4){
                int lighting=int(s.rate);
                if(Combo("4x 光照  N",&lighting,rateLabels,IM_ARRAYSIZE(rateLabels)))s.rate=MsaaLighting(lighting);
            }
        }
        if(!s.tiled()&&s.usesLists()){
            int prune=int(s.pruning);
            if(Combo("筛选模式",&prune,pruningLabels,IM_ARRAYSIZE(pruningLabels))){
                s.pruning=Pruning(prune);nextStats=nextProbe=0;
            }
        }
        SliderInt("点光源", &s.lights,0,s.lightLimit(),"%d",ImGuiSliderFlags_Logarithmic|ImGuiSliderFlags_AlwaysClamp);
        SliderFloat("点光强度",&s.lightGain,0,2,"%.2f");
        SliderFloat("曝光",&s.exposure,-3.f,3.f,"%+.2f EV");
        SliderFloat("日光角度",&s.sunTurn,-180.f,180.f,"%.1f");
        SliderFloat("日光强度",&s.sunGain,0.f,3.f,"%.2f");
        SliderFloat("环境亮度",&s.ambient,0.f,2.f,"%.2f");
        SliderFloat("泛光",&s.bloom,0,.35f,"%.3f");
        SliderFloat("体积雾",&s.fog,0,.18f,"%.3f");
        SliderFloat("遮蔽强度",&s.aoGain,0,2,"%.2f");
        PopItemWidth();
        if(BeginTable("effects",2)) {
            TableNextColumn();if(Checkbox("日光阴影",&s.shadows)&&!s.shadows&&s.sunView())s.inspect=Inspect::Final;
            TableNextColumn();Checkbox("环境光照",&s.ibl);
            TableNextColumn();Checkbox("法线贴图",&s.normalMap);
            TableNextColumn();Checkbox("环境光遮蔽",&s.ssao);
            TableNextColumn();BeginDisabled(!s.shadowBudget);Checkbox("点光阴影",&s.localShadows);EndDisabled();
            TableNextColumn();Checkbox("显示光源",&s.markers);
            EndTable();
        }
        }
        if(advanced){
            int submission=int(s.submission);
            BeginDisabled(!r.pipe.indirect.available||!r.sampleOwnership);
            SetNextItemWidth(181);
            if(Combo("绘制提交 F10",&submission,submissionLabels,3)){
                s.submission=Submission(submission);nextVisibility=0;
                if(!submission)s.showVisibility=false;
            }
            EndDisabled();
            if(r.stream.active&&s.submission!=Submission::Cpu){
                Checkbox("显示俯视图  F4",&s.showVisibility);
                TextColored(accent,"保留 %zu / %zu     MDI %d + %d",visibility.emitted,
                            visibility.candidates,r.depthDraws,r.opaqueDraws);
                TextColored(quiet,"视锥剔除 %zu    遮挡剔除 %zu",visibility.culled,visibility.occluded);
            }
            Separator();
        }
        SetNextItemWidth(181);
        Combo("输出重建",&s.upscale,"原分辨率\0双线性 2x\0双三次 2x\0神经超分 2x\0");
        if(s.upscale)TextColored(quiet,"%d x %d  ->  %d x %d",r.targets.w,r.targets.h,r.finalSurface().width,r.finalSurface().height);
        int method=s.aaMode();
        SetNextItemWidth(181);
        if(Combo("抗锯齿  F7",&method,"关闭\0FXAA\0TAA\0" "4x MSAA\0"))s.chooseAA(method);
        int filter=s.rt;
        SetNextItemWidth(181);
        if(Combo("光追日影",&filter,"关闭\0原始采样\0空间滤波\0时间累积\0神经降噪\0时空双边\0"))s.chooseRays(filter);
        if(s.rt){
            if(!s.useRays())TextColored(quiet,"请切换至单采样延迟渲染并开启阴影");
            if(advanced){
                SetNextItemWidth(181);SliderInt("光追步幅",&s.rtStride,1,4,"%d",ImGuiSliderFlags_AlwaysClamp);
                SetNextItemWidth(181);SliderInt("每像素射线",&s.rtSamples,1,8,"%d",ImGuiSliderFlags_AlwaysClamp);
                SetNextItemWidth(181);SliderFloat("日光角半径",&s.rtAngle,.05f,16.f,"%.2f deg",ImGuiSliderFlags_AlwaysClamp);
                SetNextItemWidth(181);
                if(Combo("光追诊断",&s.rtView,"完整画面\0原始采样\0滤波结果\0历史长度\0重建置信度\0")){
                    s.inspect=Inspect::Final;s.viewMode=0;
                }
                if(s.useRays())TextColored(quiet,"BVH  %zu 面   %zu 实例   %.1f MiB",r.rays.world.triangles.size(),
                    r.rays.world.instances.size(),r.rays.world.bytes/1048576.);
            }
        }
        if(s.taa&&advanced){
            bool adaptive=s.resolve!=0;
            if(Checkbox("随镜头运动调节采样",&adaptive))s.resolve=adaptive?1:0;
            SetNextItemWidth(181);SliderFloat("时间锐化",&s.sharpen,0,1,"%.2f");
            int inspect=s.inspect<=Inspect::History?int(s.inspect):0;
            SetNextItemWidth(181);
            if(Combo("时间诊断",&inspect,inspectLabels,3)){s.inspect=Inspect(inspect);s.viewMode=0;}
        }
        if(advanced){
            Separator();
            int mode=int(s.reflections);
            SetNextItemWidth(181);
            if(Combo("镜面反射  F8",&mode,reflectionLabels,5))s.chooseReflections(Reflections(mode));
            if(s.reflections!=Reflections::Off){
                if(s.useBounce()&&!s.rt){
                    SetNextItemWidth(181);SliderInt("光追步幅",&s.rtStride,1,4,"%d",ImGuiSliderFlags_AlwaysClamp);
                }
                int layer=s.reflectionView()?int(s.inspect)-2:0;
                const char* layersList[]{inspectLabels[0],inspectLabels[3],inspectLabels[4],inspectLabels[5],inspectLabels[6],inspectLabels[7]};
                SetNextItemWidth(181);
                if(Combo("反射诊断",&layer,layersList,6)){s.inspect=layer?Inspect(layer+2):Inspect::Final;s.viewMode=0;}
                if(s.inspect==Inspect::HiZ){
                    SetNextItemWidth(181);SliderInt("深度层级",&s.hiLevel,0,std::max(1,r.hiZ.levels-1));
                }
                if(s.useSSR()){SetNextItemWidth(181);SliderInt("追踪步数",&s.raySteps,8,192);}
                SetNextItemWidth(181);SliderFloat("反射强度",&s.reflectGain,0,1,"%.2f");
                if(s.useProbes()&&Button("重拍反射探针")){r.reflections.dirty=true;r.temporal.invalidate();}
            }
        }
        if(advanced){
            Separator();
            int light=int(s.sunFilter);
            SetNextItemWidth(181);
            if(Combo("日光阴影  F9",&light,sunFilterLabels,3)){s.chooseRays(0);s.lightMode(SunFilter(light),s.contact);}
            if(s.sunFilter!=SunFilter::Fixed){
                int size=s.cascadeSize==512?0:s.cascadeSize==1024?1:2;
                SetNextItemWidth(181);
                if(Combo("每级分辨率",&size,"512\0" "1024\0" "2048\0")){s.cascadeSize=512<<size;r.temporal.invalidate();}
                if(s.sunFilter==SunFilter::Soft){
                    SetNextItemWidth(181);SliderFloat("日光半径",&s.sunRadius,.05f,4.f,"%.2f deg",ImGuiSliderFlags_AlwaysClamp);
                }
            }
            if(Checkbox("接触阴影",&s.contact)){
                if(s.contact){s.chooseRays(0);s.shadows=true;}
                else if(s.inspect==Inspect::Contact)s.inspect=Inspect::Final;
            }
            if(s.contact){
                SetNextItemWidth(181);SliderFloat("追踪距离",&s.contactLength,.05f,1.5f,"%.2f m",ImGuiSliderFlags_AlwaysClamp);
            }
            int debug=s.sunView()?int(s.inspect)-7:0;
            const char* shadowLayers[]{inspectLabels[0],inspectLabels[8],inspectLabels[9],inspectLabels[10]};
            SetNextItemWidth(181);
            if(Combo("日光诊断",&debug,shadowLayers,4)){
                s.inspect=debug?Inspect(7+debug):Inspect::Final;s.viewMode=0;
                if(debug){s.chooseRays(0);s.shadows=true;}
                if(debug==1&&s.sunFilter==SunFilter::Fixed)s.sunFilter=SunFilter::Cascaded;
                if(debug==2)s.sunFilter=SunFilter::Soft;
                if(debug==3)s.contact=true;
            }
        }
        int scale=s.scale<.7f?0:s.scale<.9f?1:2;
        SetNextItemWidth(181);
        if(Combo("内部分辨率",&scale,"60%\0" "75%\0" "100%\0"))s.scale=scale==0?.6f:(scale==1?.75f:1.f);
        PopStyleVar();
        End();
    }
    void draw(Renderer& r,Settings& s) {
        auto size=GetIO().DisplaySize;
        const float w=size.x,h=size.y;
        if(!show)return;
        const auto flags=floating|ImGuiWindowFlags_AlwaysAutoResize|ImGuiWindowFlags_NoScrollbar;
        SetNextWindowPos({18,16});
        PushStyleVar(ImGuiStyleVar_WindowPadding,{14,11});
        Begin("##identity",nullptr,flags);
        auto d=GetWindowDrawList();auto p=GetCursorScreenPos();
        const ImU32 tint=IM_COL32(252,187,88,255);
        d->AddTriangle({p.x,p.y+20},{p.x+10,p.y+1},{p.x+20,p.y+20},tint,2.1f);
        d->AddCircleFilled({p.x+10,p.y+14},2.6f,tint,14);
        Dummy({24,21});SameLine();
        PushFont(title);TextUnformatted("ATRIA  3.1");PopFont();SameLine(159);
        const char* visibilityViews[]={"完整画面","原始采样","滤波结果","历史长度","重建置信度"};
        bool diagnostic=s.useRays()&&!s.viewMode&&s.rtView&&s.inspect==Inspect::Final;
        const char* activeView=diagnostic?visibilityViews[s.rtView]:
              !s.viewMode&&s.inspect!=Inspect::Final?inspectLabels[int(s.inspect)]:views[s.viewMode];
        SetCursorPosY(GetCursorPosY()+2);TextColored(quiet,"%s  /  %s",s.label.c_str(),activeView);
        End();
        if(w>740) {
            SetNextWindowPos({w-18,16},{},ImVec2(1,0));
            Begin("##status",nullptr,flags);
            TextColored(accent,"%.2f ms",smooth.total());SameLine();
            const bool indicate=s.path==RenderPath::Clustered&&s.pruning!=Pruning::Box;
            TextColored(quiet,"GPU   /   %d 灯   /   %s",s.lights,indicate?pruningLabels[int(s.pruning)]:pathLabels[int(s.path)]);
            if(w>=950&&(s.useRays()||s.useBounce()||s.upscale)){
                const char* methods[]={"","Raw","Spatial","Temporal","Neural","Guided"};
                const char* scales[]={"","  /  Linear 2x","  /  Cubic 2x","  /  Neural 2x"};
                SameLine();TextColored(accent,"%s%s%s",s.useRays()?methods[s.rt]:"",s.useBounce()?"  BVH":"",scales[s.upscale]);
            }
            if(w>=1130&&r.budget.enabled()){
                SameLine();TextColored(accent,"AUTO  L%d",r.budget.level);
            }
            End();
        }
        SetNextWindowPos({w*.5f,h-18},{},ImVec2(.5f,1));
        Begin("##strip",nullptr,flags);
        const int totalScenes=int(r.presets.size());
        if(totalScenes<=6&&w>=int(836+104*totalScenes)) {
            for(int i=0;i<totalScenes;i++) {
                if(i)SameLine();
                PushID(i);
                string name=std::to_string(i+1)+"  "+r.presets[i].label;
                if(button(name.c_str(),s.scene==i,96))scene(s,r,i);
                if(IsItemHovered())SetTooltip("%s",r.presets[i].label.c_str());
                PopID();
            }
        } else {
            SetNextItemWidth(w<815?130.f:166.f);
            SetCursorPosY(GetCursorPosY()+2);
            if(BeginCombo("##scenes",s.label.c_str())) {
                for(int i=0;i<totalScenes;++i) {
                    string label=std::to_string(i+1)+"  "+r.presets[i].label;
                    if(Selectable(label.c_str(),s.scene==i))scene(s,r,i);
                }
                EndCombo();
            }
        }
        SameLine();SetNextItemWidth(w<830?122.f:147.f);
        if((s.inspect!=Inspect::Final&&s.viewMode==0)||diagnostic){
            if(Button("返回最终画面",{w<830?122.f:147.f,30})){s.inspect=Inspect::Final;s.rtView=0;}
        }else if(Combo("##view",&s.viewMode,views,s.viewCount()))nextView(s,s.viewMode);
        if(w>=940){
            SameLine();
            if(button("3.1 预设",false,94))OpenPopup("##quality");
            if(BeginPopup("##quality")){
                const char* labels[]={"仅光栅  /  TAA","光追日影  /  神经降噪","均衡  /  自适应光追","质量  /  1:1 光追","双网络  /  神经超分"};
                for(int i=0;i<5;++i)if(Selectable(labels[i]))showcase(s,r,i);
                EndPopup();
            }
        }
        SameLine();if(button(touring?"停止":"漫游",touring,60))beginTour(s,r);
        SameLine();if(button("编辑",editor.open,60))toggleEditor(s,r);
        SameLine();if(button("阴影",lab,60))toggleLab();
        SameLine();if(button("分层",layers.open,60))toggleLayers(s,r);
        if(w>=1024){SameLine();if(button("性能 F12",perf.visible,94))togglePerformance(s);}
        SameLine();if(button("设置",settings,60)){settings=!settings;help=false;editor.open=false;lab=layers.open=false;}
        SameLine();if(button("帮助",help,60)){help=!help;settings=false;editor.open=false;lab=layers.open=false;}
        End();
        PopStyleVar();
        if(settings||editor.open||help||lab||layers.open||stats||s.showVisibility)perf.visible=false;
        if(perf.visible){
            auto result=perf.draw(r,s,w,h,title);
            if(!result.empty())toast(result);
        }
        if(editor.open)editor.draw(s,r,w,h,floating);
        if(lab)shadowPanel(r,s,smooth.localMs,w,h);
        if(layers.open)layers.draw(s,w,h);
        if(settings)sliders(r,s,w,h);
        if(showsMap(s)&&r.stream.active)mapWindow(w,h,flags);
        else if((settings&&w>=846)||(stats&&(!editor.open||w>=820))) {
            SetNextWindowPos({18,h-85},{},ImVec2(0,1));
            Begin("##profile",nullptr,flags);
            TextColored(accent,"GPU 耗时  /  ms"); SameLine(213);
            Text("%.2f ms",smooth.total());Separator();
            PushItemWidth(265);
            timings(r,s);
            TextColored(quiet,"%zu 个实例   /   %zu 个资源   /   %zu 张贴图",r.items.size(),r.sceneResources,r.textureCount);
            PopItemWidth();
            Dummy({285,1});
            End();
        }
        if(s.viewMode==1&&s.usesLists()&&r.framePath==s.path) {
            auto mouse=GetIO().MousePos;
            if(glfwGetTime()>=nextProbe) {
                nextProbe=glfwGetTime()+.12;
                if(mouse.x<0||mouse.x>=w||mouse.y<0||mouse.y>=h)mouse={w*.5f,h*.5f};
                int tx=std::clamp(int(mouse.x/w*r.targets.w),0,r.targets.w-1);
                int ty=std::clamp(int((1.f-mouse.y/h)*r.targets.h),0,r.targets.h-1);
                float depth=1.f;
                glGetTextureSubImage(r.targets.hdr.depth,0,tx,ty,0,1,1,1,GL_DEPTH_COMPONENT,GL_FLOAT,sizeof(float),&depth);
                float zn=s.camera.nearClip,zf=s.camera.farClip;
                float z=zn*zf/(zf-depth*(zf-zn));
                int nx=r.compact()?fineX:gridX,ny=r.compact()?fineY:gridY;
                int x=int((tx+.5f)*nx/r.targets.w),y=int((ty+.5f)*ny/r.targets.h);
                int slice=s.camera.sliceAt(z,r.compact()?fineZ:gridZ);
                Uint count=0;
                glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
                int cell=r.tiled()?r.tileIndex(tx,ty):x+nx*(y+ny*slice);
                if(r.compact()) {
                    glGetNamedBufferSubData(r.lookup,GLintptr(cell*sizeof(Uint)),sizeof(Uint),&count);
                    count=count==0xffffffffu?Uint(s.lights):count>>16u;
                }else glGetNamedBufferSubData(r.counts,GLintptr(cell*sizeof(Uint)),sizeof(Uint),&count);
                probeCount=depth<1.f?int(count):-1;probeSlice=slice;
            }
            SetNextWindowPos({18,69});Begin("##legend",nullptr,flags);
            TextColored(quiet,"候选灯数   /   鼠标位置");
            if(probeCount>=0&&s.tiled())Text("%d 盏灯    分块 %d x %d",probeCount,r.tilesX,r.tilesY);
            else if(probeCount>=0) Text("%d 盏灯    深度层 %d / %d",probeCount,probeSlice+1,r.compact()?fineZ:gridZ);
            else TextUnformatted("天空");
            auto a=GetCursorScreenPos();
            ImU32 stops[]={IM_COL32(14,31,71,255),IM_COL32(24,172,188,255),IM_COL32(237,150,51,255),IM_COL32(242,57,34,255)};
            for(int i=0;i<3;i++) GetWindowDrawList()->AddRectFilledMultiColor(
                {a.x+i*55,a.y},{a.x+(i+1)*55,a.y+5},stops[i],stops[i+1],stops[i+1],stops[i]);
            Dummy({165,6});TextColored(quiet,"0           8          32       64+");
            End();
        }
        if(s.viewMode==15&&s.deferred()&&s.samples==4) {
            SetNextWindowPos({18,69});Begin("##coverage",nullptr,flags);
            TextColored(quiet,"4x MSAA   /   覆盖类型");
            TextColored({.40f,.79f,.91f,1},"同一三角形");
            TextColored({1,.74f,.25f,1},"几何交界");
            TextColored({1,.39f,.51f,1},"天空轮廓");
            if(s.rate==MsaaLighting::Adaptive)TextColored({.33f,1,.69f,1},"近灯保护");
            End();
        }
        if(s.sunView()){
            SetNextWindowPos({18,69});Begin("##sun",nullptr,flags);
            if(s.inspect==Inspect::Cascades){
                constexpr ImVec4 palette[]={{.18f,.83f,.72f,1},{.32f,.57f,.98f,1},{.98f,.69f,.27f,1},{.82f,.44f,.93f,1}};
                for(int i=0;i<4;++i)TextColored(palette[i],"C%d    %.1f m    /    %.1f mm",i+1,r.cascades.farEnds[i],1000*r.cascades.texel[i]);
            }else if(s.inspect==Inspect::Radius)TextColored(accent,"半影半径    0 - 10 cm");
            else TextColored(accent,"暖色    /    接触阴影");
            End();
        }
        if(s.useBounce()&&s.inspect==Inspect::Hits) {
            SetNextWindowPos({18,69});Begin("##bvh",nullptr,flags);
            TextColored({1,.54f,.23f,1},"橙色   屏幕外命中");
            TextColored({.23f,.94f,.8f,1},"青色   屏幕内命中");
            End();
        }
        if(s.useTemporal()&&(s.inspect==Inspect::History||s.inspect==Inspect::Velocity)){
            SetNextWindowPos({18,69});Begin("##temporal",nullptr,flags);
            if(s.inspect==Inspect::History){
                TextColored({1,.42f,.25f,1},"橙红   拒绝旧帧");
                TextColored({.23f,.94f,.8f,1},"青色   复用历史");
            } else {
                TextColored(quiet,"运动矢量   /   当前到上一帧");
                TextUnformatted("红色水平，绿色竖直");
            }
            End();
        }
        if(help) {
            SetNextWindowPos({w-18,76},{},ImVec2(1,0));
            SetNextWindowSizeConstraints({320,130},{400,std::max(135.f,h-164)});
            Begin("##help",nullptr,floating|ImGuiWindowFlags_AlwaysAutoResize);
            TextColored(accent,"操作指南");SameLine();TextColored(quiet,"可拖入 JSON");Separator();
            const char* shortcuts[][2]={
                {"W A S D","移动相机，按住 Shift 加速"},{"Q / E","降低或升高相机"},{"右键拖动","环视，滚轮调整视角"},
                {"1 - 9 / 0","切换场景"},{"[ / ]","循环光追日影或输出重建"},{"P / O","镜头漫游或环绕"},{"空格","暂停或继续动画"},
                {"C / T / U","逐灯、分块或切换筛灯模式"},{"X / Y / N","延迟、材质布局或 4x 光照"},{"G","显示或隐藏性能面板"},{"F / V","热力图或切换调试视图"},{"L / M","移动日光或切换 4x MSAA"},
                {"I / Ctrl+S","编辑场景或导出 JSON"},{"F6","从磁盘重载场景与模型"},
                {"F4 / F10","俯视图或切换绘制提交方式"},{"F3 / F9","进阶设置或日光阴影"},{"F7 / F8","抗锯齿或切换反射"},{"J / B","局部阴影或切换预算"},{"K / Z","深度分层或切换首层"},
                {"R / F5","恢复镜头或重载着色器"},{"F2 / F11","保存无界面截图或全屏"},{"F12","帧分析与性能预算"},
                {"Tab / H","设置或隐藏界面"},{"F1 / Esc","帮助或退出"}};
            for(auto& row:shortcuts){TextColored(quiet,"%s",row[0]);SameLine(114);TextUnformatted(row[1]);}
            End();
        }
        if(glfwGetTime()<noticeUntil){
            if(w<950)SetNextWindowPos({18,70});
            else SetNextWindowPos({w*.5f,16},{},ImVec2(.5f,0));
            Begin("##message",nullptr,flags|ImGuiWindowFlags_NoInputs);
            PushTextWrapPos(w<950?282.f:w-620.f);
            TextUnformatted(notice.c_str());PopTextWrapPos();End();
        }
    }
};
void keyboard(Panel& ui,GLFWwindow* window,Renderer& r,Settings& s,float dt) {
    auto& io=GetIO();
    if(!io.WantTextInput&&IsKeyPressed(ImGuiKey_Escape,false)) {
        if(ui.perf.visible)ui.perf.visible=false;
        else if(ui.help)ui.help=false;
        else if(ui.settings)ui.settings=false;
        else if(ui.editor.open)ui.editor.open=false;
        else if(ui.lab)ui.lab=false;
        else if(ui.layers.open)ui.layers.open=false;
        else if(ui.touring){ui.beginTour(s,r);ui.show=true;}
        else glfwSetWindowShouldClose(window,GL_TRUE);
    }
    if(!io.WantTextInput) {
        if(io.KeyCtrl&&IsKeyPressed(ImGuiKey_S,false))ui.editor.requestSave=true;
        if(IsKeyPressed(ImGuiKey_F6,false))ui.editor.requestReload=true;
        if(IsKeyPressed(ImGuiKey_F12,false))ui.togglePerformance(s);
    }
    if(!io.WantCaptureKeyboard) {
        if(IsKeyPressed(ImGuiKey_J,false))ui.toggleLab();
        if(IsKeyPressed(ImGuiKey_K,false))ui.toggleLayers(s,r);
        if(IsKeyPressed(ImGuiKey_Z,false)) {
            ui.layers.flip(s);ui.toast(s.camera.firstSlice>0?"合并首层":"全程对数");
        }
        if(IsKeyPressed(ImGuiKey_B,false)) {
            s.shadowBudget=s.shadowBudget<2?2:s.shadowBudget<4?4:0;
            s.localShadows=true;
            if(!s.shadowBudget&&s.viewMode==9)s.viewMode=0;
            ui.toast("投影预算 "+std::to_string(s.shadowBudget)+" 盏");
        }
        if(IsKeyPressed(ImGuiKey_I,false))ui.toggleEditor(s,r);
        for(int i=0;i<std::min(9,int(r.presets.size()));i++) if(IsKeyPressed(ImGuiKey(ImGuiKey_1+i),false))ui.scene(s,r,i);
        if(r.presets.size()>=10&&IsKeyPressed(ImGuiKey_0,false))ui.scene(s,r,9);
        if(IsKeyPressed(ImGuiKey_LeftBracket,false)&&r.sampleOwnership){
            constexpr int next[]={1,2,3,5,0,4};
            const char* labels[]={"关闭","原始采样","空间滤波","时间累积","神经降噪","时空双边"};
            s.chooseRays(next[s.rt]);ui.layers.open=false;
            ui.toast(string("光追日影  /  ")+labels[s.rt]);
        }
        if(IsKeyPressed(ImGuiKey_RightBracket,false)){
            const char* labels[]={"原分辨率","双线性 2x","双三次 2x","神经超分 2x"};
            s.upscale=(s.upscale+1)%4;
            ui.toast(string("输出重建  /  ")+labels[s.upscale]);
        }
        if(IsKeyPressed(ImGuiKey_Tab,false)){ui.show=true;ui.lab=ui.layers.open=false;ui.settings=!ui.settings;ui.help=false;ui.editor.open=false;}
        if(IsKeyPressed(ImGuiKey_F1,false)){ui.show=true;ui.lab=ui.layers.open=false;ui.help=!ui.help;ui.settings=false;ui.editor.open=false;}
        if(IsKeyPressed(ImGuiKey_H,false))ui.show=!ui.show;
        if(IsKeyPressed(ImGuiKey_G,false)){if(s.showVisibility)ui.stats=false;s.showVisibility=false;ui.stats=!ui.stats;ui.show=true;ui.lab=ui.layers.open=false;if(!ui.stats)ui.settings=false;}
        if(IsKeyPressed(ImGuiKey_F2,false))ui.needsPhoto=true;
        if(IsKeyPressed(ImGuiKey_F5,false)) {
            try {r.reload();ui.toast("着色器已重载");}
            catch(const std::exception& e){info(e.what());ui.toast("重载失败，保留原有着色器。详情见 atria.log",4.);}
        }
        if(IsKeyPressed(ImGuiKey_F11,false)){
            if(!ui.fullscreen){
                auto mon=glfwGetPrimaryMonitor();auto mode=glfwGetVideoMode(mon);
                glfwGetWindowPos(window,&ui.px,&ui.py);glfwGetWindowSize(window,&ui.pw,&ui.ph);
                glfwSetWindowMonitor(window,mon,0,0,mode->width,mode->height,mode->refreshRate);
            }else glfwSetWindowMonitor(window,nullptr,ui.px,ui.py,ui.pw,ui.ph,GLFW_DONT_CARE);
            ui.fullscreen=!ui.fullscreen;
        }
        if(IsKeyPressed(ImGuiKey_L,false)){
            s.cycleSun=!s.cycleSun;ui.toast(s.cycleSun?"日光运动已开启":"日光运动已关闭");
        }
        if(IsKeyPressed(ImGuiKey_P,false))ui.beginTour(s,r);
        if(IsKeyPressed(ImGuiKey_O,false)){ui.spin=!ui.spin;ui.touring=false;}
        if(IsKeyPressed(ImGuiKey_Space,false)){s.animate=!s.animate;ui.toast(s.animate?"继续动画":"动画已暂停");}
        if(IsKeyPressed(ImGuiKey_R,false)){s.camera=r.presets[s.scene].camera;ui.touring=ui.spin=false;}
        if(IsKeyPressed(ImGuiKey_F,false))ui.nextView(s,s.viewMode==1?0:1);
        if(IsKeyPressed(ImGuiKey_V,false))ui.nextView(s,(s.viewMode+1)%(s.viewCount()));
        if(IsKeyPressed(ImGuiKey_F3,false)){
            ui.settings=!(ui.advanced&&ui.settings);ui.advanced=true;ui.show=true;
            ui.help=ui.lab=ui.layers.open=ui.editor.open=false;
        }
        if(IsKeyPressed(ImGuiKey_F4,false)&&!io.KeyAlt){
            if(r.pipe.indirect.available&&r.sampleOwnership){
                if(s.submission==Submission::Cpu)s.submission=Submission::HiZ;
                s.showVisibility=!s.showVisibility;ui.show=true;ui.nextVisibility=0;
                if(s.showVisibility){
                    ui.editor.open=ui.lab=ui.layers.open=ui.help=false;
                    s.viewMode=0;s.inspect=Inspect::Final;
                }
            }else ui.toast("当前不支持 GPU 提交");
        }
        if(IsKeyPressed(ImGuiKey_F10,false)){
            if(r.pipe.indirect.available&&r.sampleOwnership){
                s.submission=Submission((int(s.submission)+1)%3);ui.nextVisibility=0;
                if(s.submission==Submission::Cpu)s.showVisibility=false;
                ui.toast(string("绘制提交   /   ")+submissionLabels[int(s.submission)]);
            }else ui.toast("当前不支持 GPU 提交");
        }
        if(IsKeyPressed(ImGuiKey_F9,false)){
            s.chooseRays(0);
            if(!s.shadows||s.sunFilter==SunFilter::Fixed)s.lightMode(SunFilter::Cascaded,false);
            else if(s.sunFilter==SunFilter::Cascaded)s.lightMode(SunFilter::Soft,false);
            else if(!s.contact)s.lightMode(SunFilter::Soft,true);
            else s.lightMode(SunFilter::Fixed,false);
            ui.toast(string(sunFilterLabels[int(s.sunFilter)])+(s.contact?" + 接触阴影":""));
        }
        if(IsKeyPressed(ImGuiKey_F8,false)){
            constexpr Reflections cycle[]={Reflections::Screen,Reflections::Hybrid,Reflections::Traced,Reflections::Local,Reflections::Off};
            s.chooseReflections(cycle[int(s.reflections)]);
            ui.layers.open=false;ui.nextStats=0;ui.toast(string("反射   /   ")+reflectionLabels[int(s.reflections)]);
        }
        if(IsKeyPressed(ImGuiKey_F7,false)){
            const char* methods[]={"关闭抗锯齿","FXAA","TAA","4x MSAA"};
            s.chooseAA((s.aaMode()+1)%4);s.viewMode=0;ui.layers.request=ui.layers.open;ui.toast(methods[s.aaMode()]);
        }
        if(IsKeyPressed(ImGuiKey_M,false)){
            s.setSamples(s.samples==4?1:4);ui.layers.request=ui.layers.open;ui.toast(s.samples==4?"4x MSAA":"1x");
        }
        if(IsKeyPressed(ImGuiKey_N,false)&&s.deferred()&&s.samples==4){
            s.rate=MsaaLighting((int(s.rate)+1)%IM_ARRAYSIZE(rateLabels));
            ui.toast(rateLabels[int(s.rate)]);
        }
        if(IsKeyPressed(ImGuiKey_X,false))ui.choosePath(s,s.deferred()?RenderPath::Clustered:RenderPath::Deferred);
        if(IsKeyPressed(ImGuiKey_Y,false)&&s.deferred()){
            s.packed=!s.packed;ui.toast(s.packed?"G-buffer  /  16 B/点":"G-buffer  /  32 B/点");
        }
        if(IsKeyPressed(ImGuiKey_C,false))ui.choosePath(s,s.usesLists()?RenderPath::Forward:RenderPath::Clustered);
        if(IsKeyPressed(ImGuiKey_U,false)) {
            if(!s.deferred())ui.choosePath(s,RenderPath::Clustered);
            s.pruning=Pruning((int(s.pruning)+1)%IM_ARRAYSIZE(pruningLabels));
            ui.layers.open=false;ui.nextStats=ui.nextProbe=0;ui.toast(pruningLabels[int(s.pruning)]);
        }
        if(IsKeyPressed(ImGuiKey_T,false))ui.choosePath(s,s.tiled()?RenderPath::Clustered:RenderPath::Tiled);
    }
    if(!io.WantCaptureMouse&&IsMouseClicked(ImGuiMouseButton_Right)) {
        ui.right=true;glfwSetInputMode(window,GLFW_CURSOR,GLFW_CURSOR_DISABLED);
    }
    if(ui.right&&(!IsMouseDown(ImGuiMouseButton_Right)||!glfwGetWindowAttrib(window,GLFW_FOCUSED))) {
        ui.right=false;glfwSetInputMode(window,GLFW_CURSOR,GLFW_CURSOR_NORMAL);
    }
    auto& cam=s.camera;
    vec3 f=glm::normalize(cam.look-cam.eye), up(0,1,0),side=glm::normalize(glm::cross(f,up));
    if(ui.right) {
        float yaw=std::atan2(f.x,-f.z)+io.MouseDelta.x*.003f;
        float pitch=glm::clamp(std::asin(f.y)-io.MouseDelta.y*.003f,-1.5f,1.5f);
        vec3 dir(std::sin(yaw)*std::cos(pitch),std::sin(pitch),-std::cos(yaw)*std::cos(pitch));
        cam.look=cam.eye+dir*glm::distance(cam.eye,cam.look);
        ui.touring=ui.spin=false;
    }
    if(!io.WantCaptureMouse && io.MouseWheel!=0) {
        ui.touring=false;
        cam.fov=glm::clamp(cam.fov-io.MouseWheel*2.5f,18.f,96.f);
    }
    if(!io.WantCaptureKeyboard&&!io.KeyCtrl) {
        auto down=[](ImGuiKey key){return IsKeyDown(key)?1.f:0.f;};
        vec3 dir=f*(down(ImGuiKey_W)-down(ImGuiKey_S))+side*(down(ImGuiKey_D)-down(ImGuiKey_A))
               +up*(down(ImGuiKey_E)-down(ImGuiKey_Q));
        if(glm::length(dir)>.01f){
            vec3 step=glm::normalize(dir)*dt*s.moveSpeed*(io.KeyShift?3.f:1.f);
            cam.eye+=step;cam.look+=step;ui.touring=ui.spin=false;
        }
    }
    if(s.animate) {
        s.time+=dt;
        if(ui.touring) {ui.tourTime+=dt;tourCamera(s,r,ui.tourTime);s.time=ui.tourTime;}
        if(ui.spin) {
            float a=dt*.28f;
            vec3 offset=cam.eye-cam.look;
            if(s.panorama) {
                // A standing panoramic shot in the hall avoids sending the
                // camera through walls. In the studio circle the object.
                cam.look=cam.eye-vec3(glm::rotate(mat4(1),a,up)*vec4(offset,0));
            } else cam.eye=cam.look+vec3(glm::rotate(mat4(1),a,up)*vec4(offset,0));
        }
    }
}
void testUI(Panel& ui,Renderer& r,Settings& s,GLFWwindow* w,int step) {
    const int last=int(r.presets.size())-1;
    int inspect=std::min(4,last);
    const auto& preset=r.presets.at(inspect);
    const auto models=preset.models.size(),lamps=preset.pointLights.size();
    const auto expected=std::min<size_t>(maxLights,lamps+1);
    if(step==0)ui.scene(s,r,std::min(1,last));
    if(step==4)ui.settings=true;
    if(step==8){ui.settings=false;ui.help=true;}
    if(step==11){
        ui.help=false;glfwSetWindowSize(w,810,540);s.viewMode=1;
    }
    if(step==14){ui.scene(s,r,std::min(2,last));s.scale=.75f;ui.spin=true;}
    if(step==17){ui.scene(s,r,std::min(3,last));s.samples=4;}
    if(step==19){ui.beginTour(s,r);s.scale=.6f;}
    if(step==21){ui.show=false;ui.needsPhoto=true;}
    if(step==22){ui.show=true;ui.noticeUntil=0;}
    if(step==22){
        ui.scene(s,r,inspect);s.samples=1;s.scale=1;ui.spin=false;
        glfwSetWindowSize(w,1280,720);
    }
    if(step==25)ui.editor.open=true;
    if(step==28) {
        ui.editor.duplicate(s);
        require(s.models.size()==models+1,"UI duplicate");
        s.models.back().visible=false;
        ui.editor.tab=1;
    }
    if(step==31) {
        ui.editor.addLamp(s);
        require(s.pointLights.size()==expected,"UI add lamp");
        s.lightGain=.85f;
        ui.editor.requestSave=true;
    }
    if(step==33){ui.editor.tab=2;ui.noticeUntil=0;}
    if(step==36){
        ui.scene(s,r,inspect==0?last:0);ui.scene(s,r,inspect);
        require(s.models.size()==models+1&&s.pointLights.size()==expected&&s.lightGain==.85f,"UI drafts");
        ui.editor.requestReset=true;
    }
    if(step==37){
        require(s.models.size()==models&&s.pointLights.size()==lamps,"UI reset");
        ui.editor.tab=0;ui.noticeUntil=0;glfwSetWindowSize(w,730,456);
    }
    if(step==40){ui.editor.open=false;ui.editor.requestReload=true;}
    if(step==41) {
        require(ui.drafts.empty()&&s.scene==inspect&&s.lightGain==1&&!ui.lastSaved.empty(),"UI disk reload");
        glfwSetWindowSize(w,1280,720);ui.scene(s,r,r.startup);
        ui.toggleLab();ui.noticeUntil=0;
    }
    if(step>=42&&step<=50)s.time=.02f*float(step-42);
    if(step==45)s.viewMode=9;
    if(step==48){s.viewMode=0;s.shadowBudget=0;}
    if(step==49){require(r.activeCubes==0,"Zero shadow budget UI");s.shadowBudget=2;}
    if(step==50)s.shadowBudget=4;
    if(step==51) {
        ui.lab=false;
        int i=namedPreset(r,"Afterglow");
        if(i>=0) {
            ui.scene(s,r,i);s.lights=std::min(512,s.lightLimit());s.time=1.25f;
            s.markers=false;s.animate=false;s.camera.firstSlice=0;
        }
        s.samples=1;s.viewMode=0;s.scale=1;
        ui.toggleLayers(s,r);ui.noticeUntil=0;
    }
    if(step==53&&r.sampleOwnership)require(ui.layers.ready,"Layer probe did not finish");
    if(step==54) {
        bool old=s.camera.firstSlice>0;ui.layers.flip(s);
        require(old!=(s.camera.firstSlice>0),"Layer switch");s.viewMode=1;
    }
    if(step==56) {
        if(s.name=="Afterglow") {
            s.camera.eye=layerViews()[1].eye;s.camera.look=layerViews()[1].look;
        }
        ui.layers.request=true;
    }
    if(step==58&&r.sampleOwnership)require(ui.layers.ready,"Second layer probe did not finish");
    if(step==59) {
        ui.layers.open=false;ui.settings=true;ui.nextStats=0;s.path=RenderPath::Tiled;s.tileSize=16;
        if(s.name=="Afterglow"){s.camera.eye=layerViews()[0].eye;s.camera.look=layerViews()[0].look;}
    }
    if(step==62){require(r.tiled(),"Tiled HUD");s.tileSize=0;s.samples=4;ui.nextStats=0;}
    if(step==65){
        require(r.tiled()&&r.cellCount==gridX*gridY,"Matched grid HUD");
        s.path=RenderPath::Clustered;s.samples=1;s.camera.firstSlice=0;
        s.pruning=Pruning::Compact;ui.nextStats=ui.nextProbe=0;
    }
    if(step==68){
        require(r.compact(),"Compact path");
        s.pruning=Pruning::Visible;ui.nextStats=ui.nextProbe=0;
    }
    if(step==71){
        s.samples=4;s.pruning=Pruning::Box;s.viewMode=0;ui.choosePath(s,RenderPath::Deferred);
        require(s.samples==4,"Deferred must keep 4x MSAA");s.rate=MsaaLighting::Adaptive;ui.noticeUntil=0;
    }
    if(step==74){
        require(s.deferred()&&r.targets.samples==4&&r.targets.buffers[0].bytes&&r.targets.edgeBytes,"Quality adaptive 4x MRT");
        s.rate=MsaaLighting::Full;
        s.packed=true;ui.nextView(s,12);
    }
    if(step==77){
        require(r.targets.buffers[1].bytes&&!r.targets.buffers[0].bytes,"Packed MRT release");
        require(!r.targets.edgeBytes,"Classification stencil must be released");
        s.rate=MsaaLighting::Adaptive;ui.nextView(s,15);
        ui.layers.flip(s);
        require(s.deferred()&&s.viewMode==15,"Slice shortcut left deferred coverage");
        ui.layers.flip(s);
    }
    if(step==80){
        s.setSamples(1);
        require(s.viewMode==0,"Coverage view leaked into single sampling");
        ui.nextView(s,11);
    }
    if(step==81){
        require(r.targets.samples==1&&!r.targets.edgeBytes&&r.targets.buffers[1].bytes,"Single-sample MRT transition");
        ui.choosePath(s,RenderPath::Clustered);ui.noticeUntil=0;
        require(!s.viewMode,"G-buffer view leaked into forward pass");
    }
    if(step==82){
        require(!r.targets.buffers[0].bytes&&!r.targets.buffers[1].bytes,"MRT release on forward switch");
        ui.settings=false;s.pruning=Pruning::Box;
        string filename=utf8(ui.lastSaved);
        const char* path=filename.c_str();
        ui.queueDrop(1,&path);
    }
    if(step==83)require(r.configPath==ui.lastSaved&&r.presets.size()==1&&s.scene==0,"Opening a dropped file");
    if(step==84){
        s.chooseAA(2);s.inspect=Inspect::History;s.viewMode=0;s.animate=false;
        s.path=RenderPath::Deferred;ui.settings=true;ui.advanced=true;ui.noticeUntil=0;
    }
    if(step==88){require(r.temporal.age>=3,"TAA in HUD");s.inspect=Inspect::Velocity;s.camera.eye.z+=.1f;}
    if(step==90){
        s.chooseAA(1);require(!s.taa&&s.inspect==Inspect::Final&&s.fxaa,"Exit temporal inspector");
        ui.settings=false;
    }
    if(step==91){
        r.reloadScenes(s,root/"scenes"/"aurora.json");ui.refreshFonts=true;
        s.chooseAA(2);s.chooseReflections(Reflections::Hybrid);s.packed=true;
        ui.advanced=ui.settings=true;ui.stats=false;ui.noticeUntil=0;
    }
    if(step==95){
        require(r.reflections.boxes.size()==2&&r.hiZ.levels>=9,"Reflection HUD");
        s.inspect=Inspect::Hits;
    }
    if(step==98){
        s.chooseAA(3);require(!s.reflectionView()&&!s.useReflections(),"Reflection mode leaked into MSAA");
    }
    if(step==100){
        r.reloadScenes(s,root/"scenes"/"day.json");ui.refreshFonts=true;
        s.chooseAA(2);s.lightMode(SunFilter::Soft,true);s.inspect=Inspect::Cascades;
        s.path=RenderPath::Deferred;ui.advanced=ui.settings=true;s.markers=false;
    }
    if(step==103){
        require(r.cascades.valid&&r.contacts.color.id,"CSM or contact HUD");
        s.inspect=Inspect::Radius;
    }
    if(step==105){s.inspect=Inspect::Contact;}
    if(step==107){s.inspect=Inspect::Final;s.chooseAA(3);}
    if(step==109){s.lightMode(SunFilter::Fixed,false);s.chooseAA(1);}
    if(step==111&&r.pipe.indirect.available&&r.sampleOwnership){
        r.reloadScenes(s,root/"scenes"/"harbor.json");ui.refreshFonts=true;
        s.chooseAA(2);s.path=RenderPath::Deferred;s.packed=true;s.scale=1;
        s.submission=Submission::HiZ;s.showVisibility=true;
        ui.advanced=ui.settings=true;ui.noticeUntil=0;ui.nextVisibility=0;
    }
    if(step==115&&r.pipe.indirect.available&&r.sampleOwnership){
        require(r.stream.active&&ui.visibility.occluded>0&&r.opaqueDraws==2,"Indirect HUD");
        require(ui.overview.color.id!=0,"Map overlay not allocated");
        s.showVisibility=false;s.submission=Submission::Indirect;s.chooseAA(3);ui.nextVisibility=0;
    }
    if(step==119&&r.pipe.indirect.available&&r.sampleOwnership){
        require(r.stream.active&&!ui.visibility.occluded&&!r.hiZ.range.id&&!ui.overview.color.id,"MDI HUD");
        s.submission=Submission::Cpu;s.chooseAA(1);
    }
    if(step==120)require(!r.stream.active&&!r.stream.commands.id,"Indirect buffers retained");
    if(step==121&&r.sampleOwnership){
        r.reloadScenes(s,root/"scenes"/"studio-next.json");ui.refreshFonts=true;
        ui.settings=ui.help=ui.stats=false;ui.show=true;ui.noticeUntil=0;
        ui.scene(s,r,0);ui.showcase(s,r,4);
    }
    if(step==124&&r.sampleOwnership){
        require(r.rays.age>=2&&r.sr.active&&s.useBounce()&&s.useTemporal(),"Neural pipeline inactive");
        require(r.rays.gridX==r.targets.w&&r.rays.gridY==r.targets.h,"Dual network grid mismatch");
        s.rtView=2;
    }
    if(step==126&&r.sampleOwnership){
        ui.showcase(s,r,2);s.inspect=Inspect::Hits;
    }
    if(step==129&&r.sampleOwnership){
        require(!r.sr.active&&r.rays.gridX==(r.targets.w+1)/2,"Balanced preset grid mismatch");
        ui.showcase(s,r,0);
    }
    if(step==130&&r.sampleOwnership)require(!r.rays.world.bottom.id&&!r.sr.active,"Tracing resources retained");
}
// Some window systems allow a hidden swap chain to run hundreds of frames
// ahead of the GPU. Keep at most three submissions in flight. Poll input even
// while the queue is full. No glFinish or blocking timestamp reads are needed.
struct FrameQueue {
    std::array<GLsync,3> fences{};
    size_t next=0;
    ~FrameQueue(){for(auto fence:fences)if(fence)glDeleteSync(fence);}
    bool ready(){
        auto& fence=fences[next];
        if(!fence)return true;
        GLenum status=glClientWaitSync(fence,GL_SYNC_FLUSH_COMMANDS_BIT,0);
        require(status!=GL_WAIT_FAILED,"Frame fence query failed");
        if(status==GL_TIMEOUT_EXPIRED)return false;
        glDeleteSync(fence);fence=nullptr;return true;
    }
    void submitted(){
        fences[next]=glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
        require(fences[next]!=nullptr,"Frame fence unavailable");
        next=(next+1)%fences.size();
    }
};
} // namespace
void interactive(GLFWwindow* window,Renderer& r,Settings& s,const fs::path& out,bool smoke,bool play,int profileFrames) {
    Panel ui;ui.init(window,r);
    ui.perf.directory=out;
    if(r.timer.details)ui.togglePerformance(s);
    const bool replay=smoke&&ui.perf.visible;
    const int end=profileFrames?profileFrames+79:154;
    const auto origin=s.camera;
    const float t0=s.time;
    std::ofstream raw;
    if(profileFrames){
        raw.open(out/"profile.rgba",std::ios::binary);
        require(raw.good(),"Cannot open profile recording");
    }
    if(play){ui.beginTour(s,r);ui.show=ui.perf.visible;}
    glfwSetWindowSizeLimits(window,720,430,GLFW_DONT_CARE,GLFW_DONT_CARE);
    if(!smoke) {
        int x=0,y=0,w=0,h=0,ww=0,wh=0;
        glfwGetMonitorWorkarea(glfwGetPrimaryMonitor(),&x,&y,&w,&h);
        glfwGetWindowSize(window,&ww,&wh);
        ww=std::min(ww,w-40);wh=std::min(wh,h-72);
        glfwSetWindowSize(window,ww,wh);
        glfwSetWindowPos(window,x+(w-ww)/2,y+(h-wh)/2+8);
        glfwShowWindow(window);
        glfwSwapInterval(1);
    }
    double last=glfwGetTime();
    int step=0;
    FrameQueue queue;
    while(!glfwWindowShouldClose(window)){
        glfwPollEvents();
        if(!queue.ready()){glfwWaitEventsTimeout(.001);continue;}
        if(ui.refreshFonts) {
            ImGui_ImplOpenGL3_DestroyFontsTexture();GetIO().Fonts->Clear();
            ui.fonts(r);require(ImGui_ImplOpenGL3_CreateFontsTexture(),"Unable to refresh labels");
            ui.refreshFonts=false;
        }
        if(replay){
            float t=float(step-80)/(profileFrames?30.f:60.f);
            s.camera=origin;s.time=t0+t;
            auto right=glm::normalize(glm::cross(origin.look-origin.eye,origin.up));
            float dx=.072f*glm::length(origin.look-origin.eye)*std::sin(t*3.f);
            s.camera.eye+=dx*right;s.camera.look+=.15f*dx*right;
            if(!profileFrames){
                if(step==121)ui.perf.all=true;
                if(step==132){glfwSetWindowSize(window,800,500);ui.perf.all=false;}
                if(step==151)ui.togglePerformance(s);
            }
        }else if(smoke)testUI(ui,r,s,window,step);
        int w=0,h=0;glfwGetFramebufferSize(window,&w,&h);
        if(w<1||h<1) {glfwWaitEventsTimeout(.1);continue;}
        double now=glfwGetTime();
        float dt=smoke?1.f/60.f:float(std::clamp(now-last,0.,.10));last=now;
        ImGui_ImplOpenGL3_NewFrame();ImGui_ImplGlfw_NewFrame();NewFrame();
        if(!smoke)keyboard(ui,window,r,s,dt);
        if(smoke&&!replay&&step>=19&&step<=21)tourCamera(s,r,float(step-19)*.2f);
        int rw=std::max(1,int(w*s.scale+.5f)),rh=std::max(1,int(h*s.scale+.5f));
        bool probe=ui.layers.open&&ui.layers.request;
        if(probe)ui.layers.measure(r,s,rw,rh);
        r.timer.details=ui.show&&ui.perf.visible;
        r.render(s,rw,rh,(smoke&&!replay)||probe);
        if(r.timer.details)ui.perf.observe(r,now);
        if(ui.showsMap(s)&&r.stream.active)r.paintVisibility(ui.overview);
        else if(ui.overview.color.id)ui.overview=Surface{};
        r.present(w,h);
        const Timings& t=r.timer.latest;
        if(ui.smooth.total()<.0001||smoke)ui.smooth=t;
        else if(t.total()>.001) {
            for(int i=0;i<Timings::stages;++i)ui.smooth.ms[i]+=(t.ms[i]-ui.smooth.ms[i])*.13;
            for(int i=0;i<5;i++)ui.smooth.shading[i]+=(t.shading[i]-ui.smooth.shading[i])*.13;
            ui.smooth.localMs+=(t.localMs-ui.smooth.localMs)*.13;
        }
        if((ui.stats||ui.settings)&&ui.show&&!ui.showsMap(s)&&s.usesLists()&&
           (now>=ui.nextStats||ui.observedLights!=s.lights||smoke)) {
            ui.observedLights=s.lights;
            ui.grid=readGrid(r);ui.nextStats=now+.48;
        }
        if(ui.show&&((ui.settings&&ui.advanced)||ui.showsMap(s))&&r.stream.active&&
           (now>=ui.nextVisibility||smoke||r.stream.records.size()!=ui.visibility.candidates)){
            ui.visibility=r.stream.inspect();ui.nextVisibility=now+.48;
        }
        if(ui.needsPhoto) {
            std::ostringstream name;
            name<<"Atria-"<<std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::system_clock::now().time_since_epoch()).count()<<".png";
            savePng(out/name.str(),rw,rh,readPixels(r.finalSurface()));
            ui.needsPhoto=false;ui.toast("截图已保存至 captures");
        }
        ui.draw(r,s);ui.actions(s,r,out);Render();ImGui_ImplOpenGL3_RenderDrawData(GetDrawData());
        if(replay){
            const bool snap=profileFrames?step==end:(step==120||step==130||step==150);
            if(snap||(profileFrames&&step>=80)){
                vector<uint8_t> pixels(size_t(w)*h*4);
                glReadPixels(0,0,w,h,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
                if(profileFrames){
                    raw.write(reinterpret_cast<const char*>(pixels.data()),std::streamsize(pixels.size()));
                    require(raw.good(),"Profile recording failed");
                }
                if(snap){
                    const char* name=profileFrames||step==120?"performance":step==130?"all-stages":"compact";
                    savePng(out/(string(name)+".png"),w,h,pixels);
                    require(ui.perf.size>=(step==150?10:60),"Missing asynchronous GPU data");
                    ui.perf.save(out/(string(name)+".csv"));
                }
            }
            if(step==154&&!profileFrames)require(!r.timer.details&&!ui.perf.visible,"Profile did not close");
        }
        if(smoke&&!replay&&(step==3||step==7||step==10||step==13||step==16||step==18||step==24||step==27||step==30||step==35||step==39||step==44||step==47||step==48||step==53||step==55||step==58||step==61||step==64||step==67||step==70||step==73||step==76||step==79||step==87||step==88||step==94||step==97||step==102||step==104||step==106||step==114||step==118||step==123||step==125||step==128||step==130)){
            vector<uint8_t> pixels(size_t(w)*h*4);
            glReadPixels(0,0,w,h,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
            savePng(out/("ui-"+std::to_string(step)+".png"),w,h,pixels);
        }
        queue.submitted();glfwSwapBuffers(window);checkGL("Interactive frame");
        if(smoke&&++step>(replay?end:130))break;
    }
    glfwSetDropCallback(window,nullptr);glfwSetWindowUserPointer(window,nullptr);
    ui.shutdown();
    if(replay){
        if(profileFrames){raw.flush();require(raw.good(),"Profile output failed");}
        info("PASS performance overlay, asynchronous GPU queries, CSV export | skipped ",r.timer.dropped);
    }else if(smoke) info("PASS UI smoke: scenes, inspector, shadow lab, layer panel, edits, export, drafts, reload, drop, resize, 4x MSAA, forward/deferred, G-buffer, tour, capture, temporal AA, SSR + probes, sun cascades, PCSS + contact, indirect submission, neural SR, neural shadows, BVH reflections");
}
} // namespace atria
