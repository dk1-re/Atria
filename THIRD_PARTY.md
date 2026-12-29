# 参考实现与资源

Atria 是为学习和测试分簇渲染编写的本地工程。第三方资源分别适用各自条款。

## 技术参考

- [HybridRenderingEngine](https://github.com/Angelo1211/HybridRenderingEngine)，Angel Ortiz，MIT。参考主分支实现的渲染步骤与[作者的技术文章](https://www.aortiz.me/2018/12/21/CG.html)。本工程的 C++ 和 GLSL 重新编写，没有直接打包上游可执行文件。
- [Clustered Deferred and Forward Shading](https://www.cse.chalmers.se/~uffe/clustered_shading_preprint.pdf)，Ola Olsson、Markus Billeter、Ulf Assarsson，2012。

## 测试场景

- [Sponza](https://github.com/KhronosGroup/glTF-Sample-Assets/tree/main/Models/Sponza) 来自 Khronos glTF Sample Assets。原建筑由 Marko Dabrovic 创建，Crytek 版本由 Frank Meinl 制作，Morgan McGuire 和 Alexandre Pestana 等人处理了模型与材质。Khronos 元数据标注 © 2016 Crytek，适用 [CRYENGINE Limited License Agreement](https://www.cryengine.com/marketplace/product/crytek/sponza-sample-scene)。此包未包含 Sponza 模型和材质。公开分享代码前排除 `assets/Sponza`，接收者可从原地址单独获取。原始资源说明见 [Sponza 来源记录](docs/Sponza-origin.md)。
- [Flight Helmet](https://github.com/KhronosGroup/glTF-Sample-Assets/tree/main/Models/FlightHelmet)，Gary Hsu，2018，Khronos 元数据标注 [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/)。原始资源说明见 [Flight Helmet 来源记录](docs/FlightHelmet-origin.md)。
- [Venice Sunset](https://polyhaven.com/a/venice_sunset)，Greg Zaal。 [Studio Small 08](https://polyhaven.com/a/studio_small_08)，Sergej Majboroda。两张 HDR 均来自 Poly Haven，采用 [CC0](https://polyhaven.com/license)。
- 材质球、摄影棚地面、镜面展厅、基座、楼体、桥梁和道路由 [模型代码](src/model.cpp)生成。临港夜航的布局由 [场景生成器](tools/harbor.py)写入 JSON。中文界面使用电脑上已有的系统字体，工程没有打包系统字体。

- 2.0 演示由 [导出脚本](tools/reel.py)调用外部 FFmpeg 合成。工程未打包 FFmpeg 或系统字体，播放成片和运行渲染器都无需安装 FFmpeg。

- 3.0 的旋结、环形展廊和测量用遮挡物由 [参数曲面及几何代码](vulkan/sculpture.hpp)生成。OpenGL 版本在 [场景模型](src/orbit.cpp)中拆分静态展台和动态雕塑。Vulkan 版本使用独立的顶点光照近似、G-buffer 与着色程序。
- 3.0 的两份网络权重来自本机渲染的训练对，见 [训练脚本](tools/learning/train.py)。数据清单保留文件摘要和划分，不含训练图片与原始张量。可选训练使用外部 PyTorch、NumPy 和 Pillow。运行时直接在 OpenGL 计算着色器上推理。
- 3.0 演示使用 [相机轨迹和帧导出脚本](tools/reel30.py) 和 [合成脚本](tools/reel30_compose.py)，由 Atria 在本机逐帧渲染。视频编码依赖外部 FFmpeg、NumPy、Pillow 和 Windows 字体。

## 软件依赖

| 组件 | 用途 | 许可文件 |
|---|---|---|
| [GLFW 3.4](https://github.com/glfw/glfw) | 窗口与输入 | [zlib/libpng](third_party/GLFW.LICENSE) |
| [GLM 1.0.1](https://github.com/g-truc/glm) | 向量、矩阵 | [GLM.LICENSE](third_party/GLM.LICENSE) |
| [Dear ImGui 1.91.9b docking](https://github.com/ocornut/imgui) | 实时控制台 | [MIT](third_party/ImGui.LICENSE) |
| [glad 2.0.8](https://github.com/Dav1dde/glad) | OpenGL 4.5 入口 | [GLAD](third_party/GLAD.LICENSE)、[Khronos](third_party/Khronos.LICENSE) |
| [cgltf 1.15](https://github.com/jkuhlmann/cgltf) | glTF 解析 | [头文件内 MIT 条款](third_party/cgltf.h) |
| [stb_image 2.34 及 stb_image_write 1.19](https://github.com/nothings/stb) | 贴图解码、PNG 导出 | [stb.LICENSE](third_party/stb.LICENSE) |
| [nlohmann/json 3.11.3](https://github.com/nlohmann/json) | 场景配置 | [MIT](third_party/JSON.LICENSE) |
| [Khronos Vulkan-Headers v1.2.162](https://github.com/KhronosGroup/Vulkan-Headers/tree/v1.2.162) | Vulkan 核心接口声明，运行时动态加载设备驱动 | [Apache 2.0](third_party/vulkan/LICENSE.txt) |
