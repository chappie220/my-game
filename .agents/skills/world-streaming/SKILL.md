---
name: world-streaming
description: 排查 OMG 行星瓦片、区域聚落、都市圈街区与局部步行流送中的迟到回调、驻留预算、可见性跳变和跨 LOD 过渡，含独立 Python 状态机夹具。
---

# 世界分区流送

## 适用与边界

- **触发条件**：异步块加载/卸载、滞后或取消回调、内存/GPU 驻留预算、跨 LOD 过渡闪断、传送预备及编辑层重载保真。
- **不适用**：生成数据本身边界错误交 `procedural-generation`，固定内容几何缝交 `terrain-surface`，落盘原子性交 `save-persistence`。
- **真实入口**：
  - 行星与区域：[TileStream](../../../engine/streaming/tiles.hpp)、[RegionalSet](../../../engine/settlement/regional_stream.hpp)、[ResourceManager](../../../engine/resources/resource_manager.hpp)、[TaskSystem](../../../engine/threading/task_system.hpp)（`cancel` 仅对排队任务生效）。
  - 都市圈分层驻留：[WorldLayer](../../../game/runtime/metro_world.hpp)、[SpatialIndex 与 Transition](../../../engine/settlement/metro/stream.hpp)、[Display](../../../game/runtime/metro_display.cpp)、[远景与逐页几何](../../../game/runtime/metro_geometry.cpp)（见 [都市圈流送用例](../procedural-city/references/metropolitan.md)）。
  - 局部步行交接：[HomeScene](../../../game/runtime/home_scene.cpp) 与 [StreetState](../../../game/runtime/home_mesh.hpp)（按 [沿街折返](../../../docs/INTERIORS.md) 核对 40° 门缝、14–23 m 交接带与 25 m 外释放折返）。

## 执行流程

1. **显式状态机与代际隔离**：定义带版本 `CellKey`，区分持久 ID、请求代际与运行时句柄。由单一逻辑所有者维护 `候选 -> 请求中 -> 数据就绪 -> 玩法必需就绪 -> 激活 -> 待卸载 / 失败`；所有后台阶段携带请求代际与源版本，提交点直接丢弃过期或已取消结果。
2. **分维度预算与抢占调度**：分别追踪待处理字节、CPU 驻留、GPU 驻留与每帧激活预算；合并多源请求，优先保障碰撞与玩法必需数据，抢占可重建远区显示工作。预取距离覆盖 `最大速度 × 实测玩法就绪延迟 + 安全余量`。候选优先队列出入队 `O(log K)`，任务表 `O(K)`。
3. **两阶段激活与互补过渡**：仅在模拟步/所有者提交点激活；新页就绪后才替换旧页，过渡途中折返验证两端覆盖互补直至完全退出再释放。瞬时传送分预备与提交两步，失败保留源位置；加载/卸载阈值分离，任一活动租约保留该块。
4. **分层卸载与安全释放**：卸载前阻断新引用；脏块必须持久化成功后再释内存，落盘失败保留脏态并限流新工作；跨块迁移在同一提交内转移归属并保留持久 ID。GPU 资源释放依赖 RHI 完成的提交批次，严禁按场景移除时刻立即销毁。
5. **分层回归定位**：分别核对未改街区与编辑区重载不复活（[编辑回归](../../../tests/metro_edits.cpp)、[实机序列](../../../tests/metro_graphics.py)），全景下降、沿街跨区、村镇进城与快速折返独立采样，区分回读/验证/常规帧时。

## 质量检查与验收

- 运行分层 C++ 流送回归与内置行为状态机夹具：
  ```bash
  ctest --preset debug --no-tests=error -R '^(PlanetStreaming|RegionalStream|MetroStream|MetroEdits|HomeStreet|walkable[.]stream_lifecycle|xiangzhou[.]vehicle_stream)'
  python3 -B .agents/skills/world-streaming/tests/streaming_fixture.py
  ```
- [Python 行为夹具](tests/streaming_fixture.py) 用线程门控复现迟到完成、并发回调与单项预算拒绝/重试；附加 `--without-completion-guard` 时迟到断言预期失败（真实块、GPU 资源与性能预算另由 [MetroStream](../../../tests/metro_stream.cpp)、[RegionalStream](../../../tests/regional_stream.cpp)、[PlanetStreaming](../../../tests/planet_stream.cpp) 与 [HomeStreet](../../../tests/home_street.cpp) 验收）。
- 覆盖最高设计速度跨界、多源共享、冷块传送、取消后晚到、RHI 在途卸载、写盘失败与内存压力，核对实体 ID 唯一性、退出排空、脏块保留及无缺失地面。

## 常见错误

- 用空闲队列长度代替真实 CPU/GPU 内存预算，或把网格可见误当玩法激活完成。
- 后台工作线程持有场景裸引用，或在工作线程同步等待同池后继任务引发死锁。
- 提前销毁跨区共享资源，或单帧只跑模拟而未覆盖沿途折返释放路径。

## 参考资料

- [Open Game Skills 的流送契约、状态和案例](https://github.com/jammyfu/open-game-skills/tree/cdd133e8fd71b45fb519c49cd3532b1bed3ec83c/skills/disciplines/world-streaming)
- [项目现有任务与资源语义](../../../docs/ENGINE_DESIGN.md)
