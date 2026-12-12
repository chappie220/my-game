---
name: planetary-generation
description: 处理 OMG 行星面地址、球面距离与面积、切平面和天体时间，排查跨面、层级、极区及相机精度误差。
---

# 行星坐标与全局生成

## 使用场景和约束

适用于球面寻址、面积、地表局部坐标及天体状态。由 [Definition、Tile 与 Patch](../../../engine/planet/types.hpp)、[拓扑实现](../../../engine/planet/topology.cpp) 和 [坐标变换](../../../engine/planet/coordinates.hpp) 追踪实际地址。[splitPosition](../../../engine/world/coordinates.hpp) 用于笛卡尔分区。地形场见 [terrain-geology](../terrain-geology/SKILL.md)，LOD 接缝见 [terrain-surface](../terrain-surface/SKILL.md)。

[Tangent](../../../engine/planet/coordinates.hpp) 的局部轴依次为东、北、上。经纬入参为弧度，北极指向 +Y，正东经 90° 指向 −Z。使用 `arcDistance` 计算弧长，面积以球面三角形分解或对照 [都市圈实现](../../../engine/settlement/metro/plan.cpp) 核算。切平面四边形需先映回球面。用 [行星测试](../../../tests/planet_lod.cpp) 与 [都市圈面积测试](../../../tests/metro_planning.cpp) 检验面角、极点和跨块总量。

## 工作流程和实现

1. 固定 `Definition` 的 id、seed、generator 和 topology、半径和高度单位、天体局部坐标轴、惯性参考系、时间原点、自转和轨道参数、六个面的朝向。让整数 `(face, level, tileX, tileY)` 表示持久地址，验证层级以及整数移位和乘法上下界。
2. 单块将整数格点映射到统一的立方体整数格，消解跨面翻转、角点和父子 LOD 重合处的等价地址。复用 `direction`、`locate`、`neighbor`，验证面边往返时按相应反向边返回原地址。若上下游用面积积分或长度阈值，计算局部球面度量及面积权重，测量投影变形。N 个样本独立求值 O(N) 时间、可按块并行，缓存完整样本 O(N) 空间。
3. 上游按行星统一键生成海陆、板块和气候区域索引。以世界方向查询基础字段，父子层级重合样本共享取样定义。若流送需要近似，明确近似的读者、分辨率和数值误差，避免渲染 LOD 改变游戏状态。
4. 在 C++23 中保留双精度行星坐标，以确定朝向的局部切平面维护物理与相机相对坐标。构造切向基时给极区选择明确参考轴。迁移原点在模拟步边界同步更新查询版本与依赖缓存。先在双精度下减去原点再转换成渲染单精度。
5. 现有日照从 [Orbit 与 Sun](../../../engine/environment/fields.hpp) 追到环境步进。扩展天体时从同一物理时间快照计算位置和朝向，再将光照、当地太阳高度及可见性发布给渲染与气候。记录轨道近似适用的时间范围。通过已知位置与时间测试太阳时角、昼夜及月相，视角变更仅改变渲染表达。

## 质量检查和验收

遍历十二条面边和八个立方体角，检查邻面互反与索引反转。固定种子，比较跨面、同面及父子 LOD 重合位置的共享采样。测试最大支持层级、非法面、非正半径、极区局部基、重定位前后场景变换和碰撞状态连续。提交角度、米制误差与地球尺度场景的采样耗时和峰值。视觉变化额外保留固定视角回读。

## 常见错误

分面随机流独立扰动同一公共采样点。直接比较二维面坐标求球面距离。按面格点数量等权计算全球水量。迁移原点时用单精度世界坐标相减。

## 参考

[NOAA FV3 的分面网格和面积实现](https://github.com/NOAA-GFDL/GFDL_atmos_cubed_sphere/blob/1a4f031a85e65152784dff605a31b1083df29dbd/tools/fv_grid_tools.F90)。[NOAA FV3 设计说明](https://www.gfdl.noaa.gov/fv3/)。
