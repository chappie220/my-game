#!/usr/bin/env python3
"""End-to-end MCP stdio integration tests for codex_mcp_server.py."""

from __future__ import annotations

import json
import os
from pathlib import Path
import stat
import subprocess
import sys
import tempfile
import unittest

PLUGIN_ROOT = Path(__file__).resolve().parents[1]
SERVER_SCRIPT = PLUGIN_ROOT / "server" / "codex_mcp_server.py"

FAKE_CODEX = r"""#!/usr/bin/env python3
import json
import os
import sys
import time

args = sys.argv[1:]
mode = "exec"
if len(args) >= 2 and args[0] == "exec" and args[1] in ("resume", "review"):
    mode = args[1]

out_file = None
for idx, tok in enumerate(args):
    if tok in ("-o", "--output-last-message") and idx + 1 < len(args):
        out_file = args[idx + 1]

prompt = ""
if "-" in args:
    prompt = sys.stdin.read().strip()

if "SLEEP_LONG" in prompt:
    print(json.dumps({"type": "thread.started", "thread_id": "0199a213-sleep-0001"}), flush=True)
    time.sleep(30)
    sys.exit(0)

if "FAIL_HARD" in prompt:
    print("simulated codex auth error", file=sys.stderr, flush=True)
    sys.exit(2)

thread_id = "0199a213-81c0-7800-8aa1-bbab2a035a53"
if mode == "resume":
    thread_id = args[2]

print("WARNING: harmless pre-json line", flush=True)
print(json.dumps({"type": "thread.started", "thread_id": thread_id}), flush=True)
print(
    json.dumps(
        {
            "type": "item.completed",
            "item": {
                "id": "item_1",
                "type": "command_execution",
                "command": "git status",
                "exit_code": 0,
                "status": "completed",
            },
        }
    ),
    flush=True,
)
reply = f"mode={mode} cwd={os.getcwd()} args={' '.join(args)} prompt={prompt}"
print(
    json.dumps(
        {
            "type": "item.completed",
            "item": {"id": "item_2", "type": "agent_message", "text": reply},
        }
    ),
    flush=True,
)
print(
    json.dumps(
        {
            "type": "turn.completed",
            "usage": {"input_tokens": 120, "cached_input_tokens": 20, "output_tokens": 35},
        }
    ),
    flush=True,
)
if out_file:
    with open(out_file, "w", encoding="utf-8") as fh:
        fh.write(reply + "\n")
"""


class CodexMcpServerTest(unittest.TestCase):
    def setUp(self) -> None:
        self.tmp = tempfile.TemporaryDirectory()
        self.tmp_path = Path(self.tmp.name)
        self.fake_codex = self.tmp_path / "fake-codex"
        self.fake_codex.write_text(FAKE_CODEX, encoding="utf-8")
        self.fake_codex.chmod(self.fake_codex.stat().st_mode | stat.S_IXUSR)

        self.data_dir = self.tmp_path / "plugin-data"
        self.work_dir = self.tmp_path / "workspace"
        self.work_dir.mkdir()

        env = os.environ.copy()
        env["CODEX_BIN"] = str(self.fake_codex)
        env["PLUGIN_DATA"] = str(self.data_dir)
        env["PLUGIN_ROOT"] = str(PLUGIN_ROOT)

        mcp_cfg = json.loads((PLUGIN_ROOT / "mcp_config.json").read_text(encoding="utf-8"))
        spec = mcp_cfg["mcpServers"]["codex"]
        expanded_args = [a.replace("${PLUGIN_ROOT}", str(PLUGIN_ROOT)) for a in spec["args"]]
        self.proc = subprocess.Popen(
            [spec["command"], *expanded_args],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            encoding="utf-8",
            bufsize=1,
            env=env,
        )
        self._req_id = 0

    def tearDown(self) -> None:
        if self.proc.stdin and not self.proc.stdin.closed:
            self.proc.stdin.close()
        try:
            self.proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            self.proc.wait(timeout=5)
        if self.proc.stdout and not self.proc.stdout.closed:
            self.proc.stdout.close()
        if self.proc.stderr and not self.proc.stderr.closed:
            self.proc.stderr.close()
        self.tmp.cleanup()

    def rpc(self, method: str, params: dict | None = None) -> dict:
        self._req_id += 1
        req = {"jsonrpc": "2.0", "id": self._req_id, "method": method}
        if params is not None:
            req["params"] = params
        assert self.proc.stdin is not None and self.proc.stdout is not None
        self.proc.stdin.write(json.dumps(req) + "\n")
        self.proc.stdin.flush()
        line = self.proc.stdout.readline()
        self.assertTrue(line, "Expected JSON-RPC response line from MCP server")
        resp = json.loads(line)
        self.assertEqual(resp["id"], self._req_id)
        return resp

    def call_tool(self, name: str, arguments: dict) -> tuple[dict, bool]:
        resp = self.rpc("tools/call", {"name": name, "arguments": arguments})
        self.assertIn("result", resp)
        result = resp["result"]
        payload = json.loads(result["content"][0]["text"])
        return payload, bool(result["isError"])

    def test_initialize_list_spawn_resume_review_kill(self) -> None:
        init = self.rpc("initialize", {"protocolVersion": "2025-03-26"})
        self.assertEqual(init["result"]["serverInfo"]["name"], "codex-subagent")
        self.assertEqual(init["result"]["protocolVersion"], "2025-03-26")

        # Notification should not emit a response.
        assert self.proc.stdin is not None
        self.proc.stdin.write(json.dumps({"jsonrpc": "2.0", "method": "notifications/initialized"}) + "\n")
        self.proc.stdin.flush()

        tools = self.rpc("tools/list")["result"]["tools"]
        tool_names = {t["name"] for t in tools}
        self.assertEqual(
            tool_names,
            {"codex_spawn", "codex_message", "codex_review", "codex_wait", "codex_list", "codex_kill"},
        )

        # 1. Spawn and wait synchronously
        spawned, is_err = self.call_tool(
            "codex_spawn",
            {
                "prompt": "Implement feature X",
                "cwd": str(self.work_dir),
                "role": "Implementer",
                "sandbox": "read-only",
                "model": "gpt-5.4",
                "reasoning_effort": "high",
                "worktree": True,
                "wait_seconds": 10,
            },
        )
        self.assertFalse(is_err, spawned)
        self.assertEqual(spawned["status"], "completed")
        self.assertEqual(spawned["session_id"], "0199a213-81c0-7800-8aa1-bbab2a035a53")
        self.assertEqual(spawned["usage"]["output_tokens"], 35)
        self.assertIn("-s read-only", spawned["output"])
        self.assertIn("-m gpt-5.4", spawned["output"])
        self.assertIn("--worktree", spawned["output"])
        self.assertIn("Implement feature X", spawned["output"])

        # 2. Wait with include_events
        waited, is_err = self.call_tool(
            "codex_wait", {"task_id": spawned["task_id"], "timeout_seconds": 0, "include_events": True}
        )
        self.assertFalse(is_err)
        self.assertTrue(any(ev.get("type") == "command_execution" for ev in waited["events"]))

        # 3. Follow-up message via task_id -> codex exec resume <session_id>
        resumed, is_err = self.call_tool(
            "codex_message",
            {
                "task_id": spawned["task_id"],
                "prompt": "Now add a unit test",
                "wait_seconds": 10,
            },
        )
        self.assertFalse(is_err, resumed)
        self.assertEqual(resumed["status"], "completed")
        self.assertEqual(resumed["mode"], "resume")
        self.assertEqual(resumed["session_id"], spawned["session_id"])
        self.assertEqual(resumed["parent_task_id"], spawned["task_id"])
        self.assertIn("Now add a unit test", resumed["output"])

        # 4. Dedicated code review
        reviewed, is_err = self.call_tool(
            "codex_review",
            {"cwd": str(self.work_dir), "uncommitted": True, "wait_seconds": 10},
        )
        self.assertFalse(is_err, reviewed)
        self.assertEqual(reviewed["status"], "completed")
        self.assertEqual(reviewed["mode"], "review")
        self.assertIn("--uncommitted", reviewed["output"])

        # 5. Async background worker + codex_kill
        bg, is_err = self.call_tool(
            "codex_spawn",
            {"prompt": "SLEEP_LONG", "cwd": str(self.work_dir), "wait_seconds": 0},
        )
        self.assertFalse(is_err)
        self.assertEqual(bg["status"], "running")

        killed, is_err = self.call_tool("codex_kill", {"task_id": bg["task_id"]})
        self.assertFalse(is_err)
        self.assertEqual(killed["status"], "killed")

        # 6. Non-zero exit surfaces error explicitly
        failed, is_err = self.call_tool(
            "codex_spawn",
            {"prompt": "FAIL_HARD", "cwd": str(self.work_dir), "wait_seconds": 10},
        )
        self.assertFalse(is_err)
        self.assertEqual(failed["status"], "failed")
        self.assertEqual(failed["exit_code"], 2)
        self.assertIn("simulated codex auth error", failed["error"])

        # 7. Validation errors return isError=True cleanly
        bad, is_err = self.call_tool("codex_spawn", {"prompt": "hi", "sandbox": "bogus"})
        self.assertTrue(is_err)
        self.assertIn("sandbox", bad["error"])

        # 8. List tasks shows all launched workers
        listed, is_err = self.call_tool("codex_list", {})
        self.assertFalse(is_err)
        self.assertEqual(listed["count"], 5)


if __name__ == "__main__":
    unittest.main()
