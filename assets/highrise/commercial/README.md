# 高层建筑商业布局权重

只在离线训练时使用 Python、NumPy 和 PyTorch。游戏运行时复用 `engine/hillside/model/dit.cpp`
的 `OMGMIC02` 接口，没有新推理依赖。公寓套内仍读取 `assets/hillside/{a,b}/dit_fp32.bin`，
没有重新训练或复制为另一组住宅权重。

## 训练和决策边界

商业模型的单位是**家具簇**，不是每张椅子。每个矩形单元的净尺寸以米计，
原点在中心，XY 为水平轴，+Z 向上，门法线朝内。大堂只把中央接待区作为采样单元，
不把整个楼板当一个放大后的房间。接口见 `engine/highrise/commercial.hpp`。

- 条件 28 维：宽深各除以 12、门中心相对于半尺寸的坐标、门法线、两个长宽比、
  四类房间的独热向量（幅度 2），以及按房间类别分段的 4 组门坐标和法线。
  条件不包含家具位置。时间另有 16 维正弦/余弦编码。
- 24 个槽位，各 17 维：8 类簇独热向量（幅度 2）、相对 XY（半尺寸归一化）、
  正面方向 FX/FY、设计占地宽深和参考高度（分别除以 4、4、3）、落地标高 0、
  存在标志 ±1。类别顺序为四人工位、六人会议桌椅、前台、茶水柜台、沙发、盆栽、
  书柜、茶座。室内数据采用按功能分组的槽位，解码时按存在分数降序，稳定处理同分。
- 生成器对门口和轴对齐占地做清洗，再对每个基础样本做 4 次旋转 × 2 种镜像。
  前向训练是直线 Flow Matching，起点为独立标准高斯，预测速度为目标减噪声。
  位置、朝向、存在位加权，目标为 70% 有效槽位损失 + 30% 空槽损失。
- 游戏从 PCG32 + Box-Muller 噪声开始，12 步正向欧拉积分。四层宽 128、四头，
  806,545 个参数，工作区 102,672 字节。存在分数为正才算活跃提议。网络预测仍会有
  越界、重叠或缺项，故在网络外再按功能区域约束匹配和补全；真实物件尺寸来自
  `game/highrise/clusters.cpp` 的 Prefab，而非网络估计高度。不能把最终几何合规率
  当成原始预测合规率。训练数据仅覆盖这个原型的商用单元，不能外推为任意商业空间。

## 复现

下列命令在仓库根目录执行。CPU 实训环境 Python 3.12、PyTorch 2.8.0+cpu、
NumPy 2.3.5；用新目录保留已验收版本。训练时硬件、线程或数值库变化可影响拟合结果，
与同一份权重在推理时的可重复性是两件事。

```sh
export OMP_NUM_THREADS=4 MKL_NUM_THREADS=4 OPENBLAS_NUM_THREADS=1
b=build/commercial
python3 -B tools/commercial/dataset.py "$b/data.npz"
python3 -Bu tools/commercial/train.py "$b/data.npz" "$b/net.npz"
python3 -B tools/commercial/export.py "$b/net.npz" "$b/model"
python3 -B tools/commercial/audit.py "$b/data.npz" "$b/model"
build/release/omg_hillside_dit_tests "$b/model/commercial.bin" "$b/model/golden_fp32.bin" \
    "$b/model/commercial_fp16.bin" "$b/model/golden_fp16.bin"
build/release/omg_commercial_tests "$b/model/commercial.bin" "$b/states.raw" 64
```

## 仓库版本验证

```sh
(cd assets/highrise/commercial && sha256sum -c SHA256SUMS)
ctest --preset release -R '^highrise\.(golden_commercial|commercial_semantics)$' -V
# 可选：Linux 的 g++、AArch64 静态交叉工具链、qemu-aarch64
bash tests/highrise_commercial_cross.sh
```

`commercial.bin` 是游戏加载的 FP32 版（3,227,572 字节），`commercial_fp16.bin`
是相同权重的半精度存储版（1,614,482 字节）。各自对应一份 `golden_fp*.bin`。
独立 NumPy 参考端用各自精度的量化后参数执行前向，矩阵使用双精度累加并在张量边界
转回 FP32；检查嵌入、四个残差块、速度、初始噪声和每一步状态。两版分别与对应基准比较，
不要求两种量化精度互相无损。Linux 非 Sanitizer 构建的堆计数探针只覆盖噪声及欧拉循环，
不包括模型加载、场景对象构造与渲染。样例数为 6,250 × 8 = 50,000，另有独立生成的
256 × 8 = 2,048 条固定验证集。详见同目录 `training.csv`；第 0 行为首次优化前验证。
