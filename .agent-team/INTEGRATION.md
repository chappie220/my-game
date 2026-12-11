# Worktree 与集成

## 派发

CTO 在任何编辑前检查状态及 Git 根目录。冻结基准提交，记录各文件和接口的唯一修改负责人。单个工作流可以使用当前专用分支。并行写入按独立分支和 Worktree 派发。同一接口需要两方参与时，先由接口所有者在一个候选建立契约，再由消费者接入。

以下以 OMG-WORLD-001 为例，从 OMG 根目录检查已有分支与目录，再创建该任务的 Worktree。

    git status --short --branch
    git worktree list
    git worktree add -b codex/omg-world-001 ~/.codex/worktrees/omg-world-001/oh-my-game HEAD
    git -C ~/.codex/worktrees/omg-world-001/oh-my-game status --short --branch

Desktop 中使用项目 Worktree 入口，或把 Git 创建的目录附加到任务聊天。每条构建命令均在任务目录执行。代理继承的聊天目录可能仍是原目录，派发指令应明示绝对路径并检查 git rev-parse --show-toplevel。

## 接收

1. 子代理提交候选引用或固定快照，注明变更、已运行与缺测的检查、输出、分支和遗留事项。工作生成物留在所在 Worktree 的 build 目录。
2. CTO 比对修改范围。独立测试与独立审查针对实际接收的同一份候选检查。先在集成候选复测共享接口与受影响调用方，再填写 [质量门禁](QUALITY_GATES.md)。
3. 失败退回原负责人。在同一快照应用补丁后重新固定候选，并复核受影响证据。冲突先联系活跃文件所有者，由 CTO 协调。
4. 按根 [AGENTS.md](../AGENTS.md) 获取合并或推送的明确授权。以候选状态更新任务。Worktree 清理前检查状态、未合入提交和本地测试产物，保留仍需要的引用与证据。

[Codex Worktree 文档](https://learn.chatgpt.com/docs/environments/git-worktrees)。
