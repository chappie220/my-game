---
name: codex-subagent
description: >-
  Delegate tasks to local headless Codex CLI (`codex exec`) as an Antigravity
  subagent using the `codex-subagent` MCP server (`codex_spawn`, `codex_message`,
  `codex_review`, `codex_wait`, `codex_list`, `codex_kill`) with zero-polling
  reactive completion wakeup and output-only (final text + modified images) results.
---

# Codex Subagent Delegation (Zero-Polling Reactive Workflow)

Use this skill when delegating coding, debugging, refactoring, or review tasks to headless **Codex CLI** (`codex exec`).

## Mandatory Zero-Polling Workflow

1. **Launch asynchronously (`wait_seconds=0`, the default)**:
   - Call `codex_spawn`, `codex_message`, or `codex_review` with `wait_seconds=0`.
   - When the task is running, the MCP server returns a `wait_command` (e.g. `cat /tmp/agy-codex-subagent/fifo/<task_id>.wait.fifo`).
2. **Wait reactively with ONE sandboxed `run_command` (NEVER poll, NEVER set timers)**:
   - Immediately call `run_command(CommandLine=wait_command, WaitMsBeforeAsync=500)` (`BypassSandbox: false`) and **end your turn** (call no more tools).
   - `cat <fifo>` blocks inside the kernel at 0% CPU with no 3-minute MCP timeout. The exact millisecond Codex finishes, the MCP server writes the final result to the FIFO, `cat` exits 0, and Antigravity wakes you up automatically.
   - Do **NOT** loop on `codex_wait` and do **NOT** set `schedule` polling timers while a `wait_command` task is active.
3. **Consume ONLY final text output & modified images**:
   - The completion payload contains strictly `task_id`, `status`, `session_id`, `elapsed_seconds`, `output` (Codex's final assistant text), `images` (newly created/modified image paths), and `error` (on failure)—no intermediate bash commands or raw logs.
   - Inspect returned `images` directly with `read_file` when visual verification applies.
4. **Iterate via `codex_message` instead of restarting**:
   - Pass the previous `task_id` or `session_id` to `codex_message` to preserve Codex's full context, and again wait reactively with its returned `wait_command`.
