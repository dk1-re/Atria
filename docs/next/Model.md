# 两个小型网络怎样进入一帧

[使用说明](../../README.md) · [实验口径与复现](Reproduce.md) · [超分权重](../../models/sr.mlp) · [软阴影权重](../../models/visibility.mlp)

Atria 3.0 在两个不同位置调用模型。第一个处理方向光可见度，结果参与延迟光照。第二个在色调映射后处理低分辨率显示图。两者都用普通 FP32 运算和 OpenGL 4.5 计算着色器，可以单独开关。训练在 CPU 上完成，运行查看器不需要 Python、PyTorch、CUDA 或外部推理服务。

## 2.3 · 单帧 2× 超分

[计算着色器](../../shaders/upscale.comp) · [训练对](../../tools/learning/sr_pairs.py) · [原生正确性测试](../../src/upscale_test.cpp)

- 一个工作线程对应一个输入像素，读取边界复制的 5 × 5 邻域。用 (R + 2G + B) / 4 计算亮度，减去中心值后，除以带 0.025 噪声底的均方根。第 13 项传入映射至 −1 到 1 的中心亮度。
- 25 → 32 → 16 → 4，共 1,428 个权重与偏置。两层隐藏层使用负半轴斜率为 0.125 的 Leaky ReLU。四个输出重建四个高分辨率子像素的亮度，色度沿用双线性结果。完全平坦区域保持原亮度。
- 输入宽高是输出各轴向上取整的一半。最后一行与最后一列按真实边界写入。CPU 参考实现用随机纹理、常量区域和奇数尺寸验证坐标顺序、颜色与边界。正式整图测试还会检查所有重建方法读取的低分辨率图完全一致或低于数值容差。
- 这是显示空间单帧重建。相机运动矢量供前序 TAA 使用，超分网络本身没有历史输入。强高光、小号文字和已经丢失的几何细节仍可能出现混叠。场景简单时，推理成本可能大于少画像素节省的时间。

训练集有 242 组图像。每组为同一相机和物体姿态的 384 × 216 输入及 768 × 432 目标，目标来自四次独立偏移投影平均。训练、验证、测试分别为 168、24、50 组。训练集采出 2,064,384 个邻域。用于画质对比的原生程序另取 16 个投影位置构造整幅 RGB 参考图。

## 2.4 · 时间累积后的可见度降噪

[射线和历史](../../shaders/ray_trace.comp) · [特征与推理](../../shaders/ray_filter.comp) · [训练对](../../tools/learning/ray_pairs.py) · [原生正确性测试](../../src/ray_test.cpp)

- 从可见不透明表面向太阳圆盘发射射线。时间累积依据屏幕前一帧位置、深度和法线验证。对移动实例使用上一帧刚体变换，运动投影区域按扫掠包围范围限制历史长度。镜头切换、场景变化、步幅变化或失效历史会触发重置。
- 16 个特征由同一段计算着色器提取。包括当前采样、时间估计、3 × 3 和 5 × 5 邻域的几何加权均值、极值、历史长度、有效支持度、斜率、局部标准差、当前与历史差异、历史置信度、法线与光照夹角项和太阳圆盘尺度。
- 16 → 16 → 8 → 1，共 417 个参数。以 62% 中心时间估计加 38% 小邻域时间估计为基值。网络预测校正量，再除以历史长度的平方根。结果限制在 0 到 1。完全受光与完全遮挡的均匀区域直接保留。
- 可见度先在射线网格重建，再按深度和几何关系上采样到着色分辨率。网络只处理不透明接收面的日光投影。镜面反射另用几何引导的滤波。玻璃、雾和局部灯光仍使用已有光栅路径。

可见度数据有 378 组，其中 246 组为 320 × 180、96 次参考采样，132 组为 512 × 288、160 次参考采样。训练、验证、测试分别为 258、42、78 组。每条记录为 16 个输入、1 个高采样目标和 1 个原始样本。训练集 3,170,304 条，部分样本优先取自半影。验证和测试在有效表面均匀抽样。推理特征中没有高采样参考值。

## 如何判断结果

两项训练都将 Duet、Afterglow 和 StudioPair 的场景布局保留给测试，验证集取自其余布局的独立帧。同一模型或材质可能出现在不同布局中。Orbit、Sundial 是另外加入的程序化展厅，没有参与这两次训练。本次测量能说明这批场景的表现，无法保证对任意游戏内容都有相同提升。

| 独立测试集 | 样本 | 简单基线 PSNR | 网络 PSNR | 平均绝对误差，折算到 255 |
|---|---:|---:|---:|---:|
| 超分邻域的四个亮度子像素 | 204,800 | 27.58 dB | 29.90 dB | 3.260 |
| 软阴影的单个可见度值 | 638,976 | 16.45 dB | 29.76 dB | 2.326 |

上表的简单基线分别为复制中心亮度和直接使用单条日光射线。工程的整图对比另有双线性、Catmull–Rom、时间累积和时空双边等基线。不要将亮度邻域、整幅 RGB 和阴影可见度的 dB 数值互相比较。

| 模型 | 数据划分和 SHA-256 | 训练日志 | 验证与测试 | 导出后复算 |
|---|---|---|---|---|
| 超分 | 242 组（完整源码包中的 `learning/sr/split.csv`） | 48 轮（完整源码包中的 `learning/sr/history.csv`） | 选择第 42 轮（完整源码包中的 `learning/sr/scores.csv`） | NumPy（完整源码包中的 `learning/sr/export-check.txt`） |
| 可见度 | 378 组（完整源码包中的 `learning/visibility/split.csv`） | 84 轮（完整源码包中的 `learning/visibility/history.csv`） | 选择第 68 轮（完整源码包中的 `learning/visibility/scores.csv`） | NumPy（完整源码包中的 `learning/visibility/export-check.txt`） |

选取验证 PSNR 最高的轮次，再评估测试集。推理文件只有文本浮点数和网络尺寸。加载器检查任务名称、版本、每层维度、有限数范围和参数数量，拒绝多余内容。没有反序列化可执行模型对象。

## 本地复现

在工程根目录运行。仅校验已发布的模型和日志只需要 Python 3.10 以上的标准库。

~~~bat
python tests\check_next.py --models-only
~~~

从零再训练需要完整包的场景、可运行的 bin、Python 3.10 以上、NumPy、Pillow 和 PyTorch。下面的采集目录必须是新目录。请预留数 GiB 临时空间。若使用不同虚拟环境，采集与独立检查使用 NumPy 和 Pillow，训练使用 CPU 版 PyTorch 与 NumPy。

~~~bat
python tools\learning\sr_pairs.py captures\training\sr --capture
python tools\learning\train.py sr captures\training\sr\patches captures\models\sr --epochs 48 --objective balanced --seed 37
python tools\learning\evaluate.py sr captures\training\sr\patches --weights captures\models\sr\sr.mlp
python tools\learning\ray_pairs.py captures\training\visibility --capture
python tools\learning\train.py visibility captures\training\visibility\patches captures\models\visibility --epochs 84 --objective residual --seed 37
python tools\learning\evaluate.py visibility captures\training\visibility\patches --weights captures\models\visibility\visibility.mlp
~~~

[训练脚本](../../tools/learning/train.py)使用 AdamW、余弦学习率、批次 4,096、随机种子 37。默认训练目标与发布权重一致。[独立检查器](../../tools/learning/evaluate.py)只依赖 NumPy，去掉 --weights 可读取发布权重。加 --verify 可对照记录值，适用于复用原始数据缓存的情况。环境、驱动或训练库变动都会影响数值复现。发布包省略了可重新采集的原始训练帧和张量。

新权重默认写到 captures 子目录。要在查看器里试用，请在工程副本中替换对应的 models 文件并重启。发布校验脚本会报告与原始摘要不同的文件。
