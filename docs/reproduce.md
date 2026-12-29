# 在另一台显卡上复测

## 2.0 · 用当前硬件选画质

**快速测一次**。关闭其他 GPU 程序，笔记本接通电源并记录电源模式。在项目根目录运行 `benchmark-gpu.cmd`。结果保存到 `captures\submission`。再次运行会更新同名文件。先看 `720\atria.log` 前两行，确认实际使用的显卡和驱动。完整包每种分辨率 12 组，Studio 缺少日光中庭，保留 9 组。原生测试无需 Python。

- **对比画质**。在完整包的 `docs\modern.html` 或单文件对照页选择导入，选取 `720\submission.csv` 或 `1080\submission.csv`。要同时比较两个分辨率，可先将文件另存至同一目录，使用不同文件名后一起导入。每次导入都会替换上次结果。三轮脚本已将两份表放在同一目录。选择街区可分别查看固定和横移结果。对照图来自随包样本，导入只改变计时。表格在本地解析。
- **核对采样**。用 Python 3.9 或更高版本运行 `python tests\check_modern.py captures\submission`。它核查本机的命令、计数、深度、图像、计时与分位数。单独运行 `python tests\check_modern.py` 复核完整包内的历史数据。仅保留数值的 Studio 或数据包需追加 `--data-only`。
- **复测三轮**。选一个还不存在的文件夹，运行下面两条命令。第一条先做正确性检查，再启动六个相互独立的计时进程。输出 `pooled\submission-720.csv` 和 `pooled\submission-1080.csv` 可导入同一对照页。合并已有结果时去掉 `--capture`。脚本核对设备、驱动、场景、逐帧序号、分段总和与分位数。请自行保持功耗、温度和后台负载可比。

~~~bat
python tools\merge_submissions.py --capture captures\three-runs
python tests\check_modern.py captures\three-runs
~~~

三轮目录沿用[归档结构](submission/series.csv)。第一轮放在 `720` 和 `1080`，第二、三轮放在 `retests\B` 与 `retests\C` 下同名目录。每组先预热 16 帧，同步记录 24 帧。连续渲染另用相同相机轨迹和独立的 16 帧预热，前后各排空一次队列。每种配置最终有 72 个同步帧和 3 个连续渲染均值。GPU 中位数与 P95 取升序第 36 与第 69 个数。CPU 提交、GPU 和连续帧的计时边界不同，不能相加。首次探针拍摄、截图、交换和界面都不在基准内。

| 字段 | 含义 |
| --- | --- |
| track | 0 固定，1 横移到同一终点 |
| preset | street 比较提交路径，base、balanced、high 比较画质 |
| cpu_ms / gpu_ms / gpu_p95_ms | CPU 提交中位数、GPU 六段总时长的中位数与 P95 |
| sync_ms / queued_ms | 同步等待每帧完成的墙钟中位数、独立连续渲染每帧均值 |
| frustum / occluded / retained | 终点帧的视锥外、被遮挡和参与着色批次，三者之和等于 candidates |
| depth_calls / color_calls | 不透明深度与着色阶段的 API 绘制调用次数 |
| changed_pixels | 街道相对 CPU 路径的 RGB 差异像素。画质档没有逐批对照，不能用这一列推断两档画面相同 |

16.67 ms 和 33.33 ms 分别对应每秒 60 和 30 帧的总预算。建议同时看 GPU P95、连续渲染均值和真实窗口中的移动表现。若希望稳定帧率，应给界面和系统负载留出余量。只在一台显卡上的测量无法保证其他设备的帧率。

## 2.0 · 每档画质占用多少图形内存

在 Windows 上准备一个新目录，运行以下命令。完整工程依次测试镜面展厅和日光中庭，Studio 只测镜面展厅。

~~~bat
python tools\preset_memory.py --capture captures\preset-memory
~~~

脚本使用三个启动入口的渲染参数，另将默认和高画质两档扩展到 1080p。每轮轮换配置顺序，每个场景和配置各启动一个新进程。连续执行三轮，完整工程合计 30 个进程。每次都用初始机位和固定时间。轻量档渲染一帧，TAA 先积累到第 16 帧。截图完成后读取当前适配器的 DXGI 本地内存段进程用量。只汇总三次均有有效读数的组。缺少可匹配的适配器或同名适配器读数不一致时，该项留空。

[逐次记录](submission/residency/samples.csv)包括设备、字节数与 PNG 摘要。[三次汇总](submission/residency/summary.csv)给出读数个数、最小值、中位数、最大值和不同截图数量。去掉 `--capture` 可以从记录和日志重新汇总。每一帧的实际用量会随纹理、缓存、驱动和场景切换改变。核显使用共享内存，这个单点读数无法推算峰值、独显最低显存或其他显卡上的帧率。

## 2.0 · 运动与多采样回归

以下检查包含 GPU 读回，应与性能测试分开运行。完整包和 Studio 包均可执行。每项使用不同输出目录，防止覆盖计时数据。

~~~bat
bin\Atria.exe --temporal-check --out captures\rigid
bin\Atria.exe --gpu-check --motion-runs 300 --edge-runs 500 --out captures\motion
bin\Atria.exe --msaa-check --out captures\msaa
~~~

- `motion.csv` 检查相机和单个刚体。`motion-ranges.csv` 单独检查两个不连续的图元编号区间和运动停止。
- `--motion-runs` 可设为 1 到 500，缺省为 1。大于 1 时写出 `motion-runs.csv`，每轮包含相同的 9 个镜头时刻，各与 GPU 视锥、GPU 遮挡比一次。每帧的参考由 CPU 逐批提交并用同一 GPU 渲染。常规 `gpu-check.csv` 只计第一轮。
- `--edge-runs` 取 1 到 500，省略时不重复 4× 场景。开启后用一帧固定参考对照每轮 CPU、GPU 视锥与 GPU 遮挡的采样值，另存 `edge-runs.csv`、各机位的参考图和硬件实际返回的 `sample-positions.csv`。完整包测试白天的遮罩场景和夜间的 512 灯场景，夜景交替使用紧凑列表和逐灯参考。Studio 改测双盔展台。
- `lighting-replay.csv` 使用原有的 4× 几何缓冲重新逐灯着色，记录逐样本和最终画面的差异。`msaa.csv` 另存从深度开始完整重画的逐灯参考。两项都要求图元编号、深度、样本颜色和最终 RGB 一致。完整包含中庭与玻璃用例，Studio 保留展厅和天空。
- 如果新检查发现采样点差异，`failed-samples.csv` 用 `replay` 和 `rerender` 区分两次逐灯比较，`submission` 表示 GPU 提交与 CPU 逐批比较。表格同时记录左下角原点的 OpenGL 坐标、左上角原点的 PNG 坐标、样本编号、图元、深度及 RGB 三通道的半精度原始位。仅后处理有差异时，此表只有表头。单采样绘制对照的颜色超出原阈值时，另存 `failed-colors.csv` 和两张失败帧。
- 查看每个目录中的 `atria.log` 及进程退出码。每项应以 `GL errors: 0` 结束，退出码为 0。只比较同一设备同一进程内的配对结果。

## 2.0 · 比较 4× 边缘处理的成本

~~~bat
python tools\edge_cost.py --capture captures\edge-cost
~~~

完整包与 Studio 均使用双盔展台，固定在 1280 × 720。选择尚不存在的目录。脚本复制 Studio 所需的资源、着色器和场景，使用同一个程序依次启动像素中心、顶点重建、顶点重建、像素中心四个进程。对照组在副本中跳过混合样本的重建调用，保留其余几何、绑定及光照配置。每个进程分正反两轮，轮换七种配置顺序。每轮每项预热 4 帧、记录 24 帧。每种处理方式每项共 96 帧。比较样本覆盖、显卡及驱动后，写出 `edge-cost.csv`。去掉 `--capture` 即可从已有的四组结果重新汇总。归档在 [cost](submission/cost/edge-cost.csv)。

完整包中运行 `python tools\triangle_report.py` 可用随包的未改动 Sponza、白天镜头以及已归档的采样位置重画图元 131079 的示意图。

## 1.6 与 1.6.1 · 历史测试

以下流程使用完整 Win64 包或已补齐 Sponza 的源码包。所有输出写入各自的 `captures` 目录，随包的 `docs` 保留为只读参考。若已有同名测量结果，先另存到单独目录。

## 设备与画质

保持接电与电源模式一致，退出占用 GPU 的应用。先看 `atria.log` 前两行，记录实际 OpenGL 渲染器和驱动。双显卡电脑应以进程实际使用的渲染器为准。记录机器、驱动、日期、温度或频率异常。不要把不同设备的帧样本合并计算分位数。

1.6 的主对照在 1280 × 720 和 1920 × 1080 下使用单采样和 FXAA。夜景固定在 1.25 秒，关闭点光标记。4 个机位 × 3 档灯数 × 5 种配置，两轮交错，每轮每种配置记录 20 帧，先预热 4 帧。程序会检查计时区间内没有影图更新与逐像素探针。GPU 耗时不含窗口交换、界面或回读。输出的 PNG 与 CSV 不参与计时。

## 一次运行并整理结果

在工程根目录打开命令提示符。需要 Python 3.9 或更新版本，全部检查都使用标准库。若 Python 没在 PATH 上，可先用 `set "ATRIA_PYTHON=D:\Python\python.exe"` 指向本机实际位置。正常打开渲染器或运行单项原生基准均无需 Python。

~~~bat
benchmark-device.cmd --quick
benchmark-device.cmd
~~~

第一条运行图元归属、单采样延迟和四采样延迟三项检查。第二条从头运行同样的检查，接着执行分层、单采样路径、组合优化和四采样计时。每次启动新建一个时间戳目录，不覆盖之前的测量。完整运行共记录 2,880 + 4,800 + 1,152 + 5,880 = 14,712 帧，另有预热和画质验证。耗时取决于 GPU。分辨率高且逐灯负载大时，需要给程序留出时间。

结果在 `captures\device-时间戳`。打开 `summary.md` 快速查看对照，在 `compare.csv` 查找 120 组单采样结果，在 `compare-4x.csv` 中另查 140 组四采样结果。分层交互页位于 `layers\report.html`。同目录的 `measurements.zip` 只含摘要、表格和日志，截图留在本机，脚本不联网。两次运行若报告同一型号和驱动，无法从该标识认定是第二款 GPU。完整包另附 `docs\deferred\memory.csv`，进程显存由下面的独立脚本测量。

如只需单个实验，可选用以下命令。

## 多采样延迟

每个分辨率使用 4 个夜景机位和 128、1,024 两档灯数，另有中庭双盔 128 灯及展台双盔 4 灯。对照为分簇前向，以及高精度和紧凑材质各三种延迟光照。每轮先预热 4 帧再记录 21 帧，两轮反转次序。每条路径在每轮中恰好排在首位 3 次。详细原理见[四采样实验](msaa.md)。

~~~bat
benchmark-msaa.cmd
python tests\check_msaa.py captures\msaa\checks --quick
python tests\check_msaa.py captures\msaa\720
python tests\check_msaa.py captures\msaa\1080
python tools\compare_devices.py captures\msaa --msaa --out captures\compare-4x.csv
python tools\memory_probe.py --msaa
~~~

Studio 源码包在未加入中庭模型时，四采样实验只运行展台和纯天空。此时为前三条 Python 检查命令附加 `--studio`。设备比较和显存脚本需要完整场景。

## 快速检查

在工程根目录的命令提示符中运行。下列 Python 命令使用 Python 3.9 或更新版本的标准库。

~~~bat
bin\Atria.exe --owner-check --out captures\ownership
bin\Atria.exe --deferred-check --out captures\quick
python tests\check_deferred.py captures\quick --quick
~~~

先确认两次日志末尾均为零 OpenGL 错误。相同精度、不同灯表的比较必须通过严格阈值。遇到失败请保留当前日志、驱动版本、失败截图与 CSV，暂不纳入性能结论。

## 完整复测

~~~bat
benchmark-deferred.cmd
python tests\check_deferred.py captures\deferred\720
python tests\check_deferred.py captures\deferred\1080
python tools\compare_devices.py captures\deferred --out captures\compare.csv
python tools\memory_probe.py
~~~

对照脚本读取本机数据和随包数据，重算每帧阶段总和、分位数与顺序，共列出 120 个配置。百分比按（本机 ÷ 随包 − 1）计算，负号表示耗时下降。输出文件需使用新文件名。若本机与包内是同一台机器，这只代表重测差异。

显存脚本分开启动 18 个进程，在 512 灯下交替顺序，各跑三次。仅在 DXGI 匹配的适配器返回相同进程使用量时记录数值。空值代表不可用。该数字包含驱动、模型、纹理、阴影及其他资源。分开对照理论附件大小，不能把进程用量视为硬件读写带宽。

## 本机 1.6 分层复测

Intel UHD Graphics 770，驱动 32.0.101.7088，720p 单采样与 FXAA。4 个机位、3 档灯数、2 种分层策略，每轮采集 60 帧，运行 2 轮，合计 2,880 帧。下表只列 1,024 灯，每格单位为毫秒，依次给出 GPU 整帧中位数和 P95。变化按合并首层相对全程对数的中位帧时计算。首层终点为 1 米。

| 机位 | 全程对数 | 合并首层 | 中位耗时变化 |
|---|---:|---:|---:|
| 默认 | 38.48 / 39.91 | 36.56 / 37.74 | -4.98% |
| 近景 | 32.67 / 33.96 | 33.01 / 34.22 | 1.06% |
| 走廊 | 37.04 / 45.18 | 35.01 / 43.64 | -5.48% |
| 俯视 | 31.78 / 36.10 | 29.92 / 33.18 | -5.85% |

近景大量表面集中在前 1 米，合并首层时同一层要容纳更多候选灯，主要收益出现在其他机位。仍保留对数分层作为默认。此表为 1.6 重新采集的结果。早期分层报告展示对应历史版本的数据。

[24 组汇总](layer-retest/layers.csv) · [2,880 帧记录](layer-retest/layer-samples.csv) · [可见像素](layer-retest/coverage.csv) · [32 组画面对照](layer-retest/layers-checks.csv) · [日志](layer-retest/atria.log)

## 早期实验

~~~bat
benchmark-layers.cmd
python tools\layer_report.py captures\layer-bench
benchmark-paths.cmd
python tests\check_paths.py captures\paths-bench
benchmark-tuning.cmd
python tests\check_tuning.py captures\tune-bench
~~~

若要严格复测旧版本，请使用对应发布包。1.6 可以重跑这些实验，但共用的材质与图元归属逻辑已经改变。分析时以同一版本、设备、机位、灯数和画质下的对照为主。
