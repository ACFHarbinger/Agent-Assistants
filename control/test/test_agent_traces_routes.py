"""Tests for read-only /api/telemetry/agent-traces/* routes (AGENT-TELEMETRY-V1)."""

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
from urllib.parse import quote, urlencode

from src.server import routes, serve


_SCHEMA_SQL = """
PRAGMA journal_mode=WAL;
CREATE TABLE ingest_cursors (
    source_path TEXT PRIMARY KEY,
    agent TEXT,
    cursor_type TEXT,
    cursor_value TEXT,
    mtime_ns INTEGER,
    updated_at TEXT
);
CREATE TABLE sessions (
    session_id TEXT PRIMARY KEY,
    agent TEXT,
    model TEXT,
    worktree TEXT,
    branch TEXT,
    started_at TEXT,
    ended_at TEXT,
    status TEXT,
    input_tokens INTEGER,
    output_tokens INTEGER,
    cache_tokens INTEGER,
    source_path TEXT
);
CREATE TABLE events (
    event_id TEXT PRIMARY KEY,
    session_id TEXT,
    seq INTEGER,
    ts TEXT,
    kind TEXT,
    tool_name TEXT,
    target_path TEXT,
    command TEXT,
    exit_code INTEGER,
    lines_added INTEGER,
    lines_deleted INTEGER,
    summary TEXT,
    raw_ref TEXT
);
CREATE TABLE flags (
    flag_id TEXT PRIMARY KEY,
    session_id TEXT,
    event_id TEXT,
    ts TEXT,
    rule_id TEXT,
    severity TEXT,
    title TEXT,
    evidence_json TEXT,
    resolved INTEGER
);
"""


def _seed_db(db_file: Path) -> None:
    db_file.parent.mkdir(parents=True, exist_ok=True)
    conn = sqlite3.connect(str(db_file))
    try:
        conn.executescript(_SCHEMA_SQL)
        home = str(Path.home())
        conn.executemany(
            "INSERT INTO sessions VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
            [
                (
                    "claude:sess-1",
                    "claude",
                    "claude-opus",
                    f"{home}/worktrees/claude-ui",
                    "agent/claude-ui-overhaul",
                    "2026-12-27T01:00:00Z",
                    "2026-12-27T01:30:00Z",
                    "done",
                    1000,
                    500,
                    200,
                    f"{home}/.claude/projects/rp/sess-1.jsonl",
                ),
                (
                    "codex:sess-2",
                    "codex",
                    "gpt-5-codex",
                    f"{home}/worktrees/codex-finish",
                    "agent/codex-finish",
                    "2026-12-27T04:00:00Z",
                    "2026-12-27T04:45:00Z",
                    "failed",
                    2000,
                    800,
                    100,
                    f"{home}/.codex/sessions/2026/12/27/rollout-2.jsonl",
                ),
                (
                    "agy:sess-3",
                    "gemini",
                    "gemini-3",
                    f"{home}/worktrees/gemini-3-telemetry",
                    "agent/gemini-3-telemetry",
                    "2026-12-27T05:00:00Z",
                    "2026-12-27T05:20:00Z",
                    "done",
                    600,
                    400,
                    50,
                    f"{home}/.gemini/antigravity-cli/conversations/s3.db",
                ),
            ],
        )
        conn.executemany(
            "INSERT INTO events VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
            [
                (
                    "ev-c1",
                    "claude:sess-1",
                    1,
                    "2026-12-27T01:05:00Z",
                    "prompt",
                    "",
                    "",
                    "",
                    None,
                    0,
                    0,
                    "Fix telemetry replies",
                    f"{home}/.claude/projects/rp/sess-1.jsonl:1",
                ),
                (
                    "ev-c2",
                    "claude:sess-1",
                    2,
                    "2026-12-27T01:10:00Z",
                    "file_touch",
                    "edit_file",
                    "dashboard/src/screens/telemetry/telemetry_screen.cpp",
                    "",
                    0,
                    12,
                    3,
                    "Pass owner to get_json",
                    f"{home}/.claude/projects/rp/sess-1.jsonl:2",
                ),
                (
                    "ev-c3",
                    "claude:sess-1",
                    3,
                    "2026-12-27T01:12:00Z",
                    "shell",
                    "bash",
                    "",
                    "ctest --preset debug -R telemetry",
                    0,
                    0,
                    0,
                    "ctest passed",
                    f"{home}/.claude/projects/rp/sess-1.jsonl:3",
                ),
                (
                    "ev-x1",
                    "codex:sess-2",
                    1,
                    "2026-12-27T04:05:00Z",
                    "file_touch",
                    "apply_patch",
                    "dashboard/src/screens/telemetry/telemetry_screen.cpp",
                    "",
                    0,
                    5,
                    25,
                    "Edited telemetry screen",
                    "",
                ),
                (
                    "ev-x2",
                    "codex:sess-2",
                    2,
                    "2026-12-27T04:10:00Z",
                    "shell",
                    "bash",
                    "dashboard/src/screens/telemetry/telemetry_screen.cpp",
                    "cmake --build --preset debug",
                    1,
                    0,
                    0,
                    "compile error",
                    "",
                ),
                (
                    "ev-x3",
                    "codex:sess-2",
                    3,
                    "2026-12-27T04:15:00Z",
                    "error",
                    "bash",
                    "config/banned_tags.txt",
                    "touch config/banned_tags.txt",
                    2,
                    0,
                    0,
                    "scope breach attempt",
                    "",
                ),
                (
                    "ev-g1",
                    "agy:sess-3",
                    1,
                    "2026-12-27T05:05:00Z",
                    "file_touch",
                    "write_file",
                    "control/src/dashboard/telemetry/agent_traces.py",
                    "",
                    0,
                    120,
                    0,
                    "Created agent_traces.py",
                    "",
                ),
                (
                    "ev-g2",
                    "agy:sess-3",
                    2,
                    "2026-12-27T05:10:00Z",
                    "shell",
                    "run_command",
                    "",
                    "python3 -m unittest",
                    0,
                    0,
                    0,
                    "unit tests passed",
                    "",
                ),
            ],
        )
        conn.executemany(
            "INSERT INTO flags VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)",
            [
                (
                    "fl-1",
                    "codex:sess-2",
                    "ev-x3",
                    "2026-12-27T04:15:01Z",
                    "SCOPE_BREACH",
                    "HIGH",
                    "Protected path touched",
                    json.dumps({"path": "config/banned_tags.txt"}),
                    0,
                ),
                (
                    "fl-2",
                    "codex:sess-2",
                    "ev-x2",
                    "2026-12-27T04:11:00Z",
                    "RETRY_LOOP",
                    "MEDIUM",
                    "Repeated build failures",
                    json.dumps({"repeats": 3}),
                    0,
                ),
                (
                    "fl-3",
                    "claude:sess-1",
                    "ev-c2",
                    "2026-12-27T01:11:00Z",
                    "REFUSAL_OR_SKIP",
                    "LOW",
                    "Minor note",
                    "{not-valid-json",
                    0,
                ),
                (
                    "fl-4",
                    "agy:sess-3",
                    "ev-g1",
                    "2026-12-27T05:06:00Z",
                    "RETRY_LOOP",
                    "MEDIUM",
                    "Resolved loop should not affect severity",
                    json.dumps({"resolved": True}),
                    1,
                ),
            ],
        )
        conn.commit()
    finally:
        conn.close()


class AgentTracesRoutesTest(unittest.TestCase):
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

    def _get(self, path: str, *, expected_status: int = 200, **query: str) -> dict:
        conn = http.client.HTTPConnection("127.0.0.1", self.server.server_port, timeout=10)
        self.addCleanup(conn.close)
        qs = urlencode({k: v for k, v in query.items() if v is not None})
        target = f"{path}?{qs}" if qs else path
        conn.request("GET", target)
        resp = conn.getresponse()
        raw = resp.read()
        self.assertEqual(resp.status, expected_status, raw.decode("utf-8", errors="replace"))
        return json.loads(raw.decode("utf-8"))

    def test_access_levels_are_overseer_read(self) -> None:
        for path in (
            "/api/telemetry/agent-traces/sessions",
            "/api/telemetry/agent-traces/sessions/abc/events",
            "/api/telemetry/agent-traces/hotspots",
            "/api/telemetry/agent-traces/compare",
        ):
            self.assertTrue(routes.overseer_read("GET", path), path)
            self.assertFalse(routes.overseer_route("GET", path), path)

    def test_missing_db_returns_graceful_empty_200_and_never_creates_file(self) -> None:
        self.assertFalse(self.db_file.exists())
        s = self._get("/api/telemetry/agent-traces/sessions")
        self.assertFalse(s["db_exists"])
        self.assertEqual(s["sessions"], [])
        self.assertEqual(s["total"], 0)
        self.assertTrue(s["notice"])

        e = self._get("/api/telemetry/agent-traces/sessions/any-id/events")
        self.assertFalse(e["db_exists"])
        self.assertEqual(e["events"], [])
        self.assertEqual(e["flags"], [])

        h = self._get("/api/telemetry/agent-traces/hotspots")
        self.assertFalse(h["db_exists"])
        self.assertEqual(h["hotspots"], [])

        c = self._get("/api/telemetry/agent-traces/compare")
        self.assertFalse(c["db_exists"])
        self.assertEqual(c["buckets"], [])
        self.assertFalse(self.db_file.exists(), "read-only routes must never create agent_traces.db")

    def test_empty_db_without_tables_is_graceful(self) -> None:
        self.db_file.parent.mkdir(parents=True, exist_ok=True)
        sqlite3.connect(str(self.db_file)).close()
        s = self._get("/api/telemetry/agent-traces/sessions")
        self.assertTrue(s["db_exists"])
        self.assertFalse(s["schema_ready"])
        self.assertEqual(s["sessions"], [])

    def test_sessions_filters_pagination_and_redaction(self) -> None:
        _seed_db(self.db_file)
        before_sha = hashlib.sha256(self.db_file.read_bytes()).hexdigest()

        all_res = self._get("/api/telemetry/agent-traces/sessions")
        self.assertTrue(all_res["db_exists"])
        self.assertEqual(all_res["total"], 3)
        self.assertEqual([r["session_id"] for r in all_res["sessions"]],
                         ["agy:sess-3", "codex:sess-2", "claude:sess-1"])
        self.assertEqual(all_res["agents"], ["claude", "codex", "gemini"])
        # Resolved flag on agy:sess-3 does not mark it flagged.
        self.assertEqual(all_res["sessions"][0]["max_severity"], "CLEAN")
        self.assertEqual(all_res["sessions"][1]["max_severity"], "HIGH")
        self.assertEqual(all_res["sessions"][1]["flag_counts"], {"HIGH": 1, "MEDIUM": 1, "LOW": 0, "total": 2})
        self.assertEqual(all_res["sessions"][2]["max_severity"], "LOW")
        self.assertTrue(all_res["sessions"][0]["worktree"].startswith("~"))

        # Filter by severity, agent, branch substring, worktree substring, since, pagination.
        high_only = self._get("/api/telemetry/agent-traces/sessions", severity="HIGH")
        self.assertEqual([r["session_id"] for r in high_only["sessions"]], ["codex:sess-2"])

        clean_only = self._get("/api/telemetry/agent-traces/sessions", severity="CLEAN")
        self.assertEqual([r["session_id"] for r in clean_only["sessions"]], ["agy:sess-3"])

        by_agent = self._get("/api/telemetry/agent-traces/sessions", agent="claude")
        self.assertEqual([r["session_id"] for r in by_agent["sessions"]], ["claude:sess-1"])

        by_branch = self._get("/api/telemetry/agent-traces/sessions", branch="overhaul")
        self.assertEqual([r["session_id"] for r in by_branch["sessions"]], ["claude:sess-1"])

        by_since = self._get("/api/telemetry/agent-traces/sessions", since="2026-12-27T04:00:00Z")
        self.assertEqual([r["session_id"] for r in by_since["sessions"]], ["agy:sess-3", "codex:sess-2"])

        paged = self._get("/api/telemetry/agent-traces/sessions", limit="1", offset="1")
        self.assertEqual(paged["total"], 3)
        self.assertEqual([r["session_id"] for r in paged["sessions"]], ["codex:sess-2"])

        # SQL injection & LIKE metacharacters are matched literally.
        injected = self._get("/api/telemetry/agent-traces/sessions", branch="' OR 1=1 --")
        self.assertEqual(injected["sessions"], [])
        percent = self._get("/api/telemetry/agent-traces/sessions", worktree="%")
        self.assertEqual(percent["sessions"], [])

        # Invalid params return 400.
        self._get("/api/telemetry/agent-traces/sessions", severity="CRITICAL", expected_status=400)
        self._get("/api/telemetry/agent-traces/sessions", limit="abc", expected_status=400)
        self._get("/api/telemetry/agent-traces/sessions", offset="-1", expected_status=400)

        after_sha = hashlib.sha256(self.db_file.read_bytes()).hexdigest()
        self.assertEqual(before_sha, after_sha, "read-only queries must never mutate agent_traces.db")

    def test_session_events_ordering_flags_and_404(self) -> None:
        _seed_db(self.db_file)
        sid = quote("codex:sess-2", safe="")
        res = self._get(f"/api/telemetry/agent-traces/sessions/{sid}/events")
        self.assertTrue(res["db_exists"])
        self.assertTrue(res["found"])
        self.assertEqual(res["total_events"], 3)
        self.assertEqual([e["seq"] for e in res["events"]], [1, 2, 3])
        self.assertFalse(res["events"][0]["is_error"])
        self.assertTrue(res["events"][1]["is_error"])
        self.assertTrue(res["events"][1]["is_loop"])
        self.assertEqual(res["events"][1]["max_flag_severity"], "MEDIUM")
        self.assertTrue(res["events"][2]["is_error"])
        self.assertEqual(res["events"][2]["max_flag_severity"], "HIGH")
        self.assertEqual(len(res["flags"]), 2)

        # Malformed evidence_json on claude:sess-1 falls back safely.
        csid = quote("claude:sess-1", safe="")
        cres = self._get(f"/api/telemetry/agent-traces/sessions/{csid}/events")
        self.assertEqual(cres["flags"][0]["evidence"], {"raw": "{not-valid-json"})

        # Unknown session when DB exists returns 404.
        self._get("/api/telemetry/agent-traces/sessions/no-such-session/events", expected_status=404)

    def test_hotspots_aggregation(self) -> None:
        _seed_db(self.db_file)
        res = self._get("/api/telemetry/agent-traces/hotspots")
        self.assertTrue(res["db_exists"])
        self.assertEqual(res["total"], 3)
        by_path = {row["target_path"]: row for row in res["hotspots"]}
        tscreen = by_path["dashboard/src/screens/telemetry/telemetry_screen.cpp"]
        self.assertEqual(tscreen["touch_count"], 3)
        self.assertEqual(tscreen["session_count"], 2)
        self.assertEqual(tscreen["agents"], ["claude", "codex"])
        self.assertEqual(tscreen["lines_added"], 17)
        self.assertEqual(tscreen["lines_deleted"], 28)
        self.assertEqual(tscreen["churn"], 45)
        self.assertEqual(tscreen["error_count"], 1)
        self.assertEqual(tscreen["retry_flag_count"], 1)
        self.assertEqual(tscreen["flag_count"], 2)

        banned = by_path["config/banned_tags.txt"]
        self.assertEqual(banned["max_severity"], "HIGH")
        self.assertEqual(banned["flag_count"], 1)

    def test_compare_agents_and_before_after(self) -> None:
        _seed_db(self.db_file)
        # All-agents summary
        all_agents = self._get("/api/telemetry/agent-traces/compare")
        self.assertEqual(all_agents["mode"], "agents")
        self.assertEqual(len(all_agents["buckets"]), 3)

        # Pairwise agent-vs-agent
        pair = self._get("/api/telemetry/agent-traces/compare", agent_a="claude", agent_b="codex")
        self.assertEqual([b["key"] for b in pair["buckets"]], ["claude", "codex"])
        b_claude, b_codex = pair["buckets"]
        self.assertEqual(b_claude["total_tokens"], 1700)
        self.assertEqual(b_codex["total_tokens"], 2900)
        self.assertAlmostEqual(b_claude["failure_rate"], 0.0)
        self.assertAlmostEqual(b_codex["failure_rate"], 1.0)
        self.assertAlmostEqual(b_codex["loop_rate"], 1.0)
        self.assertEqual(b_codex["rule_counts"]["SCOPE_BREACH"], 1)
        self.assertEqual(b_codex["rule_counts"]["RETRY_LOOP"], 1)
        self.assertEqual(pair["delta"]["total_tokens"], 1200)
        self.assertEqual(pair["delta"]["high_flags"], 1)

        # Before / after timestamp cutoff
        ba = self._get("/api/telemetry/agent-traces/compare", cutoff="2026-12-27T03:00:00Z")
        self.assertEqual(ba["mode"], "before_after")
        self.assertEqual([b["key"] for b in ba["buckets"]], ["before", "after"])
        self.assertEqual(ba["buckets"][0]["session_count"], 1)
        self.assertEqual(ba["buckets"][1]["session_count"], 2)
        self.assertEqual(ba["delta"]["session_count"], 1)

    def test_status_pills_artifact_extraction_and_image_endpoint(self) -> None:
        _seed_db(self.db_file)
        # Create a real 1x1 PNG under the isolated ROGUE_PLAY_DATA/screenshots/ folder.
        shots_dir = self.data_dir / "screenshots" / "gemini-2"
        shots_dir.mkdir(parents=True, exist_ok=True)
        png_bytes = (
            b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR\x00\x00\x00\x01\x00\x00\x00\x01"
            b"\x08\x02\x00\x00\x00\x90wS\xde\x00\x00\x00\x0cIDATx\x9cc```\x00\x00"
            b"\x00\x04\x00\x01\xf6\x178U\x00\x00\x00\x00IEND\xaeB`\x82"
        )
        shot_file = shots_dir / "preview.png"
        shot_file.write_bytes(png_bytes)

        # Insert an event referencing that PNG on agy:sess-3.
        conn = sqlite3.connect(str(self.db_file))
        try:
            conn.execute(
                "INSERT INTO events VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
                (
                    "ev-art-1",
                    "agy:sess-3",
                    2,
                    "2026-12-27T05:10:00Z",
                    "tool_result",
                    "screen_capture",
                    str(shot_file),
                    "screen_capture --out preview.png",
                    0,
                    0,
                    0,
                    f"Captured UI preview at {shot_file}",
                    "",
                ),
            )
            conn.commit()
        finally:
            conn.close()

        # Sessions payload includes status_pill, artifact_count, and latest_artifact.
        sessions_res = self._get("/api/telemetry/agent-traces/sessions")
        by_id = {s["session_id"]: s for s in sessions_res["sessions"]}
        self.assertEqual(by_id["codex:sess-2"]["status_pill"]["tone"], "error")
        self.assertIn("HIGH", by_id["codex:sess-2"]["status_pill"]["label"])
        self.assertEqual(by_id["agy:sess-3"]["artifact_count"], 1)
        self.assertTrue(by_id["agy:sess-3"]["latest_artifact"].endswith("preview.png"))
        self.assertIn("|", by_id["agy:sess-3"]["status_pill"]["label"])
        self.assertEqual(by_id["agy:sess-3"]["status_pill"]["tone"], "ok")

        # Events payload includes extracted artifacts and 1-line verdict.
        sid = quote("agy:sess-3", safe="")
        ev_res = self._get(f"/api/telemetry/agent-traces/sessions/{sid}/events")
        self.assertEqual(len(ev_res["artifacts"]), 1)
        art = ev_res["artifacts"][0]
        self.assertTrue(art["exists"])
        self.assertEqual(art["tone"], "ok")
        self.assertIn("PASS", art["verdict"])

        # /artifact serves valid PNG bytes under allowlisted screenshots dir.
        conn_http = http.client.HTTPConnection("127.0.0.1", self.server.server_port, timeout=15)
        self.addCleanup(conn_http.close)
        q = urlencode({"path": str(shot_file)})
        conn_http.request("GET", f"/api/telemetry/agent-traces/artifact?{q}")
        resp = conn_http.getresponse()
        body = resp.read()
        self.assertEqual(resp.status, 200)
        self.assertEqual(resp.getheader("Content-Type"), "image/png")
        self.assertEqual(body, png_bytes)

        # Reject bad magic bytes (400), missing path (400), outside-allowlist path (403), missing (404).
        bad_png = shots_dir / "corrupt.png"
        bad_png.write_bytes(b"not-a-png")
        for target, code in (
            (str(bad_png), 400),
            (str(shots_dir / "missing.png"), 404),
            ("/etc/passwd.png", 403),
            ("config/secret.png", 403),
        ):
            self._get(f"/api/telemetry/agent-traces/artifact?{urlencode({'path': target})}", expected_status=code)
        self._get("/api/telemetry/agent-traces/artifact", expected_status=400)


if __name__ == "__main__":
    unittest.main()
