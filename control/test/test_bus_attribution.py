"""Who is stamped on a bus write, and what /health says about the caller.

Every test gets its own CA_HOME, data root, hot folder and bus log, so nothing reaches a real
checkout's ``.agent/bus``."""

from __future__ import annotations

import json
import os
import re
import sys
from pathlib import Path
from unittest import mock

from src.server.accounts import bootstrap_overseer, save_account, set_enabled
from src.server.bus_sender import BUS_SENDER

from support import ServerCase

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "ci" / "agent"))
import bus_log  # noqa: E402

MARK = "AA-TEST-EVENT"


class BusCase(ServerCase):
    def setUp(self) -> None:
        super().setUp()
        self.log = self.home / "bus" / "events.jsonl"
        patcher = mock.patch.dict(os.environ, {
            "ROGUE_PLAY_DATA": str(self.home / "data"),
            "ROGUE_PLAY_HOT": str(self.home / "hot"),
            "ROGUE_PLAY_BUS_LOG": str(self.log),
            "ROGUE_PLAY_BUS": str(self.log),
        })
        patcher.start()
        self.addCleanup(patcher.stop)
        self.start()
        self.log.parent.mkdir(parents=True)
        self.question = bus_log.append_event(self.log, bus_log.make_event(
            sender="tester", ev_type="question", title=f"{MARK} which one?",
            options=["a:first", "b:second"], body=f"{MARK} pick"))["id"]

    def ask(self, method: str, path: str, token: str | None = None, body: dict | None = None):
        status, _, payload = self.call(method, path, body, token=token)
        return status, payload

    def senders(self) -> list[str]:
        """The ``from`` of every event after the seeded question."""
        return [event["from"] for event in bus_log.read_events(self.log)][1:]

    def post_both(self, token: str | None) -> list[int]:
        answer = self.ask("POST", "/bus/answer", token,
                           {"reply_to": self.question, "option": "a", "body": MARK})[0]
        task = self.ask("POST", "/bus/task", token, {"title": f"{MARK} task", "from": "spoof"})[0]
        return [answer, task]


class BusSenderTest(BusCase):
    def test_without_accounts_the_sender_stays_overseer(self) -> None:
        self.assertEqual(self.post_both(None), [201, 201])
        self.assertEqual(self.senders(), ["overseer", "overseer"])

    def test_the_account_that_posted_is_stamped(self) -> None:
        lead = bootstrap_overseer("lead")
        lead2 = save_account("lead2", "overseer")["token"]
        self.assertEqual(self.post_both(lead), [201, 201])
        self.assertEqual(self.post_both(lead2), [201, 201])
        self.assertEqual(self.senders(), ["lead", "lead", "lead2", "lead2"])

    def test_an_account_called_local_keeps_its_name(self) -> None:
        token = bootstrap_overseer("local")
        self.assertEqual(self.post_both(token), [201, 201])
        self.assertEqual(self.senders(), ["local", "local"])

    def test_a_partner_is_refused(self) -> None:
        bootstrap_overseer("lead")
        partner = save_account("partner1", "partner")["token"]
        for method, path in (("POST", "/bus/answer"), ("POST", "/bus/task"), ("GET", "/bus/questions")):
            status, body = self.ask(method, path, partner,
                                     {"reply_to": self.question, "title": MARK} if method == "POST" else None)
            self.assertEqual((status, body["error"]), (403, "overseer role required"), path)
        self.assertEqual(self.senders(), [])

    def test_a_name_the_bus_cannot_carry_is_refused_not_cut(self) -> None:
        bootstrap_overseer("lead")
        for name in ("n" * 33, "_lead", "-lead"):
            token = save_account(name, "overseer")["token"]
            status, body = self.ask("POST", "/bus/task", token, {"title": MARK})
            self.assertEqual(status, 400, name)
            self.assertIn("cannot post to the agent bus", body["error"])
        self.assertEqual(self.senders(), [])
        longest = save_account("n" * 32, "overseer")["token"]
        self.assertEqual(self.ask("POST", "/bus/task", longest, {"title": MARK})[0], 201)
        self.assertEqual(self.senders(), ["n" * 32])

    def test_the_pattern_is_the_bus_log_one(self) -> None:
        self.assertEqual(BUS_SENDER.pattern, bus_log._AGENT_RE.pattern)
        self.assertIsNotNone(re.fullmatch(BUS_SENDER, "lead"))


class HealthIdentityTest(BusCase):
    """The dashboard learns who a token belongs to from GET /health."""

    def session(self, token: str | None) -> dict:
        status, body = self.ask("GET", "/health", token)
        self.assertEqual(status, 200)
        return body["session"]

    def test_before_accounts_exist(self) -> None:
        session = self.session(None)
        self.assertFalse(session["accounts_initialized"])
        self.assertEqual(session["account"], {"name": "local", "role": "overseer"})
        self.assertIsNone(self.session("made-up")["account"])

    def test_good_bad_rotated_and_disabled_tokens(self) -> None:
        bootstrap_overseer("lead")
        first = save_account("partner1", "partner")["token"]
        self.assertEqual(self.session(first)["account"], {"name": "partner1", "role": "partner"})
        for token in (None, "made-up"):
            session = self.session(token)
            self.assertTrue(session["accounts_initialized"])
            self.assertIsNone(session["account"])
        rotated = save_account("partner1", "partner")["token"]
        self.assertIsNone(self.session(first)["account"])
        self.assertEqual(self.session(rotated)["account"]["name"], "partner1")
        # The token the disabled account holds now, not an older rotated one.
        disabled = set_enabled("partner1", False)["token"]
        self.assertIsNone(self.session(disabled)["account"])
        self.assertEqual(self.ask("GET", "/bus/feed", disabled)[0], 401)
