#!/usr/bin/env python3
"""MCP stdio server that wraps headless `codex exec` as an Antigravity subagent."""

from __future__ import annotations

import atexit
from collections import deque
from dataclasses import dataclass, field
import json
import os
from pathlib import Path
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time
import uuid
from typing import Any

SERVER_NAME = "codex-subagent"
SERVER_VERSION = "1.0.0"
DEFAULT_PROTOCOL_VERSION = "2025-03-26"
SUPPORTED_PROTOCOL_VERSIONS = {"2024-11-05", "2025-03-26", "2025-06-18"}
VALID_SANDBOXES = {"read-only", "workspace-write", "danger-full-access"}
VALID_EFFORTS = {"low", "medium", "high", "xhigh"}
MAX_WAIT_SECONDS = 300.0
MAX_RECENT_EVENTS = 40
MAX_STDERR_LINES = 80


class ToolError(Exception):
    """Explicit tool-level error returned to the MCP client."""


def find_codex_binary() -> str:
    override = os.environ.get("CODEX_BIN", "").strip()
    if override:
        path = Path(override).expanduser()
        if path.is_file() and os.access(path, os.X_OK):
            return str(path)
        raise ToolError(f"CODEX_BIN is set to {override!r}, which is not an executable file.")

    found = shutil.which("codex")
    if found:
        return found

    for candidate in (
        Path.home() / ".local" / "bin" / "codex",
        Path("/usr/local/bin/codex"),
        Path("/usr/bin/codex"),
    ):
        if candidate.is_file() and os.access(candidate, os.X_OK):
            return str(candidate)

    raise ToolError(
        "Could not locate the `codex` CLI executable in PATH or ~/.local/bin/codex. "
        "Install Codex CLI or set CODEX_BIN."
    )


def resolve_data_dir() -> Path:
    base = os.environ.get("PLUGIN_DATA", "").strip()
    root = Path(base) if base else Path(tempfile.gettempdir()) / "agy-codex-subagent"
    tasks_dir = root / "tasks"
    tasks_dir.mkdir(parents=True, exist_ok=True)
    return tasks_dir


def resolve_cwd(raw_cwd: str | None) -> Path:
    cwd = Path(raw_cwd).expanduser() if raw_cwd else Path.cwd()
    cwd = cwd.resolve()
    if not cwd.is_dir():
        raise ToolError(f"Working directory does not exist: {cwd}")
    return cwd


def validate_wait(value: Any, default: float) -> float:
    if value is None:
        return default
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        raise ToolError("wait/timeout seconds must be a number.")
    wait = float(value)
    if wait < 0 or wait > MAX_WAIT_SECONDS:
        raise ToolError(f"wait/timeout seconds must be between 0 and {int(MAX_WAIT_SECONDS)}.")
    return wait


def summarize_item(item: dict[str, Any]) -> dict[str, Any]:
    item_type = str(item.get("type", "unknown"))
    summary: dict[str, Any] = {"type": item_type}
    if "id" in item:
        summary["id"] = item["id"]
    if item_type == "agent_message":
        text = str(item.get("text", ""))
        summary["text"] = text[:500] + ("..." if len(text) > 500 else "")
    elif item_type == "command_execution":
        if "command" in item:
            summary["command"] = item["command"]
        if "exit_code" in item:
            summary["exit_code"] = item["exit_code"]
        if "status" in item:
            summary["status"] = item["status"]
    elif item_type == "file_change":
        if "changes" in item:
            summary["changes"] = item["changes"]
        if "status" in item:
            summary["status"] = item["status"]
    elif item_type == "reasoning":
        text = str(item.get("text", ""))
        summary["text"] = text[:300] + ("..." if len(text) > 300 else "")
    elif "status" in item:
        summary["status"] = item["status"]
    return summary


@dataclass
class CodexTask:
    task_id: str
    mode: str
    role: str
    cwd: str
    sandbox: str | None
    model: str | None
    worktree: bool
    command: list[str]
    last_message_path: Path
    events_log_path: Path
    stderr_log_path: Path
    meta_path: Path
    started_at: float = field(default_factory=time.time)
    finished_at: float | None = None
    status: str = "running"
    exit_code: int | None = None
    session_id: str | None = None
    parent_task_id: str | None = None
    latest_agent_message: str = ""
    final_message: str = ""
    usage: dict[str, Any] | None = None
    error: str | None = None
    events: deque[dict[str, Any]] = field(default_factory=lambda: deque(maxlen=MAX_RECENT_EVENTS))
    stderr_tail: deque[str] = field(default_factory=lambda: deque(maxlen=MAX_STDERR_LINES))
    process: subprocess.Popen[str] | None = None
    done: threading.Event = field(default_factory=threading.Event)

    def snapshot(self, include_events: bool = False) -> dict[str, Any]:
        end = self.finished_at if self.finished_at is not None else time.time()
        payload: dict[str, Any] = {
            "task_id": self.task_id,
            "mode": self.mode,
            "role": self.role,
            "status": self.status,
            "session_id": self.session_id,
            "cwd": self.cwd,
            "sandbox": self.sandbox,
            "model": self.model,
            "worktree": self.worktree,
            "elapsed_seconds": round(max(0.0, end - self.started_at), 2),
            "exit_code": self.exit_code,
        }
        if self.parent_task_id:
            payload["parent_task_id"] = self.parent_task_id
        if self.usage:
            payload["usage"] = self.usage
        if self.error:
            payload["error"] = self.error
        if self.status == "running":
            if self.latest_agent_message:
                payload["latest_message"] = self.latest_agent_message
            if self.events:
                payload["last_event"] = self.events[-1]
        else:
            payload["output"] = self.final_message or self.latest_agent_message
            if self.status != "completed" and self.stderr_tail:
                payload["stderr_tail"] = "\n".join(self.stderr_tail)
        if include_events:
            payload["events"] = list(self.events)
            if self.stderr_tail:
                payload["stderr_tail"] = "\n".join(self.stderr_tail)
        payload["logs"] = {
            "events": str(self.events_log_path),
            "stderr": str(self.stderr_log_path),
            "last_message": str(self.last_message_path),
        }
        return payload


class TaskManager:
    def __init__(self, data_dir: Path | None = None) -> None:
        self.data_dir = data_dir or resolve_data_dir()
        self.data_dir.mkdir(parents=True, exist_ok=True)
        self._lock = threading.Lock()
        self._tasks: dict[str, CodexTask] = {}

    def _persist_meta(self, task: CodexTask) -> None:
        try:
            task.meta_path.write_text(
                json.dumps(task.snapshot(include_events=False), ensure_ascii=False, indent=2),
                encoding="utf-8",
            )
        except OSError:
            pass

    def _start_process(
        self,
        *,
        mode: str,
        role: str,
        cwd: Path,
        sandbox: str | None,
        model: str | None,
        worktree: bool,
        command: list[str],
        prompt: str | None,
        session_id: str | None = None,
        parent_task_id: str | None = None,
    ) -> CodexTask:
        task_id = f"codex-{uuid.uuid4().hex[:10]}"
        last_msg = self.data_dir / f"{task_id}.last.txt"
        events_log = self.data_dir / f"{task_id}.events.jsonl"
        stderr_log = self.data_dir / f"{task_id}.stderr.log"
        meta_path = self.data_dir / f"{task_id}.meta.json"

        # Inject the generated -o path right after the subcommand flags marker.
        final_cmd = [str(last_msg) if tok == "__LAST_MSG_PATH__" else tok for tok in command]

        try:
            proc = subprocess.Popen(
                final_cmd,
                cwd=str(cwd),
                stdin=subprocess.PIPE if prompt is not None else subprocess.DEVNULL,
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                text=True,
                encoding="utf-8",
                errors="replace",
                bufsize=1,
                start_new_session=True,
            )
        except OSError as exc:
            raise ToolError(f"Failed to launch Codex process: {exc}") from exc

        if prompt is not None and proc.stdin is not None:
            try:
                proc.stdin.write(prompt)
                if not prompt.endswith("\n"):
                    proc.stdin.write("\n")
                proc.stdin.close()
            except OSError as exc:
                self._terminate_process(proc)
                raise ToolError(f"Failed to write prompt to Codex stdin: {exc}") from exc

        task = CodexTask(
            task_id=task_id,
            mode=mode,
            role=role,
            cwd=str(cwd),
            sandbox=sandbox,
            model=model,
            worktree=worktree,
            command=final_cmd,
            last_message_path=last_msg,
            events_log_path=events_log,
            stderr_log_path=stderr_log,
            meta_path=meta_path,
            session_id=session_id,
            parent_task_id=parent_task_id,
            process=proc,
        )
        with self._lock:
            self._tasks[task_id] = task
        self._persist_meta(task)

        threading.Thread(target=self._pump_stdout, args=(task,), daemon=True).start()
        threading.Thread(target=self._pump_stderr, args=(task,), daemon=True).start()
        threading.Thread(target=self._reap, args=(task,), daemon=True).start()
        return task

    def _pump_stdout(self, task: CodexTask) -> None:
        proc = task.process
        if proc is None or proc.stdout is None:
            return
        try:
            with task.events_log_path.open("w", encoding="utf-8") as log_file:
                for raw_line in proc.stdout:
                    log_file.write(raw_line)
                    log_file.flush()
                    line = raw_line.strip()
                    if not line:
                        continue
                    try:
                        event = json.loads(line)
                    except json.JSONDecodeError:
                        with self._lock:
                            task.events.append({"type": "raw_stdout", "text": line[:400]})
                        continue
                    if not isinstance(event, dict):
                        continue
                    self._handle_event(task, event)
        finally:
            proc.stdout.close()

    def _handle_event(self, task: CodexTask, event: dict[str, Any]) -> None:
        etype = str(event.get("type", ""))
        with self._lock:
            if etype == "thread.started":
                tid = event.get("thread_id")
                if isinstance(tid, str) and tid:
                    task.session_id = tid
                task.events.append({"type": "thread.started", "thread_id": task.session_id})
            elif etype in ("item.completed", "item.started"):
                item = event.get("item")
                if isinstance(item, dict):
                    summary = summarize_item(item)
                    summary["event"] = etype
                    task.events.append(summary)
                    if etype == "item.completed" and item.get("type") == "agent_message":
                        text = item.get("text")
                        if isinstance(text, str) and text.strip():
                            task.latest_agent_message = text
            elif etype == "turn.completed":
                usage = event.get("usage")
                if isinstance(usage, dict):
                    task.usage = usage
                task.events.append({"type": "turn.completed", "usage": task.usage})
            elif etype in ("turn.failed", "error"):
                err = event.get("error") or event.get("message") or event
                if isinstance(err, dict):
                    err = err.get("message") or json.dumps(err, ensure_ascii=False)
                task.error = str(err)
                task.events.append({"type": etype, "error": task.error})

    def _pump_stderr(self, task: CodexTask) -> None:
        proc = task.process
        if proc is None or proc.stderr is None:
            return
        try:
            with task.stderr_log_path.open("w", encoding="utf-8") as log_file:
                for raw_line in proc.stderr:
                    log_file.write(raw_line)
                    log_file.flush()
                    line = raw_line.rstrip("\r\n")
                    if line:
                        with self._lock:
                            task.stderr_tail.append(line)
        finally:
            proc.stderr.close()

    def _reap(self, task: CodexTask) -> None:
        proc = task.process
        if proc is None:
            return
        code = proc.wait()
        final_msg = ""
        if task.last_message_path.is_file():
            try:
                final_msg = task.last_message_path.read_text(encoding="utf-8").strip()
            except OSError:
                final_msg = ""
        with self._lock:
            task.exit_code = code
            task.finished_at = time.time()
            if final_msg:
                task.final_message = final_msg
            if task.status == "running":
                if code == 0 and not task.error:
                    task.status = "completed"
                else:
                    task.status = "failed"
                    if not task.error:
                        tail = "\n".join(list(task.stderr_tail)[-10:])
                        task.error = tail or f"codex exited with status {code}"
            task.done.set()
        self._persist_meta(task)

    @staticmethod
    def _terminate_process(proc: subprocess.Popen[str]) -> None:
        if proc.poll() is not None:
            return
        try:
            pgid = os.getpgid(proc.pid)
            os.killpg(pgid, signal.SIGTERM)
        except OSError:
            try:
                proc.terminate()
            except OSError:
                return
        deadline = time.monotonic() + 3.0
        while time.monotonic() < deadline:
            if proc.poll() is not None:
                return
            time.sleep(0.05)
        try:
            pgid = os.getpgid(proc.pid)
            os.killpg(pgid, signal.SIGKILL)
        except OSError:
            try:
                proc.kill()
            except OSError:
                pass

    def spawn(self, args: dict[str, Any]) -> dict[str, Any]:
        prompt = args.get("prompt")
        if not isinstance(prompt, str) or not prompt.strip():
            raise ToolError("`prompt` must be a non-empty string.")
        cwd = resolve_cwd(args.get("cwd"))
        role = str(args.get("role") or "Codex Worker").strip()
        sandbox = str(args.get("sandbox") or "workspace-write")
        if sandbox not in VALID_SANDBOXES:
            raise ToolError(f"`sandbox` must be one of {sorted(VALID_SANDBOXES)}.")
        model = args.get("model")
        if model is not None and (not isinstance(model, str) or not model.strip()):
            raise ToolError("`model` must be a non-empty string if provided.")
        profile = args.get("profile")
        if profile is not None and (not isinstance(profile, str) or not profile.strip()):
            raise ToolError("`profile` must be a non-empty string if provided.")
        effort = args.get("reasoning_effort")
        if effort is not None and effort not in VALID_EFFORTS:
            raise ToolError(f"`reasoning_effort` must be one of {sorted(VALID_EFFORTS)}.")
        worktree = bool(args.get("worktree", False))
        ephemeral = bool(args.get("ephemeral", False))
        skip_git_check = bool(args.get("skip_git_repo_check", False))
        add_dirs = args.get("add_dirs") or []
        if not isinstance(add_dirs, list) or not all(isinstance(d, str) and d.strip() for d in add_dirs):
            raise ToolError("`add_dirs` must be an array of non-empty directory paths.")
        wait_seconds = validate_wait(args.get("wait_seconds"), default=0.0)

        codex_bin = find_codex_binary()
        cmd = [
            codex_bin,
            "exec",
            "--json",
            "--color",
            "never",
            "-o",
            "__LAST_MSG_PATH__",
            "-C",
            str(cwd),
            "-s",
            sandbox,
        ]
        if model:
            cmd.extend(["-m", model.strip()])
        if profile:
            cmd.extend(["-p", profile.strip()])
        if effort:
            cmd.extend(["-c", f"model_reasoning_effort={effort}"])
        if worktree:
            cmd.append("--worktree")
        if ephemeral:
            cmd.append("--ephemeral")
        if skip_git_check:
            cmd.append("--skip-git-repo-check")
        for extra in add_dirs:
            cmd.extend(["--add-dir", str(Path(extra).expanduser().resolve())])
        cmd.append("-")

        task = self._start_process(
            mode="exec",
            role=role,
            cwd=cwd,
            sandbox=sandbox,
            model=model.strip() if model else None,
            worktree=worktree,
            command=cmd,
            prompt=prompt,
        )
        if wait_seconds > 0:
            task.done.wait(timeout=wait_seconds)
        with self._lock:
            return task.snapshot(include_events=False)

    def message(self, args: dict[str, Any]) -> dict[str, Any]:
        prompt = args.get("prompt")
        if not isinstance(prompt, str) or not prompt.strip():
            raise ToolError("`prompt` must be a non-empty string.")
        task_id = args.get("task_id")
        session_id = args.get("session_id")
        if not task_id and not session_id:
            raise ToolError("Provide either `task_id` or `session_id` to continue a Codex session.")

        parent: CodexTask | None = None
        if task_id:
            with self._lock:
                parent = self._tasks.get(str(task_id))
            if parent is None:
                raise ToolError(f"Unknown task_id: {task_id}")
            if parent.status == "running":
                raise ToolError(
                    f"Task {task_id} is still running. Wait for it with `codex_wait` before sending a follow-up."
                )
            if not session_id:
                session_id = parent.session_id
            if not session_id:
                raise ToolError(
                    f"Task {task_id} has no recorded session_id (it may have failed before thread.started or used ephemeral=true)."
                )

        if not isinstance(session_id, str) or not session_id.strip():
            raise ToolError("`session_id` must be a non-empty string.")

        cwd = resolve_cwd(args.get("cwd") or (parent.cwd if parent else None))
        role = str(args.get("role") or (parent.role if parent else "Codex Worker")).strip()
        model = args.get("model") or (parent.model if parent else None)
        effort = args.get("reasoning_effort")
        if effort is not None and effort not in VALID_EFFORTS:
            raise ToolError(f"`reasoning_effort` must be one of {sorted(VALID_EFFORTS)}.")
        skip_git_check = bool(args.get("skip_git_repo_check", False))
        wait_seconds = validate_wait(args.get("wait_seconds"), default=0.0)

        codex_bin = find_codex_binary()
        cmd = [
            codex_bin,
            "exec",
            "resume",
            session_id.strip(),
            "--json",
            "-o",
            "__LAST_MSG_PATH__",
        ]
        if model:
            cmd.extend(["-m", str(model).strip()])
        if effort:
            cmd.extend(["-c", f"model_reasoning_effort={effort}"])
        if skip_git_check:
            cmd.append("--skip-git-repo-check")
        cmd.append("-")

        task = self._start_process(
            mode="resume",
            role=role,
            cwd=cwd,
            sandbox=parent.sandbox if parent else None,
            model=str(model).strip() if model else None,
            worktree=parent.worktree if parent else False,
            command=cmd,
            prompt=prompt,
            session_id=session_id.strip(),
            parent_task_id=parent.task_id if parent else None,
        )
        if wait_seconds > 0:
            task.done.wait(timeout=wait_seconds)
        with self._lock:
            return task.snapshot(include_events=False)

    def review(self, args: dict[str, Any]) -> dict[str, Any]:
        cwd = resolve_cwd(args.get("cwd"))
        uncommitted = bool(args.get("uncommitted", False))
        base = args.get("base")
        commit = args.get("commit")
        prompt = args.get("prompt")
        if sum(bool(x) for x in (uncommitted, base, commit)) > 1:
            raise ToolError("Specify at most one of `uncommitted`, `base`, or `commit`.")
        if not uncommitted and not base and not commit and not prompt:
            uncommitted = True
        model = args.get("model")
        effort = args.get("reasoning_effort")
        if effort is not None and effort not in VALID_EFFORTS:
            raise ToolError(f"`reasoning_effort` must be one of {sorted(VALID_EFFORTS)}.")
        wait_seconds = validate_wait(args.get("wait_seconds"), default=0.0)

        codex_bin = find_codex_binary()
        cmd = [codex_bin, "exec", "review", "--json", "-o", "__LAST_MSG_PATH__"]
        if uncommitted:
            cmd.append("--uncommitted")
        elif base:
            cmd.extend(["--base", str(base).strip()])
        elif commit:
            cmd.extend(["--commit", str(commit).strip()])
        if model:
            cmd.extend(["-m", str(model).strip()])
        if effort:
            cmd.extend(["-c", f"model_reasoning_effort={effort}"])
        prompt_text: str | None = None
        if isinstance(prompt, str) and prompt.strip():
            cmd.append("-")
            prompt_text = prompt

        task = self._start_process(
            mode="review",
            role=str(args.get("role") or "Codex Reviewer").strip(),
            cwd=cwd,
            sandbox="read-only",
            model=str(model).strip() if model else None,
            worktree=False,
            command=cmd,
            prompt=prompt_text,
        )
        if wait_seconds > 0:
            task.done.wait(timeout=wait_seconds)
        with self._lock:
            return task.snapshot(include_events=False)

    def wait(self, args: dict[str, Any]) -> dict[str, Any]:
        task_id = args.get("task_id")
        if not isinstance(task_id, str) or not task_id.strip():
            raise ToolError("`task_id` must be a non-empty string.")
        timeout = validate_wait(args.get("timeout_seconds"), default=60.0)
        include_events = bool(args.get("include_events", False))
        with self._lock:
            task = self._tasks.get(task_id.strip())
        if task is None:
            raise ToolError(f"Unknown task_id: {task_id}")
        if timeout > 0:
            task.done.wait(timeout=timeout)
        with self._lock:
            return task.snapshot(include_events=include_events)

    def list_tasks(self, args: dict[str, Any]) -> dict[str, Any]:
        only_running = bool(args.get("only_running", False))
        with self._lock:
            items = []
            for task in self._tasks.values():
                if only_running and task.status != "running":
                    continue
                snap = task.snapshot(include_events=False)
                if "output" in snap and len(snap["output"]) > 300:
                    snap["output"] = snap["output"][:300] + "..."
                items.append(snap)
        return {"count": len(items), "tasks": items}

    def kill(self, args: dict[str, Any]) -> dict[str, Any]:
        task_id = args.get("task_id")
        if not isinstance(task_id, str) or not task_id.strip():
            raise ToolError("`task_id` must be a non-empty string.")
        with self._lock:
            task = self._tasks.get(task_id.strip())
        if task is None:
            raise ToolError(f"Unknown task_id: {task_id}")
        proc = task.process
        if proc is not None and proc.poll() is None:
            with self._lock:
                task.status = "killed"
                task.error = "Terminated by parent agent."
            self._terminate_process(proc)
            task.done.wait(timeout=5.0)
        with self._lock:
            return task.snapshot(include_events=False)

    def shutdown(self) -> None:
        with self._lock:
            running = [t for t in self._tasks.values() if t.process is not None and t.process.poll() is None]
        for task in running:
            if task.process is not None:
                self._terminate_process(task.process)


TOOLS: list[dict[str, Any]] = [
    {
        "name": "codex_spawn",
        "description": (
            "Launch a headless Codex CLI (`codex exec`) subagent to research, edit, test, or debug. "
            "Returns immediately with a task_id when wait_seconds=0 (great for parallel fan-out), "
            "or waits up to wait_seconds before returning progress/final output."
        ),
        "inputSchema": {
            "type": "object",
            "properties": {
                "prompt": {"type": "string", "description": "Clear task brief, scope, constraints, and acceptance criteria."},
                "cwd": {"type": "string", "description": "Working directory for Codex (defaults to current workspace)."},
                "role": {"type": "string", "description": "Short label differentiating sibling Codex subagents (e.g. 'C++ Implementer')."},
                "sandbox": {
                    "type": "string",
                    "enum": ["read-only", "workspace-write", "danger-full-access"],
                    "default": "workspace-write",
                    "description": "Codex execution sandbox policy. Use 'read-only' for audits/research and 'workspace-write' for edits.",
                },
                "model": {"type": "string", "description": "Optional Codex model override (omit to use Codex default)."},
                "profile": {"type": "string", "description": "Optional Codex config profile (-p)."},
                "reasoning_effort": {
                    "type": "string",
                    "enum": ["low", "medium", "high", "xhigh"],
                    "description": "Optional Codex reasoning effort override.",
                },
                "worktree": {
                    "type": "boolean",
                    "default": False,
                    "description": "Run Codex in an isolated managed Git worktree (--worktree) to prevent edit conflicts.",
                },
                "ephemeral": {
                    "type": "boolean",
                    "default": False,
                    "description": "Do not persist Codex session files (ephemeral sessions cannot be resumed with codex_message).",
                },
                "skip_git_repo_check": {
                    "type": "boolean",
                    "default": False,
                    "description": "Allow running Codex outside a Git repository.",
                },
                "add_dirs": {
                    "type": "array",
                    "items": {"type": "string"},
                    "description": "Additional writable directories alongside cwd (--add-dir).",
                },
                "wait_seconds": {
                    "type": "number",
                    "default": 0,
                    "minimum": 0,
                    "maximum": 300,
                    "description": "Seconds to wait before returning (0 = return immediately in background; never kills task on timeout).",
                },
            },
            "required": ["prompt"],
        },
    },
    {
        "name": "codex_message",
        "description": (
            "Send a follow-up message to an existing Codex subagent session (`codex exec resume`), "
            "preserving its full prior context."
        ),
        "inputSchema": {
            "type": "object",
            "properties": {
                "task_id": {"type": "string", "description": "Previous task_id returned by codex_spawn / codex_message."},
                "session_id": {"type": "string", "description": "Explicit Codex session/thread UUID (optional if task_id is given)."},
                "prompt": {"type": "string", "description": "Follow-up instructions or questions."},
                "cwd": {"type": "string", "description": "Working directory override (defaults to parent task's cwd)."},
                "model": {"type": "string", "description": "Optional model override."},
                "reasoning_effort": {"type": "string", "enum": ["low", "medium", "high", "xhigh"]},
                "skip_git_repo_check": {"type": "boolean", "default": False},
                "wait_seconds": {"type": "number", "default": 0, "minimum": 0, "maximum": 300},
            },
            "required": ["prompt"],
        },
    },
    {
        "name": "codex_review",
        "description": "Run a read-only headless Codex code review (`codex exec review`) against uncommitted changes, a base branch, or a commit.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "cwd": {"type": "string", "description": "Repository directory to review."},
                "uncommitted": {"type": "boolean", "description": "Review staged, unstaged, and untracked changes."},
                "base": {"type": "string", "description": "Review changes against the given base branch."},
                "commit": {"type": "string", "description": "Review changes introduced by a specific commit SHA."},
                "prompt": {"type": "string", "description": "Optional custom review instructions."},
                "role": {"type": "string", "description": "Optional label (default: 'Codex Reviewer')."},
                "model": {"type": "string"},
                "reasoning_effort": {"type": "string", "enum": ["low", "medium", "high", "xhigh"]},
                "wait_seconds": {"type": "number", "default": 0, "minimum": 0, "maximum": 300},
            },
        },
    },
    {
        "name": "codex_wait",
        "description": "Wait for a Codex subagent task to finish (up to timeout_seconds) or poll its current status (timeout_seconds=0).",
        "inputSchema": {
            "type": "object",
            "properties": {
                "task_id": {"type": "string", "description": "The task_id to wait for or inspect."},
                "timeout_seconds": {
                    "type": "number",
                    "default": 60,
                    "minimum": 0,
                    "maximum": 300,
                    "description": "Max seconds to wait before returning current state (0 = instant status check).",
                },
                "include_events": {
                    "type": "boolean",
                    "default": False,
                    "description": "Include recent structured JSONL activity events (commands, file changes, reasoning).",
                },
            },
            "required": ["task_id"],
        },
    },
    {
        "name": "codex_list",
        "description": "List all Codex subagent tasks launched in this session along with their status and session_id.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "only_running": {"type": "boolean", "default": False},
            },
        },
    },
    {
        "name": "codex_kill",
        "description": "Terminate a running Codex subagent task and its child process group.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "task_id": {"type": "string", "description": "The running task_id to terminate."},
            },
            "required": ["task_id"],
        },
    },
]


class McpStdioServer:
    def __init__(self, manager: TaskManager) -> None:
        self.manager = manager

    def handle_request(self, message: dict[str, Any]) -> dict[str, Any] | None:
        method = message.get("method")
        req_id = message.get("id")
        params = message.get("params") or {}

        # Notifications have no id and must not receive a response.
        if req_id is None:
            return None

        if method == "initialize":
            requested = params.get("protocolVersion")
            version = requested if requested in SUPPORTED_PROTOCOL_VERSIONS else DEFAULT_PROTOCOL_VERSION
            return {
                "jsonrpc": "2.0",
                "id": req_id,
                "result": {
                    "protocolVersion": version,
                    "capabilities": {"tools": {"listChanged": False}},
                    "serverInfo": {"name": SERVER_NAME, "version": SERVER_VERSION},
                },
            }

        if method == "ping":
            return {"jsonrpc": "2.0", "id": req_id, "result": {}}

        if method == "tools/list":
            return {"jsonrpc": "2.0", "id": req_id, "result": {"tools": TOOLS}}

        if method == "tools/call":
            return self._call_tool(req_id, params)

        return {
            "jsonrpc": "2.0",
            "id": req_id,
            "error": {"code": -32601, "message": f"Method not found: {method}"},
        }

    def _call_tool(self, req_id: Any, params: dict[str, Any]) -> dict[str, Any]:
        name = params.get("name")
        args = params.get("arguments") or {}
        if not isinstance(args, dict):
            return self._tool_response(req_id, {"error": "Tool arguments must be a JSON object."}, is_error=True)

        dispatch = {
            "codex_spawn": self.manager.spawn,
            "codex_message": self.manager.message,
            "codex_review": self.manager.review,
            "codex_wait": self.manager.wait,
            "codex_list": self.manager.list_tasks,
            "codex_kill": self.manager.kill,
        }
        handler = dispatch.get(str(name))
        if handler is None:
            return {
                "jsonrpc": "2.0",
                "id": req_id,
                "error": {"code": -32602, "message": f"Unknown tool: {name}"},
            }
        try:
            result = handler(args)
            return self._tool_response(req_id, result, is_error=False)
        except ToolError as exc:
            return self._tool_response(req_id, {"error": str(exc)}, is_error=True)
        except Exception as exc:  # Top-level RPC boundary: report explicit failure.
            return self._tool_response(req_id, {"error": f"Internal server error: {exc}"}, is_error=True)

    @staticmethod
    def _tool_response(req_id: Any, payload: dict[str, Any], *, is_error: bool) -> dict[str, Any]:
        return {
            "jsonrpc": "2.0",
            "id": req_id,
            "result": {
                "content": [{"type": "text", "text": json.dumps(payload, ensure_ascii=False, indent=2)}],
                "isError": is_error,
            },
        }

    def serve(self, stdin: Any = sys.stdin, stdout: Any = sys.stdout) -> None:
        for raw_line in stdin:
            line = raw_line.strip()
            if not line:
                continue
            try:
                message = json.loads(line)
            except json.JSONDecodeError as exc:
                err = {
                    "jsonrpc": "2.0",
                    "id": None,
                    "error": {"code": -32700, "message": f"Parse error: {exc}"},
                }
                stdout.write(json.dumps(err, ensure_ascii=False) + "\n")
                stdout.flush()
                continue
            if not isinstance(message, dict):
                continue
            response = self.handle_request(message)
            if response is not None:
                stdout.write(json.dumps(response, ensure_ascii=False) + "\n")
                stdout.flush()


def main() -> int:
    manager = TaskManager()
    atexit.register(manager.shutdown)

    def _handle_signal(_signum: int, _frame: Any) -> None:
        manager.shutdown()
        raise SystemExit(0)

    signal.signal(signal.SIGTERM, _handle_signal)
    signal.signal(signal.SIGINT, _handle_signal)

    server = McpStdioServer(manager)
    server.serve()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
