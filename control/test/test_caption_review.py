"""Exercise the real loopback caption routes with private, disposable reviews."""

import hashlib
import http.client
import json
import os
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import MagicMock
from urllib.parse import urlencode

import pytest
from src.artlab.png_edit import encode_png
from src.dashboard.review import caption_bundles, caption_review
from src.server import routes, serve
from src.server.accounts import bootstrap_overseer, save_account
from src.shared.errors import JobError

from rp_host import needs_host, needs_package


def _png(width: int) -> bytes:
    return encode_png(width, 1, 3, [bytearray((200, 125, 3) * width)])


def _validate(groups, trigger, brief):
    for group in groups:
        if group["caption"] == "stop-probe":
            raise ValueError(f"{group['_label']} blocked.")
        group["warning"] = group["caption"] == "flag-probe"
    if trigger:
        return {"images": sum(len(g["files"]) for g in groups), "with_trigger": 1}


def _request(port, route, *, data=None, status=200, token=None, **query):
    client = http.client.HTTPConnection("127.0.0.1", port, timeout=5)
    try:
        path = "/caption-review/" + route + "?" + urlencode(query)
        headers = {"Authorization": "Bearer " + token} if token else {}
        client.request(
            "GET" if data is None else "POST",
            path,
            body=None if data is None else json.dumps(data),
            headers=headers,
        )
        response = client.getresponse()
        raw = response.read()
        assert response.status == status, raw[:200]
        if response.headers["Content-Type"] == "image/png":
            return raw
        return json.loads(raw)
    finally:
        client.close()


@pytest.fixture
def review(tmp_path, monkeypatch):
    for key in ("CA_HOME", "ROGUE_PLAY_HOT", "ROGUE_PLAY_PLAYTESTS_DIR"):
        monkeypatch.setenv(key, str(tmp_path / key))
    monkeypatch.setenv("ROGUE_PLAY_DATA", str(tmp_path))
    monkeypatch.delenv("ROGUE_PLAY_CAPTION_ROOTS", raising=False)
    monkeypatch.delenv("ROGUE_PLAY_CAPTION_IMAGES", raising=False)
    # The host tests exercise the real filter and scanner. These routes also run standalone.
    policy = SimpleNamespace(
        validate=_validate,
        brief_warning=lambda text: text == "flag-probe",
        thumbnail=lambda data: _png(1),
    )
    monkeypatch.setattr(caption_review, "_host", lambda: policy)
    folder = tmp_path / "agent-scratch" / "set + 1" / "review" / "ready"
    (folder / "drafts").mkdir(parents=True)
    source = tmp_path / "training set"
    source.mkdir()
    hashes = {}
    links = []
    for i, name in enumerate(("main.png", "with &.png", "other.png"), 2):
        image = source / name
        image.write_bytes(_png(i))
        links.append(f'<img src="{image.as_uri()}">')
        hashes[name] = hashlib.sha256(image.read_bytes()).hexdigest()
        (folder / "drafts" / image.with_suffix(".txt").name).write_text("baseline\n")
    group = {"files": list(hashes), "caption": "baseline", "approved": None, "warning": False}
    document = {"brief": "first", "approved": None, "groups": [group], "sha256": hashes}
    (folder / "captions.json").write_text(json.dumps(document))
    (folder / "captions.html").write_text("".join(links))
    (folder.parent / "plan.json").write_text('{"trigger":"marker"}')
    (folder / "audit.json").write_text('{"v2":{"images":3}}')
    (folder / "bleed.json").write_text("{}")
    server = serve(port=0, catalog_bridge=MagicMock())
    try:
        port = server.server_port
        overseer = bootstrap_overseer("overseer")
        partner = save_account("partner", "partner")["token"]
        entries = _request(port, "bundles", token=overseer)["bundles"]
        assert len(entries) == 1 and entries[0]["label"] == "set + 1 / review / ready"
        uid = entries[0]["id"]
        loaded = _request(port, "load", bundle=uid, token=overseer)
        yield port, folder, source, loaded, overseer, partner
    finally:
        server.shutdown()
        server.server_close()


def test_caption_review_http_requires_overseer_after_bootstrap(review):
    port, _, _, data, overseer, partner = review
    bundle = data["bundle"]
    load = {"bundle": bundle}
    image = {"bundle": bundle, "file": "main.png"}
    _request(port, "load", status=401, **load)
    _request(port, "image", status=401, **image)
    _request(port, "save", data=data, status=401)
    _request(port, "load", token=partner, status=403, **load)
    _request(port, "image", token=partner, status=403, **image)
    _request(port, "save", data=data, token=partner, status=403)
    assert _request(port, "load", token=overseer, **load)["bundle"] == bundle
    assert _request(port, "image", token=overseer, **image).startswith(b"\x89PNG")
    saved = _request(port, "save", data=data, token=overseer)
    assert saved["bundle"] == bundle


def test_save_splits_overrides_syncs_drafts_and_keeps_provenance(review):
    port, folder, _, data, token, _ = review
    assert data["trigger"] == "marker" and not data["notices"]
    data.update(brief="flag-probe", approved=True)
    data["groups"][0].update(
        caption="marker",
        approved=False,
        overrides={"with &.png": "flag-probe", "other.png": "flag-probe"},
    )
    result = _request(port, "save", data=data, token=token)
    assert result == _request(port, "load", bundle=data["bundle"], token=token)
    assert result["revision"] != data["revision"] and result["notices"]
    on_disk = json.loads((folder / "captions.json").read_text())
    assert on_disk["sha256"] == data["sha256"]
    assert on_disk["brief"] == "flag-probe" and on_disk["approved"] is True
    assert "revision" not in on_disk
    group, split = on_disk["groups"]
    assert group == {
        "files": ["main.png"],
        "caption": "marker",
        "warning": False,
        "approved": False,
    }
    assert split == {
        "files": ["with &.png", "other.png"],
        "caption": "flag-probe",
        "warning": True,
        "approved": False,
    }
    for group in on_disk["groups"]:
        for name in group["files"]:
            assert (folder / "drafts" / Path(name).with_suffix(".txt")).read_text() == (
                group["caption"] + "\n"
            )
    assert json.loads((folder / "audit.json").read_text()) == {
        "v2": {"images": 3},
        "draft": {"images": 3, "with_trigger": 1},
    }
    assert (folder / "bleed.json").read_text() == "{}"
    assert "Reload" in _request(port, "save", data=data, status=409, token=token)["error"]


def test_private_images_and_relocation(review, monkeypatch):
    port, _, source, data, token, _ = review
    args = {"bundle": data["bundle"], "file": "with &.png"}
    assert _request(port, "image", size="thumb", token=token, **args) == _png(1)
    assert _request(port, "image", size="full", token=token, **args) == _png(3)
    _request(port, "image", bundle=data["bundle"], file="../outside.png", status=404, token=token)
    _request(port, "load", bundle=data["bundle"] + "/../../ready", status=404, token=token)
    relocated = source.rename(source.with_name("relocated"))
    _request(port, "image", status=404, token=token, **args)
    monkeypatch.setenv("ROGUE_PLAY_CAPTION_IMAGES", str(relocated))
    assert _request(port, "image", size="full", token=token, **args) == _png(3)
    (relocated / args["file"]).write_bytes(_png(8))
    _request(port, "image", size="full", status=409, token=token, **args)


def test_configured_root_large_edit_and_no_trigger(review, monkeypatch):
    port, folder, _, data, token, _ = review
    (folder.parent / "plan.json").unlink()
    monkeypatch.setenv("ROGUE_PLAY_CAPTION_ROOTS", str(folder))
    bundle = _request(port, "bundles", token=token)["bundles"][0]["id"]
    data = _request(port, "load", bundle=bundle, token=token)
    assert data["notices"]
    data["brief"] = "description " * 6000
    assert _request(port, "save", data=data, token=token)["brief"] == data["brief"]
    assert (folder / "audit.json").read_text() == '{"v2":{"images":3}}'


def test_new_bundle_can_use_a_plan_without_html(review):
    port, folder, source, data, token, _ = review
    (folder / "captions.html").unlink()
    source.rename(folder / "relocated")
    (folder / "plan.json").write_text('{"trigger":"marker","images":"relocated"}')
    assert _request(
        port, "image", bundle=data["bundle"], file="other.png", size="full", token=token
    ) == _png(4)


def test_caption_config_path_cannot_leave_the_bundle(tmp_path, monkeypatch):
    monkeypatch.delenv("ROGUE_PLAY_CAPTION_IMAGES", raising=False)
    folder = tmp_path / "bundle"
    inside = folder / "images"
    outside = tmp_path / "outside"
    inside.mkdir(parents=True)
    outside.mkdir()
    assert caption_bundles.images(folder, {"images": "images"}, {}, "main.png") == inside.resolve()
    for source in (str(outside), "../outside", ".."):
        with pytest.raises(JobError, match="stay inside the review bundle"):
            caption_bundles.images(folder, {"images": source}, {}, "main.png")
    monkeypatch.setenv("ROGUE_PLAY_CAPTION_IMAGES", str(outside))
    assert caption_bundles.images(folder, {"images": str(outside)}, {}, "main.png") == outside


def _snapshot(folder):
    return {f: f.read_bytes() for f in folder.rglob("*") if f.is_file()}


def test_rejected_edits_and_write_failure_leave_every_file_unchanged(review, monkeypatch):
    port, folder, _, data, token, _ = review
    before = _snapshot(folder)
    for patch, status in (
        ({"approved": 1}, 400),
        ({"files": ["../outside.png"]}, 400),
        ({"overrides": {"missing.png": "probe"}}, 400),
        ({"caption": ""}, 400),
        ({"overrides": {"main.png": "stop-probe"}}, 422),
    ):
        result = _request(
            port,
            "save",
            data={**data, "groups": [{**data["groups"][0], **patch}]},
            status=status,
            token=token,
        )
        if status == 422:
            assert "Group 1 · main.png" in result["error"]
    _request(port, "save", data={**data, "sha256": {}}, status=400, token=token)
    assert _snapshot(folder) == before
    replace = os.replace

    def fail_manifest(src, dst):
        if dst == folder / "captions.json":
            raise OSError("test failure")
        return replace(src, dst)

    monkeypatch.setattr(os, "replace", fail_manifest)
    data["groups"][0]["caption"] = "changed"
    _request(port, "save", data=data, status=500, token=token)
    assert _snapshot(folder) == before


def test_refuse_linked_draft_and_false_image(review):
    port, folder, source, data, token, _ = review
    target = source / "original.txt"
    draft = folder / "drafts" / "main.txt"
    draft.rename(target)
    draft.symlink_to(target)
    _request(port, "save", data=data, status=400, token=token)
    assert target.read_text() == "baseline\n"
    (source / "main.png").write_bytes(b"not an image")
    doc = json.loads((folder / "captions.json").read_text())
    doc["sha256"]["main.png"] = hashlib.sha256(b"not an image").hexdigest()
    (folder / "captions.json").write_text(json.dumps(doc))
    _request(
        port, "image", bundle=data["bundle"], file="main.png", size="full", status=415, token=token
    )


def test_private_routes():
    for path in ("load", "bundles", "image"):
        assert routes.overseer_read("GET", "/caption-review/" + path)
    assert routes.overseer_route("POST", "/caption-review/save")


def test_load_and_save_count_clip_tokens_before_write(review):
    port, folder, _, data, token, _ = review
    audit = data["token_audit"]
    assert audit["limit"] == 75
    assert audit["rows"]
    assert audit["rows"][0]["caption"] == "baseline"
    assert audit["rows"][0]["tokens"] >= 1
    assert audit["rows"][0]["over_75"] is False
    before = (folder / "captions.json").read_text()
    long_caption = " ".join(["tag"] * 80)
    data["groups"][0]["caption"] = long_caption
    saved = _request(port, "save", data=data, token=token)
    flagged = saved["token_audit"]["over_75"]
    assert flagged and flagged[0]["tokens"] > 75
    assert any("75 CLIP tokens" in notice for notice in saved["notices"])
    assert (folder / "drafts" / "main.txt").read_text() == long_caption + "\n"
    assert (folder / "captions.json").read_text() != before
    on_disk = json.loads((folder / "captions.json").read_text())
    assert "token_audit" not in on_disk
    assert on_disk["groups"][0]["caption"] == long_caption


@needs_host("host/src/review/caption_review.py")
@needs_package("PIL")
@needs_package("numpy")
def test_host_scan_and_thumbnail_over_http(review, monkeypatch):
    from host.src.review import caption_review as host

    monkeypatch.setattr(caption_review, "_host", lambda: host)
    port, _, _, data, token, _ = review
    data["groups"][0].update(caption="marker", overrides={"other.png": "probe"})
    stored = _request(port, "save", data=data, token=token)
    assert [g["warning"] for g in stored["groups"]] == [False, False]
    assert stored["audit"]["draft"]["with_trigger"] == 2
    assert stored["audit"]["draft"]["without_trigger"] == 1
    assert _request(port, "image", bundle=data["bundle"], file="other.png", token=token).startswith(
        b"\x89PNG"
    )
