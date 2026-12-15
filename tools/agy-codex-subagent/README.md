# Antigravity 插件：Codex Subagent（无头 Codex 子代理 v1.1.0）

将本机无头 **Codex CLI (`codex exec`)** 封装为 Antigravity (`agy`) 插件：
- **零轮询、完成即唤醒**：启动任务后返回一条 `wait_command`（`cat /tmp/agy-codex-subagent/fifo/<task_id>.wait.fifo`），由 `agy` 通过沙箱内后台 `run_command` 在内核态静默阻塞（0% CPU、无 3 分钟 MCP 超时、无需定时器）。Codex 退出瞬间自动写入结果并唤醒主代理。
- **纯净结果视图**：仅返回 Codex 的**最终正文输出（`output`）**和**本次新生成/修改的图片路径（`images`）**（以及失败时的 `error`），不透出中间 bash 命令或原始事件日志。

## 暴露的 MCP 工具

| 工具 | 底层命令 | 作用 |
| --- | --- | --- |
| `codex_spawn` | `codex exec --json -o ... -` | 异步启动无头 Codex 子代理并返回 `wait_command` |
| `codex_message` | `codex exec resume <session_id>` | 向已有 Codex 会话续聊并返回 `wait_command` |
| `codex_review` | `codex exec review --json` | 只读无头代码审查并返回 `wait_command` |
| `codex_wait` | 读取最终结果（短等待 ≤120s） | 读取已完成任务的最终正文与图片列表 |
| `codex_list` | 内存任务表 | 查看当前会话所有任务状态 |
| `codex_kill` | 终止进程组并解除 FIFO 阻塞 | 干净终止运行中的任务并立刻唤醒等待端 |

## 校验与安装

```bash
python3 -W default -m unittest discover -s tools/agy-codex-subagent/tests -v
agy plugin validate tools/agy-codex-subagent --strict
agy plugin install tools/agy-codex-subagent
```
