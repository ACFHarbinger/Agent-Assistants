"""Request-path, retry, role, capture-id and Host gates on the control server."""

from __future__ import annotations

import unittest
from unittest import mock

from support import ServerCase, TempHome

from src.agents.harness.capture.claude import latest_transcript_path
from src.agents.harness.capture.context import resolve_capture_session_id
from src.agents.harness.capture.files import require_segment
from src.agents.routes import tasks as task_routes
from src.agents.store import open_hub, tasks
from src.agents.store.errors import StoreError
from src.agents.store.tasks_steps import parse_step
from src.agents.store.wakes import set_wake_policy
from src.server import accounts
from src.shared.errors import JobError
from test_capture_fakes import offline_capture, register_harness_session, temp_dir


def step(agent: str, **extra) -> dict:
    return parse_step({"agent": agent, "instruction": "do it", **extra})


class PathAndHostGateTest(ServerCase):
    def setUp(self) -> None:
        super().setUp()
        self.start()

    def test_encoded_dot_dot_is_not_found(self) -> None:
        for path in ("/%2e%2e/health", "/ca/%2e%2e/tasks", "/.%2e/health", "/%2e./health",
                     "/%2E%2E/health", "/%252e%252e/health", "/ca/tasks/%2e%2e"):
            with self.subTest(path=path):
                status, _, body = self.call("GET", path)
                self.assertEqual((status, body), (404, {"error": "not found"}))

    def test_plain_dot_dot_is_still_not_found(self) -> None:
        status, _, body = self.call("GET", "/../health")
        self.assertEqual((status, body), (404, {"error": "not found"}))

    def test_a_safe_path_still_answers(self) -> None:
        status, _, body = self.call("GET", "/health")
        self.assertEqual(status, 200)
        self.assertTrue(body["ok"])


class MissingAccountsAuthTest(ServerCase):
    def setUp(self) -> None:
        super().setUp()
        self.start()

    def test_no_authorization_is_local_overseer_until_bootstrap(self) -> None:
        self.assertFalse(accounts.accounts_initialized())
        status, _, body = self.call("GET", "/health")
        self.assertEqual(status, 200)
        self.assertEqual(body["session"]["account"], {"name": "local", "role": "overseer"})

    def test_presented_authorization_does_not_fall_through_to_overseer(self) -> None:
        self.assertFalse(accounts.accounts_initialized())
        status, _, body = self.call("GET", "/ca/tasks", token="not-a-real-token")
        self.assertEqual(status, 401)
        self.assertIn("error", body)
        status, _, body = self.call("GET", "/accounts", headers={"Authorization": "Bearer nope"})
        self.assertEqual(status, 401)


class RetryGateTest(TempHome):
    def setUp(self) -> None:
        super().setUp()
        with open_hub() as hub:
            set_wake_policy(hub, {"default_requires_human_gate": False, "allow_auto_wake": True})

    def test_retry_is_refused_while_approval_gates_are_open(self) -> None:
        with open_hub() as hub:
            set_wake_policy(hub, {"default_requires_human_gate": True, "allow_auto_wake": False})
            task = tasks.create_task(hub, "gated", None, [step("claude")], 4, True)
            waiting = tasks.advance_task(hub, task["id"], None, None)
            self.assertEqual(waiting["status"], "input_required")
            with self.assertRaises(StoreError) as refused:
                tasks.retry_task(hub, task["id"], None, None)
            self.assertIn("approval gates are still unresolved", str(refused.exception))
            self.assertEqual(tasks.get_task(hub, task["id"])["status"], "input_required")

    def test_failed_full_stage_retry_keeps_the_open_window(self) -> None:
        with open_hub() as hub:
            task = tasks.create_task(
                hub, "parallel", None,
                [step("claude", parallel_group="g", max_retries=2),
                 step("gemini", parallel_group="g", max_retries=2)],
                2, False,
            )
            running = tasks.advance_task(hub, task["id"], None, None)
            self.assertEqual(running["status"], "running")
            self.assertEqual(running["open_agents"], ["claude", "gemini"])
            before = (list(running["open_agents"]), list(running["pending_agents"]),
                      running["last_message_id"], dict(running["attempts"]))
            with mock.patch("src.agents.store.tasks_dispatch.activate_stage",
                            side_effect=StoreError("invalid", "dispatch failed")):
                with self.assertRaises(StoreError):
                    tasks.retry_task(hub, task["id"], None, None)
            after = tasks.get_task(hub, task["id"])
            self.assertEqual((after["open_agents"], after["pending_agents"], after["last_message_id"],
                              after["attempts"]), before)
            self.assertEqual(after["status"], "running")


class RetryRoleTest(ServerCase):
    def setUp(self) -> None:
        super().setUp()
        self.overseer = accounts.bootstrap_overseer("cross")
        self.partner = accounts.save_account("pat", "partner")["token"]
        self.start()

    def test_retry_route_is_overseer(self) -> None:
        row = next(r for r in task_routes.ROUTES if r.path == "/ca/tasks/retry")
        self.assertEqual(row.role, "overseer")

    def test_partner_cannot_retry(self) -> None:
        status, _, body = self.call("POST", "/ca/tasks/retry", {"id": "missing"}, token=self.partner)
        self.assertEqual((status, body), (403, {"error": "overseer role required"}))


class CaptureIdTest(TempHome):
    def test_require_segment_rejects_escapes(self) -> None:
        for bad in ("", "  ", ".", "..", "../x", "a/b", "a\\b", "%2e%2e", "%2e%2e/x", "foo\x00bar"):
            with self.subTest(bad=bad):
                with self.assertRaises(JobError) as refused:
                    require_segment(bad)
                self.assertEqual(refused.exception.status, 400)

    def test_require_segment_keeps_a_plain_id(self) -> None:
        self.assertEqual(require_segment(" sess-1 "), "sess-1")
        self.assertEqual(require_segment("managed-disk-1"), "managed-disk-1")

    def test_resolve_rejects_an_escaping_explicit_id(self) -> None:
        cx = offline_capture(temp_dir(self))
        with open_hub() as hub:
            register_harness_session(hub, "claude", "/abs/ws", "registered-1", None)
            with self.assertRaises(JobError):
                resolve_capture_session_id(hub, cx, "claude", "/abs/ws", "../outside")

    def test_claude_finder_does_not_join_an_escaping_id(self) -> None:
        root = temp_dir(self)
        with self.assertRaises(JobError):
            latest_transcript_path(str(root), "/abs/ws", "../../etc/passwd")


class WebStatusUrlTest(ServerCase):
    def setUp(self) -> None:
        super().setUp()
        self.overseer = accounts.bootstrap_overseer("cross")
        self.partner = accounts.save_account("pat", "partner")["token"]
        self.start()

    def test_partner_status_omits_the_launch_url(self) -> None:
        session = {"harness": "deepseek", "workspace": "/abs/repo",
                   "url": "http://127.0.0.1:9/launch-token", "port": 9, "pid": 1,
                   "detail": "DeepSeek web app on http://127.0.0.1:9"}
        query = "harness=deepseek&workspace=%2Fabs%2Frepo"
        with mock.patch("src.agents.harness.web_app.status", return_value=dict(session)):
            status, _, overseer_body = self.call("GET", f"/ca/harness/web/status?{query}",
                                                 token=self.overseer)
            self.assertEqual(status, 200)
            self.assertEqual(overseer_body["url"], session["url"])
            status, _, partner_body = self.call("GET", f"/ca/harness/web/status?{query}",
                                                token=self.partner)
            self.assertEqual(status, 200)
            self.assertNotIn("url", partner_body)
            self.assertEqual(partner_body["pid"], 1)
            self.assertEqual(partner_body["detail"], session["detail"])


if __name__ == "__main__":
    unittest.main()
