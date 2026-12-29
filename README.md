# Atria 3.1 · 实时混合渲染器

**Windows x64 · C++20 · OpenGL 4.5 · GLSL · 独立 Vulkan 子通道实验**

在分簇延迟渲染管线上加入 BVH 光线追踪。相机看不到的物体也能在镜中出现，低采样率的日光阴影则由一个 417 参数的神经网络降噪。按 F12 可以在移动镜头时检查每个渲染阶段的 GPU 耗时。

![Atria 实机渲染的 Orbit 展厅](docs/next/Orbit.png)

[编译与操作指南](BUILD.md) · [性能与画质](docs/performance/Results.md) · [实验设计](docs/performance/Design.md) · [复测步骤](docs/performance/Reproduce.md) · [第三方来源](THIRD_PARTY.md)

## 读一帧的渲染流程

| 阶段 | 代码与实现 |
| --- | --- |
| 可见面与局部光 | [G-buffer](src/gbuffer.cpp) 存储表面信息。[分簇计算](shaders/cluster.comp)筛选影响局部空间的光源，供[延迟着色](shaders/deferred.frag)使用。 |
| 场景求交 | [BVH 构建](src/bvh.cpp)按网格和实例组织两级层次结构，以 12 桶 SAH 选择划分。节点按深度优先顺序写入 SSBO。[GLSL 遍历](shaders/ray_bvh.glsl)用跳转索引略过不相交的子树。 |
| 镜面反射 | [追踪最近交点](shaders/ray_closest.glsl)后，可见交点复用屏幕颜色，画外或被遮挡的交点用[重建的表面属性](shaders/ray_surface.glsl)计算光照。 |
| 日光降噪 | [小型网络](docs/next/Model.md)读取时空特征，修正低采样率下的日光可见度。仓库含[训练代码](tools/learning/train.py)、[权重](models)及 [GPU 推理](src/learning.cpp)实现。 |
| 性能预算 | [性能控制](src/performance.cpp)按 GPU 时间调整采样数、射线步幅和内部着色尺寸。[帧分析](src/profiler.cpp)记录渲染阶段与实际生效的配置。 |

## 固定画质下的版本对照

Intel UHD Graphics 770，720p，移动镜头，固定均衡档。每版每场景两轮，各取 120 帧，合并后计算 GPU 帧耗时的第 95 百分位数。3.1 将 BVH 叶节点的三角形上限从 4 降至 2，在计算组内共享 TAA 邻域，另有多项优化。表中是整版差异。

| 场景 | 3.0 GPU P95 | 3.1 GPU P95 | 降幅 |
| --- | ---: | ---: | ---: |
| Orbit | 28.06 ms | 26.44 ms | **5.8%** |
| Aurora | 26.44 ms | 24.23 ms | **8.4%** |
| Aurelia | 34.67 ms | 31.91 ms | **8.0%** |

在两段各 48 帧的轨迹中，以 96 spp 为参考，神经降噪相对时空双边滤波的日光可见度平均 PSNR 分别提高 **1.68 dB** 和 **2.32 dB**。该指标只覆盖日光可见度。GPU 耗时与整机帧间隔有不同的测量范围。

![帧分析面板与逐阶段耗时](docs/performance/Profile.png)

## 运行与核对

- 用 Python 3.10 或更新版本运行 `python verify_results.py`，从逐帧记录复算以上两组指标，无需图形设备或额外 Python 包。
- 安装 Visual Studio 2022 的 C++ 桌面组件、Windows SDK、CMake 与 Ninja，运行 [build.cmd](build.cmd) 构建并执行 CTest。[验证记录](docs/performance/tests/studio.txt)包含 54 项测试。
- 运行 [run-profile.cmd](run-profile.cmd) 查看性能面板，或运行 [run-fixed.cmd](run-fixed.cmd) 固定画质。按住鼠标右键转向，WASD 移动，F2 截图，F12 开关面板。
- [Vulkan 实验](vulkan)是独立的离屏子通道验证。主渲染器和本页的性能测量使用 OpenGL。

公开的 Studio 源码含六个场景。历史测量来自完整工程，Orbit 和 Aurora 可在 Studio 运行，Aurelia 的原始记录保留供离线复核。仓库不分发 Sponza 模型与材质。分簇渲染参考 HybridRenderingEngine，具体来源与依赖许可见 [THIRD_PARTY.md](THIRD_PARTY.md)。
