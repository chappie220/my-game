---
name: planetary-generation
description: 处理 OMG 立方球面寻址、球面弧长与面积、局部切平面、双精度原点迁移和天体日照时间，排查跨面翻转、父子层级、极区与相机精度误差。
---

# 行星坐标与全局生成

## 适用与边界

- **触发条件**：立方球面 `(face, level, tileX, tileY)` 寻址、球面距离/面积度量、极区与局部切平面构造、双精度大世界原点迁移及太阳/天体快照计算。
- **不适用**：高程与水文侵蚀交 `terrain-geology`，网格缝合与 LOD 裂缝交 `terrain-surface`，分块随机键通用约定交 `procedural-generation`。
- **真实入口**：[Definition、Tile 与 Patch](../../../engine/planet/types.hpp)、[拓扑实现](../../../engine/planet/topology.cpp)、[坐标变换与 Tangent](../../../engine/planet/coordinates.hpp)（局部轴为东/北/上，经纬为弧度，北极 `+Y`，东经 90° `−Z`）、笛卡尔分区 [splitPosition](../../../engine/world/coordinates.hpp)、面积核算对照 [都市圈规划](../../../engine/settlement/metro/plan.cpp) 及日照输入 [Orbit 与 Sun](../../../engine/environment/fields.hpp)。

## 执行流程

1. **冻结行星定义与整数地址域**：固定 `Definition` 的 `id`、`seed`、`generator`、`topology`、半径与高度单位、参考系、时间原点、自转/轨道参数及六面朝向。以整数 `(face, level, tileX, tileY)` 作持久地址，在边界校验层级、位移和乘法上界。
2. **消解跨面、角点与父子等价地址**：单块整数格点映射到统一立方体整数格；复用 `direction`、`locate`、`neighbor`，验证沿面边跨面再沿反向边返回原地址。弧长用 `arcDistance`，面积以球面三角形分解（切平面四边形须先映回球面）；测量投影变形，按块并行独立求值（`N` 样本 `O(N)` 时间与空间）。
3. **全球统一采样键与字段一致性**：海陆、板块与气候索引按行星统一方向键求值，父子 LOD 重合样本共享取样定义；若流送引入近似，显式记录读者、分辨率与误差上界，严禁渲染 LOD 改变权威游戏状态。
4. **双精度世界坐标与极区切平面**：C++23 侧保持双精度行星坐标，极区切平面选用确定参考轴。原点迁移在模拟步边界同步刷新查询版本与缓存；始终先在 `double` 下减去相机/局部原点，再转为 `float` 送入渲染。
5. **物理时间驱动天体快照**：扩展太阳/月球等天体时，从同一物理时间快照求位置、朝向与当地太阳高度并同步发布给渲染与气候，记录轨道近似有效时间窗，保证相机视角变化不改变天体模拟态。

## 质量检查与验收

- 运行行星与球面面积回归：
  ```bash
  ctest --preset debug --no-tests=error -R '(PlanetLod|MetroPlanning)'
  ```
- 遍历全部 12 条面边与 8 个立方体角，验证邻面互反、索引反转及同种子跨面/同面/父子重合采样一致（对照 [行星测试](../../../tests/planet_lod.cpp) 与 [都市圈面积测试](../../../tests/metro_planning.cpp)）。
- 覆盖最大层级、非法面、非正半径、极区局部基及原点迁移前后的场景变换与碰撞连续性；记录角度/米制误差、地球尺度采样耗时与峰值，视觉改动附固定视角回读。

## 常见错误

- 分面使用独立随机流扰动公共边界采样点，导致跨面裂隙。
- 直接用二维面坐标欧氏距离或面格点数等权替代球面弧长与面积权重。
- 在原点迁移或相机相对计算中先转 `float` 再做世界坐标相减。
- 在极区未固定参考轴导致切平面基向量翻转或退化。

## 参考资料

- [NOAA FV3 的分面网格和面积实现](https://github.com/NOAA-GFDL/GFDL_atmos_cubed_sphere/blob/1a4f031a85e65152784dff605a31b1083df29dbd/tools/fv_grid_tools.F90)
- [NOAA FV3 设计说明](https://www.gfdl.noaa.gov/fv3/)
