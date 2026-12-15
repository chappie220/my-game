---
name: procedural-generation
description: 设计和验证 OMG 种子驱动的确定性内容生成，覆盖任务顺序无关随机键、分块共享边归属、稳定实体 ID、版本重放与受约束拓扑生成。
---

# 确定性程序生成

## 适用与边界

- **触发条件**：复现失败、分块加载换序产生接缝或重复实体、稳定 ID 碰撞、配方/版本升级兼容性及约束拓扑验证。
- **不适用**：异步流送调度交 `world-streaming`，三角网格缝合交 `terrain-surface`，立方球面坐标交 `planetary-generation`。
- **真实入口**：行星地址 [Definition 与 Tile](../../../engine/planet/types.hpp)、区域聚落 [GlobalConfig 与 Place](../../../engine/settlement/global.hpp)、都市圈规划 [Plan](../../../engine/settlement/metro/plan.hpp) 与 [pageKey](../../../engine/settlement/metro/stream.hpp)、配方重放 [replay](../../../engine/settlement/replay.cpp)、修改日志 [edits](../../../engine/settlement/edits.cpp) 及异步收集 [TaskSystem](../../../engine/threading/task_system.hpp)。

## 执行流程

1. **冻结生成输入与版本契约**：显式记录世界种子、阶段名称与版本、规范化配置、坐标系、范围与硬约束；先生成水系/连通性等上游拓扑再生成下游细节。版本变更时沿 `replay.cpp` / `edits.cpp` 确认新输入参与身份、序列化与旧数据拒绝。
2. **构建顺序无关的随机键**：按语义域与规范整数地址派生 `(key, localIndex)` 直接求值或私有 PRNG；键中严禁包含指针、线程号、时间戳、容器遍历顺序或标准库可变的 `std::hash`。明确整数位宽、编码与黄金向量，浮点确定性写清编译选项与误差容限。
3. **统一共享边与对象唯一归属**：边界映射到同一整数格点，用半开区间与确定破平规则为跨块对象分配唯一所有者，邻块仅引用其稳定 ID。严格分层存放可重建基础层、人工覆盖层与玩家增删层并固定合成顺序；若独立散列生成 ID，必须检测并处理碰撞。
4. **纯数据产出与可诊断约束检查**：生成器返回纯数据与可重放诊断。无权连通校验使用 BFS（`O(V+E)` 时间与空间），跨块并行采样后按确定顺序归并发布（`O(N)`）；修复与重试设显式上限，失败时保留原始种子和未满足约束，禁止静默返回残缺成功态。
5. **在拥有者边界提交并留存基准**：通过 `TaskSystem` 收集后台结果后由拥有者安装；记录样本数、通过率、耗时分位数、峰值内存与最慢输入。

## 质量检查与验收

- 运行基础与跨区重建回归，并排除计时/RSS/线程数等运行态指标比较规范排序后的稳定 ID 与输出：
  ```bash
  ctest --preset debug --no-tests=error -R '^(foundation|MultiRegion|MetroStream)'
  ```
- 同版本生成相邻两块，完整覆盖负坐标、四角、正序/逆序、并发、取消重试及卸载重建（确认玩家删除墓碑仍在），参照 [多区域](../../../tests/multi_region.cpp) 与 [分页重建](../../../tests/metro_stream.cpp)。
- 固定种子集须含近期失败、非法参数与无解约束，明确报告通过数及实际分母。

## 常见错误

- 使用全局有状态 RNG 或按追加数组下标分配持久实体 ID。
- 在相邻两个分块内部独立插值同一条共享边，产生换序接缝。
- 仅校验局部规则而忽略跨区连通/全局约束，或升级生成器版本后破坏旧存档基础层重放。
- 依赖 `std::hash` 或无序容器迭代顺序决定生成序列。

## 参考资料

- [Open Game Skills 的生成契约和场景样例](https://github.com/jammyfu/open-game-skills/tree/cdd133e8fd71b45fb519c49cd3532b1bed3ec83c/skills/disciplines/procedural-generation)
- [Awesome Gamedev 的程序生成取样测试](https://github.com/gamedev-skills/awesome-gamedev-agent-skills/blob/38c4a0267b7fc7e454a53186992ba30d209f04ac/skills/disciplines/procedural-gen/SKILL.md)
- [Random123 的计数器随机函数黄金向量](https://github.com/DEShawResearch/random123/blob/9545ff6413f258be2f04c1d319d99aaef7521150/tests/kat_vectors)
