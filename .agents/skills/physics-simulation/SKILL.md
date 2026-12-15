---
name: physics-simulation
description: 设计或排查 OMG 的固定步长模拟、地表/室内射线与接地查询、刚体碰撞、门扇扫掠和约束求解，验证穿透、稳定性、边界与可重复性。
---

# 物理模拟

## 适用与边界

- **触发条件**：固定步长积分、地形/聚落/室内碰撞与接地查询、门扇与运动扫掠、刚体接触与约束求解及穿透/抖动排查。
- **不适用**：纯渲染网格裂缝交 `terrain-surface`，输入/会话状态机交 `gameplay-systems`。
- **真实入口**：
  - 行星地表：[raycast 与 ground](../../../engine/terrain/collision.hpp)（行星局部米制坐标，按当前缝合三角面命中）。
  - 聚落与都市圈：[probe](../../../engine/settlement/contact.hpp)（局部 Snapshot，区分地表/人行道/交叉口/建筑）、[ground 与 pavement](../../../engine/settlement/metro/detail.hpp)（跨桥等多层结构保留层级，禁止简化为单值高度）。
  - 室内与步道：[室内运动](../../../engine/physics/interior_motion.cpp)、[实际步道](../../../engine/settlement/approach.hpp)（先判门板与把手绕门轴扫过静止人体，再查玩家该步运动）及 [FrameClock](../../../engine/core/frame_clock.hpp)。

## 执行流程

1. **建立最小可复现物理夹具**：固定初值、步长、重力、质量、摩擦与期望量（如单向落体、球撞平面或门扇扫掠），测量接触时刻、穿透深度与求解后速度；同时明确暂停、世界原点迁移和资源卸载时的状态转移。
2. **固定步模拟与跨原点一致性**：按 `FrameClock` 固定步长与补步上限推进模拟，渲染侧消费插值快照。清晰划分静态、动态、运动学与触发器并定义对称碰撞掩码；跨局部原点统一换算位姿与包围盒，验证全局位置与接触状态连续。
3. **分阶段构建宽相与窄相**：先以 `O(N²)` 全配对作为小规模对照，扩展时可评估 sweep-and-prune（排序 `O(N log N)`，候选 `O(K)`，最坏 `O(N²)`，空间 `O(N+K)`）；以稳定物体 ID 显式固定接触处理顺序。
4. **半隐式积分与有界扫掠（CCD）**：初版使用半隐式 Euler 与非穿透冲量并记录步长/迭代数。高速薄障碍按相对位移与尺寸启用扫掠或 TOI，允许初始重叠、有界退出并推进剩余步长；约束求解在有实测依据时沿无共享刚体的岛并行。
5. **延迟安全提交玩法事件**：接触阶段产出有序事件，主模拟线程按 step 与稳定实体 ID 应用玩法副作用；销毁与换场延后至安全提交点。显式区分同构建可重复性、线程顺序独立性与跨硬件容差。

## 质量检查与验收

- 运行现有物理与室内回归，核对单位与容差内的终态和事件序列：
  ```bash
  ctest --preset debug --no-tests=error -R '(PlanetTerrain|InteriorMotion|Interior)'
  ```
- 覆盖静止接触/堆叠、穿墙、初始重叠、零质量/非法形状、接触后删除、跨原点、添加逆序、并行调度、相切/斜推/台阶与山地斜向入口（参照 [行星地形回归](../../../tests/planet_terrain.cpp)、[碰撞测试](../../../tests/interior_motion.cpp) 与 [路线测试](../../../tests/interior.cpp)）。
- 相同负载下记录候选对数、接触数、迭代数与 CPU 尾延迟；目视异常时同步核对命中数据。

## 常见错误

- 直接用可变渲染帧间隔推进物理积分。
- 接触法线反号、依赖非确定哈希遍历顺序，或盲目增加迭代次数掩盖错误接触集合。
- 在碰撞回调中直接增删活动物理对象容器。
- 对跨桥/多层结构退化为单值高度场查询，或在入口边界吞掉非法 `NaN` 位姿而非 fail-fast。

## 参考资料

- [OMG 固定时间步和分块坐标](../../../docs/ENGINE_DESIGN.md)
- [Awesome Gamedev 的时间步与 CCD](https://github.com/gamedev-skills/awesome-gamedev-agent-skills/blob/38c4a0267b7fc7e454a53186992ba30d209f04ac/skills/disciplines/physics-tuning/references/timestep-and-ccd.md)
- [Open Game Skills 的物理交互契约](https://github.com/jammyfu/open-game-skills/blob/cdd133e8fd71b45fb519c49cd3532b1bed3ec83c/skills/disciplines/physics-interaction/SKILL.md)
- [Jolt Physics 的扫掠用例](https://github.com/jrouwe/JoltPhysics/blob/6c9f691d604c3395d2da896122f03f0b195684dd/UnitTests/Physics/MotionQualityLinearCastTests.cpp)
