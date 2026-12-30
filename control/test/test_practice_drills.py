"""Practice drills check Cross's attempt and never rewrite a wrong answer."""

from __future__ import annotations

import os
import tempfile
import unittest

from src.dashboard.practice_drills import (
    check_attempt,
    get_drill,
    lean_available,
    list_drills,
    submit,
)
from src.shared.errors import JobError

_LEAN_OK = """induction n with
| zero => rfl
| succ n ih =>
  rw [Nat.add_succ, ih]
"""

_OPTIM_OK = """maximize 3*x + 2*y
x + y <= 4
x <= 2
x >= 0
y >= 0
claim: x=2 y=2 obj=10
"""

_OPTIM_WRONG = """maximize 3*x + 2*y
x + y <= 4
x <= 2
x >= 0
y >= 0
claim: x=0 y=0 obj=0
"""

_ROUTE_OK = "A C B D E"
_ROUTE_WRONG = "A B D E"


class PracticeDrillTests(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self._old = os.environ.get("ROGUE_PLAY_DATA")
        os.environ["ROGUE_PLAY_DATA"] = self._tmp.name

    def tearDown(self) -> None:
        if self._old is None:
            os.environ.pop("ROGUE_PLAY_DATA", None)
        else:
            os.environ["ROGUE_PLAY_DATA"] = self._old
        self._tmp.cleanup()

    def test_list_has_three_kinds_and_no_solution(self) -> None:
        payload = list_drills()
        kinds = {row["kind"] for row in payload["drills"]}
        self.assertEqual(kinds, {"lean", "optim", "routing"})
        blob = str(payload)
        self.assertNotIn("Nat.zero_add", blob)
        self.assertNotIn("induction n", blob)
        for row in payload["drills"]:
            self.assertNotIn("solution", row)
            self.assertNotIn("answer", row)
            self.assertTrue(row["prompt"])

    def test_get_unknown_is_404(self) -> None:
        with self.assertRaises(JobError) as raised:
            get_drill("no-such-drill")
        self.assertEqual(raised.exception.status, 404)

    def test_wrong_optim_is_not_rewritten(self) -> None:
        result = submit("optim-two-var", {"attempt": _OPTIM_WRONG})
        self.assertFalse(result["ok"])
        self.assertEqual(result["attempt"], _OPTIM_WRONG)
        self.assertFalse(result["rewritten"])
        self.assertNotEqual(result["attempt"].strip(), _OPTIM_OK.strip())
        saved = get_drill("optim-two-var")
        self.assertEqual(saved["last_attempt"], _OPTIM_WRONG)

    def test_correct_optim_is_accepted(self) -> None:
        result = submit("optim-two-var", {"attempt": _OPTIM_OK})
        self.assertTrue(result["ok"], result["detail"])
        self.assertEqual(result["attempt"], _OPTIM_OK)
        self.assertFalse(result["rewritten"])

    def test_wrong_route_is_not_rewritten(self) -> None:
        result = submit("routing-a-to-e", {"attempt": _ROUTE_WRONG})
        self.assertFalse(result["ok"])
        self.assertEqual(result["attempt"], _ROUTE_WRONG)
        self.assertFalse(result["rewritten"])
        self.assertNotIn("A C B D E", result["attempt"])

    def test_correct_route_is_accepted(self) -> None:
        result = submit("routing-a-to-e", {"attempt": _ROUTE_OK})
        self.assertTrue(result["ok"], result["detail"])
        self.assertEqual(result["attempt"], _ROUTE_OK)

    def test_wrong_lean_is_not_rewritten(self) -> None:
        wrong = "rfl"
        result = submit("lean-zero-add", {"attempt": wrong})
        self.assertEqual(result["attempt"], wrong)
        self.assertFalse(result["rewritten"])
        if lean_available():
            self.assertFalse(result["ok"])
            self.assertEqual(result["verdict"], "rejected")
        else:
            self.assertEqual(result["verdict"], "skipped")

    def test_correct_lean_is_accepted_when_lean_is_present(self) -> None:
        if not lean_available():
            self.skipTest("lean is not installed")
        result = submit("lean-zero-add", {"attempt": _LEAN_OK})
        self.assertTrue(result["ok"], result["detail"])
        self.assertEqual(result["attempt"], _LEAN_OK)

    def test_sorry_is_rejected_without_rewrite(self) -> None:
        attempt = "sorry"
        result = submit("lean-zero-add", {"attempt": attempt})
        self.assertFalse(result["ok"])
        self.assertEqual(result["attempt"], attempt)
        self.assertFalse(result["rewritten"])

    def test_check_attempt_does_not_mutate_input(self) -> None:
        drill = {
            "id": "routing-a-to-e",
            "kind": "routing",
            "graph": {
                "start": "A",
                "goal": "E",
                "edges": (
                    ("A", "B", 4),
                    ("A", "C", 2),
                    ("B", "C", 1),
                    ("B", "D", 5),
                    ("C", "D", 8),
                    ("C", "E", 10),
                    ("D", "E", 2),
                ),
            },
        }
        attempt = _ROUTE_WRONG
        check_attempt(drill, attempt)
        self.assertEqual(attempt, _ROUTE_WRONG)


if __name__ == "__main__":
    unittest.main()
