# Atria 3.0 · 复现实验

[返回工程](../../README.md) · [训练与独立验证](Model.md) · [实验驱动](../../tools/benchmark30.py) · [发布数据校验](../../tests/check_next.py)

在工程根目录打开命令行。图形测试会创建不可见的 OpenGL 窗口，需在具有桌面和显卡驱动的用户会话中运行。命令行示例使用 Windows CMD。对单独的图形命令使用 start /wait，便于等待进程结束。日志写在 --out 目录的 atria.log 里。

## 先跑一个小测试

~~~bat
start "" /wait bin\Atria.exe --config scenes\studio-next.json --scene 1 --path deferred --gbuffer compact --draw mdi --taa --rt neural --rt-angle 6 --rt-stride 2 --reflections bvh --width 1280 --height 720 --time 1.25 --capture --out captures\first
start "" /wait bin\Atria.exe --config scenes\studio-next.json --scene 1 --rt-check --out captures\checks
start "" /wait bin\Atria.exe --config scenes\studio-next.json --scene 3 --path deferred --gbuffer compact --sr-check --out captures\upscale
~~~

第一条保存最终画面。第二条对照 CPU 遍历、GPU 遍历和神经网络输出，另有纯离屏反射夹具。第三条核验超分像素、奇数尺寸和切回原尺寸的行为。

## 复验发布记录

Python 3.10 以上即可。第一条无需显卡即可核验已发布数据。后两条在本机重测并验证。建议先关闭其他占用 GPU 的程序。请用空目录保存新一轮测量。--streams 额外保存用于慢放的原始帧。

~~~bat
python tests\check_next.py
python tools\benchmark30.py captures\release30 --streams
python tests\check_next.py captures\release30
~~~

默认按本机是否有 Sponza 资源选择完整或 Studio 场景。可以在完整包中为后两条均加 --studio，只重测便携场景。--suite 可选择 aa、motion、sr、rt、track、mirrors、frames、checks、vk 中的一个或多个。--only 按场景名过滤采集。没有 Vulkan 的设备可把 --suite aa motion sr rt track mirrors frames checks 附到后两条命令。--resume 跳过记录中二进制摘要和参数均相同的成功运行。修改着色器、模型或驱动后请使用新的输出目录。

[benchmark-next.cmd](../../benchmark-next.cmd)只运行环廊和港口的快速对比，输出布局简化。完整统计由上面的 Python 命令生成。--rt-track 写出逐帧参考图、五种方法的灰度图及带光照的画面，磁盘开销较高。

## 从截图独立核验原生指标

[像素校验](../../tests/check_images30.py)使用 NumPy 和 Pillow，直接读取 PNG 与可选原始序列。它会复算整图误差、分块 SSIM、遮挡图有效像素、时间残差、Vulkan 最大色差与离屏实验的 RGB 变化。原生可见度在转成 PNG 前用浮点数评分。读取 8 位遮挡图时，MAE 和 RMSE 的容差为 1/255，相邻帧残差为 2/255。组合预设仅检查最终图的尺寸和有效内容。

~~~bat
python tests\check_images30.py captures\release30 --streams
python tools\compare30.py captures\release30 captures\compare.html
~~~

未保存原始序列时去掉第一条的 --streams，运动测试会核验横移、反向和停稳的代表帧。保存原始序列时，单帧指标覆盖全部帧，时间残差从第二帧起复算，因为预热末帧没有写入流。第二条从 [模板](../../tools/compare30-template.html)、原生截图和 CSV 生成离线交互页。需要包含九类完整实验的采集目录，也支持便携场景集合。页面里的 OpenGL 和 Vulkan 设备名直接取自采集日志。

每组 run.json 留有启动参数和程序摘要，运行脚本见 [benchmark30.py](../../tools/benchmark30.py)。检查已有的数值无需重新采集。使用完整的独立数据包可以进一步复核原始像素。程序目录中的 docs/next/data 只存放表格和日志，不包含大体积原图序列。

## 图像与计时怎样计算

### 2.1 · 抗锯齿

[镜头速度与抖动](../../src/temporal.cpp) · [历史合成](../../shaders/temporal.frag) · [测量代码](../../src/aa_profile.cpp)

- --resolve legacy 保留前版的合成，--resolve adaptive 为当前默认。利用两个深度、八个视锥位置估计相机运动。快速横移时收窄投影抖动范围，按覆盖率、局部范围、历史一致性和运动做合成。镜头停稳后逐步恢复采样范围与锐化。
- --aa-bench 固定 1280 × 720，紧凑延迟渲染，CPU 逐批提交。比较关闭、FXAA、TAA 和 4× MSAA，两条轨迹均预热 16 帧，采集 32 帧。镜头在同一姿态终止。MAE 是终点图与 16 次独立偏移投影平均图的 RGB 绝对差均值，单位为 8 位码值。旧基线来自 2.0 独立发布版。
- --motion-lab 在同一版本中回放旧合成、FXAA 与自适应合成。固定物体时间，只改变相机。每段 8 帧，依次横移、反向、停稳。逐帧参考图独立生成。帧间残差为 mean(abs((I[t] − I[t−1]) − (R[t] − R[t−1])))，R 是参考图。每帧都比较相同的屏幕位置，并扣除参考图本身的变化。changed_mae 只统计参考图至少一个颜色通道变化超过 8 的像素。
- --motion-frames 附加到 --motion-lab，生成 legacy、adaptive、fxaa、reference 四个 RGBA8 流，均为左下角原点。最后一段参考帧静止。下面的命令从本机复现结果生成 15 秒、三场景对照，需要完整场景、NumPy、Pillow 和 FFmpeg。

~~~bat
python tools\motion30.py captures\release30 --ffmpeg ffmpeg
~~~

### 2.2 · Vulkan 子通道

[设备与内存](../../vulkan/context.hpp) · [渲染流程](../../vulkan/render.hpp) · [着色器生成](../../vulkan/make_shaders.py) · [Android 脚本](../../vulkan/run-android.ps1)

AtriaVk 是独立的无窗口渲染实验。离线生成的 SPIR-V 已随工程提供。和 OpenGL 展厅共享参数化三角形，使用自己的固定视角、静态接触光照和简化材质，便于只切换附件读写方式。无需交换链。它没有移植查看器、全部材质或光追路径。

~~~bat
bin\AtriaVk.exe --width 1280 --height 720 --wide --frames 96 --out captures\vk
python vulkan\make_shaders.py check
~~~

同一个 77,232 三角形场景、同一缓冲、同样的着色器。split 分两次渲染，显式保存和重新加载两个 G-buffer。subpasses 在一个渲染通道里用区域依赖与输入附件完成光照，两个临时附件的内容用完后可丢弃。深度和最终颜色两边一致。每种布局先预热 8 对，再轮换先后顺序计时 96 对，读回图像在计时外完成。

- 每个像素有两张中间图，要写一次、读一次。RGBA8 对应 16 字节，RGBA16F 对应 32 字节。logical_store_reload_bytes 表示接口语义下显式的保存和加载字节数，未计压缩、缓存、深度、输出和实际瓦片拆分。零表示取消显式往返，不能据此推断外部显存访问量或功耗为零。
- 用 GPU 时间戳计算渲染区间。设备不支持时间戳时相应字段留空。CPU 提交加等待单列。Vulkan 中位数和 P95 使用排序后相邻两点的线性插值。检查包含图像非退化、Alpha 覆盖和逐像素差异。
- Windows 通过系统 Vulkan 加载器运行。--adapter 选择设备。提供 SDK 验证层的机器可加 --validation，并用 python vulkan\make_shaders.py check validate 调用 spirv-val。发布机器缺少这两项工具，已复核生成一致性、驱动执行和两条路径输出。

Android 分支需要 NDK、CMake、Ninja。使用 PowerShell 指向已安装的 NDK。默认只编译 arm64-v8a、API 26、静态 libc++ 的命令行程序。仅在明确给出 -Run 时通过 adb 向已授权设备的独立临时目录推送和运行，结果拉回到 captures。-Wide 另测 RGBA16F。未连接 Android 设备、未执行 NDK 构建，手机性能和延迟分配效果没有实测结论。

~~~powershell
.\vulkan\run-android.ps1 -Ndk $env:ANDROID_NDK_HOME
.\vulkan\run-android.ps1 -Ndk $env:ANDROID_NDK_HOME -Run -Width 1280 -Height 720 -Frames 96 -Wide
~~~

### 2.3 至 2.4 · 两种重建任务

[单帧重建](../../src/upscale_test.cpp) · [可见度测量](../../src/ray_test.cpp) · [模型训练](Model.md)

- --sr-bench 关闭抗锯齿，原生 1280 × 720 和三种 640 × 360 输入的重建方法分别预热 8 帧、采集 32 帧。三种重建共享相同输入内容，基准核验其差异。测量最终 RGB 与高分辨率 16 次偏移投影平均图之间的 PSNR、MAE 和非重叠 8 × 8 亮度块的平均 SSIM。原生单次渲染本身也存在采样误差。
- --rt-bench 全部方法复用同一采样序列。每帧每个射线网格点 1 条日光射线，参考图独立采 128 次。太阳角半径 7°，用于扩大半影便于观察。预热 8 帧，记录 24 帧。分数取最后一帧的接收面可见度，另存冷启动首帧。背景不计，深度与法线引导上采样之前评分。指标仅衡量这一信号。
- --rt-track 以 960 × 540、全分辨率射线网格重放 48 帧，前 36 帧相机往返，最后 12 帧固定。参考可见度每点采 96 次。在同一组原始样本、历史和特征上计算五种结果，避免计时交错。逐帧 PSNR 直接做算术平均，残差从第二帧起取前后帧均有效的位置。每帧像素数可变化。轨迹跟踪只用于画质检查，包含特征导出与读回。

### 3.0 · 离屏反射与整帧预算

[三角形加速结构](../../src/bvh.cpp) · [最近交点](../../shaders/ray_closest.glsl) · [镜面着色](../../shaders/ray_bounce.comp) · [反射对比](../../src/mirror_profile.cpp) · [整帧测试](../../src/frame_profile.cpp)

- --mirror-bench 关闭 AA 和光追日影，分别测关闭、SSR、SSR 与探针混合，以及光追步幅 4、2、1。步幅作用于两个屏幕轴。命中数按射线网格计数，不同网格不可直接比较数量。屏幕外命中按交点投影判定，投影在屏内但被遮挡也可能需要简化材质求值。
- --rt-check 在受控场景里将雕塑放到镜头外，关掉它的投影。检查主视图的可见三角形归属，再对比有无雕塑时地板的 SSR 和几何光追结果。另用 CPU 暴力遍历检查 GPU 任意命中和最近交点，覆盖静止、实例移动和所选场景。透明混合材质没有纳入二次射线，镂空纹理以 512 × 512 遮罩近似。
- --frame-bench 使用 1280 × 720 输出、紧凑延迟路径、间接绘制、TAA，固定日光角半径 6°。每项预热 16 帧，静止和运动各记录 48 帧。相机与物体按固定时间推进，每个方法使用同一轨迹。raster 仅光栅，shadows 新增神经软阴影，balanced 加入半宽半高的光追反射，quality 两类射线都逐像素计算，linear2x 和 neural2x 则使用 640 × 360 着色与逐像素射线网格，再扩到目标尺寸。
- OpenGL 的 GPU 总数为六个互不重叠的时间戳阶段之和。CPU 提交计入场景准备，host_wait_inclusive_ms 另将时间戳同步等待算入。界面、交换、截图保存、冷启动构建和模型加载都不在稳态 GPU 指标中。OpenGL 总耗时 P50、P95 使用最近秩次法，独立计算的分项中位数相加通常不等于总耗时中位数。它们不能直接代表交互帧率。

## 演示视频

[镜头与导出](../../tools/reel30.py) · [画面合成](../../tools/reel30_compose.py) · [离线播放器](../../tools/player30.py)

原片 1920 × 1080，流中按 1/30 秒推进，前 15 帧预热。输出中的每个动态画面都来自本机渲染。成片合成使用同帧裁切、诊断滑动对照、文字、淡入淡出与格式编码。画面播放速度独立于 GPU 实时性能。建议准备 30 GiB 临时空间和含 libx264 的 FFmpeg。

~~~bat
python tools\reel30.py --folder captures\film30 --ffmpeg ffmpeg
python tools\player30.py --folder captures\film30 --ffmpeg ffmpeg
~~~

Studio 版请给第二条命令加 --studio。视频导出依赖 NumPy、Pillow、FFmpeg 和本机 Windows 字体。完整包两条都加 --studio 可仅使用六个便携场景。--preview 可在第一条命令中先检查镜头构图。使用 --render-only 和 --encode-only 可以分开采集与编码。
