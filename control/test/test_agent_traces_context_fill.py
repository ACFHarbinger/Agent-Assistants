"""Route tests for the CLASSROOM data fields: context_fill, last_input_context_tokens, last_event_at.

Covers the v2 schema (computed fill), old-schema degradation (nulls), the
session events route, and the read-only guarantee (database file untouched).
Fixtures are synthetic and written to a temp data dir.
"""

from __future__ import annotations

import hashlib
import http.client
import json
import os
import sqlite3
import tempfile
import unittest
from pathlib import Path
from unittest.mock import MagicMock, patch
from urllib.parse import urlencode

from src.server import serve

_V2_SCHEMA_SQL = """
CREATE TABLE ingest_cursors (
    source_path TEXT PRIMARY KEY, agent TEXT, cursor_type TEXT, cursor_value TEXT,
    mtime_ns INTEGER, updated_at TEXT
);
CREATE TABLE sessions (
    session_id TEXT PRIMARY KEY, agent TEXT, model TEXT, worktree TEXT, branch TEXT,
    started_at TEXT, ended_at TEXT, status TEXT, input_tokens INTEGER, output_tokens INTEGER,
    cache_tokens INTEGER, source_path TEXT, last_input_context_tokens INTEGER
);
CREATE TABLE events (
    event_id TEXT PRIMARY KEY, session_id TEXT, seq INTEGER, ts TEXT, kind TEXT,
    tool_name TEXT, target_path TEXT, command TEXT, exit_code INTEGER,
    lines_added INTEGER, lines_deleted INTEGER, summary TEXT, raw_ref TEXT
);
CREATE TABLE flags (
    flag_id TEXT PRIMARY KEY, session_id TEXT, event_id TEXT, ts TEXT, rule_id TEXT,
    severity TEXT, title TEXT, evidence_json TEXT, resolved INTEGER
);
CREATE TABLE model_context_limits (
    model TEXT PRIMARY KEY, context_limit INTEGER NOT NULL, updated_at TEXT NOT NULL
);
"""

_V1_SESSIONS_DDL = """
CREATE TABLE sessions (
    session_id TEXT PRIMARY KEY, agent TEXT, model TEXT, worktree TEXT, branch TEXT,
    started_at TEXT, ended_at TEXT, status TEXT, input_tokens INTEGER, output_tokens INTEGER,
    cache_tokens INTEGER, source_path TEXT
);
CREATE TABLE events (
    event_id TEXT PRIMARY KEY, session_id TEXT, seq INTEGER, ts TEXT, kind TEXT,
    tool_name TEXT, target_path TEXT, command TEXT, exit_code INTEGER,
    lines_added INTEGER, lines_deleted INTEGER, summary TEXT, raw_ref TEXT
);
"""


def _insert_session(conn: sqlite3.Connection, sid: str, model: str, context_tokens) -> None:
    conn.execute(
        "INSERT INTO sessions VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?)",
        (
            sid, "vibe", model, "worktree-a", "agent/test", "2026-12-31T10:00:00Z",
            "2026-12-31T11:00:00Z", "recorded", 1000, 500, 200, "/tmp/sess.jsonl", context_tokens,
        ),
    )


def _insert_event(conn: sqlite3.Connection, eid: str, sid: str, seq: int, ts: str) -> None:
    conn.execute(
        "INSERT INTO events VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?)",
        (eid, sid, seq, ts, "assistant", "", "", "", None, 0, 0, "summary", "/tmp/sess.jsonl:1"),
    )


class AgentTracesContextFillTest(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self._tmp.cleanup)
        self.data_dir = Path(self._tmp.name) / "data"
        self.db_file = self.data_dir / "telemetry" / "agent_traces.db"
        env = patch.dict(
            os.environ,
            {
                "ROGUE_PLAY_DATA": str(self.data_dir),
                "CA_HOME": str(Path(self._tmp.name) / "ca"),
                "ROGUE_PLAY_HOT": str(Path(self._tmp.name) / "hot"),
                "ROGUE_PLAY_PLAYTESTS_DIR": str(Path(self._tmp.name) / "playtests"),
            },
        )
        env.start()
        self.addCleanup(env.stop)
        self.server = serve(port=0, catalog_bridge=MagicMock())
        self.addCleanup(self.server.server_close)
        self.addCleanup(self.server.shutdown)

    def _get(self, path: str, **query: str) -> dict:
        conn = http.client.HTTPConnection("127.0.0.1", self.server.server_port, timeout=10)
        self.addCleanup(conn.close)
        qs = urlencode({k: v for k, v in query.items() if v is not None})
        target = f"{path}?{qs}" if qs else path
        conn.request("GET", target)
        resp = conn.getresponse()
        raw = resp.read()
        self.assertEqual(resp.status, 200, raw.decode("utf-8", errors="replace"))
        return json.loads(raw.decode("utf-8"))

    def _seed_v2(self, sessions: list[tuple[str, str, object]], limits: dict[str, int]) -> None:
        self.db_file.parent.mkdir(parents=True, exist_ok=True)
        conn = sqlite3.connect(str(self.db_file))
        try:
            conn.executescript(_V2_SCHEMA_SQL)
            for sid, model, context_tokens in sessions:
                _insert_session(conn, sid, model, context_tokens)
                _insert_event(conn, f"{sid}-ev1", sid, 1, "2026-12-31T10:30:00Z")
                _insert_event(conn, f"{sid}-ev2", sid, 2, "2026-12-31T11:00:00Z")
            for model, limit in limits.items():
                conn.execute(
                    "INSERT INTO model_context_limits VALUES (?,?,?)",
                    (model, limit, "2026-12-31T12:00:00Z"),
                )
            conn.commit()
        finally:
            conn.close()

    def _session(self, payload: dict, sid: str) -> dict:
        for item in payload["sessions"]:
            if item["session_id"] == sid:
                return item
        self.fail(f"session {sid} not in payload: {payload}")

    def test_sessions_expose_context_fill_and_last_event_at(self) -> None:
        self._seed_v2([("s1", "test-model", 50000)], {"test-model": 100000})
        payload = self._get("/api/telemetry/agent-traces/sessions")
        session = self._session(payload, "s1")
        self.assertEqual(session["last_input_context_tokens"], 50000)
        self.assertEqual(session["context_fill"], 0.5)
        self.assertEqual(session["last_event_at"], "2026-12-31T11:00:00Z")

    def test_context_fill_null_when_model_has_no_limit(self) -> None:
        self._seed_v2([("s1", "unknown-model", 50000)], {})
        session = self._session(self._get("/api/telemetry/agent-traces/sessions"), "s1")
        self.assertEqual(session["last_input_context_tokens"], 50000)
        self.assertIsNone(session["context_fill"])

    def test_context_fill_null_when_no_context_captured(self) -> None:
        self._seed_v2([("s1", "test-model", None)], {"test-model": 100000})
        session = self._session(self._get("/api/telemetry/agent-traces/sessions"), "s1")
        self.assertIsNone(session["last_input_context_tokens"])
        self.assertIsNone(session["context_fill"])

    def test_context_fill_clamped_to_one(self) -> None:
        self._seed_v2([("s1", "test-model", 150000)], {"test-model": 100000})
        session = self._session(self._get("/api/telemetry/agent-traces/sessions"), "s1")
        self.assertEqual(session["context_fill"], 1.0)

    def test_session_events_route_exposes_the_same_fields(self) -> None:
        self._seed_v2([("s1", "test-model", 50000)], {"test-model": 100000})
        payload = self._get("/api/telemetry/agent-traces/sessions/s1/events")
        session = payload["session"]
        self.assertEqual(session["last_input_context_tokens"], 50000)
        self.assertEqual(session["context_fill"], 0.5)
        self.assertEqual(session["last_event_at"], "2026-12-31T11:00:00Z")

    def test_old_schema_degrades_to_null_but_keeps_last_event_at(self) -> None:
        self.db_file.parent.mkdir(parents=True, exist_ok=True)
        conn = sqlite3.connect(str(self.db_file))
        try:
            conn.executescript(_V1_SESSIONS_DDL)
            conn.execute(
                "INSERT INTO sessions VALUES (?,?,?,?,?,?,?,?,?,?,?,?)",
                ("s1", "vibe", "test-model", "w", "b", "2026-12-31T10:00:00Z",
                 "2026-12-31T11:00:00Z", "recorded", 1, 2, 3, "/tmp/sess.jsonl"),
            )
            _insert_event(conn, "ev1", "s1", 1, "2026-12-31T10:45:00Z")
            conn.commit()
        finally:
            conn.close()
        session = self._session(self._get("/api/telemetry/agent-traces/sessions"), "s1")
        self.assertIsNone(session["last_input_context_tokens"])
        self.assertIsNone(session["context_fill"])
        self.assertEqual(session["last_event_at"], "2026-12-31T10:45:00Z")

    def test_reads_never_modify_the_database(self) -> None:
        self._seed_v2([("s1", "test-model", 50000)], {"test-model": 100000})
        before = hashlib.sha256(self.db_file.read_bytes()).hexdigest()
        self._get("/api/telemetry/agent-traces/sessions")
        self._get("/api/telemetry/agent-traces/sessions/s1/events")
        after = hashlib.sha256(self.db_file.read_bytes()).hexdigest()
        self.assertEqual(before, after)


if __name__ == "__main__":
    unittest.main()
