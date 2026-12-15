---
name: terrain-surface
description: 将 OMG 地形与水域场转为一致的网格、LOD 缝合、碰撞三角面和表面查询，排查混合 LOD 裂缝、法线跳变、岸线漂移与桥下净空异常。
---

# 地表网格与可交互边界

## 适用与边界

- **触发条件**：混合 LOD 接边裂缝、接地台阶、桥面/河床/侧坡几何错位、跨块法线不连续及岸线/涉水边界漂移。
- **不适用**：底层高程/流域生成错误交 `terrain-geology`，异步块调度与替换交 `world-streaming`，材质过渡变淡先查 [覆盖权重](../../../shaders/common/coverage.glsl) 而非强改高程。
- **真实入口**：[行星地表](../../../engine/terrain/surface.cpp)、[Patch 与 stitch 掩码](../../../engine/planet/types.hpp)、[地表射线](../../../engine/terrain/collision.cpp)、[局部聚落铺装](../../../engine/settlement/pavement.cpp) 及 [都市圈地表](../../../game/runtime/metro_surface.cpp)。

## 执行流程

1. **全局整数顶点与一圈 Halo 法线**：每边 `R` 格区块采用 `R+1` 顶点采样，边角由全局整数地址确定；中心差分法线增加一圈邻块 halo 并按真实采样间距计算切向差。局部基插值法线保持归一化，刻意断开的崖壁用显式拓扑表达。
2. **统一渲染网格与碰撞查询契约**：固定三角剖分方向与插值规则，把允许的高度、坡度与法线误差写入接口契约；分阶段执行采样 -> 网格生成 -> 上传 -> 碰撞安装（单块 `O(R²)`，跨块并行求样），提交前核对同源数据版本。
3. **确定性 2:1 混合 LOD 接边**：相邻差一级时按 `Patch` 的 `stitch` 掩码在共享边做 `2:1` 三角带合并（单边 `O(R)`），使细边可见顶点与粗边共用端点；更大级差须限制邻块等级差或补过渡。裙边仅作显示兜底，不能替代缝合与碰撞校验。
4. **同源水域与涉水迟滞**：从同一高程和水域接口派生岸距、坡度与入水/出水迟滞阈值；视觉波峰仅用于渲染，触发与浮力的权威水位留在模拟侧。地形修改递增版本号，协调网格、碰撞与导航同步切换。
5. **用相机相对回读定位斜视与近景缺陷**：基于 [渲染链路](../../../docs/RENDERING.md) 固定视角核对跨块色彩、法线与碰撞偏差；诊断视图在 renderer 层消费数据，不向 RHI 泄漏地形逻辑。

## 质量检查与验收

- 运行地表与都市圈表面几何回归：
  ```bash
  ctest --preset debug --no-tests=error -R '(PlanetTerrain|PlanetLod|MetroSurface)'
  ```
- 固定 `Tile` 切换全部 `stitch` 组合复验三角形与射线命中；沿都市圈共享边核对河道加密、桥头横坡、桥面、河床与侧坡（对照 [地表测试](../../../tests/metro_surface.cpp)）。
- 覆盖四块交角、负坐标、混合 LOD 特殊角、陡坡、重载陈旧结果、跨边步行与水陆双向穿越，记录网格构造耗时、几何内存与碰撞刷新延迟并做斜视/近景目视核对。

## 常见错误

- 仅靠裙边遮挡视觉裂缝后关闭接边与碰撞测试。
- 用区块局部编号决定共享边对角线方向，破坏跨块对称性。
- 把最高地形分辨率假定为所有系统的固定 LOD，或用渲染波峰直接切换游泳/涉水状态。
- 用修改高程的方式掩盖覆盖权重导致的视觉变淡。

## 参考资料

- [Open Game Skills 的地表契约及验收场景](https://github.com/jammyfu/open-game-skills/tree/cdd133e8fd71b45fb519c49cd3532b1bed3ec83c/skills/disciplines/terrain-surface)
- [Cesium 多分辨率地形规格中的边索引说明](https://github.com/CesiumGS/quantized-mesh/blob/50f791a33672e17cb099b70fd73455bafdcfc3e6/README.md)
