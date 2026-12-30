"""M-UX-40 (#568) tests for tasks_cli: piped JSON parity, TTY tables, show, and wait."""

from __future__ import annotations

import contextlib
import io
import json
import os
import tempfile
import threading
import time
import unittest
from pathlib import Path
from unittest.mock import patch

from src.dashboard.overseer import tasks
from src.main import main


class _FakeTty(io.StringIO):
    def __init__(self, tty: bool) -> None:
        super().__init__()
        self._tty = tty

    def isatty(self) -> bool:
        return self._tty


class TasksCliMux40Tests(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self._tmp.cleanup)
        base = Path(self._tmp.name)
        env = patch.dict(
            os.environ,
            {
                "ROGUE_PLAY_DATA": str(base / "data"),
                "ROGUE_PLAY_HOT": str(base / "hot"),
            },
        )
        env.start()
        self.addCleanup(env.stop)

    def _run(self, argv: list[str], *, tty: bool = False) -> tuple[int, str, str]:
        out = _FakeTty(tty)
        err = io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            code = main(argv)
        return code, out.getvalue(), err.getvalue()

    def test_piped_list_and_show_emit_byte_for_byte_json(self) -> None:
        created = tasks.create(
            "Review Verdigris batch",
            "Five combat stills",
            where="Review / concepts / mob-1",
            created_by="codex",
            items=["art-lab:game/art/concepts/mob-1/a.png"],
        )
        expected_list = json.dumps(tasks.list_tasks(), ensure_ascii=False, indent=2) + "\n"
        code, stdout, _ = self._run(["task", "list"], tty=False)
        self.assertEqual(code, 0)
        self.assertEqual(stdout, expected_list)

        # --json on a TTY matches piped JSON byte for byte.
        code_tty_json, stdout_tty_json, _ = self._run(["task", "list", "--json"], tty=True)
        self.assertEqual(code_tty_json, 0)
        self.assertEqual(stdout_tty_json, expected_list)

        expected_show = json.dumps(tasks.get_task(created["id"]), ensure_ascii=False, indent=2) + "\n"
        code_show, stdout_show, _ = self._run(["task", "show", created["id"]], tty=False)
        self.assertEqual(code_show, 0)
        self.assertEqual(stdout_show, expected_show)

        code_show_json, stdout_show_json, _ = self._run(
            ["task", "show", created["id"], "--json"], tty=True
        )
        self.assertEqual(code_show_json, 0)
        self.assertEqual(stdout_show_json, expected_show)

    def test_tty_and_table_flag_render_human_tables(self) -> None:
        created = tasks.create("Check clips", "Watch take", created_by="gemini-3")

        code_tty, out_tty, _ = self._run(["task", "list"], tty=True)
        self.assertEqual(code_tty, 0)
        self.assertIn("STATUS", out_tty)
        self.assertIn("Check clips", out_tty)
        self.assertIn(created["id"], out_tty)

        code_flag, out_flag, _ = self._run(["task", "list", "--table"], tty=False)
        self.assertEqual(code_flag, 0)
        self.assertEqual(out_flag, out_tty)

        code_show_tty, out_show_tty, _ = self._run(["task", "show", created["id"]], tty=True)
        self.assertEqual(code_show_tty, 0)
        self.assertIn("STATUS", out_show_tty)
        self.assertIn("TITLE", out_show_tty)
        self.assertIn("Check clips", out_show_tty)
        self.assertIn("HISTORY", out_show_tty)

        code_show_flag, out_show_flag, _ = self._run(
            ["task", "show", created["id"], "--table"], tty=False
        )
        self.assertEqual(code_show_flag, 0)
        self.assertEqual(out_show_flag, out_show_tty)

    def test_show_missing_task_returns_error(self) -> None:
        code, _, err = self._run(["task", "show", "nonexistent-id"], tty=False)
        self.assertEqual(code, 1)
        self.assertIn("unknown task", err)

    def test_wait_returns_on_done_and_distinguishes_rejection_and_timeout(self) -> None:
        done_task = tasks.create("Approve me", "Ready", created_by="gemini-3")
        def _mark_done() -> None:
            time.sleep(0.05)
            tasks.update(done_task["id"], status="done", note="looks good")

        t = threading.Thread(target=_mark_done)
        t.start()
        code, out, _ = self._run(
            ["task", "wait", done_task["id"], "--timeout", "2.0", "--interval", "0.02"],
            tty=False,
        )
        t.join()
        self.assertEqual(code, 0)
        parsed = json.loads(out)
        self.assertEqual(parsed["status"], "done")

        rej_task = tasks.create("Reject me", "Fix hands", created_by="gemini-3")
        tasks.update(rej_task["id"], status="rejected", note="left hand")
        code_rej, out_rej, _ = self._run(
            ["task", "wait", rej_task["id"], "--table"], tty=False
        )
        self.assertEqual(code_rej, 2)
        self.assertIn("rejected", out_rej)
        self.assertIn("left hand", out_rej)

        wait_task = tasks.create("Still open", "Pending", created_by="gemini-3")
        code_to, out_to, err_to = self._run(
            ["task", "wait", wait_task["id"], "--timeout", "0.05", "--interval", "0.02"],
            tty=False,
        )
        self.assertEqual(code_to, 124)
        self.assertEqual(out_to, "")
        self.assertIn("timed out", err_to)

        code_missing, _, err_missing = self._run(
            ["task", "wait", "missing-id", "--timeout", "0.5"], tty=False
        )
        self.assertEqual(code_missing, 1)
        self.assertIn("unknown task", err_missing)
