"""HTTP for ``/ca/reminders``."""

from __future__ import annotations

from datetime import UTC, datetime

from src.agents import reminders as engine
from src.agents import reminders_io
from src.agents.store import open_hub
from src.server import accounts

from support import ServerCase


def at(hour: int, minute: int) -> float:
    return datetime(2026, 3, 2, hour, minute, tzinfo=UTC).timestamp()


class ReminderRoutesTest(ServerCase):
    def setUp(self) -> None:
        super().setUp()
        self.overseer = accounts.bootstrap_overseer("cross")
        self.partner = accounts.save_account("pat", "partner")["token"]
        self.start()

    def test_partner_is_refused_on_writes(self) -> None:
        for method, path, body in (
            ("POST", "/ca/reminders/enabled", {"enabled": True}),
            ("POST", "/ca/reminders/intensity", {"intensity": "low"}),
            ("POST", "/ca/reminders", {"node_id": "n", "anchor": "start", "offset_min": 5}),
            ("DELETE", "/ca/reminders/x", None),
            ("POST", "/ca/reminders/autostart", {"enabled": True}),
            ("POST", "/ca/reminders/tick", {}),
        ):
            status, _, payload = self.call(method, path, body, token=self.partner)
            self.assertEqual(payload, {"error": "overseer role required"}, path)
            self.assertEqual(status, 403)

    def test_status_toggle_list_and_tick(self) -> None:
        status, _, payload = self.call("GET", "/ca/reminders/status", token=self.partner)
        self.assertEqual(status, 200)
        self.assertFalse(payload["enabled"])
        self.assertEqual(payload["intensity"], "normal")
        self.assertIsNone(payload["next"])

        status, _, payload = self.call(
            "POST", "/ca/reminders/enabled", {"enabled": True}, token=self.overseer
        )
        self.assertEqual(payload, {"enabled": True})
        status, _, payload = self.call(
            "POST", "/ca/reminders/intensity", {"intensity": "low"}, token=self.overseer
        )
        self.assertEqual(payload, {"intensity": "low"})

        status, _, payload = self.call(
            "POST",
            "/ca/reminders",
            {"node_id": "item-1", "anchor": "start", "offset_min": 15},
            token=self.overseer,
        )
        self.assertIn("id", payload)
        reminder_id = payload["id"]
        status, _, listed = self.call("GET", "/ca/reminders?node_id=item-1", token=self.partner)
        self.assertEqual(listed[0]["id"], reminder_id)
        status, _, _ = self.call("DELETE", f"/ca/reminders/{reminder_id}", token=self.overseer)
        self.assertEqual(status, 200)
        status, _, listed = self.call("GET", "/ca/reminders?node_id=item-1", token=self.partner)
        self.assertEqual(listed, [])

        status, _, auto = self.call("GET", "/ca/reminders/autostart", token=self.partner)
        self.assertEqual(auto, {"enabled": False, "applied": False})
        status, _, auto = self.call(
            "POST", "/ca/reminders/autostart", {"enabled": True}, token=self.overseer
        )
        self.assertEqual(auto, {"enabled": True, "applied": True})
        desktop = reminders_io.autostart_desktop_path(self.home)
        self.assertTrue(desktop.is_file())
        self.assertIn("--minimized", desktop.read_text(encoding="utf-8"))
        status, _, auto = self.call("GET", "/ca/reminders/autostart", token=self.partner)
        self.assertEqual(auto, {"enabled": True, "applied": True})
        status, _, auto = self.call(
            "POST", "/ca/reminders/autostart", {"enabled": False}, token=self.overseer
        )
        self.assertEqual(auto, {"enabled": False, "applied": True})
        self.assertFalse(desktop.exists())

        with open_hub() as hub:
            state = reminders_io.load_state(hub.data_dir)
            engine.set_enabled(state, True, at(8, 0))
            reminders_io.save_state(hub.data_dir, state)
        status, _, payload = self.call(
            "POST", "/ca/reminders/tick", {"now": at(8, 50)}, token=self.overseer
        )
        self.assertEqual(status, 200)
        self.assertEqual(payload["shown"], 0)
        self.assertEqual(payload["notices"], [])
