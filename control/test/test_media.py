"""Media browser: sandbox, kinds, take records, verdict log, HTTP Range."""

from __future__ import annotations

import fcntl
import hashlib
import json
import os
import tempfile
import threading
import unittest
import urllib.error
import urllib.request
from pathlib import Path
from unittest.mock import patch

from src.agents.routes import ANY, OVERSEER
from src.dashboard.review import media, meta, seen
from src.server import routes, serve
from src.server.accounts import bootstrap_overseer, save_account
from src.shared.errors import JobError


class MediaTests(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self._tmp.cleanup)
        base = Path(self._tmp.name)
        self.clips = base / "clips"
        (self.clips / "cut").mkdir(parents=True)
        (self.clips / "cut" / "take_seed7.ogv").write_bytes(bytes(range(200)))
        (self.clips / "cut" / "take_seed7.take.json").write_text(json.dumps({"seed": 7, "branch": "fast"}))
        (self.clips / "cut" / "take_seed7.mp4").write_bytes(b"mp4data")
        (self.clips / "cut" / "notes.txt").write_text("no")
        (self.clips / "cut" / ".hidden.mp4").write_bytes(b"x")
        (base / "models").mkdir()
        (base / "models" / "prop.glb").write_bytes(b"glTF")
        self.ui = base / "ui"
        (self.ui / "icons").mkdir(parents=True)
        (self.ui / "icons" / "cost.png").write_bytes(b"\x89PNG\r\n\x1a\n")
        (self.ui / "icons" / "cost.svg").write_text("<svg xmlns='http://www.w3.org/2000/svg'/>")
        self.art_models = base / "art_models"
        (self.art_models / "props").mkdir(parents=True)
        (self.art_models / "props" / "lantern.glb").write_bytes(b"glTF")
        env = patch.dict(os.environ, {
            "ROGUE_PLAY_DATA": str(base / "data"),
            "ROGUE_PLAY_HOT": str(base / "hot"),
            "ROGUE_PLAY_MEDIA_CLIPS": str(self.clips),
            "ROGUE_PLAY_MEDIA_MODELS": str(base / "models"),
            "ROGUE_PLAY_MEDIA_CONCEPTS": str(base / "missing"),
            "ROGUE_PLAY_MEDIA_UI": str(self.ui),
            "ROGUE_PLAY_MEDIA_ART_MODELS": str(self.art_models),
            "ROGUE_PLAY_MEDIA_OUTFITS": str(base / "outfits"),
            "ROGUE_PLAY_MEDIA_IGP": "/nonexistent/igp",
        })
        env.start()
        self.addCleanup(env.stop)

    def test_listing_reports_truncation_before_the_slice(self):
        many = self.ui / "many"
        many.mkdir()
        for i in range(media._MAX + 1):
            (many / f"f{i:04d}.png").write_bytes(b"\x89PNG\r\n\x1a\n")
        listing = media.list_dir("ui", "many")
        self.assertEqual(len(listing["files"]), media._MAX)
        self.assertTrue(listing["truncated"])
        exact = self.ui / "exact"
        exact.mkdir()
        for i in range(media._MAX):
            (exact / f"f{i:04d}.png").write_bytes(b"\x89PNG\r\n\x1a\n")
        full = media.list_dir("ui", "exact")
        self.assertEqual(len(full["files"]), media._MAX)
        self.assertFalse(full["truncated"])

    def test_merged_listing_reports_truncation_before_the_slice(self):
        trees = {}
        for ident, prefix in (("tree-a", "a"), ("tree-b", "b")):
            root = Path(self._tmp.name) / ident
            folder = root / "game" / "art" / "ui" / "icons"
            folder.mkdir(parents=True)
            for i in range(300):
                (folder / f"{prefix}{i:04d}.png").write_bytes(b"\x89PNG\r\n\x1a\n")
            trees[ident] = root
        with patch.dict(os.environ, {"ROGUE_PLAY_MEDIA_UI": ""}), \
                patch.object(media.worktrees, "read_paths",
                             return_value=[("tree-a", trees["tree-a"]), ("tree-b", trees["tree-b"])]), \
                patch.object(media.worktrees, "path_for", side_effect=trees.__getitem__):
            listing = media.list_dir("ui", "icons")
        self.assertEqual(len(listing["files"]), media._MAX)
        self.assertTrue(listing["truncated"])
        self.assertIsNone(listing["worktree"])

    def test_mark_dir_seen_walks_past_the_listing_cap(self):
        many = self.ui / "many"
        many.mkdir()
        for i in range(media._MAX + 1):
            (many / f"f{i:04d}.png").write_bytes(b"\x89PNG\r\n\x1a\n")
        listing = media.list_dir("ui", "many")
        self.assertEqual(len(listing["files"]), media._MAX)
        self.assertTrue(listing["truncated"])
        marked = media.mark_dir_seen("ui", "many", None, False)
        self.assertEqual(marked["files"], media._MAX + 1)
        self.assertEqual(marked["marked"], media._MAX + 1)
        self.assertFalse(marked["capped"])
        last = f"f{media._MAX:04d}.png"
        self.assertTrue(media.file_info("ui", f"many/{last}"))
        opened = media.seen.index()
        self.assertIn(("ui", "", f"many/{last}"), opened)

    def test_omitted_worktree_file_lookup_uses_the_read_set(self):
        trees = {}
        for ident, payload in (("tree-a", b"READPNG"), ("tree-b", b"WRITEPNG")):
            root = Path(self._tmp.name) / ident
            folder = root / "game" / "art" / "concepts"
            folder.mkdir(parents=True)
            (folder / "card.png").write_bytes(payload)
            trees[ident] = root
        with patch.dict(os.environ, {"ROGUE_PLAY_MEDIA_CONCEPTS": ""}), \
                patch.object(media.worktrees, "read_paths",
                             return_value=[("tree-a", trees["tree-a"])]), \
                patch.object(media.worktrees, "path_for", side_effect=trees.__getitem__), \
                patch.object(media.worktrees, "write_path", return_value=trees["tree-b"]):
            listing = media.list_dir("concepts", "")
            path, _ = media.file_info("concepts", "card.png")
        self.assertEqual([f["name"] for f in listing["files"]], ["card.png"])
        self.assertEqual(path.read_bytes(), b"READPNG")

    def test_file_lookup_rejects_unknown_worktree_and_keeps_a_named_tree(self):
        trees = {}
        for ident, payload in (("tree-a", b"READPNG"), ("tree-b", b"ASKEDPNG")):
            root = Path(self._tmp.name) / ident
            folder = root / "game" / "art" / "concepts"
            folder.mkdir(parents=True)
            (folder / "card.png").write_bytes(payload)
            trees[ident] = root

        def path_for(ident: str):
            if ident not in trees:
                raise JobError("unknown worktree", 404)
            return trees[ident]

        with patch.dict(os.environ, {"ROGUE_PLAY_MEDIA_CONCEPTS": ""}), \
                patch.object(media.worktrees, "read_paths",
                             return_value=[("tree-a", trees["tree-a"])]), \
                patch.object(media.worktrees, "path_for", side_effect=path_for), \
                patch.object(media.worktrees, "write_path", return_value=trees["tree-b"]):
            with self.assertRaises(JobError) as missing:
                media.file_info("concepts", "card.png", "no-such-tree")
            self.assertEqual(missing.exception.status, 404)
            path, _ = media.file_info("concepts", "card.png", "tree-b")
        self.assertEqual(path.read_bytes(), b"ASKEDPNG")

    def test_omitted_worktree_file_lookup_follows_the_read_set(self):
        trees = {}
        for ident, payload in (("read", b"read"), ("write", b"write"), ("other", b"other")):
            root = Path(self._tmp.name) / ident
            folder = root / "game" / "art" / "ui" / "icons"
            folder.mkdir(parents=True)
            (folder / "mark.png").write_bytes(b"\x89PNG\r\n\x1a\n" + payload)
            trees[ident] = root
        env = {"ROGUE_PLAY_MEDIA_UI": ""}
        with patch.dict(os.environ, env), \
                patch.object(media.worktrees, "read_paths",
                             return_value=[("read", trees["read"])]), \
                patch.object(media.worktrees, "write_path", return_value=trees["write"]), \
                patch.object(media.worktrees, "path_for", side_effect=trees.__getitem__):
            path, _mime = media.file_info("ui", "icons/mark.png")
            self.assertEqual(path.read_bytes()[-4:], b"read")
            named, _mime = media.file_info("ui", "icons/mark.png", "other")
            self.assertEqual(named.read_bytes()[-5:], b"other")
        with patch.dict(os.environ, env), \
                patch.object(media.worktrees, "read_paths",
                             return_value=[("read", trees["read"]), ("write", trees["write"])]), \
                patch.object(media.worktrees, "write_path", return_value=trees["write"]), \
                patch.object(media.worktrees, "path_for", side_effect=trees.__getitem__):
            with self.assertRaises(JobError) as ctx:
                media.file_info("ui", "icons/mark.png")
            self.assertIn("worktree is required", str(ctx.exception))
            path, _mime = media.file_info("ui", "icons/mark.png", "read")
            self.assertEqual(path.read_bytes()[-4:], b"read")

    def test_merged_listing_reraises_an_invalid_path(self):
        trees = {}
        for ident in ("tree-a", "tree-b"):
            root = Path(self._tmp.name) / ident
            (root / "game" / "art" / "ui" / "icons").mkdir(parents=True)
            trees[ident] = root
        with patch.dict(os.environ, {"ROGUE_PLAY_MEDIA_UI": ""}), \
                patch.object(media.worktrees, "read_paths",
                             return_value=[("tree-a", trees["tree-a"]), ("tree-b", trees["tree-b"])]), \
                patch.object(media.worktrees, "path_for", side_effect=trees.__getitem__):
            missing = media.list_dir("ui", "missing-folder")
            self.assertEqual(missing["files"], [])
            self.assertEqual(missing["dirs"], [])
            with self.assertRaises(JobError) as ctx:
                media.list_dir("ui", "../etc")
            self.assertIn("invalid media path", str(ctx.exception))


    def test_review_writes_are_overseer_only(self):
        for path in ("/media/verdict", "/media/seen", "/media/seen/dir",
                     "/media/meta", "/media/meta/sync"):
            row, _args = routes.find("POST", path)
            self.assertEqual(row.role, OVERSEER, path)
        self.assertEqual(routes.find("GET", "/media/meta")[0].role, ANY)
        self.assertEqual(routes.find("GET", "/media/list")[0].role, ANY)

    def test_listing_kinds_and_hidden(self):
        top = media.list_dir("clips", "")
        self.assertEqual(top["dirs"], ["cut"])
        files = {f["name"]: f for f in media.list_dir("clips", "cut")["files"]}
        self.assertEqual(sorted(files), ["take_seed7.mp4", "take_seed7.ogv"])
        self.assertEqual(files["take_seed7.ogv"]["kind"], "video")
        self.assertTrue(files["take_seed7.ogv"]["has_record"])
        self.assertEqual(media.list_dir("models", "")["files"][0]["kind"], "model")
        self.assertEqual(media.list_dir("concepts", "")["files"], [])  # missing root is empty, not an error
        ui_files = {f["name"]: f for f in media.list_dir("ui", "icons")["files"]}
        self.assertEqual(sorted(ui_files), ["cost.png", "cost.svg"])
        self.assertEqual(ui_files["cost.png"]["kind"], "image")
        self.assertEqual(ui_files["cost.svg"]["kind"], "image")
        art_model_files = media.list_dir("art_models", "props")["files"]
        self.assertEqual([(f["name"], f["kind"]) for f in art_model_files], [("lantern.glb", "model")])
        root_ids = {r["id"]: r["present"] for r in media.list_roots()["roots"]}
        self.assertTrue(root_ids["ui"])
        self.assertTrue(root_ids["art_models"])

    def test_missing_folder_and_unknown_worktree_are_empty(self):
        missing = media.list_dir("clips", "layered-gt-w1/adult_f_tpose")
        self.assertEqual(missing["files"], [])
        self.assertEqual(missing["dirs"], [])
        self.assertEqual(missing["path"], "layered-gt-w1/adult_f_tpose")
        with patch.dict(os.environ, {"ROGUE_PLAY_MEDIA_MODELS": ""}):
            gone = media.list_dir("models", "layered-gt-w1/adult_f_tpose", "no-such-tree")
        self.assertEqual(gone["files"], [])
        self.assertEqual(gone["dirs"], [])
        self.assertEqual(gone["worktree"], "no-such-tree")
        with self.assertRaises(JobError):
            media.list_dir("nope", "")

    def test_media_worktree_listing_alias(self):
        row, args = routes.find("GET", "/media/art-lab")
        self.assertEqual((row.path, args), ("/media/{worktree}", ("art-lab",)))
        for reserved in ("/media/list", "/media/file", "/media/meta"):
            self.assertEqual(routes.find("GET", reserved)[0].path, reserved)
        self.assertTrue(routes.claims("GET", "/media/art-lab"))
        self.assertTrue(routes.claims("GET", "/media/list"))
        status, body, ctype = routes.handle(
            "GET", "/media/art-lab",
            {"root": ["models"], "dir": ["layered-gt-w1/adult_f_tpose"], "worktree": ["art-lab"]},
            None, b"", None,
        )
        self.assertEqual((status, ctype.split(";")[0]), (200, "application/json"))
        self.assertEqual(body["root"], "models")
        self.assertEqual(body["path"], "layered-gt-w1/adult_f_tpose")
        self.assertEqual(body["files"], [])
        self.assertEqual(body["dirs"], [])
        self.assertEqual(body["worktree"], "art-lab")

    def test_mark_dir_seen_is_recursive_idempotent_and_keeps_verdicts(self):
        (self.ui / "icons" / "sub").mkdir()
        (self.ui / "icons" / "sub" / "deep.png").write_bytes(b"\x89PNG\r\n\x1a\n")
        media.save_verdict("ui", "icons/cost.png", "keep", "", False, None)
        first = media.mark_dir_seen("ui", "icons", None, True)
        self.assertEqual(first["files"], 3)
        self.assertEqual(first["marked"], 3)
        self.assertEqual(first["folders"], 2)
        listing = media.list_dir("ui", "icons")
        self.assertTrue(all(f["seen"] for f in listing["files"]))
        self.assertTrue(media.list_dir("ui", "icons/sub")["files"][0]["seen"])
        again = media.mark_dir_seen("ui", "icons", None, True)
        self.assertEqual(again["marked"], 0)
        self.assertFalse(again["truncated"])
        self.assertEqual(len(media.latest_verdicts("ui")["verdicts"]), 1)  # seen never writes a verdict

    def test_mark_dir_seen_not_recursive_and_rejects_bad_input(self):
        (self.ui / "icons" / "sub").mkdir()
        (self.ui / "icons" / "sub" / "deep.png").write_bytes(b"\x89PNG\r\n\x1a\n")
        out = media.mark_dir_seen("ui", "icons", None, False)
        self.assertEqual(out["files"], 2)
        self.assertFalse(media.list_dir("ui", "icons/sub")["files"][0]["seen"])
        with self.assertRaises(JobError):
            media.mark_dir_seen("nope", "", None, True)
        with self.assertRaises(JobError):
            media.mark_dir_seen("ui", "../etc", None, True)

    def test_ui_and_art_models_file_info_and_verdict(self):
        path, mime = media.file_info("ui", "icons/cost.svg")
        self.assertEqual(path.name, "cost.svg")
        self.assertEqual(mime, "image/svg+xml")
        model_path, model_mime = media.file_info("art_models", "props/lantern.glb")
        self.assertEqual(model_path.name, "lantern.glb")
        self.assertEqual(model_mime, "model/gltf-binary")
        saved = media.save_verdict("ui", "icons/cost.png", "keep", "crisp at 32px", True)
        self.assertEqual((saved["root"], saved["verdict"]), ("ui", "keep"))
        saved_model = media.save_verdict("art_models", "props/lantern.glb", "maybe", "check silhouette", False)
        self.assertEqual((saved_model["root"], saved_model["verdict"]), ("art_models", "maybe"))
        self.assertEqual(len(media.latest_verdicts("ui")["verdicts"]), 1)
        self.assertEqual(len(media.latest_verdicts("art_models")["verdicts"]), 1)
        with self.assertRaises(JobError):
            media.file_info("ui", "../clips/cut/take_seed7.ogv")

    def test_sandbox(self):
        for bad in ("../x", "cut/../../x", "/etc", "cut/..", "a\\b"):
            with self.assertRaises(JobError, msg=bad):
                media.list_dir("clips", bad)
        with self.assertRaises(JobError):
            media.list_dir("nope", "")
        with self.assertRaises(JobError):
            media.file_info("clips", "cut/notes.txt")
        outside = Path(self._tmp.name) / "secret.png"
        outside.write_bytes(b"x")
        (self.clips / "link.png").symlink_to(outside)
        with self.assertRaises(JobError):
            media.file_info("clips", "link.png")

    def test_record_beside_clip(self):
        self.assertEqual(media.record("clips", "cut/take_seed7.ogv")["record"], {"seed": 7, "branch": "fast"})
        # the same record serves the mp4 and the ogv of one take
        self.assertEqual(media.record("clips", "cut/take_seed7.mp4")["record"]["seed"], 7)
        self.assertIsNone(media.record("models", "prop.glb")["record"])

    def test_verdicts_latest_wins_and_validates(self):
        media.save_verdict("clips", "cut/take_seed7.ogv", "maybe", "blade grows", False)
        media.save_verdict("clips", "cut/take_seed7.ogv", "reject", " blade too long ", True)
        rows = media.latest_verdicts("clips")["verdicts"]
        latest = next(row for row in rows if row["path"] == "cut/take_seed7.ogv")
        self.assertEqual((latest["verdict"], latest["note"], latest["watched_all"]), ("reject", "blade too long", True))
        self.assertEqual(media.latest_verdicts("clips", "other")["verdicts"], [])
        with self.assertRaises(JobError):
            media.save_verdict("clips", "cut/take_seed7.ogv", "winner", "", False)
        with self.assertRaises(JobError):
            media.save_verdict("clips", "cut/missing.ogv", "keep", "", False)

    def test_verdict_score_optional_and_validated(self):
        media.save_verdict("clips", "cut/take_seed7.ogv", "keep", "", False)
        self.assertNotIn("score", media.latest_verdicts("clips")["verdicts"][0])
        media.save_verdict("clips", "cut/take_seed7.ogv", "keep", "", False, score=3)
        self.assertEqual(media.latest_verdicts("clips")["verdicts"][0]["score"], 3)
        media.save_verdict("clips", "cut/take_seed7.ogv", "maybe", "", False, score=0)
        self.assertEqual(media.latest_verdicts("clips")["verdicts"][0]["score"], 0)
        media.save_verdict("clips", "cut/take_seed7.ogv", "maybe", "", False)
        self.assertIsNone(media.latest_verdicts("clips")["verdicts"][0].get("score"))
        for bad in (5, -1, True, 2.0, "3"):
            with self.assertRaises(JobError) as ctx:
                media.save_verdict("clips", "cut/take_seed7.ogv", "keep", "", False, score=bad)
            self.assertIn("score must be an integer from 0 to 4", str(ctx.exception))
        lines = media._log().read_text(encoding="utf-8").splitlines()
        self.assertEqual(len(lines), 4)

    def test_digest_tracks_bytes_without_hashing_listings(self):
        path = self.ui / "icons/cost.png"
        original = path.stat()
        digest = hashlib.sha256(path.read_bytes()).hexdigest()
        initial = media.list_dir("ui", "icons")["files"][0]
        before = media.unreviewed()["total"]
        row = media.save_verdict("ui", "icons/cost.png", "keep", "", False, score=0,
                                 wrong_for_character=True, sha256=digest, revision=initial["revision"])
        self.assertEqual(row["sha256"], digest)
        with patch("hashlib.file_digest", side_effect=AssertionError("bulk hashing")):
            current = media.list_dir("ui", "icons")["files"][0]
            self.assertTrue(current["reviewed"])
            self.assertTrue(current["wrong_for_character"])
            self.assertEqual(current["score"], 0)
            self.assertEqual(media.latest_verdicts("ui")["verdicts"], [row])
            self.assertEqual(media.unreviewed()["total"], before - 1)
            # Same name, same size and same mtime, but a different file.
            replacement = path.with_suffix(".new")
            replacement.write_bytes(b"x" * original.st_size)
            os.utime(replacement, ns=(original.st_atime_ns, original.st_mtime_ns))
            replacement.replace(path)
            fresh = media.list_dir("ui", "icons")["files"][0]
            self.assertFalse(fresh["reviewed"])
            self.assertNotIn("wrong_for_character", fresh)
            self.assertNotIn("score", fresh)
            self.assertEqual(media.latest_verdicts("ui")["verdicts"], [])
            self.assertEqual(media.unreviewed()["total"], before)
        for stale in ({"sha256": digest}, {"revision": initial["revision"]}):
            with self.assertRaises(JobError) as ctx:
                media.save_verdict("ui", "icons/cost.png", "keep", "", False, **stale)
            self.assertEqual(ctx.exception.status, 409)
        self.assertEqual(media._read_log(), [row])
        legacy_client = media.save_verdict("ui", "icons/cost.png", "keep", "", False)
        self.assertNotIn("wrong_for_character", legacy_client)
        self.assertNotEqual(row["sha256"], legacy_client["sha256"])
        self.assertEqual(media._read_log(), [row, legacy_client])

    def test_verdict_legacy_row_and_boolean_flag(self):
        old = {"path": "icons/cost.png", "root": "ui", "verdict": "maybe", "size": 8}
        media._log().write_text(json.dumps(old) + "\n", encoding="utf-8")
        self.assertEqual(media.latest_verdicts("ui")["verdicts"], [old])
        self.assertTrue(media.list_dir("ui", "icons")["files"][0]["reviewed"])
        for bad in (1, "false", [], 0):
            with self.assertRaises(JobError):
                media.save_verdict("ui", "icons/cost.png", "keep", "", False,
                                   wrong_for_character=bad)
        new = media.save_verdict("ui", "icons/cost.png", "reject", "", False,
                                 wrong_for_character=False)
        self.assertIs(new["wrong_for_character"], False)
        self.assertNotIn("score", new)
        self.assertEqual(media._read_log(), [old, new])

    def test_replacement_during_digest_does_not_save(self):
        real_digest = hashlib.file_digest

        def replace(stream, algo):
            digest = real_digest(stream, algo)
            (self.ui / "icons/cost.png").write_bytes(b"changed")
            return digest

        with patch("hashlib.file_digest", side_effect=replace), self.assertRaises(JobError) as ctx:
            media.save_verdict("ui", "icons/cost.png", "keep", "", False)
        self.assertEqual(ctx.exception.status, 409)
        self.assertEqual(media._read_log(), [])

    def test_http_range_and_verdict(self):
        headers = {"Authorization": "Bearer " + bootstrap_overseer("test-overseer")}
        server = serve("127.0.0.1", 0)
        self.addCleanup(server.server_close)
        self.addCleanup(server.shutdown)
        host, port = server.server_address[:2]
        base = f"http://{host}:{port}"
        url = f"{base}/media/file?root=clips&path=cut/take_seed7.ogv"
        with urllib.request.urlopen(urllib.request.Request(url, headers=headers)) as r:
            self.assertEqual((r.status, r.headers["Content-Type"], r.headers["Accept-Ranges"]), (200, "video/ogg", "bytes"))
            self.assertEqual(len(r.read()), 200)
        with urllib.request.urlopen(urllib.request.Request(url, headers={**headers, "Range": "bytes=10-19"})) as r:
            self.assertEqual(r.status, 206)
            self.assertEqual(r.headers["Content-Range"], "bytes 10-19/200")
            self.assertEqual(r.read(), bytes(range(10, 20)))
        with urllib.request.urlopen(urllib.request.Request(url, headers={**headers, "Range": "bytes=-5"})) as r:
            self.assertEqual(r.read(), bytes(range(195, 200)))
        with self.assertRaises(urllib.error.HTTPError) as ctx:
            urllib.request.urlopen(urllib.request.Request(url, headers={**headers, "Range": "bytes=500-"}))
        self.assertEqual(ctx.exception.code, 416)
        ctx.exception.close()
        with self.assertRaises(urllib.error.HTTPError) as ctx:
            urllib.request.urlopen(urllib.request.Request(f"{base}/media/file?root=clips&path=../x", headers=headers))
        self.assertEqual(ctx.exception.code, 400)
        ctx.exception.close()
        body = json.dumps({"root": "clips", "path": "cut/take_seed7.ogv", "verdict": "keep", "note": "ok",
                           "watched_all": True, "wrong_for_character": True, "score": 4,
                           "sha256": hashlib.sha256(bytes(range(200))).hexdigest()}).encode()
        req = urllib.request.Request(f"{base}/media/verdict", data=body, method="POST",
                                     headers={**headers, "content-type": "application/json"})
        with urllib.request.urlopen(req) as r:
            saved = json.load(r)
            self.assertEqual(saved["verdict"], "keep")
            self.assertTrue(saved["wrong_for_character"])
            self.assertEqual(saved["score"], 4)
            self.assertEqual(saved["sha256"], hashlib.sha256(bytes(range(200))).hexdigest())
        with urllib.request.urlopen(urllib.request.Request(f"{base}/media/verdicts?root=clips", headers=headers)) as r:
            self.assertIn("cut/take_seed7.ogv", [row["path"] for row in json.load(r)["verdicts"]])

    def test_nan_verdict_body_is_400_and_is_not_stored(self):
        headers = {"Authorization": "Bearer " + bootstrap_overseer("test-overseer"),
                   "content-type": "application/json"}
        server = serve("127.0.0.1", 0)
        self.addCleanup(server.server_close)
        self.addCleanup(server.shutdown)
        host, port = server.server_address[:2]
        before = media._read_log()
        for raw in (b'{"root": "clips", "path": "cut/take_seed7.ogv", "verdict": "keep", "score": NaN}',
                    b'{"root": "clips", "path": "cut/take_seed7.ogv", "verdict": "keep", "n": Infinity}'):
            req = urllib.request.Request(f"http://{host}:{port}/media/verdict", data=raw,
                                         method="POST", headers=headers)
            with self.assertRaises(urllib.error.HTTPError) as ctx:
                urllib.request.urlopen(req)
            self.assertEqual(ctx.exception.code, 400)
            self.assertEqual(json.loads(ctx.exception.read()), {"error": "body must be JSON"})
            ctx.exception.close()
        self.assertEqual(media._read_log(), before)

    def test_verdict_and_meta_appends_take_an_exclusive_lock(self):
        held: list[int] = []
        real = fcntl.flock

        def spy(fd, op):
            held.append(op)
            return real(fd, op)

        with patch("src.dashboard.review.media.fcntl.flock", side_effect=spy):
            media.save_verdict("ui", "icons/cost.png", "keep", "locked", False)
        self.assertIn(fcntl.LOCK_EX, held)
        self.assertTrue(media._log().with_suffix(".lock").is_file())

        held.clear()
        with patch("src.dashboard.review.meta.fcntl.flock", side_effect=spy):
            meta.save("ui", "icons/cost.png", None, {"note": "locked"}, sync=False)
        self.assertIn(fcntl.LOCK_EX, held)
        self.assertTrue(meta._log().with_suffix(".lock").is_file())

        errors: list[BaseException] = []

        def write_verdict(i: int) -> None:
            try:
                media.save_verdict("ui", "icons/cost.png", "maybe", f"thread-{i}", False)
            except BaseException as exc:  # noqa: BLE001 — collect from worker threads
                errors.append(exc)

        threads = [threading.Thread(target=write_verdict, args=(i,)) for i in range(12)]
        for thread in threads:
            thread.start()
        for thread in threads:
            thread.join()
        self.assertEqual(errors, [])
        lines = media._log().read_text(encoding="utf-8").splitlines()
        parsed = [json.loads(line) for line in lines]
        notes = {row.get("note") for row in parsed}
        self.assertTrue({f"thread-{i}" for i in range(12)} <= notes)

    def test_review_writes_refuse_a_partner(self):
        bootstrap_overseer("test-overseer")
        partner = save_account("pal", "partner")["token"]
        server = serve("127.0.0.1", 0)
        self.addCleanup(server.server_close)
        self.addCleanup(server.shutdown)
        host, port = server.server_address[:2]
        headers = {"Authorization": "Bearer " + partner, "content-type": "application/json"}
        for path, body in (
            ("/media/verdict", {"root": "clips", "path": "cut/take_seed7.ogv", "verdict": "keep"}),
            ("/media/seen", {"root": "clips", "path": "cut/take_seed7.ogv"}),
            ("/media/seen/dir", {"root": "ui", "dir": "icons"}),
            ("/media/meta", {"root": "ui", "path": "icons/cost.png"}),
            ("/media/meta/sync", {}),
        ):
            req = urllib.request.Request(
                f"http://{host}:{port}{path}", data=json.dumps(body).encode(),
                method="POST", headers=headers,
            )
            with self.assertRaises(urllib.error.HTTPError) as ctx:
                urllib.request.urlopen(req)
            self.assertEqual(ctx.exception.code, 403, path)
            ctx.exception.close()

    def test_corrupt_seen_store_is_not_replaced_by_mark(self):
        store = seen.store_path()
        kept = {"items": [
            {"root": "ui", "path": "icons/cost.png", "worktree": "", "seen_at": "2026-01-01T00:00:00Z"},
            {"root": "legacy", "path": "old.png", "worktree": "", "seen_at": "2026-01-01T00:00:00Z"},
        ]}
        store.write_text(json.dumps(kept), encoding="utf-8")
        media.mark_seen("ui", "icons/cost.svg")
        saved = json.loads(store.read_text(encoding="utf-8"))
        roots = {(row["root"], row["path"]) for row in saved["items"]}
        self.assertIn(("legacy", "old.png"), roots)
        self.assertIn(("ui", "icons/cost.png"), roots)
        self.assertIn(("ui", "icons/cost.svg"), roots)

        store.write_text("{not json", encoding="utf-8")
        with self.assertRaises(JobError) as ctx:
            media.mark_seen("ui", "icons/cost.png")
        self.assertEqual(ctx.exception.status, 409)
        self.assertEqual(store.read_text(encoding="utf-8"), "{not json")

        store.write_text('{"items": "nope"}', encoding="utf-8")
        with self.assertRaises(JobError):
            seen.mark("ui", "icons/cost.png")
        self.assertEqual(store.read_text(encoding="utf-8"), '{"items": "nope"}')

        store.write_text(json.dumps(kept), encoding="utf-8")
        with patch.object(Path, "read_text", side_effect=OSError("denied")):
            with self.assertRaises(JobError):
                seen.mark("ui", "icons/cost.svg")
        self.assertEqual(json.loads(store.read_text(encoding="utf-8")), kept)

    def test_mark_dir_seen_reports_listing_and_walk_caps(self):
        many = self.ui / "many"
        many.mkdir()
        for i in range(media._MAX + 1):
            (many / f"f{i:04d}.png").write_bytes(b"\x89PNG\r\n\x1a\n")
        marked = media.mark_dir_seen("ui", "many", None, False)
        self.assertEqual(marked["files"], media._MAX + 1)
        self.assertFalse(marked["truncated"])
        self.assertFalse(marked["capped"])

        walk = self.ui / "walk"
        walk.mkdir()
        (walk / "a.png").write_bytes(b"\x89PNG\r\n\x1a\n")
        (walk / "b.png").write_bytes(b"\x89PNG\r\n\x1a\n")
        (walk / "sub").mkdir()
        (walk / "sub" / "c.png").write_bytes(b"\x89PNG\r\n\x1a\n")
        with patch.object(media, "_MARK_DIR_CAP", 2):
            cut = media.mark_dir_seen("ui", "walk", None, True)
        self.assertEqual(cut["files"], 2)
        self.assertTrue(cut["truncated"])

    def test_merged_listing_skips_unknown_worktree_and_keeps_invalid_path(self):
        trees = {}
        for ident in ("tree-a", "tree-b"):
            root = Path(self._tmp.name) / ident
            folder = root / "game" / "art" / "ui" / "icons"
            folder.mkdir(parents=True)
            (folder / f"{ident}.png").write_bytes(b"\x89PNG\r\n\x1a\n")
            trees[ident] = root
        def path_for(ident):
            if ident == "gone":
                raise JobError("unknown worktree", 404)
            return trees[ident]
        with patch.dict(os.environ, {"ROGUE_PLAY_MEDIA_UI": ""}), \
                patch.object(media.worktrees, "read_paths",
                             return_value=[("tree-a", trees["tree-a"]), ("gone", Path("/nope")),
                                           ("tree-b", trees["tree-b"])]), \
                patch.object(media.worktrees, "path_for", side_effect=path_for):
            listing = media.list_dir("ui", "icons")
            names = {(f["name"], f.get("worktree")) for f in listing["files"]}
            self.assertEqual(names, {("tree-a.png", "tree-a"), ("tree-b.png", "tree-b")})
            with self.assertRaises(JobError) as ctx:
                media.list_dir("ui", "../etc")
            self.assertEqual(str(ctx.exception), "invalid media path")
            missing = media.list_dir("ui", "absent")
            self.assertEqual(missing["files"], [])
            self.assertEqual(missing["dirs"], [])


if __name__ == "__main__":
    unittest.main()
