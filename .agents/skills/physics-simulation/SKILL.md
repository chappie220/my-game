---
name: physics-simulation
description: "设计或排查 OMG 的固定步长、刚体碰撞、约束求解、运动扫掠和物理交互，验证穿透、稳定性、边界与可重复性。"
---

# 物理模拟

## 适用范围与约束

适用于接地查询、碰撞和刚体约束。行星已有 [raycast 与 ground](../../../engine/terrain/collision.hpp)，按当前缝合的三角面命中，输入为行星局部米制坐标。聚落 [probe](../../../engine/settlement/contact.hpp) 读取局部 Snapshot，区分地表、人行道、交叉口与建筑。都市圈 [ground 与 pavement](../../../engine/settlement/metro/detail.hpp) 以街区局部数据采样。先核对数据版本、参考系、射线与查询的表面。通用刚体解算仍需单独实现。

用 [行星地形回归](../../../tests/planet_terrain.cpp) 覆盖接缝、退化输入和未命中。跨桥等多层路面保留实际结构层级，不能只取单值高度。需要积分时再沿用 [FrameClock](../../../engine/core/frame_clock.hpp) 的固定步和补步上限。

[室内运动](../../../engine/physics/interior_motion.cpp) 在建筑局部坐标检查脚底支撑、台阶与门扇。先判定门板和把手绕固定门轴扫过静止人体的区间，再检查玩家在该步姿态下的运动。门前先用 [实际步道](../../../engine/settlement/approach.hpp) 构造 GroundMap，同时保留未铺装土面的测区高度。[碰撞测试](../../../tests/interior_motion.cpp) 检查相切、斜推和台阶，[路线测试](../../../tests/interior.cpp) 检查山地斜向入口。

## 工作流程和实现指导

1. 用一个可复现小场景定义初值、步长、重力、质量、摩擦和期望量。先做单向落体或球体撞平面，测量接触时刻、接触深度与求解后速度。记录暂停、世界原点变化或资源卸载时的状态转移。
2. 以固定步更新模拟并在渲染侧插值快照。按交互需求划分静态、动态、运动学物体和触发器，对物理层与掩码定义对称规则。跨局部原点统一换算位姿、查询和包围盒，并验证全局位置及接触状态连续。
3. 窄相确定接触法线、深度或碰撞时刻，解析公式用于简单体，复杂几何随用例扩展。初版以 O(N²) 对数全检查作为小规模对照。需要扩展时可评估轴向 sweep-and-prune，排序 O(N log N)，候选发生成本至少 O(K)，拥挤区间最坏 O(N²)，空间 O(N+K) 含输出。加入碰撞过滤与稳定物体 ID；接触处理顺序显式固定。
4. 先建立半隐式 Euler 与简单非穿透冲量的可验证路径，记录时间步和迭代次数。高速薄障碍按相对位移及物体尺寸选择扫掠或 TOI，迭代必须允许初始重叠、有界退出以及 TOI 剩余步推进。连续碰撞能力须说明使用的形状、旋转和相对运动限制。约束求解的主要成本包括迭代次数乘以接触和约束数；有测量依据时沿无共享刚体的岛并行。
5. 从接触阶段生成有序事件，主线程按 step 与实体 ID 应用玩法交互。回调中的销毁和换场延后到安全提交阶段，验证重复触发与配对失效。区分同构建固定输入可重复性、跨线程顺序独立性与跨硬件位级承诺。

## 质量检查和验收

- 测试静止接触和堆叠、穿墙风险、初始重叠、零质量或非法形状、接触后删除、跨原点、添加逆序和并行调度。比较明确单位与容差的终态和事件序列。
- 在相同更新负载下记录候选数、实际接触数、时间步、求解迭代和 CPU 尾延迟。需要目视验收时同时检查物理状态或命中数据。
- 常见错误包括用渲染帧间隔推进物理、接触法线反号、依赖非确定容器遍历、只加迭代次数掩盖错误的接触集合，以及通过碰撞回调直接修改活动对象容器。

## 参考资料

- [OMG 固定时间步和分块坐标](../../../docs/ENGINE_DESIGN.md)。
- [Awesome Gamedev 的时间步与 CCD](https://github.com/gamedev-skills/awesome-gamedev-agent-skills/blob/38c4a0267b7fc7e454a53186992ba30d209f04ac/skills/disciplines/physics-tuning/references/timestep-and-ccd.md)。
- [Open Game Skills 的物理交互契约](https://github.com/jammyfu/open-game-skills/blob/cdd133e8fd71b45fb519c49cd3532b1bed3ec83c/skills/disciplines/physics-interaction/SKILL.md)。
- [Jolt Physics 的扫掠用例](https://github.com/jrouwe/JoltPhysics/blob/6c9f691d604c3395d2da896122f03f0b195684dd/UnitTests/Physics/MotionQualityLinearCastTests.cpp)。借鉴同场景的离散与连续对照、对象添加顺序测试。
