"""Live HTTP authorization for the overseer credit routes."""

from __future__ import annotations

import json
import urllib.error
import urllib.request

import pytest
from src.server import serve
from src.server.accounts import bootstrap_overseer, save_account

from rp_host import HOST, needs_host, needs_package

_CRITIQUE = {"image": "art.png", "brief": "palette", "live": False}


def _call(base, method, path, token=None, payload=None):
    headers = {}
    if token:
        headers["Authorization"] = "Bearer " + token
    raw = None if payload is None else json.dumps(payload).encode()
    if raw is not None:
        headers["Content-Type"] = "application/json"
    request = urllib.request.Request(base + path, data=raw, headers=headers, method=method)
    try:
        response = urllib.request.urlopen(request, timeout=10)
    except urllib.error.HTTPError as exc:
        response = exc
    with response:
        body = response.read()
        parsed = json.loads(body) if body else {}
        return response.status, parsed


@pytest.fixture
def credit_http(tmp_path, monkeypatch):
    monkeypatch.setenv("ROGUE_PLAY_DATA", str(tmp_path))
    monkeypatch.setenv("CA_HOME", str(tmp_path / "ca"))
    monkeypatch.setenv("ROGUE_PLAY_HOT", str(tmp_path / "hot"))
    overseer = bootstrap_overseer("overseer")
    partner = save_account("partner", "partner")["token"]
    server = serve(port=0)
    try:
        yield f"http://127.0.0.1:{server.server_port}", overseer, partner
    finally:
        server.shutdown()
        server.server_close()


def test_credit_routes_refuse_missing_and_partner_tokens(credit_http):
    base, _, partner = credit_http
    for method, path, payload in (
        ("GET", "/credit/balance", None),
        ("POST", "/credit/critique", _CRITIQUE),
    ):
        assert _call(base, method, path, payload=payload)[0] == 401, path
        assert _call(base, method, path, partner, payload)[0] == 403, path


@needs_host("generation/src/api/client.py")
@needs_package("yaml", "PyYAML")
@needs_package("PIL")
def test_overseer_hits_the_dry_credit_path(credit_http):
    base, overseer, _ = credit_http
    status, balance = _call(base, "GET", "/credit/balance", overseer)
    assert status == 200, balance
    assert {"credit_usd", "spent_usd", "left_usd", "calls"} <= set(balance)
    image = HOST / "game" / "art" / "ui" / "map" / "png" / "boss_32.png"
    status, critique = _call(
        base,
        "POST",
        "/credit/critique",
        overseer,
        {"image": str(image), "brief": "palette", "live": False},
    )
    assert status == 200, critique
    assert critique["live"] is False
    assert critique["image"] == image.name
