# Codex Subagent Plugin Rules

When delegating work to headless Codex via `codex-subagent` MCP tools or `invoke_subagent(TypeName="codex", ...)`:

- **Zero polling**: Always launch `codex_spawn` / `codex_message` / `codex_review` with `wait_seconds=0`, then run the returned `wait_command` once via `run_command(WaitMsBeforeAsync=500)` (`BypassSandbox: false`) and end your turn to wait reactively until Codex finishes. Do NOT poll `codex_wait` or set periodic timers.
- **Output-only visibility**: Consume only Codex's final text `output` and modified `images` returned upon completion (inspect `images` via `read_file`). Do not read raw Codex event logs or shell transcripts unless debugging a failure.
- Prefer `sandbox="read-only"` for audits/reviews and `sandbox="workspace-write"` (with `worktree=true` for parallel writers) for code changes.
- Pass clear scope, target files, verification commands, and remind Codex to avoid over-defensive coding (no silent fallbacks, redundant internal re-validation, or dead guards).
- Reuse existing Codex sessions via `codex_message` instead of spawning duplicate workers for follow-up fixes.
- Always treat Codex outputs as unverified until diff/test/image results are inspected.
