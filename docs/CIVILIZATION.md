# Phase 6 全球文明使用指南

从区域总账继续进入城市时，可以用 `omg_metropolitan global --center ID` 复算某个聚落，用 `global --census` 检查所有聚落。区域种子、人口与分辨率应保持一致。面积档位、影像与容量在[大都市规划](METROPOLITAN.md)中说明。

`omg_civilization` 在无窗口的情况下运行全球规划并导出检查数据。`omg_runtime` 可在[整球场景](MULTI_REGION.md)中浏览不同陆块，也可加载同一配置的一个聚落或固定样区。以下命令从仓库根目录执行。

```bash
cmake --preset release
cmake --build --preset release
build/release/omg_civilization summary
build/release/omg_civilization atlas build/world
build/release/omg_civilization inspect > build/atlas.html
build/release/omg_civilization map > build/atlas.svg
build/release/omg_civilization regions > build/regions.csv
build/release/omg_civilization corridors > build/corridors.csv
build/release/omg_civilization roads > build/roads.csv
build/release/omg_runtime --settlement global
build/release/omg_runtime --settlement global --center 13079924674791186456 --orthographic --layers 64
```

两个程序的全球入口共用 `--seed`、`--region-level`、`--population`，默认值分别为 74821、4、300000000。分辨率可选 1 至 6，人口为 0 至 10¹²。默认全球视图允许人口为零。显式局部检查选项未指定 ID 时选择人口最多的中心，找不到可选中心时报告错误。全球入口根据等级确定圈数，不接受 `--rings`。

## 如何复核一处聚落

1. 打开 [HTML 检查器](INSPECTOR.md)，按格号查看九组分类、环境否决、父级画像、人口与用地多边形。SVG 可悬停读取中心 ID。等距圆柱投影在高纬拉伸，应以表中球面面积为准。
2. 在 `regions.csv` 按 `index` 查格。`receiver` 指向下游格号，`corridors.csv` 两端对应区域 `id`。启动运行时用 `center` 或子聚落 ID。所有 ID 请按十进制字符串或无符号 64 位整数读取，避免浮点舍入。
3. 比较规划位置与实际选址。中心规划点取自格内地表勘测，局部选址会在格内搜索可建场地，按相邻走廊确定道路朝向偏好，再在 2 m 地表网格上复核。无连通道路、无可开发街区或无可建地块时记录原因并尝试其他候选。仅需全球统计时直接读取 `GlobalPlan`。
4. 查询[区域分类与精度](REGIONAL_CLASSIFICATION.md)、[四级画像](REGIONAL_PROFILE.md)、[用地和缓冲](LAND_USE_PLANNING.md)、[聚落与人口](GLOBAL_SETTLEMENT.md)、[路网](ROAD_NETWORK.md)、[农业](AGRICULTURE.md)及[局部生成和存档](SETTLEMENT.md)。跨区走廊和桥隧细化样段仍不足以支持整球连续驾驶。

## 固定样区

```bash
build/release/omg_civilization study gx-mixed build/gx-mixed
build/release/omg_runtime --headless --settlement study-gx-mixed --validation --frames 4 --capture build/gx-mixed/runtime.ppm
```

两条命令使用同一份[样区定义](../engine/settlement/scenarios.hpp)。样区共享行星种子，人口预算与地方先验可不同。它们用于对照游戏参数，未导入现实城市地图。

| 场景 | 键 |
|---|---|
| 广西河谷、城乡混合、山地 | `gx-valley`、`gx-mixed`、`gx-hills` |
| 珠三角、制造业、城乡过渡、粤北、香洲 | `delta`、`manufacturing`、`fringe`、`north`、`xiangzhou` |
| 山地隧道、河谷桥梁 | `pass`、`crossing` |
| 绿洲、热带、极寒、全球分布 | `oasis`、`tropical`、`polar`、`world` |

每个输出目录包含土地用途、画像、聚落、道路、农业、工业、绿地和建筑密度八张 SVG。画像与聚落展示区域尺度，其他图通常展示局部测区。`world` 的八张图展示全球统计，运行画面只展示该配置选定的一个测区。用 `study.csv` 中的规划与布局 ID 对照运行日志。分区、农田、建筑和工业设施可分别在 `zones.csv`、`fields.csv`、`buildings.csv`、`plants.csv` 追溯。

## 历史对照

早期全球规划的[验收记录](../.agent-team/reports/civilization.md)保留了[全球图](images/civilization/atlas.png)、[最大中心](images/civilization/global.png)、[区域 555](images/civilization/town.png)和[乡村](images/civilization/farm.png)的截图。它们对应旧版画像与用地算法。本版复核请以上述命令重新生成图层并回读画面。

## 当前查看入口

- [离线图集](STUDY_INDEX.md)能对照固定样区的运行时截图与道路、地块等八幅诊断图。每个计划可用 `omg_civilization inspect --study xiangzhou` 等命令单独导出。默认世界和带地方先验的世界可能共用格号，比较时需核对规划 ID。
- [三级流送](REGIONAL_STREAM.md)说明所有权、缓存和退订。[存档配方](REPLAY.md)说明如何分开保存与重建战略规划和玩家修改。
- [全球多区域验收](../.agent-team/reports/multi-region.md)和[初版验收](../.agent-team/reports/phase6.md)分别记录对应版本的实际输出和适用范围。

默认世界的检查器选中 1515 格。该画面使用自动分类。

![默认世界的球面分区和区域检查器](images/global-civilization/inspector.png)

同格使用香洲沿海先验和该样区的人口预算后，Vulkan 读回的局部街区如下。沿岸地形和建筑用地均由生成器产生。

![沿海测区的高层住宅、滨水空间与工业片区](images/global-civilization/xiangzhou.png)
