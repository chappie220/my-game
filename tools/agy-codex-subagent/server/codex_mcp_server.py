#!/usr/bin/env python3
"""MCP stdio server that wraps headless `codex exec` as an Antigravity subagent.

Returns only Codex's final assistant text output and created/modified image paths,
and provides a POSIX FIFO (`wait_command`) so the parent agent can block in-kernel
via an async `run_command` and wake up immediately on completion with zero polling.
"""

from __future__ import annotations

import atexit
from dataclasses import dataclass, field
import errno
import json
import os
from pathlib import Path
import re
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
SERVER_VERSION = "1.1.0"
DEFAULT_PROTOCOL_VERSION = "2025-03-26"
SUPPORTED_PROTOCOL_VERSIONS = {"2024-11-05", "2025-03-26", "2025-06-18"}
VALID_SANDBOXES = {"read-only", "workspace-write", "danger-full-access"}
VALID_EFFORTS = {"low", "medium", "high", "xhigh"}
MAX_WAIT_SECONDS = 120.0
IMAGE_EXTS = {".png", ".jpg", ".jpeg", ".webp", ".ppm"}
SKIP_DIRS = {".git", "build", "node_modules", "__pycache__", ".cache", ".venv", "venv"}
IMAGE_PATH_RE = re.compile(
    r"(?:sandbox:)?((?:/[^\s`'\"()<>]+|\.{0,2}/[^\s`'\"()<>]+|[A-Za-z0-9_.-]+(?:/[A-Za-z0-9_.-]+)+)\.(?:png|jpe?g|webp|ppm))",
    re.IGNORECASE,
)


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


def resolve_fifo_dir() -> Path:
    # Always place FIFOs under /tmp so standard-sandbox `cat <fifo>` can read them.
    override = os.environ.get("CODEX_FIFO_DIR", "").strip()
    fifo_dir = Path(override) if override else Path(tempfile.gettempdir()) / "agy-codex-subagent" / "fifo"
    fifo_dir.mkdir(parents=True, exist_ok=True)
    return fifo_dir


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


def snapshot_images(cwd: Path) -> dict[str, tuple[int, int]]:
    """Capture (mtime_ns, size) for existing image files in /tmp and cwd."""
    found: dict[str, tuple[int, int]] = {}
    tmp_dir = Path(tempfile.gettempdir())
    try:
        for entry in tmp_dir.iterdir():
            if entry.suffix.lower() in IMAGE_EXTS and entry.is_file():
                try:
                    st = entry.stat()
                    found[str(entry.resolve())] = (st.st_mtime_ns, st.st_size)
                except OSError:
                    pass
    except OSError:
        pass

    for root, dirs, files in os.walk(cwd):
        dirs[:] = [d for d in dirs if d not in SKIP_DIRS]
        for fname in files:
            if Path(fname).suffix.lower() not in IMAGE_EXTS:
                continue
            fpath = Path(root) / fname
            try:
                st = fpath.stat()
                found[str(fpath.resolve())] = (st.st_mtime_ns, st.st_size)
            except OSError:
                pass
    return found


def detect_modified_images(
    cwd: Path, before: dict[str, tuple[int, int]], output_text: str
) -> list[str]:
    after = snapshot_images(cwd)
    changed: set[str] = set()
    for path, meta in after.items():
        if before.get(path) != meta:
            changed.add(path)

    for match in IMAGE_PATH_RE.finditer(output_text):
        raw = match.group(1)
        candidate = Path(raw)
        if not candidate.is_absolute():
            candidate = cwd / candidate
        try:
            resolved = candidate.resolve()
            if resolved.is_file() and resolved.suffix.lower() in IMAGE_EXTS:
                changed.add(str(resolved))
        except OSError:
            pass
    return sorted(changed)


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
    fifo_path: Path
    before_images: dict[str, tuple[int, int]]
    started_at: float = field(default_factory=time.time)
    finished_at: float | None = None
    status: str = "running"
    exit_code: int | None = None
    session_id: str | None = None
    parent_task_id: str | None = None
    latest_agent_message: str = ""
    final_message: str = ""
    images: list[str] = field(default_factory=list)
    error: str | None = None
    stderr_tail: list[str] = field(default_factory=list)
    fifo_armed: bool = False
    fifo_published: bool = False
    process: subprocess.Popen[str] | None = None
    done: threading.Event = field(default_factory=threading.Event)

    def snapshot(self) -> dict[str, Any]:
        end = self.finished_at if self.finished_at is not None else time.time()
        payload: dict[str, Any] = {
            "task_id": self.task_id,
            "mode": self.mode,
            "role": self.role,
            "status": self.status,
            "session_id": self.session_id,
            "elapsed_seconds": round(max(0.0, end - self.started_at), 2),
        }
        if self.parent_task_id:
            payload["parent_task_id"] = self.parent_task_id
        if self.status == "running":
            if self.fifo_armed:
                payload["wait_command"] = f"cat {self.fifo_path}"
        else:
            payload["exit_code"] = self.exit_code
            payload["output"] = self.final_message or self.latest_agent_message
            payload["images"] = list(self.images)
            if self.error:
                payload["error"] = self.error
        return payload


class TaskManager:
    def __init__(self, data_dir: Path | None = None, fifo_dir: Path | None = None) -> None:
        self.data_dir = data_dir or resolve_data_dir()
        self.fifo_dir = fifo_dir or resolve_fifo_dir()
        self.data_dir.mkdir(parents=True, exist_ok=True)
        self.fifo_dir.mkdir(parents=True, exist_ok=True)
        self._lock = threading.Lock()
        self._tasks: dict[str, CodexTask] = {}

    def _create_fifo(self, task_id: str) -> Path:
        fifo_path = self.fifo_dir / f"{task_id}.wait.fifo"
        if fifo_path.exists():
            fifo_path.unlink()
        os.mkfifo(fifo_path, 0o600)
        return fifo_path

    @staticmethod
    def _cleanup_fifo(fifo_path: Path) -> None:
        try:
            fifo_path.unlink()
        except FileNotFoundError:
            pass
        except OSError:
            pass

    def _publish_fifo(self, task: CodexTask, payload_text: str) -> None:
        fd: int | None = None
        try:
            # Blocks until the parent's `cat <fifo>` opens the read end.
            fd = os.open(str(task.fifo_path), os.O_WRONLY)
            data = payload_text.encode("utf-8")
            view = memoryview(data)
            written = 0
            while written < len(data):
                try:
                    n = os.write(fd, view[written:])
                    if n <= 0:
                        break
                    written += n
                except OSError as exc:
                    if exc.errno == errno.EINTR:
                        continue
                    break
        except OSError:
            pass
        finally:
            if fd is not None:
                try:
                    os.close(fd)
                except OSError:
                    pass
            with self._lock:
                task.fifo_published = True
            self._cleanup_fifo(task.fifo_path)

    def _unblock_fifo_writer(self, task: CodexTask) -> None:
        if not task.fifo_armed or task.fifo_published or not task.fifo_path.exists():
            self._cleanup_fifo(task.fifo_path)
            return
        try:
            fd = os.open(str(task.fifo_path), os.O_RDONLY | os.O_NONBLOCK)
            os.close(fd)
        except OSError:
            pass
        self._cleanup_fifo(task.fifo_path)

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
        fifo_path = self._create_fifo(task_id)
        before_images = snapshot_images(cwd)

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
            self._cleanup_fifo(fifo_path)
            raise ToolError(f"Failed to launch Codex process: {exc}") from exc

        if prompt is not None and proc.stdin is not None:
            try:
                proc.stdin.write(prompt)
                if not prompt.endswith("\n"):
                    proc.stdin.write("\n")
                proc.stdin.close()
            except OSError as exc:
                self._terminate_process(proc)
                self._cleanup_fifo(fifo_path)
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
            fifo_path=fifo_path,
            before_images=before_images,
            session_id=session_id,
            parent_task_id=parent_task_id,
            process=proc,
        )
        with self._lock:
            self._tasks[task_id] = task

        threading.Thread(target=self._pump_stdout, args=(task,), daemon=True).start()
        threading.Thread(target=self._pump_stderr, args=(task,), daemon=True).start()
        threading.Thread(target=self._reap, args=(task,), daemon=True).start()
        return task

    def _pump_stdout(self, task: CodexTask) -> None:
        proc = task.process
        if proc is None or proc.stdout is None:
            return
        try:
            for raw_line in proc.stdout:
                line = raw_line.strip()
                if not line:
                    continue
                try:
                    event = json.loads(line)
                except json.JSONDecodeError:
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
            elif etype == "item.completed":
                item = event.get("item")
                if isinstance(item, dict) and item.get("type") == "agent_message":
                    text = item.get("text")
                    if isinstance(text, str) and text.strip():
                        task.latest_agent_message = text
            elif etype in ("turn.failed", "error"):
                err = event.get("error") or event.get("message") or event
                if isinstance(err, dict):
                    err = err.get("message") or json.dumps(err, ensure_ascii=False)
                task.error = str(err)

    def _pump_stderr(self, task: CodexTask) -> None:
        proc = task.process
        if proc is None or proc.stderr is None:
            return
        try:
            for raw_line in proc.stderr:
                line = raw_line.rstrip("\r\n")
                if line:
                    with self._lock:
                        task.stderr_tail.append(line)
                        if len(task.stderr_tail) > 20:
                            del task.stderr_tail[:-20]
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
            try:
                task.last_message_path.unlink()
            except OSError:
                pass

        with self._lock:
            output_text = final_msg or task.latest_agent_message
        images = detect_modified_images(Path(task.cwd), task.before_images, output_text)

        with self._lock:
            task.exit_code = code
            task.finished_at = time.time()
            if final_msg:
                task.final_message = final_msg
            task.images = images
            if task.status == "running":
                if code == 0 and not task.error:
                    task.status = "completed"
                else:
                    task.status = "failed"
                    if not task.error:
                        tail = "\n".join(task.stderr_tail[-10:])
                        task.error = tail or f"codex exited with status {code}"
            task.done.set()
            should_publish = task.fifo_armed
            payload_text = json.dumps(task.snapshot(), ensure_ascii=False, indent=2) + "\n"

        if should_publish:
            threading.Thread(
                target=self._publish_fifo, args=(task, payload_text), daemon=True
            ).start()
        else:
            self._cleanup_fifo(task.fifo_path)

    def _finalize_launch(self, task: CodexTask, wait_seconds: float) -> dict[str, Any]:
        if wait_seconds > 0:
            task.done.wait(timeout=wait_seconds)
        with self._lock:
            if task.status == "running":
                task.fifo_armed = True
            else:
                self._cleanup_fifo(task.fifo_path)
            return task.snapshot()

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
        return self._finalize_launch(task, wait_seconds)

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
                    f"Task {task_id} is still running. Wait for its completion via its wait_command first."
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
        return self._finalize_launch(task, wait_seconds)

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
        return self._finalize_launch(task, wait_seconds)

    def wait(self, args: dict[str, Any]) -> dict[str, Any]:
        task_id = args.get("task_id")
        if not isinstance(task_id, str) or not task_id.strip():
            raise ToolError("`task_id` must be a non-empty string.")
        timeout = validate_wait(args.get("timeout_seconds"), default=60.0)
        with self._lock:
            task = self._tasks.get(task_id.strip())
        if task is None:
            raise ToolError(f"Unknown task_id: {task_id}")
        if timeout > 0:
            task.done.wait(timeout=timeout)
        with self._lock:
            return task.snapshot()

    def list_tasks(self, args: dict[str, Any]) -> dict[str, Any]:
        only_running = bool(args.get("only_running", False))
        with self._lock:
            items = []
            for task in self._tasks.values():
                if only_running and task.status != "running":
                    continue
                snap = task.snapshot()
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
            return task.snapshot()

    def shutdown(self) -> None:
        with self._lock:
            tasks = list(self._tasks.values())
        for task in tasks:
            if task.process is not None and task.process.poll() is None:
                self._terminate_process(task.process)
            self._unblock_fifo_writer(task)


TOOLS: list[dict[str, Any]] = [
    {
        "name": "codex_spawn",
        "description": (
            "Launch a headless Codex CLI (`codex exec`) subagent. Defaults to wait_seconds=0 "
            "and returns a `wait_command` (`cat <fifo>`) that you should run once via background "
            "`run_command` (WaitMsBeforeAsync=500) so the system wakes you up automatically the "
            "moment Codex finishes—with zero polling and returning only final text output & modified images."
        ),
        "inputSchema": {
            "type": "object",
            "properties": {
                "prompt": {"type": "string", "description": "Clear task brief, scope, constraints, and acceptance criteria."},
                "cwd": {"type": "string", "description": "Working directory for Codex (defaults to current workspace)."},
                "role": {"type": "string", "description": "Short label differentiating sibling Codex subagents."},
                "sandbox": {
                    "type": "string",
                    "enum": ["read-only", "workspace-write", "danger-full-access"],
                    "default": "workspace-write",
                    "description": "Codex execution sandbox policy.",
                },
                "model": {"type": "string", "description": "Optional Codex model override."},
                "profile": {"type": "string", "description": "Optional Codex config profile (-p)."},
                "reasoning_effort": {
                    "type": "string",
                    "enum": ["low", "medium", "high", "xhigh"],
                    "description": "Optional Codex reasoning effort override.",
                },
                "worktree": {"type": "boolean", "default": False, "description": "Run in an isolated managed Git worktree."},
                "ephemeral": {"type": "boolean", "default": False, "description": "Do not persist Codex session files."},
                "skip_git_repo_check": {"type": "boolean", "default": False},
                "add_dirs": {"type": "array", "items": {"type": "string"}},
                "wait_seconds": {
                    "type": "number",
                    "default": 0,
                    "minimum": 0,
                    "maximum": 120,
                    "description": "Optional short sync wait (0 recommended; uses reactive wait_command on completion).",
                },
            },
            "required": ["prompt"],
        },
    },
    {
        "name": "codex_message",
        "description": (
            "Send a follow-up message to an existing Codex subagent session (`codex exec resume`). "
            "Returns `wait_command` when running so you can wait reactively via background `run_command` "
            "and receive only final text output & modified images on completion."
        ),
        "inputSchema": {
            "type": "object",
            "properties": {
                "task_id": {"type": "string", "description": "Previous task_id returned by codex_spawn / codex_message."},
                "session_id": {"type": "string", "description": "Explicit Codex session/thread UUID."},
                "prompt": {"type": "string", "description": "Follow-up instructions or questions."},
                "cwd": {"type": "string"},
                "model": {"type": "string"},
                "reasoning_effort": {"type": "string", "enum": ["low", "medium", "high", "xhigh"]},
                "skip_git_repo_check": {"type": "boolean", "default": False},
                "wait_seconds": {"type": "number", "default": 0, "minimum": 0, "maximum": 120},
            },
            "required": ["prompt"],
        },
    },
    {
        "name": "codex_review",
        "description": (
            "Run a read-only headless Codex code review (`codex exec review`). "
            "Returns `wait_command` when running for zero-polling reactive wakeup on completion."
        ),
        "inputSchema": {
            "type": "object",
            "properties": {
                "cwd": {"type": "string"},
                "uncommitted": {"type": "boolean"},
                "base": {"type": "string"},
                "commit": {"type": "string"},
                "prompt": {"type": "string"},
                "role": {"type": "string"},
                "model": {"type": "string"},
                "reasoning_effort": {"type": "string", "enum": ["low", "medium", "high", "xhigh"]},
                "wait_seconds": {"type": "number", "default": 0, "minimum": 0, "maximum": 120},
            },
        },
    },
    {
        "name": "codex_wait",
        "description": (
            "Retrieve final text output and modified images for a completed task (or short wait up to 120s). "
            "For long-running tasks, prefer running the `wait_command` returned by codex_spawn/codex_message "
            "via background `run_command` instead of polling."
        ),
        "inputSchema": {
            "type": "object",
            "properties": {
                "task_id": {"type": "string"},
                "timeout_seconds": {"type": "number", "default": 60, "minimum": 0, "maximum": 120},
            },
            "required": ["task_id"],
        },
    },
    {
        "name": "codex_list",
        "description": "List Codex subagent tasks launched in this session (clean status & final output only).",
        "inputSchema": {
            "type": "object",
            "properties": {
                "only_running": {"type": "boolean", "default": False},
            },
        },
    },
    {
        "name": "codex_kill",
        "description": "Terminate a running Codex subagent task and unblock its wait_command immediately.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "task_id": {"type": "string"},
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
