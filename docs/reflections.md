# 1.8 · 屏幕反射与局部探针

双击 `run-reflections.cmd` 打开镜面展厅。F8 按屏幕反射、混合、局部探针、关闭的顺序切换。F3 可切换层级深度、镜面入射光、屏幕命中、探针混合与追踪步数视图。相机转动时，屏幕之外的柔光箱仍能出现在探针里。

### 三层反射来源

- [分层深度](../shaders/reduce_depth.comp)使用 RG32F，一通道最近深度，一通道最远深度。奇数尺寸的父级收集所有重叠子像素，每级插入图像访问屏障。最后一级是全屏范围。深度视图的红绿分别显示最近和最远值，蓝色指示两者差距。
- [屏幕追踪](../shaders/reflections.frag)将视空间反射线投影成前后裁剪面内的屏幕线段。按单元格边界前进，与这一段的深度区间重叠就降级细化，错开就跨过整个格子。最细层检查厚度、背面和自交，屏幕边缘与高粗糙度处逐渐降低权重。命中视图的亮青色代表较高置信度，步数图由深蓝到橙表示预算用量。
- [局部探针](../src/reflections.cpp)实际绘制六个 128×128 面，继承不透明材质、遮罩、方向光和点光阴影。使用 GGX 预滤波生成 8 层。每个场景可配两个包围盒，各自计算视差校正，再混合重叠区域。橙蓝分别标记两个探针的回退贡献。未指定位置时以场景阴影中心和范围生成一个默认探针。
- 屏幕内有效命中优先，缺失部分由局部探针及 HDR 环境补足。合成先复制不透明 HDR，再用同一份 BRDF 和环境遮蔽权重替换原有镜面项。没有重复相加。玻璃、标记、TAA 和泛光在其后。

### 运行和实测

~~~bat
bin\Atria.exe --config scenes\aurora.json --gbuffer compact --reflections hybrid --taa
bin\Atria.exe --config scenes\aurora.json --reflections ssr --inspect hits --capture --out captures\hits
bin\Atria.exe --config scenes\aurora.json --reflections hybrid --inspect hiz --hiz-level 4 --capture --out captures\depth
bin\Atria.exe --reflection-check --out captures\reflection-check
bin\Atria.exe --reflection-bench --width 1280 --height 720 --repeats 24 --out captures\reflection-720
~~~

下表是 Intel UHD 770 上整帧 GPU 耗时中位数，单位为毫秒。使用紧凑延迟、TAA、6 盏点光源，预热 16 帧，每组测 24 帧。首次探针拍摄在预热段。时间不包含窗口显示和截图读回。

| 分辨率 | 关闭 | 屏幕反射 | 局部探针 | 混合 |
| --- | ---: | ---: | ---: | ---: |
| 1280×720 | 9.41 | 23.22 | 10.25 | 24.37 |
| 1920×1080 | 17.99 | 57.86 | 22.67 | 59.25 |

[对照测试代码](../src/reflection_test.cpp)对 7 种分辨率的 294,536 个深度区间逐一核对，涵盖 1×1、单行、单列和非 2 次幂尺寸。对 389×223 固定镜头，给足步数时，分层与逐像素追踪都命中 32,452 个像素，RGB 均差为零。每条参与追踪的光线平均访问 30.15 和 111.05 个格子。默认 72 步下命中 31,066 个。测试还核查 96 个探针面与层组合、序列化、更新次数、透明绘制、资源释放和零强度回归。

### 使用边界

仅单采样延迟路径启用此通道。F8 开启反射会切到延迟，若原为 4× MSAA 则改用 TAA。选择其他路径或 4× 时关闭反射。光线只访问当前视角的第一层不透明深度。快速移动、物体背面、遮挡边界或粗糙材质可能跳变。局部探针是静态快照，模型或灯光编辑完成后用 F3 的「重拍反射探针」刷新。场景切换、资源重载和探针包围盒改变时自动重拍。玻璃可见，但不会写入屏幕追踪源和探针。

参考 [McGuire 与 Mara 的屏幕空间追踪论文](https://jcgt.org/published/0003/04/04/paper.pdf) 和 [AMD 的分层深度追踪说明](https://gpuopen.com/manuals/fidelityfx_sdk/techniques/stochastic-screen-space-reflections/)。本项目使用确定性的镜面射线和粗糙度选层。
