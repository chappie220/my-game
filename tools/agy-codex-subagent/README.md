# Antigravity 插件：Codex Subagent（无头 Codex 子代理）

将本机无头 **Codex CLI (`codex exec`)** 封装为 Antigravity (`agy`) 插件，通过零依赖 Python 3 MCP Stdio 服务器与原生插件代理定义，把 Codex 变成可并行、有状态、可多轮续聊的 `agy` 子代理。

## 插件结构

```text
agy-codex-subagent/
├── plugin.json                        # Antigravity 插件清单
├── assets/logo.svg                    # 插件图标
├── mcp_config.json                    # 注册 stdio MCP 服务器 `codex-subagent`
├── server/codex_mcp_server.py         # 零依赖 Python 3 MCP 服务器（封装 codex exec）
├── agents/codex.md                    # 原生 `codex` 子代理定义（支持 invoke_subagent）
├── skills/codex-subagent/SKILL.md     # 教 agy 何时及如何调度 Codex 子代理
├── rules/AGENTS.md                    # 委派与反过度防御约束
└── tests/test_codex_mcp.py            # 单元测试与端到端 MCP 协议集成测试
```

## 暴露的 MCP 工具

| 工具 | 底层命令 | 作用 |
| --- | --- | --- |
| `codex_spawn` | `codex exec --json -o ... -` | 启动无头 Codex 子代理（支持 `sandbox`、`worktree`、`model`、`reasoning_effort`、`wait_seconds` 异步/同步模式） |
| `codex_wait` | 等待子进程退出 / 读取事件 | 阻塞等待任务完成或查询实时进度与最近 JSONL 事件 |
| `codex_message` | `codex exec resume <session_id>` | 向已有 Codex 子代理发送续聊指令，保留完整上下文 |
| `codex_review` | `codex exec review --json` | 只读无头代码审查（支持 `uncommitted` / `base` / `commit`） |
| `codex_list` | 内存任务表 | 查看当前会话所有运行中/已完成的 Codex 子代理 |
| `codex_kill` | 终止进程组 (`SIGTERM`/`SIGKILL`) | 干净终止运行中的 Codex 子代理及其子进程 |

## 校验与安装

```bash
# 1. 运行插件自带单测与 MCP 协议集成测试
python3 -m unittest discover -s tools/agy-codex-subagent/tests -v

# 2. 使用 agy 官方校验器严格检查插件
agy plugin validate tools/agy-codex-subagent --strict

# 3. 安装并启用插件（重启/新开 agy 会话后生效）
agy plugin install tools/agy-codex-subagent
agy plugin list
```

## 运行前提

- 本机已安装 `codex` CLI（自动查找 `CODEX_BIN`、`PATH` 或 `~/.local/bin/codex`）并已完成 `codex login`。
- Python 3.10+（仅使用标准库，无需额外安装依赖）。
