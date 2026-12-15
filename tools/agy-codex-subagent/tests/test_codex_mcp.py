#!/usr/bin/env python3
"""End-to-end MCP stdio & FIFO reactive-wakeup tests for codex_mcp_server.py."""

from __future__ import annotations

import json
import os
from pathlib import Path
import shlex
import stat
import subprocess
import tempfile
import time
import unittest

PLUGIN_ROOT = Path(__file__).resolve().parents[1]

FAKE_CODEX = r"""#!/usr/bin/env python3
import json
import os
from pathlib import Path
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

thread_id = "0199a213-81c0-7800-8aa1-bbab2a035a53"
if "SLEEP_SHORT_AND_IMAGE" in prompt:
    thread_id = "0199a213-fifo-0002"
    time.sleep(0.35)
    img = Path(os.getcwd()) / "rendered_face.png"
    img.write_bytes(b"\x89PNG\r\n\x1a\nfake-png-payload")

if "FAIL_HARD" in prompt:
    print("simulated codex auth error", file=sys.stderr, flush=True)
    sys.exit(2)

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
                "command": "secret_internal_bash_command --never-leak",
                "exit_code": 0,
                "status": "completed",
            },
        }
    ),
    flush=True,
)
reply = f"mode={mode} prompt={prompt}"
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
            "usage": {"input_tokens": 120, "output_tokens": 35},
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
        self.fifo_dir = self.tmp_path / "fifos"
        self.work_dir = self.tmp_path / "workspace"
        self.work_dir.mkdir()

        env = os.environ.copy()
        env["CODEX_BIN"] = str(self.fake_codex)
        env["PLUGIN_DATA"] = str(self.data_dir)
        env["CODEX_FIFO_DIR"] = str(self.fifo_dir)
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

    def assert_clean_schema(self, payload: dict) -> None:
        for forbidden in ("last_event", "events", "logs", "usage", "stderr_tail"):
            self.assertNotIn(forbidden, payload)
        self.assertNotIn("secret_internal_bash_command", json.dumps(payload))

    def test_fifo_reactive_wait_images_and_output_only_schema(self) -> None:
        init = self.rpc("initialize", {"protocolVersion": "2025-03-26"})
        self.assertEqual(init["result"]["serverInfo"]["name"], "codex-subagent")
        self.assertEqual(init["result"]["serverInfo"]["version"], "1.1.0")

        # 1. Async spawn -> blocks via FIFO `cat <fifo>` -> receives ONLY final output & modified image
        launched, is_err = self.call_tool(
            "codex_spawn",
            {
                "prompt": "SLEEP_SHORT_AND_IMAGE",
                "cwd": str(self.work_dir),
                "role": "Renderer",
                "wait_seconds": 0,
            },
        )
        self.assertFalse(is_err, launched)
        self.assertEqual(launched["status"], "running")
        self.assertIn("wait_command", launched)
        self.assert_clean_schema(launched)

        wait_cmd = shlex.split(launched["wait_command"])
        t0 = time.monotonic()
        done = subprocess.run(wait_cmd, capture_output=True, text=True, timeout=10, check=True)
        elapsed = time.monotonic() - t0
        self.assertGreaterEqual(elapsed, 0.2)

        result = json.loads(done.stdout)
        self.assertEqual(result["status"], "completed")
        self.assertEqual(result["session_id"], "0199a213-fifo-0002")
        self.assertIn("SLEEP_SHORT_AND_IMAGE", result["output"])
        expected_img = str((self.work_dir / "rendered_face.png").resolve())
        self.assertIn(expected_img, result["images"])
        self.assert_clean_schema(result)

        # 2. Follow-up via codex_message (sync wait) keeps session_id & clean schema
        resumed, is_err = self.call_tool(
            "codex_message",
            {"task_id": launched["task_id"], "prompt": "Polish lighting", "wait_seconds": 10},
        )
        self.assertFalse(is_err, resumed)
        self.assertEqual(resumed["status"], "completed")
        self.assertEqual(resumed["mode"], "resume")
        self.assertEqual(resumed["session_id"], "0199a213-fifo-0002")
        self.assertEqual(resumed["parent_task_id"], launched["task_id"])
        self.assert_clean_schema(resumed)

        # 3. Review works cleanly
        reviewed, is_err = self.call_tool(
            "codex_review",
            {"cwd": str(self.work_dir), "uncommitted": True, "wait_seconds": 10},
        )
        self.assertFalse(is_err, reviewed)
        self.assertEqual(reviewed["status"], "completed")
        self.assertEqual(reviewed["mode"], "review")
        self.assert_clean_schema(reviewed)

        # 4. Kill unblocks an active FIFO reader immediately
        bg, is_err = self.call_tool(
            "codex_spawn",
            {"prompt": "SLEEP_LONG", "cwd": str(self.work_dir), "wait_seconds": 0},
        )
        self.assertFalse(is_err)
        self.assertEqual(bg["status"], "running")
        cat_proc = subprocess.Popen(
            shlex.split(bg["wait_command"]),
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
        )
        try:
            time.sleep(0.1)
            killed, is_err = self.call_tool("codex_kill", {"task_id": bg["task_id"]})
            self.assertFalse(is_err)
            self.assertEqual(killed["status"], "killed")
            out, _ = cat_proc.communicate(timeout=10)
            self.assertEqual(cat_proc.returncode, 0)
            fifo_killed = json.loads(out)
            self.assertEqual(fifo_killed["status"], "killed")
            self.assert_clean_schema(fifo_killed)
        finally:
            if cat_proc.poll() is None:
                cat_proc.kill()
                cat_proc.wait(timeout=5)

        # 5. Failure surfaces explicit error & clean schema
        failed, is_err = self.call_tool(
            "codex_spawn",
            {"prompt": "FAIL_HARD", "cwd": str(self.work_dir), "wait_seconds": 10},
        )
        self.assertFalse(is_err)
        self.assertEqual(failed["status"], "failed")
        self.assertEqual(failed["exit_code"], 2)
        self.assertIn("simulated codex auth error", failed["error"])
        self.assert_clean_schema(failed)

        # 6. Validation errors return isError=True
        bad, is_err = self.call_tool("codex_spawn", {"prompt": "hi", "sandbox": "bogus"})
        self.assertTrue(is_err)
        self.assertIn("sandbox", bad["error"])

        # 7. List tasks returns clean snapshots
        listed, is_err = self.call_tool("codex_list", {})
        self.assertFalse(is_err)
        self.assertEqual(listed["count"], 5)
        for item in listed["tasks"]:
            self.assert_clean_schema(item)


if __name__ == "__main__":
    unittest.main()
