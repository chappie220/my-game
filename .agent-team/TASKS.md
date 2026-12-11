# 任务与看板

[任务账本](tasks.toml) 保存任务 ID、团队、负责人、输入输出、依赖、写入范围、验收和状态。从仓库根目录执行以下命令得到看板或检查完整 Studio。

    python3 tools/validate_studio.py --board
    python3 tools/validate_studio.py

| 状态 | 含义 |
| --- | --- |
| Backlog | 尚在排期或依赖待交付 |
| Ready | 负责人、输入和判据明确，依赖已完成 |
| In Progress | 已派发，含分支和路径范围 |
| Review | 已用完整 Git SHA 或快照摘要固定候选，并已交给独立验收 |
| Blocked | 有明确阻塞原因、解除条件和负责人 |
| Completed | 候选和对应证据已记录，六类门禁均有结论 |

常见流转为 Backlog → Ready → In Progress → Review → Completed。失败的审查返回 In Progress。外部前置不足时，标记 Blocked 并同步 [阻塞记录](BLOCKERS.md)。委员会状态由 CTO 更新，子代理通过当前会话返回证据。校验器检查当前快照的依赖、写入冲突和门禁证据字段。时序、真实性及身份核对由独立验收人员完成。

每个新任务可参照 [任务样例](tasks.toml) 添加一张卡。工作写入范围填已有或预定的具体文件或目录，读取范围可以重叠。In Progress 与 Review 持有写入范围，直到退出状态。二次验收应在实际代码或契约变化后进行。
