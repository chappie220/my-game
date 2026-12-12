---
name: world-streaming
description: 排查 OMG 行星瓦片、区域和都市圈街区流送中的迟到、内存、可见性跳变与跨 LOD 过渡。
---

# 世界分区流送

## 使用场景和约束

适用于异步流送、跨界跳变、预算、陈旧回调和传送。按请求对象跟踪 [TileStream](../../../engine/streaming/tiles.hpp) 的地表租约与上传、[RegionalSet](../../../engine/settlement/regional_stream.hpp) 的全局和局部分页，或 [WorldLayer](../../../game/runtime/metro_world.hpp) 的都市圈驻留。[ResourceManager](../../../engine/resources/resource_manager.hpp) 管理共享请求，[TaskSystem](../../../engine/threading/task_system.hpp) 只可取消尚在排队的任务。生成边界见 [procedural-generation](../procedural-generation/SKILL.md)，落盘见 [save-persistence](../save-persistence/SKILL.md)。

都市圈从 [SpatialIndex、Transition](../../../engine/settlement/metro/stream.hpp) 跟到 [Display](../../../game/runtime/metro_display.cpp)。区分长期保留的全局概貌与城区、街坊、完整楼体各级。记录计划修订、页键、编辑摘要、请求与驻留数。新页就绪后才替换旧页，过渡途中折返检查两端覆盖互补，直到退出再释放。用 [MetroStream](../../../tests/metro_stream.cpp)、[RegionalStream](../../../tests/regional_stream.cpp) 和 [PlanetStreaming](../../../tests/planet_stream.cpp) 分层定位。

检查 [远景与逐页几何](../../../game/runtime/metro_geometry.cpp) 时，先比对未修改街区的两排沿街统计及突出楼体屋顶，再拆除并重载。触碰过的街区必须按日志生成存留代理。核对 [编辑回归](../../../tests/metro_edits.cpp)、[实机序列](../../../tests/metro_graphics.py) 及 [流送用例](../procedural-city/references/metropolitan.md)。全景下降、沿街跨区、村镇进城与快速折返要分别检查。记录首帧上传和移动阶段分位数，区分开启回读、开启验证和常规渲染。

局部步行从 [HomeScene](../../../game/runtime/home_scene.cpp) 跟到 [StreetState](../../../game/runtime/home_mesh.hpp)。按[沿街折返](../../../docs/INTERIORS.md)保留 40° 的门缝，走过 14 到 23 m 的交接带，在 25 m 外释放近景再折返，核对交互、碰撞和门灯。用 [HomeStreet](../../../tests/home_street.cpp) 复验实际姿态、灯窗缓存及短路段拒绝。单帧只运行模拟，无法测试沿途资源释放。

## 工作流程和实现

1. 定义带版本的 `CellKey`，分清持久 ID、请求代际与运行时句柄。单一逻辑拥有者维护候选、请求中、数据就绪、玩法必需依赖就绪、激活、待卸载和失败。每个后台阶段携带请求代际及源数据版本。提交时丢弃陈旧或取消后的结果。
2. 分别记待处理字节、CPU 驻留、GPU 驻留与帧内激活耗时。多来源请求合并，抢占可重建的远区显示工作，优先保障碰撞和必需运行数据。预取距离至少考虑最大速度乘实测到达玩法就绪的延迟，再加安全余量和激活面积。瞬时传送按预备与提交两步处理。
3. 激活由模拟步或对应拥有者提交点执行。玩法区域检查所需碰撞、导航或资源租约。传送失败则保留源位置，预算不足时保持安全边界并给出可重试状态。加载和卸载阈值分开。任一仍有效的来源或活动租约保留该块。
4. 卸载时阻止新引用并分层释放。持久化成功后再消除脏数据内存。保存失败则保留脏状态并限制新工作。跨块迁移在一次所有者提交内交换归属，具备同一持久 ID。GPU 资源释放依赖 RHI 完成的工作批次，不能仅按场景移除时间释放。
5. 对 K 个候选按优先队列逐项入队、出队时单次 O(log K)，有界任务记录 O(K)，数据内存按各阶段实测总和归档。读盘、解码和生成可重叠，安装有固定每帧预算。报告加载延迟分位数、取消丢弃率、队列峰值、驻留峰值和每帧发布时间。

## 质量检查和验收

反复穿越边界以及最高设计速度下跟踪可见与玩法就绪时间，验证无缺失地面。测试多来源共用同一块、传送到冷启动块、失败后取消且旧回调晚到、RHI 尚未消费前卸载。注入写盘失败和内存压力，再模拟拾取持久物品后的卸载重载。比较实体 ID 唯一性、退出排空、脏块保留和稳定帧耗时。用请求轨迹重放同一负载。

## 常见错误

用空闲队列长度代替内存预算。把网格可见当激活完成。销毁跨区共享资源。在后台持有场景引用。从工作线程同步等待同一个池的后继任务。

## 参考

[Open Game Skills 的流送契约、状态和案例](https://github.com/jammyfu/open-game-skills/tree/cdd133e8fd71b45fb519c49cd3532b1bed3ec83c/skills/disciplines/world-streaming)。[项目现有任务与资源语义](../../../docs/ENGINE_DESIGN.md)。

## 可运行验收夹具

[Python 行为夹具](tests/streaming_fixture.py) 用线程门控复现迟到完成、并发回调和单项预算的拒绝及重试。以下命令从仓库根目录执行，产出发布顺序和占用峰值。

    python3 -B .agents/skills/world-streaming/tests/streaming_fixture.py

附加 --without-completion-guard 时，迟到回调断言预期失败。夹具仅衡量此任务的状态机判据。真实块、GPU 资源和性能预算由 C++ 运行时单独验收。
