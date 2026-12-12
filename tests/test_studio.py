"""Regression checks for the task ledger and repository skill catalog."""
from copy import deepcopy
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from validate_studio import GATES, ROOT, check_board, check_routes, local_links, repository, skill_description


def card(number, status, path, dependencies=()):
    return {
        "id": f"OMG-QA-{number:03}",
        "title": f"Fixture {number}",
        "team": "QA",
        "owner": "test-engineer",
        "input": "Temporary synthetic inputs",
        "output": "Test artifacts",
        "acceptance": ["Known fixture matches expected result"],
        "status": status,
        "paths": [path],
        "depends": list(dependencies),
        "branch": f"codex/studio-fixture-{number}",
    }


def completed():
    task = card(1, "Completed", "engine/world")
    task["candidate"] = "a" * 40
    task["implementer"] = "fixture-worker"
    task["gate"] = {name: {"result": "passed", "evidence": "fixture observation"}
                    for name in GATES}
    task["gate"]["test"]["by"] = "fixture-tester"
    task["gate"]["review"]["by"] = "fixture-reviewer"
    task["gate"]["performance"]["result"] = "not-applicable"
    return task


class StudioBoardTests(unittest.TestCase):
    def check(self, *cards):
        check_board(cards, {"test-engineer"})

    def test_ready_after_predecessor_completed(self):
        first = completed()
        self.check(first, card(2, "Ready", "engine/world", [first["id"]]))

    def test_backlog_allowed_but_active_incomplete_dependency_rejected(self):
        first = card(1, "Backlog", "engine/world")
        blocked = card(2, "Backlog", "engine/scene", [first["id"]])
        self.check(first, blocked)
        blocked["status"] = "In Progress"
        with self.assertRaisesRegex(ValueError, "incomplete dependency"):
            self.check(first, blocked)

    def test_unknown_dependency_and_cycle_fail(self):
        first = card(1, "Backlog", "engine/world", ["OMG-QA-002"])
        with self.assertRaisesRegex(ValueError, "missing dependency"):
            self.check(first)
        second = card(2, "Backlog", "engine/scene", [first["id"]])
        with self.assertRaisesRegex(ValueError, "dependency cycle"):
            self.check(first, second)

    def test_parallel_path_conflict_requires_handoff(self):
        first = card(1, "In Progress", "engine/world")
        second = card(2, "Review", "engine/scene")
        second["candidate"] = "b" * 40
        self.check(first, second)
        second["paths"] = ["engine/world/coordinates.hpp"]
        with self.assertRaisesRegex(ValueError, "write overlap"):
            self.check(first, second)
        first["status"] = "Backlog"
        self.check(first, second)

    def test_write_claim_cannot_escape_repository(self):
        with self.assertRaisesRegex(ValueError, "invalid repository write path"):
            self.check(card(1, "In Progress", "engine/../../unknown"))

    def test_completion_rejects_missing_failed_and_self_signed_evidence(self):
        valid = completed()
        for gate, changes, expected in (
            ("static", None, "requires all six gates"),
            ("performance", {"result": "unverified"}, "evidence for performance"),
            ("test", {"result": "not-applicable"}, "evidence for test"),
            ("review", {"by": valid["implementer"]}, "require distinct actors"),
            ("test", {"by": valid["implementer"].upper() + " "}, "require distinct actors"),
        ):
            with self.subTest(gate=gate):
                task = deepcopy(valid)
                if changes is None:
                    del task["gate"][gate]
                else:
                    task["gate"][gate].update(changes)
                with self.assertRaisesRegex(ValueError, expected):
                    self.check(task)

    def test_review_cannot_claim_a_moving_branch_as_candidate(self):
        task = card(1, "Review", "engine/world")
        for candidate in ("", task["branch"]):
            task["candidate"] = candidate
            with self.assertRaisesRegex(ValueError, "candidate needs a full"):
                self.check(task)
        task["candidate"] = "b" * 40
        self.check(task)

    def test_blocked_task_requires_reason(self):
        blocked = card(1, "Blocked", "engine/world")
        with self.assertRaisesRegex(ValueError, "missing blocker"):
            self.check(blocked)
        blocked["blocker"] = "Unlock after simulator fixture arrives."
        self.check(blocked)


class StudioCatalogTests(unittest.TestCase):
    def test_repository_catalog_and_task_ledger(self):
        skills, roles, _, _ = repository(ROOT)
        self.assertIn("omg-skill-router", skills)
        self.assertIn("independent-code-reviewer", roles)

    def test_route_names_are_resolved_in_their_column(self):
        routes = ("| 触发条件 | 主角色 | 首读技能 | 按条件加入 |\n| --- | --- | --- | --- |\n"
                  "| test | `qa-owner` | `test-kit` | `test-kit` or `qa-owner` |\n")
        def validate(table):
            check_routes(table, {"test-kit"}, {"qa-owner"})
        validate(routes)
        example = "media | `qa-owner` | `video-kit` | none"
        validate(routes + "\n```md\n" + example + "\n```")
        with self.assertRaisesRegex(ValueError, "omitted"):
            check_routes(routes + "\n```md\n" + example + "\n```",
                         {"test-kit", "video-kit"}, {"qa-owner"})
        validate(routes + "duplicate | `qa-owner` | `test-kit` | none\n")
        for change, reason in (
            (routes + "duplicate | `obsolete-owner` | `test-kit` | none |", "unknown route role"),
            (routes.replace("| --- |", "| bad |", 1), "invalid route table"),
            (routes.replace("`qa-owner`", "`test-kit`", 1), "unknown route role"),
            (routes.replace("`test-kit`", "`qa-owner`", 1), "unknown route skill"),
            (routes.replace("or `qa-owner`", "or `old-name`"), "optional reference"),
            (routes.replace("`qa-owner`", "old-name", 1), "unmarked"),
            (routes.replace("`test-kit`", "test-kit`", 1), "unpaired"),
            (routes.replace("`test-kit`", "see prose", 1) + "`test-kit`", "omitted"),
        ):
            with self.subTest(table=change), self.assertRaisesRegex(ValueError, reason):
                validate(change)

    def test_commands_and_code_formatted_link_labels(self):
        with TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            page = root / "SKILL.md"
            page.write_text("`ctest -R 'a[.](b|c)'` [`Example`](source.cpp)", encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "source.cpp"):
                local_links(root, page)
            (root / "source.cpp").touch()
            local_links(root, page)

    def test_wrong_skill_name_rejected(self):
        with TemporaryDirectory() as temporary:
            path = Path(temporary) / "SKILL.md"
            path.write_text("---\nname: wrong-name\ndescription: temporary\n---\n", encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "mismatched skill name"):
                skill_description(path)


if __name__ == "__main__":
    unittest.main()
