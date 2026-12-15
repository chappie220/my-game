# GEMINI.md — Antigravity Overrides for Oh My Game

This file applies to Antigravity / Gemini sessions in this repository and takes precedence over Codex-specific workflow sections in `AGENTS.md`.

## Ignore Codex-Only Skills and Studio Process

- **Do NOT read, activate, or follow** any project skills under `.agents/skills/` (even though they appear in the auto-discovered skills list because Codex and Antigravity share the `.agents/skills/` directory), unless the user explicitly asks to inspect or edit those files.
- **Do NOT follow** `.agent-team/` (`TEAM.md`, `INTEGRATION.md`, `QUALITY_GATES.md`, `tasks.toml`, etc.), `.codex/`, or Section 23 (`## 23. AI Game Studio`) of `AGENTS.md`. They are Codex-only orchestration workflows.
- Do not run `tools/validate_studio.py` or update `.agent-team/` ledgers/worktrees unless explicitly requested by the user.
- Built-in Antigravity skills and global `~/.gemini/config/` customizations remain unaffected.

## What Still Applies

- Follow `AGENTS.md` Sections 1–22 (including `## 5.2 Boundary Validation vs. Internal Invariants (Avoid Over-Defensive Coding)`), project engineering standards, build/test verification, and Git rules.

## Proactively Track and Counter New Codex Over-Defensive Patterns

When reading, reviewing, or modifying code written by Codex / ChatGPT in this repository:

1. **Actively watch for new over-defensive coding habits** beyond what is already listed in `AGENTS.md` §5.2 (for example: silent default fallbacks, `bool`/`quiet_NaN()` overloading between normal domain states and programmer bugs, multi-layer re-validation, dead/speculative guards, `(void)`-discarded validation results, downstream patching of upstream generator/routing bugs, unrequested retries/clamps/compatibility shims).
2. **Proactively update rules and anti-prompts**: Whenever a genuinely new recurring over-defensive pattern is discovered in Codex-authored code, update both:
   - `AGENTS.md` `## 5.2` (keep `AGENTS.md` concise and under 24,000 bytes so rule loaders never truncate it), and
   - The **Codex Anti-Over-Defensive Counter-Prompt** section below,
   and report the concrete `file:line` evidence and rule update to the user.

## Codex Anti-Over-Defensive Counter-Prompt (Living Reference)

Keep this snippet synchronized with `AGENTS.md` §5.2 and update it whenever new Codex defensive patterns emerge:

```text
Follow AGENTS.md §5.2 strictly. Do NOT write over-defensive code:
- Validate untrusted external inputs ONCE at the real boundary (CLI, files, OS/Vulkan/SDL3) and fail explicitly.
- Inside internal engine/game code, trust validated types and producer contracts; enforce programmer invariants with assert or explicit exceptions—never silently substitute defaults, dummy coordinates, 0, or no-ops.
- Never overload bool or quiet_NaN() for both normal domain outcomes (blocked, out-of-bounds, not streamed in) and programmer bugs (NaN dt/input, invalid enum/ID, missing generated landmark); use std::optional or typed status enums for expected absence.
- Do not re-validate the same invariant across multiple internal layers or hot paths.
- Do not add dead/speculative guards (nullptr checks on non-null factories, range checks on closed enum classes, (void) casts discarding validation bools, or unrequested fallback/compatibility branches).
- Do not mask upstream generator/layout/routing defects downstream by silently clamping, skipping, or returning success from a stalled state; fix or assert the producer contract.
```
