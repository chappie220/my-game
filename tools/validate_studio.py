#!/usr/bin/env python3
"""Validate project-local OMG Studio definitions and optionally query Codex."""
import argparse
import json
from pathlib import Path, PurePosixPath
import queue
import re
import subprocess
import sys
from threading import Thread
import tomllib
from urllib.parse import unquote, urlsplit

ROOT = Path(__file__).resolve().parents[1]
SLUG = re.compile(r"[a-z0-9]+(?:-[a-z0-9]+)*")
LINK = re.compile(r"\]\(([^()\s]+)\)")
STATES = ("Backlog", "Ready", "In Progress", "Review", "Blocked", "Completed")
GATES = ("build", "test", "static", "interface", "review", "performance")
ARRANGEMENT = ".agent-team/ORGANIZATION.md"


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def read_toml(path):
    return tomllib.loads(path.read_text(encoding="utf-8"))


def skill_description(path):
    lines = path.read_text(encoding="utf-8").splitlines()
    require(lines[:1] == ["---"] and "---" in lines[1:], f"{path}: missing frontmatter")
    delimiter = lines.index("---", 1)
    fields = {}
    for line in lines[1:delimiter]:
        key, separator, value = line.partition(": ")
        require(separator and key in {"name", "description"} and key not in fields,
                f"{path}: unsupported or duplicate metadata field {line!r}")
        fields[key] = value.strip()
    name = fields.get("name", "")
    description = fields.get("description", "")
    if description.startswith(('"', "'")):
        require(description[-1:] == description[0], f"{path}: unclosed description")
        description = description[1:-1]
    else:
        require(": " not in description and " #" not in description,
                f"{path}: quote YAML punctuation in description")
    require(SLUG.fullmatch(name) and len(name) <= 64 and name == path.parent.name,
            f"{path}: invalid or mismatched skill name")
    require(0 < len(description) <= 1024, f"{path}: description must be 1–1024 characters")
    body = "\n".join(lines[delimiter + 1:])
    for required in (r"适用|使用场景", r"流程|工作方法", r"验收", r"常见错误|易错", r"参考"):
        require(re.search(required, body), f"{path}: missing expected coverage {required}")
    return description


def local_links(root, path):
    # A CTest pattern such as `runtime[.](a|b)` in an inline code span is
    # not a link. Keep the brackets around code-formatted link labels.
    prose = re.sub(r"`[^`\n]+`", "", path.read_text(encoding="utf-8"))
    for reference in LINK.findall(prose):
        url = urlsplit(reference)
        if url.scheme or not url.path:
            continue
        target = (path.parent / unquote(url.path)).resolve()
        require(target.is_relative_to(root) and target.exists(),
                f"{path.relative_to(root)}: missing or external local target {reference}")


def path_claim(value):
    path = PurePosixPath(value)
    require(path.parts and not path.is_absolute() and ".." not in path.parts
            and not any(part in (".git", "build") for part in path.parts)
            and str(path) == value, f"invalid repository write path {value!r}")
    return path


def evidence(card):
    task_id = card["id"]
    entries = card.get("gate", {})
    require(set(entries) == set(GATES), f"{task_id}: Completed requires all six gates")
    for name, result in entries.items():
        must_pass = name in {"test", "review"}
        allowed = {"passed"} if must_pass else {"passed", "not-applicable"}
        require(isinstance(result, dict) and result.get("result") in allowed
                and isinstance(result.get("evidence"), str) and result["evidence"].strip(),
                f"{task_id}: missing passing or scoped evidence for {name}")
    signers = [card.get("implementer"), entries["test"].get("by"), entries["review"].get("by")]
    require(all(isinstance(signer, str) and signer.strip() for signer in signers)
            and len({signer.strip().casefold() for signer in signers}) == len(signers),
            f"{task_id}: implementation, independent test and review require distinct actors")


def check_board(cards, roles):
    index = {}
    claims = []
    for card in cards:
        task_id = card.get("id", "")
        require(re.fullmatch(r"OMG-[A-Z]+-[0-9]{3}", task_id) and task_id not in index,
                f"invalid or duplicate task ID {task_id!r}")
        index[task_id] = card
        for key in ("title", "team", "owner", "input", "output", "status"):
            require(isinstance(card.get(key), str) and card[key].strip(),
                    f"{task_id}: missing {key}")
        require(card["owner"] in roles, f"{task_id}: unknown owner {card['owner']}")
        require(card["status"] in STATES, f"{task_id}: invalid state {card['status']}")
        for key in ("acceptance", "depends", "paths"):
            require(isinstance(card.get(key), list)
                    and all(isinstance(value, str) and value.strip() for value in card[key]),
                    f"{task_id}: invalid {key}")
        require(card["acceptance"] and card["paths"], f"{task_id}: empty acceptance or ownership")
        paths = [path_claim(path) for path in card["paths"]]
        if card["status"] in {"In Progress", "Review"}:
            require(isinstance(card.get("branch"), str) and card["branch"].strip(),
                    f"{task_id}: active task needs a branch")
            for path in paths:
                conflicts = [other_id for other_id, previous in claims if other_id != task_id
                             and (path.is_relative_to(previous) or previous.is_relative_to(path))]
                require(not conflicts, f"{task_id}: write overlap at {path} with {conflicts}")
                claims.append((task_id, path))
        if card["status"] == "Blocked":
            require(isinstance(card.get("blocker"), str) and card["blocker"].strip(),
                    f"{task_id}: missing blocker or unblock condition")
        if card["status"] in {"Review", "Completed"}:
            candidate = card.get("candidate", "")
            require(isinstance(candidate, str)
                    and re.fullmatch(r"[0-9a-f]{40}|[0-9a-f]{64}", candidate),
                    f"{task_id}: candidate needs a full Git SHA or snapshot digest")
        if card["status"] == "Completed":
            evidence(card)

    visited = set()

    def visit(task_id, active):
        require(task_id not in active, f"dependency cycle at {task_id}")
        if task_id in visited:
            return
        for dep in index[task_id]["depends"]:
            require(dep in index, f"{task_id}: missing dependency {dep}")
            visit(dep, active | {task_id})
            if index[task_id]["status"] in {"Ready", "In Progress", "Review", "Completed"}:
                require(index[dep]["status"] == "Completed", f"{task_id}: incomplete dependency {dep}")
        visited.add(task_id)

    for task_id in index:
        visit(task_id, set())


def check_routes(markdown, skills, roles):
    """Only the primary skill column counts as coverage, never examples or prose."""
    # Read the contiguous routing table only. Its outside pipes are optional.
    rows, fence = [], ""
    for line in markdown.splitlines():
        line = line.strip()
        if fence:
            if line.startswith(fence) and not line[len(fence):].strip(fence[0]):
                fence = ""
            continue
        if rows and "|" not in line:
            break
        if marker := re.match(r"^(`{3,}|~{3,})", line):
            fence = marker[0]
            continue
        cells = [cell.strip() for cell in line.removeprefix("|").removesuffix("|").split("|")]
        if rows or cells == ["触发条件", "主角色", "首读技能", "按条件加入"]:
            rows.append(cells)
    require(len(rows) > 2 and len(rows[1]) == 4
            and all(re.fullmatch(r":?-{3,}:?", cell.strip()) for cell in rows[1]),
            "missing or invalid route table")
    primary = set()
    for row in rows[2:]:
        require(len(row) == 4 and all(cell.strip() for cell in row), "invalid route row")
        for column, catalog, label in ((1, roles, "role"), (2, skills, "skill"),
                                       (3, roles | skills, "optional reference")):
            # Plain descriptions are valid for tasks without a dedicated skill.
            cell = row[column]
            names = set(re.findall(r"`([^`]+)`", cell))
            require(cell.count("`") == 2 * len(re.findall(r"`[^`]+`", cell)),
                    f"unpaired route marker: {cell}")
            for name in sorted(names):
                require(name in catalog, f"unknown route {label}: {name}")
            plain = re.sub(r"`[^`]+`", "", cell)
            require(not re.search(r"[a-z0-9]+(?:-[a-z0-9]+)+", plain),
                    f"unmarked route identifier: {cell}")
            if column == 2:
                primary.update(names)
    missing = skills - {"omg-skill-router"} - primary
    require(not missing, f"skill omitted from routing table: {sorted(missing)}")


def repository(root):
    skills = {}
    skill_root = root / ".agents/skills"
    for directory in sorted(path for path in skill_root.iterdir() if path.is_dir()):
        path = directory / "SKILL.md"
        skills[path.parent.name] = skill_description(path)
    require("omg-skill-router" in skills, "missing OMG skill router")

    organization = (root / ARRANGEMENT).read_text(encoding="utf-8")
    roles = set()
    for path in sorted((root / ".codex/agents").glob("*.toml")):
        attributes = read_toml(path)
        require(set(attributes) == {"name", "description", "developer_instructions"}
                and all(isinstance(v, str) and v.strip() for v in attributes.values())
                and SLUG.fullmatch(path.stem) and attributes["name"] == path.stem,
                f"{path}: invalid standalone agent definition")
        roles.add(path.stem)
    documented_roles = set(re.findall(r"\.codex/agents/([a-z0-9-]+)\.toml", organization))
    require(roles == documented_roles and "studio-cto" in roles,
            "organization table and agent roles differ")
    routes = (skill_root / "omg-skill-router/references/routes.md").read_text(encoding="utf-8")
    check_routes(routes, set(skills), roles)

    for directory in (skill_root, root / ".agent-team", root / "docs/studio"):
        for path in sorted(directory.rglob("*.md")):
            local_links(root, path)

    config = read_toml(root / ".codex/config.toml")
    limit = config["agents"]["max_concurrent_threads_per_session"]
    require(type(limit) is int and limit > 0, "invalid subagent concurrency cap")
    cards = read_toml(root / ".agent-team/tasks.toml")["task"]
    require(isinstance(cards, list) and cards, "missing task cards")
    check_board(cards, roles)
    return skills, roles, limit, cards


def codex_discovery(root, skills, limit):
    args = ["codex", "app-server", "--strict-config", "--listen", "stdio://"]
    with subprocess.Popen(args, cwd=root, text=True, encoding="utf-8",
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE) as server:
        replies = queue.Queue()

        def read_stdout():
            try:
                for line in server.stdout:
                    replies.put(json.loads(line))
            except (OSError, ValueError) as error:
                replies.put(error)
            finally:
                replies.put(None)

        reader = Thread(target=read_stdout, daemon=True)
        reader.start()

        def send(method, request_id=None, params=None):
            request = {"method": method}
            if request_id is not None:
                request.update(id=request_id, params=params)
            server.stdin.write(json.dumps(request) + "\n")
            server.stdin.flush()

        def receive(request_id):
            for _ in range(200):
                try:
                    reply = replies.get(timeout=10)
                except queue.Empty as error:
                    raise ValueError(f"Codex app-server timed out for request {request_id}") from error
                require(isinstance(reply, dict), "Codex app-server closed or returned malformed output")
                if reply.get("id") == request_id:
                    require("result" in reply, f"Codex rejected request {request_id}: {reply.get('error')}")
                    return reply["result"]
            raise ValueError(f"Codex app-server returned too many unrelated events for request {request_id}")

        try:
            send("initialize", 1, {"clientInfo": {"name": "omg-studio", "version": "1.0.0"}})
            receive(1)
            send("initialized")
            send("skills/list", 2, {"cwds": [str(root)], "forceReload": True})
            data = receive(2)["data"]
            require(len(data) == 1, "wrong number of skill catalogs returned by Codex")
            catalog = data[0]
            require(not catalog["errors"], f"Codex skill discovery errors: {catalog['errors']}")
            known = {item["name"]: item for item in catalog["skills"]
                     if Path(item.get("path", "")).is_relative_to(root / ".agents/skills")}
            require(known.keys() == skills.keys(),
                    f"Codex project catalog differs: {sorted(known.keys() ^ skills.keys())}")
            for name, description in skills.items():
                item = known[name]
                require(item.get("enabled") and item.get("description") == description,
                        f"Codex skill {name}: disabled or description mismatch")
            send("config/read", 3, {"cwd": str(root), "includeLayers": False})
            active = (receive(3)["config"]["agents"] or {}).get("max_concurrent_threads_per_session")
            require(active == limit, f"Codex effective agent cap is {active}, expected {limit}")
        finally:
            server.terminate()
            try:
                server.wait(timeout=3)
            except subprocess.TimeoutExpired:
                server.kill()
                server.wait()
            reader.join(timeout=1)
    print(f"Codex app-server discovered {len(known)} enabled project skills and read cap {active}.")


def codex_role_catalog(root, roles):
    command = ["codex", "debug", "prompt-input", "--enable", "multi_agent_v2",
               "OMG Studio local role schema probe"]
    output = subprocess.run(command, cwd=root, check=True, capture_output=True,
                            encoding="utf-8", timeout=20)
    items = json.loads(output.stdout)
    catalog = next((tool["parameters"]["properties"].get("agent_type")
                    for item in items if item.get("type") == "additional_tools"
                    for namespace in item["tools"] if namespace.get("name") == "collaboration"
                    for tool in namespace["tools"] if tool.get("name") == "spawn_agent"), None)
    require(catalog, "this Codex CLI did not expose a native role selector with multi_agent_v2")
    available = set(re.findall(r"^([a-z0-9-]+): \{", catalog["description"], re.MULTILINE))
    require(roles <= available, f"Codex did not advertise roles: {sorted(roles - available)}")
    print(f"Codex CLI advertised all {len(roles)} project roles with multi_agent_v2.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--codex", action="store_true", help="also query the local Codex app-server")
    parser.add_argument("--codex-roles", action="store_true",
                        help="probe the local CLI native role selector with multi_agent_v2")
    parser.add_argument("--board", action="store_true", help="display the checked task board")
    options = parser.parse_args()
    try:
        skills, roles, limit, cards = repository(ROOT)
        print(f"Studio: {len(skills)} skills, {len(roles)} roles, {len(cards)} tasks, cap {limit}.")
        if options.board:
            for status in STATES:
                rows = [card for card in cards if card["status"] == status]
                print(f"\n{status} ({len(rows)})")
                for card in rows:
                    print(f"  {card['id']} [{card['owner']}] {card['title']}")
        if options.codex:
            codex_discovery(ROOT, skills, limit)
        if options.codex_roles:
            codex_role_catalog(ROOT, roles)
    except (OSError, ValueError, KeyError, TypeError, subprocess.SubprocessError) as error:
        print(f"Studio validation failed: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
