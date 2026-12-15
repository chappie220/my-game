---
name: codex-subagent
description: >-
  Delegate tasks to local headless Codex CLI (`codex exec`) as an Antigravity
  subagent using the `codex-subagent` MCP server (`codex_spawn`, `codex_wait`,
  `codex_message`, `codex_review`, `codex_list`, `codex_kill`) or the `codex`
  plugin subagent type.
---

# Codex Subagent Delegation

Use this skill when the user wants Antigravity to delegate work to headless **Codex CLI** (`codex exec`)—for example second-opinion code reviews, parallel implementation workers, isolated Git worktree tasks, or multi-turn Codex subagent sessions.

## Available MCP Tools (`codex-subagent`)

- `codex_spawn`: Start a headless `codex exec --json` worker.
  - Use `sandbox="read-only"` for audits/research, `sandbox="workspace-write"` for normal edits, and `worktree=true` when multiple workers edit the same repo simultaneously.
  - Set `wait_seconds=0` to fan out multiple parallel Codex workers immediately, or `wait_seconds=60` for quick single tasks.
- `codex_wait`: Block up to `timeout_seconds` (max 300s) for a task to finish, or pass `timeout_seconds=0` to check status/events (`include_events=true`).
- `codex_message`: Continue a completed Codex worker's conversation (`codex exec resume <session_id>`) using its `task_id` or `session_id`.
- `codex_review`: Run a read-only `codex exec review` against `--uncommitted`, `--base <branch>`, or `--commit <sha>`.
- `codex_list`: Inspect all Codex tasks launched in this session.
- `codex_kill`: Terminate a stuck or unneeded Codex worker process group.

## Recommended Workflow

1. **Scope tightly**: Give Codex exact target files, acceptance criteria, and verification commands. Tell it not to add speculative fallbacks or unrelated refactors.
2. **Parallel fan-out**: Call `codex_spawn(..., wait_seconds=0)` for each independent slice (with `worktree=true` if they write files), then gather results with `codex_wait`.
3. **Iterate instead of restarting**: When Codex needs follow-up fixes or tests, call `codex_message(task_id=..., prompt=...)` so it keeps its prior context.
4. **Verify independently**: Inspect diffs and test output before declaring the task complete.
