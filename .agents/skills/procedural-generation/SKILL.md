---
name: procedural-generation
description: 设计和验证由种子驱动的 OMG 内容生成，处理随机序列、分块共享边、稳定实体标识和受约束的拓扑生成。
---

# 确定性程序生成

## 使用场景和约束

适用于复现失败、换序接缝、重复实体及版本管理。先确定地址域。行星使用 [Definition 和 Tile](../../../engine/planet/types.hpp)，区域聚落使用 [GlobalConfig 和 Place](../../../engine/settlement/global.hpp)，都市圈以 [Plan](../../../engine/settlement/metro/plan.hpp) 的 id 定位规划，以 revision 和 [pageKey](../../../engine/settlement/metro/stream.hpp) 隔离细化缓存。调度加载交给 [world-streaming](../world-streaming/SKILL.md)，三角网接缝交给 [terrain-surface](../terrain-surface/SKILL.md)。

版本变化沿 [配方重放](../../../engine/settlement/replay.cpp) 和 [修改日志](../../../engine/settlement/edits.cpp) 检查新输入是否参与身份、序列化与拒绝旧数据。复现失败时保留精确输入、规范排序后的稳定 ID 和首个差异字段。排除计时、RSS、线程池尺寸等运行态指标，再比较 [多区域](../../../tests/multi_region.cpp) 与 [分页重建](../../../tests/metro_stream.cpp) 的输出。

## 工作流程和实现

1. 冻结生成输入。记录世界种子、阶段及其版本、规范化配置、坐标体系、生成范围和硬约束。先生成水系、连通性等上游拓扑，再生成依赖于它们的细节。每阶段显式声明读取的数据版本。
2. 按语义域与规范地址确定随机键。对每个样本直接以 `(key, localIndex)` 求值，或从任务顺序无关的键派生私有 PRNG。定义整数位宽、编码、浮点取样范围和索引规则。键不包含指针、线程号、时间戳、临时容器顺序或库实现可变的 `std::hash`。确定性浮点计算要约定目标构建、舍入及允许误差，整数黄金向量单独固定。
3. 把边界映射到同一整数格点。以半开区间和确定的等距择优规则分配跨块对象唯一所有者。其他块只引用其稳定标识。分开存放可重建基础数据、人工覆盖与玩家增删层，约定合成顺序。标识来自稳定来源键，若单独散列须发现、报告和处理碰撞。
4. 生成器返回纯数据和可重放诊断。局部约束先验，必要路径使用实际运动范围或带前置条件的搜索验证。稀疏图上的无权连通检查用 BFS，时间和空间均为 O(V+E)（辅助队列和访问集合 O(V)）。按空间块并行计算独立采样，跨块归并按确定顺序发布。取样通常 O(N) 时间，缓冲与输出 O(N) 空间。限定合法修复和重试上限，失败时保留原种子和不满足的约束。
5. 通过 [TaskSystem](../../../engine/threading/task_system.hpp) 的调用方收集后台结果，再在拥有者边界安装。基准报告样本数、通过率、耗时分位数、峰值内存及最慢输入。

## 质量检查和验收

用同一版本生成两个相邻块，覆盖负坐标、四角、反序、并发、取消后重试及卸载重建。比较规范化数据、共享样本和实体 ID，确认玩家删除层仍在。固定种子组包含近期失败、无效参数和不可能约束。报告通过数及实际分母。资源不足时返回可诊断状态并验证重试一致性。当前基础测试可用 `ctest --preset debug -R '^foundation$'` 核验坐标和任务语义，生成器需有自己的测试入口。

## 常见错误

用全局有序 RNG、按追加数组下标计算 ID，或在区域内独立插值同一条边。局部规则满足后仍需检查跨区约束。调整生成器版本时验证旧存档基础层的可重建性。

## 参考

[Open Game Skills 的生成契约和场景样例](https://github.com/jammyfu/open-game-skills/tree/cdd133e8fd71b45fb519c49cd3532b1bed3ec83c/skills/disciplines/procedural-generation)。[Awesome Gamedev 的程序生成取样测试](https://github.com/gamedev-skills/awesome-gamedev-agent-skills/blob/38c4a0267b7fc7e454a53186992ba30d209f04ac/skills/disciplines/procedural-gen/SKILL.md)。[Random123 的计数器随机函数黄金向量](https://github.com/DEShawResearch/random123/blob/9545ff6413f258be2f04c1d319d99aaef7521150/tests/kat_vectors)。
