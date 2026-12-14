# 高层与沿街商铺：六类商业布局权重

同一个 `commercial.bin` 服务六类空间，游戏复用 `engine/hillside/model/dit.cpp`
及 `OMGMIC02`，不依赖 Python、PyTorch、ONNX 或外部矩阵库。公寓套内仍读取
`assets/hillside/{a,b}/dit_fp32.bin`，没有调整住宅权重。

## 布局协议

商业模型先提议**家具簇**。水平面为 XY，单位米，原点在单元中心，门法线朝内。
垂直轴为 +Z。大堂只对中央接待区采样。入口见 `engine/highrise/commercial.hpp`。

- 条件 28 维。前 8 维为宽深各除以 12、门中心相对于半尺寸的坐标、门法线、
  两个长宽比。第 8–11 号通道（从 0 编号）中只有一个非零：原四类依次为 +2，
  咖啡店和便利店分别在 8、9 号写 -2。第 12–27 号按该通道位置选择一个 4 维门信息段。
  前四类编码逐项不变；不输入家具坐标、预设标签或规则初值。时间另有 16 维正余弦编码。
- 24 槽 × 17 维。8 类簇独热（幅度 2）、相对 XY、正面方向 FX/FY、设计宽深与参考高度
  （分别除以 4、4、3）、落地标高 0、存在标志 ±1。按功能分组排序；存在分数为正方为活跃。
  类别必须结合房间解释，不能把商铺第 0 类当作高层工位。

| 房间 | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 大堂、开放办公、会议室、茶水间 | 四人工位 | 六人会议组 | 前台 | 茶水柜台 | 沙发 | 盆栽 | 书柜 | 茶座 |
| 咖啡店 | 咖啡吧台 | 双人圆桌组 | 四人卡座组 | 甜品柜 | — | 盆栽 | — | — |
| 便利店 | 收银台 | 双面货架 | 冷柜墙 | 热食台 | — | 盆栽 | — | — |

- 门店训练覆盖 9.28–9.95 m × 7.54–8.10 m，门相对中心偏移 -0.84 至 -0.44 m，再做 D4 变换。
  咖啡店卡座以整簇中心而非靠背定位；便利店给员工后场留空。运行时以净尺寸
  9.24 m × 7.51 m 和门横坐标 -0.60 / 4.62 采样，略小于训练范围，另有该尺寸的 C++ 直接回归。
  网络输出仍可能偏离合法区域，实际模型尺寸、通道、墙边对齐和防穿模由场景层处理。
  原始提议的类别和数量达标不代表已经通过实体碰撞或可达性测试。
- PCG32 + Box-Muller 标准高斯起步，12 步正向欧拉。4 层、宽 128、每层 4 头；
  806,545 参数，Arena 102,672 字节。无新增槽位、推理分支或第二套运行时权重。

## 训练及再现

从 `4e8e49f0` 的四类 FP32 权重微调，脚本校验前版文件 SHA-256 和张量表。
训练样本 3,000 组 × 8 = 24,000 条（每类 4,000 条，旧四类 16,000 条回放），
独立验证集 240 组 × 8 = 1,920 条。基础样本和验证样本分别生成，再各自旋转与镜像。
训练使用直线 Flow Matching 的目标减噪声速度场，位置、朝向、存在位加权，
有效槽位与空槽损失按 70:30 混合。每轮保存一个检查点。第一阶段均匀训练 5 轮，随后把原四类样本在采样池中各加一份，
每轮从 40,000 个条目中无放回抽 24,000 条，按 6 轮余弦退火计划继续优化。
发布的是**续训第 5 轮**，不应把学习率计划改成 5 轮。此时四个旧类别的固定验证损失均低于前版，
同时保留新增商铺角色。独立数据总数仍为 24,000，不把重复抽样当新增训练数据。
CPU 实训为 Python 3.12、PyTorch 2.8.0+cpu、NumPy 2.3.5。硬件与线程配置可能影响
重新训练的数值，不影响对同一份导出权重的确定性回归。

在有前版提交的完整仓库根目录执行。浅克隆可将前版原文件放入 `$b/previous.bin`，
不可以本版覆盖后再当成前版使用。

```sh
export OMP_NUM_THREADS=4 MKL_NUM_THREADS=4 OPENBLAS_NUM_THREADS=1
b=build/commercial
mkdir -p "$b"
git show 4e8e49f0:assets/highrise/commercial/commercial.bin > "$b/previous.bin"
python3 -B tools/commercial/dataset.py "$b/data.npz"
python3 -Bu tools/commercial/train.py "$b/data.npz" "$b/net.npz" "$b/previous.bin"
python3 -Bu tools/commercial/tune.py "$b/data.npz" "$b/net.npz" "$b/continuation"
python3 -B tools/commercial/export.py "$b/continuation/net.epoch5.npz" "$b/model"
python3 -B tools/commercial/audit.py "$b/data.npz" "$b/model"
python3 -B tools/commercial/replay.py "$b/data.npz" "$b/previous.bin" "$b/model"
```

## 验收与解释

```sh
(cd assets/highrise/commercial && sha256sum -c SHA256SUMS)
ctest --preset release -R '^highrise\.(golden_commercial|commercial_semantics)$' -V
m=assets/highrise/commercial
build/release/omg_hillside_dit_tests "$m/commercial.bin" "$m/golden_fp32.bin" \
    "$m/commercial_fp16.bin" "$m/golden_fp16.bin"
for type in commercial commercial_fp16; do
    build/release/omg_commercial_tests "$m/$type.bin" "build/$type.raw" 64
done
# 可选：Linux 的 g++、AArch64 静态交叉工具链、qemu-aarch64
bash tests/highrise_commercial_cross.sh
```

`commercial.bin` 为 3,227,572 字节 FP32 版，`commercial_fp16.bin` 为同一检查点
1,614,482 字节的半精度存储版。两者分别与各自舍入后的 NumPy 独立前向对比：
双精度累加、张量边界转 FP32，检查嵌入、四层残差、速度、噪声与每一步状态。
不要求不同量化精度之间数值相同。Linux 非 Sanitizer 构建的分配探针仅覆盖
噪声生成和 12 步采样，不包括加载、场景构造或渲染。

`training.csv` 第 0 行是微调前的六类固定验证集结果。第二阶段记录见 `replay_training.csv`，
其中第 0 行对应第一阶段最后一轮，发布点为第 5 行（六类混合损失 0.0714396）。
同一验证集用于选择检查点，不是额外的盲测集。`replay.py` 用同一批噪声和时间
分别测评六类验证损失；旧版不支持新增两类，旧模型对负号编码的输出仅供诊断。
类平均值按房间等权计算，与训练日志按混合批次汇总的损失口径不同。
