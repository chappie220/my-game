# Phase 6 全球聚落与土地利用

`planSettlements` 用同一个行星定义生成整球区域画像、人口中心、交通走廊与用地预算。返回的 `GlobalPlan` 只持有区域数据和只读的 48 小时环境快照。此时没有局部测区、建筑、网格或逐人 ECS 实体。用 `GlobalPlan::local(center)` 取出一个聚落的生成参数，再交给已有的 [Phase 6 流送器](SETTLEMENT.md)。

![默认种子的全球聚落与耕地占比](images/civilization/atlas.png)

## 使用方法

在仓库根目录执行以下命令。地图和表格不依赖窗口。SVG 可在浏览器中打开，悬停聚落圆点可读取 `--center` 参数，悬停地块和走廊可查看区域键、耕地占比、人口容量或路段长度。

```bash
cmake --preset release
cmake --build --preset release
build/release/omg_civilization
build/release/omg_civilization map >build/atlas.svg
build/release/omg_civilization regions >build/regions.csv
build/release/omg_civilization corridors >build/corridors.csv
build/release/omg_runtime --settlement global
build/release/omg_runtime --settlement global --center 1810868530398452754 --orthographic --layers 64
build/release/omg_runtime --settlement global --seed 0 --region-level 3 --population 500000 --center 1352963008711160736
```

两个程序使用相同的 `--seed`、`--region-level`、`--population`。默认值 74821、4、300000000 是游戏回归配置。层级可选 1 到 6，人口目标范围为 0 到 10¹²。后者为全球总人数，超出承载力时 `unallocated` 返回未安置人数。人口为零可观察无人世界。运行时没有可选中心时给出错误，不自动切换到预设城镇。省略中心 ID 会选人口最多的聚落。圈数由人口等级决定，全球入口拒绝同时指定 `--rings`。原来的 `--settlement plain` 等测区保留原有行为。

`regions` 每格一行。读取实际输入、六项评分、环境否决原因、六组分类权重、建筑概率、作物分数、市政需求、各类用地和人口结果。分类顺序和单位见[区域画像](REGIONS.md)。地质、地表覆盖和土壤编码从零开始，顺序见 [region.hpp](../engine/settlement/region.hpp) 和 [fields.hpp](../engine/environment/fields.hpp)。`receiver` 指向 `index`，`corridors` 的两个端点指向 `id`。以十进制字符串或 64 位无符号整数读取 ID，转成浮点数会丢失精度。

## 全球规划

1. [行星](WORLD_GENERATION.md)的等角立方球提供六面地址、球面面积和真实跨面四邻。[环境](ENVIRONMENT.md)提供水文、气象和群落。区域分类保留硬约束和混合权重。`GlobalPlan::sample` 对任意方向按单位球弦长混合六组权重。半径为 2.5 / 2ᴸ，归一化距离 d 小于 1 时权重为 (1−d)²/d²，格心处对分母设数值下限。海岸和保护区的硬限制仍按原格检查。查询遍历全表，适合离线判读和低频查询。
2. 过滤环境否决格、零容量格和适宜度 S 小于 0.25 的格子。每个剩余格最多一个中心。按 `S × (0.50 + 0.25 × 四邻平均S + 0.15 × 水源 + 0.10 × 资源)` 降序排列，平分按规范格号。小人口目标优先集中到靠前的格子，取足以容纳人口且至少覆盖目标人口除以 500 向下取整的候选数，最多用尽全部候选。
3. 用评分平方除以名次的 1.24 次方作为人口权重。按容量与权重之比依次封顶，剩余人口按权重取整，小数余额从大到小补足，人口总和加未安置人口必须等于目标。人口名次决定局部加载顺序的默认选项，调用顺序不改变人口。
4. [交通](CORRIDORS.md)按地表约束生成各可达分量的最小连接树。路权走廊宽度按高速、主干、集散、支路分别取 38、26、18、12 m，面积各半计入两端。区内施工道路拥有独立的宽度和坡度约束。
5. 扣除走廊面积和保护比例后，城镇人口占比为 `clamp(0.24 × log10(1 + 人口) − 0.63, 0, 0.98)`。城镇面积由画像密度换算，乡村居住按每人 950 m² 预留，均受剩余面积约束。剩余可用面积乘农业适宜度和市场系数得到耕地预算。有中心为 1，仅有走廊为 0.65，只毗邻市场为 0.42，其余为 0。余量和受保护部分进入保留地。海格也计入总球面面积。

面积单位为平方米。人口分级、风险阈值、成本系数和用地强度都是可复测的游戏参数，未用现实人口统计校准。L 是规划分辨率，改变它会重做气候、水系、容量、中心和路网。渲染 LOD 和加载顺序不改变 L。高分辨率下单格容量可能低于特大城市门槛，尚无跨格都市圈合并。

| 人口等级 | 人口下限 | 局部街区圈数 |
|---|---:|---:|
| Village | 1 | 1 |
| Town | 5,000 | 2 |
| SmallCity | 50,000 | 2 |
| MediumCity | 200,000 | 3 |
| LargeCity | 1,000,000 | 3 |
| Megacity | 10,000,000 | 4 |

## 局部实现与存档

地图上的点是规划格心，局部选址可能偏离。最优先的相邻走廊投影到切平面，形成主街朝向偏好。八条候选轴仍按地表采样打分。区域紧凑度、带状程度、河谷和分散程度共同影响间距、长宽比与密度。道路等级偏好进入区域走廊需求和局部交通权重。住宅按区域概率调整目标层数、坡屋顶和开间，所有建筑在地基及间距检查前调整基底尺寸，立面综合木材和明度偏好。楼层和基底概率控制同一建筑程序内的相对档位，最终尺寸受地块、用途和承载力约束。排水设计强度进入市政计算。画像中的人均用水和用电只供区域估算，局部网络按实际楼板面积和用途计负荷。

`selectSite` 先执行[原有场址勘测](SETTLEMENT.md)。区域入口会优先取中心坡度不超过 4.5%、平均坡度不超过 3%、至少 61/64 个可用样本的候选。没有连续缓坡时优先尝试附近满足硬约束的场址。首次通常到初始步长的 28 倍为止，仍无可选点或施工失败才继续扩大范围。候选中心始终限制在同一环境格。实际生成会以 2 m 网格复核道路和街区。无连通道路或无可开发街区时记录失败原因，按相同条件排除该点后重试，最多勘测 6 个施工场址。所有本地层遵守同一选址顺序，包括单街区提取。只查全球资料时直接使用 `GlobalPlan`，局部 `generate` 即使只请求站点摘要也会检查道路和街区。

完整 `Lots` 层包含[聚落周围的农田](AGRICULTURE.md)。用耕地占耕地与保留地合计的比例限制局部可用空地上的播种面积。单街区查询不重复分配外围田块。没有中心的格子只保留区域用地预算。农田、用地和桥位尚无玩家编辑层。

```cpp
using namespace omg::city;
auto plan = planSettlements();
if (!plan.centers.empty()) {
  Request request{};
  request.config = plan.local(plan.centers.front().id);
  request.edits = readChanges("center.city", request.config.key());
  auto snapshot = generate(request);
}
```

聚落 ID 由区域 ID 和类别派生，规划键进一步包含世界、画像版本、层级及人口目标。局部任务共享不可变环境快照，独立持有本中心的布局和农田参数。上层计划销毁后仍可重建。区域参数进入局部基础键，地址和耗时不入键。基础数据按同一配置重建，外墙和拆除按 `CITY1` 增量重放。每个中心使用自己的 `--city-edits` 路径，跨中心或不同基础键的日志会被拒绝。既有手工测区的键不变。

## 观察与边界

| 默认最大中心的四圈测区 | 种子 0 的乡村测区 |
|---|---|
| ![默认中心局部街区和农田](images/civilization/global.png) | ![乡村和农田](images/civilization/farm.png) |

[区域 555 重选后的街区](images/civilization/town.png)展示地块分区。回读和计数口径见[验收报告](../.agent-team/reports/civilization.md)。地图的等距圆柱投影会拉伸极区，人口和土地预算用球面面积计算。走廊只提供方向和连接意图，不保证已经铺设连续地面道路。每个中心只细化一个测区，尚不能跨城连续驾驶，也没有把规划人口逐人安置进生成的房屋。
