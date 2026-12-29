# 如何复测 Atria 3.1

[返回项目](../../README.md) · [实现说明](Design.md) · [本次实测](Results.md) · [离线对比](index.html)

## 运行与构建

在项目根目录启动 `run-profile.cmd`，或在可见的渲染窗口按 F12。面板可以导出最近至多 120 帧。`benchmark-performance.cmd` 在每个受测场景跑一次固定与自适应，输出到新的 `captures\performance-随机数` 目录。Studio 版自动跳过 Aurelia。

在 [离线报告](index.html#local) 中选择「分析自己的 CSV」。拖入面板导出的 profile 文件，或直接选中某个配置的 samples.csv。文件只在本机浏览器读取，无需运行 Python。按 16.7、25 或 33.3 ms 切换预算，观察超预算帧数。这个选择只用于当前分析，不影响程序本身。图上初始标记是最慢帧，移动指针查看具体帧号、GPU 与 CPU 时间、内部尺寸、档位和该帧最慢阶段。

面板记录按程序导出的可用帧计算。基准测试自动排除 16 帧预热。精简计时提供六段数据，详细计时与面板提供 19 段。文件上限 2 MiB，读入时会检查时间戳顺序、各阶段之和与列名。请保留程序生成的原始英文表头。

Windows x64 需要支持 OpenGL 4.5 Core 的图形驱动。从源码构建需要 Visual Studio 2022 的 C++ 桌面工具、Windows SDK、CMake、Ninja。第三方源码、模型和预编译的 Vulkan 实验着色器随包提供。运行完整测试需要 Vulkan 环境。先将压缩包完整解压到可写目录。

~~~powershell
.\build.cmd
.\verify.cmd
.\tools\verify-assets.ps1
~~~

Studio 包使用 `.\tools\verify-assets.ps1 -Studio`。只编译使用 `.\build.cmd compile`，生成的程序留在 `build\bin`。以下默认使用发行包或完整构建产出的 `bin`。

单独运行性能测试可在构建后使用 CTest。下列命令需要已将 CTest 放入 PATH，例如在 Visual Studio 开发者终端中运行。

~~~powershell
ctest --test-dir build -L performance --output-on-failure
python tests/check_performance.py --build build
~~~

用 Python 3.10 或以上执行测试脚本。脚本默认对包内归档数据做交叉检查。仅像素复算需要 NumPy 和 Pillow。

## 单场景完整命令

以下例子是 PowerShell。固定均衡档从 720p 和 640 × 360 的射线网格开始。Studio 和完整包都可直接运行。要测 Aurelia，在完整包里把配置换成 `scenes\next.json` 和场景 7。

~~~powershell
$scene = @('--config','scenes\studio-next.json','--scene','1',
    '--width','1280','--height','720','--time','1.25','--no-markers',
    '--draw','mdi','--path','deferred','--gbuffer','compact',
    '--taa','--rt','neural','--rt-angle','6','--rt-stride','2','--reflections','bvh')

.\bin\Atria.exe @scene --profile --adaptive
.\bin\Atria.exe @scene --perf-bench --perf-lite --repeats 120 --out captures\fixed
.\bin\Atria.exe @scene --perf-bench --perf-lite --repeats 120 --adaptive --gpu-budget 33.3 --out captures\adaptive
.\bin\Atria.exe @scene --perf-bench --repeats 120 --out captures\passes
.\bin\Atria.exe @scene --perf-bench --repeats 120 --classic-bvh --classic-taa --classic-ml --out captures\reference
.\bin\Atria.exe @scene --perf-bench --adaptive --perf-raw --repeats 120 --perf-replay captures\adaptive\samples.csv --out captures\images
.\bin\Atria.exe --budget-check --out captures\budget
.\bin\Atria.exe --config scenes\studio-next.json --scene 1 --memory-check --out captures\storage
~~~

| 参数 | 含义 |
|---|---|
| `--perf-bench` | 测量单个配置，使用调用方指定的渲染参数。16 帧预热后，记录 4 至 500 帧。默认 19 个阶段。 |
| `--perf-track moving` 或 `static` | 移动镜头或静帧。默认移动。相机按原版帧测试的正弦路径平移，模拟时间步长 1/60 秒。 |
| `--perf-lite` | 只保留原有总时间和粗分段，主表采用此模式。 |
| `--adaptive` 和 `--gpu-budget` | 启用预算控制。目标范围 8 至 100 ms，默认 33.3 ms。 |
| `--perf-level` | 固定到当前自适应预设的一个可用档位，用于隔离降采样代价。均衡预设范围 0 至 6。 |
| `--classic-bvh`、`--classic-taa`、`--classic-ml` | 改回原算法，保留 3.1 统计和管理逻辑。 |
| `--perf-raw` | 额外输出连续的无界面 RGBA8，原点在左下。每 120 帧 720p 约 422 MiB。不要把这次的时间当成主结果。 |
| `--perf-replay` | 从另一个目录的 samples.csv 回放整套自适应档位。要求相同的场景、时间、分辨率、帧数和画质参数。程序检查序号、时间、网格和输入尺寸。 |
| `--profile --ui-test` | 隐藏窗口运行异步采集、全阶段列表、尺寸切换和 CSV 导出。 |
| `--profile-frames N` | 录制带 HUD 的 N 帧，最多 480 帧。仅演示用途。 |

`samples.csv` 中 -16 至 -1 行是预热。`summary.csv` 统计从 0 开始的正式帧，包含 GPU P50 / P95、CPU 提交 P50、主机 P50 / P95、超预算帧数、切档次数、逻辑峰值和 DXGI 进程读数。时间单位是毫秒，容量单位是字节。缺少 DXGI 读数时保留空字段。`frame.png` 是最后一帧。每次实验使用新的输出目录。

## 重建报告

使用 `tools/benchmark31.py` 可以从任意工作目录复测。默认使用项目下的 bin 和资源。可用 `--exe` 指定自己构建的 Atria.exe。完整模式需要另备原版 3.0 文件夹，原版程序使用它自身的资源。若只比较本机两种 3.1 模式，运行 timing 一行即可。

~~~powershell
python tools/benchmark31.py captures\run31 --suite original --original ..\Atria-3.0 --frames 120 --rounds 3
python tools/benchmark31.py captures\run31 --suite timing --frames 120 --rounds 3
python tools/benchmark31.py captures\run31 --suite detail --frames 120
python tools/benchmark31.py captures\run31 --suite quality --frames 120
python tools/quality31.py captures\run31
python tests/check_performance.py --data captures\run31
python tools/report31.py --data captures\run31 --output captures\report31
~~~

Studio 版最后一行追加 `--studio`。三轮 timing 轮换场景，第二轮交换方法顺序。quality 默认按第一轮测量的档位回放，再比较原算法、3.1 固定、自适应三段 RGB8 输出。完整包按三个场景各 120 帧计算，原始像素约占 3.71 GiB。用 `--only 1` 可只测 Orbit，用 `--resume` 可跳过已通过且输入摘要一致的结果。额外测试独立保存。match 分别用原版和新版的原始 --frame-bench 入口，第一轮先测 3.0，第二轮先测 3.1。两版使用相同的六种预设顺序。pair 使用同一份 3.1 可执行程序，固定画质，关闭细分时间戳。奇数轮先跑参考路径再跑优化路径，偶数轮交换顺序。每次独立启动，尽量减小长时间负载变化带来的偏差。long 使用相同的移动路径和精简计时，延长至 500 帧。still 使用静帧。stress 在移动镜头下开启细分时间戳，测试 25 ms、16.7 ms 和两档指定内部分辨率。主表不混入这些结果。

~~~powershell
python tools/benchmark31.py captures\run31 --suite pair --frames 120 --rounds 4
python tools/benchmark31.py captures\run31 --suite match --original ..\Atria-3.0 --frames 120 --rounds 2
python tools/benchmark31.py captures\run31 --suite long --frames 500 --rounds 3
python tools/benchmark31.py captures\run31 --suite still stress --frames 120
~~~

图像误差在显示空间计算。先对所有像素和帧的 RGB 平方误差取均值，再按 255 的峰值计算 PSNR。完全相同记为 inf。亮度 SSIM 采用 BT.709 系数、8 × 8 非重叠块、总体方差和标准常数。时序误差对同一像素的两帧有符号残差作差，再取绝对值平均。它反映对照差异随时间的变化，未做光流补偿。图像比较的参照是另一个实时渲染结果，不能替代离线光照真值。

离线报告和数据包保留逐帧指标、控制轨迹、可核对的 PNG 及复测工具，省略大体积的原始 RGBA 序列。要复算所有像素，请重新生成 quality。仅校验已归档的统计不需要显卡。

~~~powershell
python tests/check_performance.py --release
python tests/check_next.py
~~~

第一条额外核对随包的完整 3.1 实验、原版末帧、二进制摘要记录和报告的分位数。第二条核对随项目保留的 3.0 数据。要重新录制自带界面的演示，可以在安装了支持 libx264 的 FFmpeg 后运行以下命令。不同于计时测试，录制包含逐帧读回，成片按每秒 30 帧播放。

~~~powershell
python tools/profile_video31.py captures\hud31 --capture --encode --frames 150
~~~
