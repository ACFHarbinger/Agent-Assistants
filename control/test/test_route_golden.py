"""Golden record of who may call what: ``claims()``, the overseer rule and the server's gate.

``fixtures/route_golden.json`` was recorded from the hand-written ``if`` chains before
step 1.9 of the architecture rework replaced them with a route table; the ``/cast`` entries
follow the rule the Cast server had before its routes moved into that table. It lists known
routes, near misses and unknown paths, and for each path:

* ``claims``: the methods the dashboard API claims,
* ``overseer``: the methods the overseer rule matches (role check plus audit),
* ``gate``: what ``ArtLabHandler._dispatch`` does before it reaches any route, one word per
  method of ``GATE_METHODS``: ``-`` no role check, ``r`` role check, ``ra`` role check and
  audit, ``static`` / ``heartbeat`` answered before authentication.

One behaviour changed on purpose and is recorded at the end of this file: a body that Python
cannot parse answers 400 on every route that reads JSON.
"""

from __future__ import annotations

import http.client
import json
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import MagicMock, patch

from src.server import ArtLabHandler, serve
from src.server.routes import ROUTES, claims, overseer_route

from test_route_table_rp import _sample

METHODS = ("GET", "HEAD", "POST", "PUT", "PATCH", "DELETE", "OPTIONS", "TRACE")
GATE_METHODS = ("GET", "HEAD", "POST", "PUT", "PATCH", "DELETE")  # the ones that reach _dispatch
FIXTURE = Path(__file__).with_name("fixtures") / "route_golden.json"


def _gate(method: str, path: str) -> str:
    """Run the real ``_dispatch`` up to the first route, with the account checks recorded."""
    seen: list[str] = []
    handler = ArtLabHandler.__new__(ArtLabHandler)
    handler.path = path
    # Dispatch refuses a missing Host before any route; the golden gate records the role check.
    handler.headers = {"Host": "127.0.0.1:1"}
    handler.server = SimpleNamespace(server_address=("127.0.0.1", 1))
    handler._send = lambda status, *_: seen.append("static" if status == 200 else str(status))
    handler._pipeline_heartbeat = lambda _job: seen.append("heartbeat")
    handler._admin = lambda *_: True  # the first route: _dispatch returns here
    with (
        patch("src.server.rp_handler.authenticate", return_value={"name": "probe", "role": "x"}),
        patch("src.server.rp_handler.require_role", lambda *_: seen.append("r")),
        patch("src.server.rp_handler.audit", lambda *_: seen.append("a")),
    ):
        handler._dispatch(method)
    return "".join(seen) or "-"


def record(path: str) -> list[str]:
    """``[claims, overseer, gate]`` for one path, as the fixture stores it."""
    return [
        " ".join(m for m in METHODS if claims(m, path)),
        " ".join(m for m in METHODS if overseer_route(m, path)),
        " ".join(_gate(m, path) for m in GATE_METHODS) if path.startswith("/") else "",
    ]


def _golden() -> dict[str, list[str]]:
    return json.loads(FIXTURE.read_text(encoding="utf-8"))


def _differences(column: int) -> list[str]:
    out = []
    for path, expected in _golden().items():
        got = record(path)[column]
        if got != expected[column]:
            out.append(f"{path!r}: expected {expected[column]!r}, got {got!r}")
    return out


def test_claims_match_the_golden_record() -> None:
    assert _differences(0) == []


def test_overseer_rule_matches_the_golden_record() -> None:
    assert _differences(1) == []


def test_server_gate_matches_the_golden_record() -> None:
    assert _differences(2) == []


def test_research_journal_gets_are_overseer_read() -> None:
    from src.server import routes

    figure = "/research/journals/j/figures/" + ("a" * 12)
    for path in ("/research/journals", "/research/journals/j-1", figure):
        assert routes.overseer_read("GET", path), path
        assert not routes.overseer_route("GET", path), path
        row, _args = routes.find("GET", path)
        assert row.role == routes.OVERSEER_READ, path
    golden = _golden()
    assert golden["/research/journals"][2].split()[0] == "r"
    assert golden["/research/journals/j-1"][2].split()[0] == "r"
    assert golden[figure][2].split()[0] == "r"
    assert "POST" in golden["/research/journals/j-1/rows"][1].split()


def test_review_and_workbench_writes_are_overseer() -> None:
    golden = _golden()
    for path in ("/media/verdict", "/media/seen", "/media/seen/dir",
                 "/media/meta", "/media/meta/sync", "/workbench/runs"):
        assert "POST" in golden[path][1].split(), path
        assert golden[path][2].split()[2] == "ra", path
    for path, row in golden.items():
        if path.startswith("/workbench/runs/") and path.endswith("/stop") and row[0] == "POST":
            assert row[1] == "POST", path
            assert row[2] == "- - ra - - -", path


def test_curate_set_and_cast_html_writes_are_overseer() -> None:
    golden = _golden()
    assert golden["/sets"][1] == "POST PUT PATCH DELETE"
    assert golden["/sets"][2] == "- - ra ra ra ra"
    for action in ("image", "move", "caption", "tags", "rating", "edit", "undo", "promote"):
        path = f"/sets/my-set/{action}"
        assert "POST" in golden[path][1].split(), path
        assert golden[path][2].split()[2] == "ra", path
        assert golden[path][2].split()[0] == "-", path  # GET stays a read
    # Catch-all set writes (PUT/PATCH/DELETE, and POST with no row of its own) are overseer too.
    assert golden["/sets/my-set"][1] == "POST PUT PATCH DELETE"
    assert golden["/sets/my-set"][2] == "- - ra ra ra ra"
    assert golden["/cast/html"][1] == "POST"
    assert golden["/cast/html"][2] == "- - ra - - -"
    assert golden["/cast/meta"][1] == ""
    assert golden["/cast/card/save"][1] == "POST"


def test_agent_traces_reads_are_recorded_as_overseer_read() -> None:
    golden = _golden()
    for path in (
        "/api/telemetry/agent-traces/sessions",
        "/api/telemetry/agent-traces/sessions/abc/events",
        "/api/telemetry/agent-traces/hotspots",
        "/api/telemetry/agent-traces/compare",
        "/api/telemetry/agent-traces/artifact",
    ):
        assert path in golden, path
        assert golden[path] == ["GET", "", "r - - - - -"], path
        assert record(path) == ["GET", "", "r - - - - -"], path



def test_golden_record_covers_unknown_paths() -> None:
    golden = _golden()
    assert golden["/no/such/route"][:2] == ["", ""]
    # Writes nobody has defined yet are still overseer-only under these prefixes.
    for prefix in ("/filters", "/settings", "/sources", "/training", "/comfy", "/tasks", "/research"):
        assert golden[f"{prefix}/unknown"][:2] == ["", "POST PUT PATCH DELETE"], prefix
    assert golden["/sets/unknown"][1] == "POST PUT PATCH DELETE"
    for prefix in ("/accounts", "/playtests", "/blind4", "/research/bench", "/research/viz"):
        assert golden[f"{prefix}/unknown"][1] == " ".join(METHODS), prefix


# Cut off, an integer past Python's digit limit, nesting past its recursion limit, and
# non-finite numbers. The integer and nesting cases ended in 500 until the Cast server
# was merged. NaN/Infinity used to parse on Rogue Play bodies.
_UNREADABLE = (b"{", b'{"n": ' + b"9" * 5000 + b"}", b"[" * 60_000,
               b'{"n": NaN}', b'{"n": Infinity}', b'{"n": -Infinity}')
# Server-answered routes that read JSON before they look anything up. Two more read it with the
# same reader but check something first: the job heartbeat (its token) and a telemetry upload
# (its session).
_SERVER_JSON = {
    ("POST", "/catalog/search"), ("POST", "/pipeline/query/preview"),
    ("POST", "/catalog/datasets"), ("POST", "/catalog/images/{image_id}/adult-review"),
    ("PUT", "/settings/cloud"),
    ("POST", "/accounts"), ("PUT", "/accounts"), ("POST", "/jobs"), ("POST", "/jobs/pipeline"),
    ("POST", "/jobs/pipeline/{id32}/cancel"), ("POST", "/extract/export-job"),
    ("POST", "/jobs/{id32}/edit"), ("POST", "/jobs/{id32}/decision"),
    ("POST", "/jobs/{id32}/comfy"),
}


def test_an_unreadable_body_is_400_on_every_route_that_reads_json(tmp_path, monkeypatch) -> None:
    for name in ("DATA", "HOT", "PLAYTESTS_DIR"):
        monkeypatch.setenv(f"ROGUE_PLAY_{name}", str(tmp_path / name.lower()))
    rows = [row for row in ROUTES
            if row.method in ("POST", "PUT", "PATCH") and not _sample(row).endswith("/image")
            and row.path != "/playtests/sessions/{id32}/telemetry"
            and (not isinstance(row.call, str) or (row.method, row.path) in _SERVER_JSON)]
    assert _SERVER_JSON <= {(row.method, row.path) for row in rows}
    server = serve(port=0, catalog_bridge=MagicMock())
    wrong = []
    try:
        for row in rows:
            for body in _UNREADABLE:
                conn = http.client.HTTPConnection("127.0.0.1", server.server_port, timeout=30)
                conn.request(row.method, _sample(row), body=body)
                response = conn.getresponse()
                got = (response.status, response.read())
                conn.close()
                if got != (400, b'{"error": "body must be JSON"}'):
                    wrong.append((row.method, row.path, body[:12], got))
    finally:
        server.shutdown()
        server.server_close()
    assert wrong == []
