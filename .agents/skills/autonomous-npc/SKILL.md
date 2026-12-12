---
name: autonomous-npc
description: 设计并验证 OMG NPC 的日程、感知、记忆、目标、导航和模拟详细度。用于自主活动、路径失效与远近模拟交接。
---

# 自主 NPC

## 适用与边界

适用于自主角色的需求、日程与记忆。先将 [人口与岗位](../../../engine/settlement/population.cpp) 和 [都市圈容量](../../../engine/settlement/metro/plan.hpp) 作为规划输入，NPC 身份、实际雇佣与收支单独落账。现有 [AccessNetwork](../../../engine/settlement/access.hpp) 提供道路级路线。感知、室内导航与日程执行仍需按用例实现。

查询时保留稳定起终点 ID 和路网版本，检查通行方式、不可达、出入口与跨区换乘。返回的稠密索引仅在原图有效，重载后重新解析。以 [Access 测试](../../../tests/access.cpp) 为对照，区分图上可达和模型实际能走通。

## 实现流程

1. 定义 C++23 值型输入与稳定 NPC ID。感知按模拟 tick 产出观测，记忆记录观察时刻和过期规则。计划读取这些状态并返回意图。执行器经权威世界系统提交命令，向计划回馈成功、等待或失败。
2. 先用可检查的日程与有限状态表达上班、进食、休息和异常。需要动态权衡时用有界候选评分，按稳定 ID 比较平分项，设冷却时间防抖。使约束、备选目标和未选原因能写入调试记录。
3. 在具备非负路径成本的路网采用有界 A*，用可证明的下界作启发式或用零启发式。二叉堆上采用索引队列，Dijkstra 在图上最坏 O((V+E) log V) 时间、O(V) 查询附加空间。每次查询设展开预算，记录总查询量与失败重试。把世界版本、请求代际和实际实体身份传给提交者，路网卸载或计划取消后丢弃过期结果。
4. 远处人口用粗时钟推进相同日程与结算 ID。近处细化移动和交互。按稳定区块分批预算与并行生成观测，权威结算由固定序列负责。交接时以共同时间轴、拥有物和经济副作用对齐。

## 质量检查与验收

同一 NPC 在无人访问时仍有日程活动。固定同一图比较 A* 与 Dijkstra 的成本，覆盖不可达、预算耗尽、导航版本变更、多个目标同分、记忆过期和切换详细度。保留每 tick 活跃 NPC 数、决策次数、路径展开量和模拟时间，用典型及拥挤样本对比。默认从 CPU 夹具验证，再接入 SDL3 Runtime 检查行为。

## 常见错误

从玩家真实位置绕过观测、每帧为全部 NPC 重算路径、把导航失败当作目的已达、交接时重复扣薪或记错时间，以及过期任务写入已经换代的实体。

## 参考资料

- [Awesome Game Dev Skills 的分层思路](https://github.com/gamedev-skills/awesome-gamedev-agent-skills/blob/38c4a0267b7fc7e454a53186992ba30d209f04ac/skills/disciplines/game-ai/SKILL.md)
- [DetourCrowd 的路径失效处理](https://github.com/recastnavigation/recastnavigation/blob/9f4ce64458dfae86e1239c525ddc219c4e9e06f1/DetourCrowd/Source/DetourCrowd.cpp)
