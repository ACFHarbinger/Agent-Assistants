"""Curate promote must refuse when the hot storage guard says no (#60)."""

from __future__ import annotations

import json
import tempfile
import urllib.error
import urllib.request
from pathlib import Path

from src.artlab.png_edit import encode_png
from src.dashboard.review import sets, sets_promote
from src.server import routes as table
from src.server import serve
from src.server.accounts import bootstrap_overseer, save_account
from src.shared.errors import JobError

from rp_host import needs_host


def _kept_set() -> str:
    created = sets.create_set("ready batch")
    png = encode_png(1, 1, 3, [bytearray([10, 20, 30])])
    sets.add_image(created["id"], png, "frame.png")
    sets.set_caption(created["id"], "frame.png", "a kept frame")
    sets.move_image(created["id"], "frame.png", "kept")
    return created["id"]


def test_promote_writes_ready_dir_when_the_guard_allows(monkeypatch):
    seen: list[int] = []

    def allow(needed: int) -> None:
        seen.append(needed)

    monkeypatch.setattr(sets_promote, "_enforce_storage_guard", allow)
    set_id = _kept_set()
    result = sets_promote.promote(set_id, adult_confirmed=True)
    ready = sets.data_root() / "dashboard" / "ready" / set_id
    assert result["files"] == ["frame.png"]
    assert result["training_manifest"] is True
    assert (ready / "frame.png").is_file()
    assert (ready / "frame.txt").read_text(encoding="utf-8") == "a kept frame\n"
    assert (ready / "dataset_manifest.json").is_file()
    assert seen and seen[0] > 0


def test_promote_refuses_and_keeps_the_previous_ready_dir(monkeypatch):
    set_id = _kept_set()
    ready = sets.data_root() / "dashboard" / "ready" / set_id
    ready.mkdir(parents=True)
    (ready / "marker.txt").write_text("keep", encoding="utf-8")

    def trip(_needed: int) -> None:
        raise JobError("hot storage guard tripped", 409)

    monkeypatch.setattr(sets_promote, "_enforce_storage_guard", trip)
    try:
        sets_promote.promote(set_id)
    except JobError as exc:
        assert exc.status == 409
        assert "storage guard" in str(exc)
    else:
        raise AssertionError("promote should have refused")
    assert (ready / "marker.txt").read_text(encoding="utf-8") == "keep"
    assert not (ready / "frame.png").exists()


def test_missing_caption_does_not_ask_the_guard(monkeypatch):
    created = sets.create_set("untitled")
    png = encode_png(1, 1, 3, [bytearray([1, 2, 3])])
    sets.add_image(created["id"], png, "blank.png")
    sets.move_image(created["id"], "blank.png", "kept")

    def fail(_needed: int) -> None:
        raise AssertionError("guard should not run")

    monkeypatch.setattr(sets_promote, "_enforce_storage_guard", fail)
    try:
        sets_promote.promote(created["id"])
    except JobError as exc:
        assert exc.status == 400
        assert "caption" in str(exc)
    else:
        raise AssertionError("empty caption should refuse")


@needs_host()  # the storage guard is the host's
def test_real_guard_refuses_an_impossible_copy():
    set_id = _kept_set()
    original = sets_promote._promote_payload_bytes

    def huge(staged, *, adult_confirmed: bool) -> int:
        original(staged, adult_confirmed=adult_confirmed)
        return 10**18

    sets_promote._promote_payload_bytes = huge
    try:
        sets_promote.promote(set_id)
    except JobError as exc:
        assert exc.status == 409
        assert "storage guard" in str(exc).lower()
    else:
        raise AssertionError("an impossible copy should trip the guard")
    finally:
        sets_promote._promote_payload_bytes = original
    ready = sets.data_root() / "dashboard" / "ready" / set_id
    assert not ready.exists()


_SET_WRITES = (
    ("POST", "/sets", {"name": "gated"}),
    ("POST", "/sets/demo/image", {}),
    ("POST", "/sets/demo/move", {}),
    ("POST", "/sets/demo/caption", {}),
    ("POST", "/sets/demo/tags", {}),
    ("POST", "/sets/demo/rating", {}),
    ("POST", "/sets/demo/edit", {}),
    ("POST", "/sets/demo/undo", {}),
    ("POST", "/sets/demo/promote", {}),
    ("PUT", "/sets/demo", {}),
    ("DELETE", "/sets/demo/caption", {}),
)
_SET_READS = ("/sets", "/sets/demo", "/sets/demo/warnings", "/sets/demo/diversity")


def _http(base: str, method: str, path: str, token: str = "", body: dict | None = None):
    headers = {"Authorization": f"Bearer {token}"} if token else {}
    data = None if body is None else json.dumps(body).encode()
    request = urllib.request.Request(base + path, data=data, headers=headers, method=method)
    try:
        with urllib.request.urlopen(request) as response:
            return response.status, json.loads(response.read() or b"{}")
    except urllib.error.HTTPError as err:
        with err:
            raw = err.read()
            try:
                parsed = json.loads(raw) if raw else {}
            except ValueError:
                parsed = {"raw": raw.decode("utf-8", "replace")}
            return err.code, parsed


@needs_host()
def test_curate_set_writes_are_overseer_and_reads_stay_open(monkeypatch):
    tmp = tempfile.TemporaryDirectory()
    try:
        root = Path(tmp.name)
        monkeypatch.setenv("ROGUE_PLAY_DATA", str(root / "data"))
        monkeypatch.setenv("ROGUE_PLAY_HOT", str(root / "hot"))
        monkeypatch.setenv("CA_HOME", str(root / "ca"))
        for method, path, _body in _SET_WRITES:
            assert table.overseer_route(method, path), f"{method} {path}"
        for path in _SET_READS:
            assert not table.overseer_route("GET", path), path
        server = serve(port=0)
        try:
            base = f"http://127.0.0.1:{server.server_port}"
            overseer = bootstrap_overseer("owner")
            partner = save_account("helper", "partner")["token"]
            for method, path, body in _SET_WRITES:
                assert _http(base, method, path, body=body)[0] == 401, f"{method} {path}"
                assert _http(base, method, path, partner, body)[0] == 403, f"{method} {path}"
            assert _http(base, "GET", "/sets", partner)[0] == 200
            created = _http(base, "POST", "/sets", overseer, {"name": "gated"})
            assert created[0] == 201, created
        finally:
            server.shutdown()
            server.server_close()
    finally:
        tmp.cleanup()
