---
name: autonomous-npc
description: 设计并验证 OMG NPC 的日程、感知、记忆、目标规划、有界导航与远近模拟详细度交接。适用于自主活动、路径失效和跨区通勤仿真。
---

# 自主 NPC

## 适用与边界

- **触发条件**：NPC 需求与日程、感知观测、记忆衰减、效用/状态规划、路网路径规划及远近模拟详细度（LOD）交接。
- **不适用**：玩家输入与交互会话交 `gameplay-systems`，经济账本与工资规则交经济系统，路网几何生成交 `procedural-city`。
- **真实入口**：以 [人口与岗位](../../../engine/settlement/population.cpp) 和 [都市圈容量](../../../engine/settlement/metro/plan.hpp) 作为规划输入（NPC 个体身份、实际雇佣与收支须单独落账）；现有 [AccessNetwork](../../../engine/settlement/access.hpp) 提供道路级路由，对照 [Access 测试](../../../tests/access.cpp) 区分图上可达与实体实际可通行。

## 执行流程

1. **分离感知、记忆、规划与权威执行**：使用 C++23 值型输入与稳定 NPC ID。感知按模拟 tick 产出受限观测（禁止直接读取玩家隐藏真值），记忆附带观测时间戳与过期规则；规划器只读状态输出意图，执行器经权威世界系统提交命令并回馈成功、等待或失败。
2. **从可解释日程到有界评分**：先用有限状态与日程覆盖通勤、工作、进食、休息与异常处置；引入动态权衡时使用有界候选评分、稳定 ID 破平与冷却防抖，使约束、候选与落选原因可写入调试轨迹。
3. **带版本与预算的导航查询**：在非负边权路网上使用有界 A*（可证明下界启发式或退化为 Dijkstra，二叉堆索引队列最坏 `O((V+E) log V)` 时间、`O(V)` 额外空间）。每次查询设展开预算并携带稳定起终点 ID、路网版本与请求代际；稠密索引仅在原图有效，路网卸载、重载或计划取消时丢弃过期结果。
4. **对齐远近模拟交接**：远区人口按粗时钟推进同一日程与结算 ID，近区细化移动和交互；按稳定区块分批并行生成观测，权威状态变更按确定顺序提交。远近交接严格对齐时间轴、持有物与经济副作用，避免重复扣薪或瞬移。

## 质量检查与验收

- 默认先在 CPU 夹具验证，再接入 SDL3 Runtime 复核行为；固定同一路网对照 A* 与 Dijkstra 成本，运行 `ctest --preset debug --no-tests=error -R '^Access[.]'` 与新增 NPC 回归。
- 覆盖无人访问时的自主日程推进、不可达目标、展开预算耗尽、导航版本变更/重载、同分目标破平、记忆过期与远近详细度往返交接。
- 记录典型与拥挤样本下的每 tick 活跃 NPC 数、决策数、路径展开量与模拟耗时。

## 常见错误

- 绕过感知系统直接偷窥玩家真实坐标或隐藏状态。
- 每帧为全部 NPC 全量重算路径，或把导航失败/预算耗尽静默当作“已到达目的地”。
- 远近模拟交接时重复结算工资、时间轴错位或丢弃持有物。
- 过期异步寻路结果写入已换代实体或失效路网稠密索引。

## 参考资料

- [Awesome Game Dev Skills 的分层思路](https://github.com/gamedev-skills/awesome-gamedev-agent-skills/blob/38c4a0267b7fc7e454a53186992ba30d209f04ac/skills/disciplines/game-ai/SKILL.md)
- [DetourCrowd 的路径失效处理](https://github.com/recastnavigation/recastnavigation/blob/9f4ce64458dfae86e1239c525ddc219c4e9e06f1/DetourCrowd/Source/DetourCrowd.cpp)
