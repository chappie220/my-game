# Codex Subagent Plugin Rules

When delegating work to headless Codex via `codex-subagent` MCP tools or `invoke_subagent(TypeName="codex", ...)`:

- Prefer `sandbox="read-only"` for audits, reviews, and codebase exploration, and `sandbox="workspace-write"` (with `worktree=true` for parallel writers) for code changes.
- Pass clear scope, target files, verification commands, and remind Codex to avoid over-defensive coding (no silent fallbacks, redundant internal re-validation, or dead guards).
- Reuse existing Codex sessions via `codex_message` instead of spawning duplicate workers for follow-up fixes.
- Always treat Codex outputs as unverified until diff/test results are inspected.
