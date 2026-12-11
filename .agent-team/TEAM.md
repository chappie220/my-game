# OMG AI Game Studio

OMG 的研发团队为独立 C++23 游戏引擎及地表开放世界提供研究、实现和验收。CTO 维持架构、任务依赖、写入归属和验收证据。角色按需求调用，在结论交接后释放并发席位。

## 开始一个任务

1. 读取 [项目章程](../AGENTS.md)，通过 [OMG 路由器](../.agents/skills/omg-skill-router/SKILL.md) 选主角色和首读技能。
2. 在 [任务账本](tasks.toml) 更新任务卡。准备前置输入、唯一的写入负责人和独立测试、审查人员。
3. 按 [集成流程](INTEGRATION.md) 划定分支和 Worktree，在派发说明中给出库目录、任务 ID、输入、文件归属、停止条件和交付证据。
4. 收到交付后执行 [质量门禁](QUALITY_GATES.md)，修复失败项。下一任务从可执行项中选取。遇到重复性缺口时更新技能并补一个反例。
5. 在 [决策记录](DECISIONS.md) 保存长期接口及取舍，在 [阻塞记录](BLOCKERS.md) 跟进需要外部输入的事项。

## Codex 执行方式

- [角色目录](../.codex/agents/) 提供 22 个项目角色，由 [组织表](ORGANIZATION.md) 定义职责。角色按需接任务。
- 可选自定义角色的客户端按角色名启动。本机 CLI 以 multi_agent_v2 功能选项暴露角色选择器。在仅能传任务名和说明的子代理接口，主会话读取角色 TOML，把职责、工作目录和验收作为派发说明。
- [项目配置](../.codex/config.toml) 上限为三个子代理。实际使用当前会话工具和项目配置允许的较低上限。只读的研究与 QA 可以并行。相互依赖的改动按接口先行，子任务无需再开子代理。
- 当前线程以用户的授权范围为边界。跨会话恢复以 Git 分支、任务账本和验收记录为准。角色配置的实际检查见 [验证记录](reports/bootstrap.md)。

[上游研究与许可证记录](../docs/studio/open-source-research.md) 和 [上游协作参考](https://github.com/affaan-m/everything-claude-code/blob/4adeee6732a12d1540f49a4d50a38ce8c97f9a53/skills/team-agent-orchestration/SKILL.md)。
