"""Overseer POST /catalog/images/{id}/adult-review persists passed/failed on the catalog row."""

from __future__ import annotations

import json
import os
import sqlite3
import tempfile
import unittest
import urllib.error
import urllib.request
from pathlib import Path
from unittest import mock

from src.server import serve
from src.server.accounts import bootstrap_overseer, save_account


class CatalogAdultReviewTests(unittest.TestCase):
    def setUp(self) -> None:
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        env = mock.patch.dict(os.environ, {
            "ROGUE_PLAY_DATA": str(self.root / "data"),
            "ROGUE_PLAY_HOT": str(self.root / "hot"),
        })
        env.start()
        self.addCleanup(env.stop)
        self.catalog = self.root / "hot" / "catalog" / "index" / "catalog.sqlite3"
        self.catalog.parent.mkdir(parents=True)
        self.blob = self.root / "hot" / "blob.bin"
        self.blob.write_bytes(b"pixels")
        conn = sqlite3.connect(self.catalog)
        conn.execute(
            "CREATE TABLE images (id TEXT PRIMARY KEY, adult_review TEXT, blob_path TEXT)"
        )
        conn.execute(
            "INSERT INTO images (id, adult_review, blob_path) VALUES (?, ?, ?)",
            ("img-1", None, str(self.blob)),
        )
        conn.commit()
        conn.close()
        self.overseer = bootstrap_overseer("overseer")
        self.partner = save_account("partner", "partner")["token"]
        self.server = serve(port=0)
        self.addCleanup(self.server.server_close)
        self.addCleanup(self.server.shutdown)
        self.base = f"http://127.0.0.1:{self.server.server_port}"

    def call(self, method, path, payload=None, token=None):
        data = json.dumps(payload).encode() if payload is not None else None
        headers = {"Authorization": f"Bearer {token}"} if token else {}
        if data is not None:
            headers["Content-Type"] = "application/json"
        request = urllib.request.Request(self.base + path, data=data, method=method, headers=headers)
        try:
            response = urllib.request.urlopen(request, timeout=30)
        except urllib.error.HTTPError as exc:
            response = exc
        with response:
            raw = response.read()
        try:
            return response.status, json.loads(raw)
        except ValueError:
            return response.status, raw

    def _row(self) -> sqlite3.Row:
        conn = sqlite3.connect(self.catalog)
        conn.row_factory = sqlite3.Row
        try:
            return conn.execute("SELECT adult_review, blob_path FROM images WHERE id = 'img-1'").fetchone()
        finally:
            conn.close()

    def test_overseer_can_record_passed_and_failed(self) -> None:
        status, body = self.call(
            "POST", "/catalog/images/img-1/adult-review",
            {"state": "passed", "notes": "looks adult"}, self.overseer)
        self.assertEqual(status, 200, body)
        self.assertEqual(body["adult_review"]["state"], "passed")
        stored = json.loads(self._row()["adult_review"])
        self.assertEqual(stored["state"], "passed")
        self.assertEqual(stored["notes"], "looks adult")
        self.assertTrue(self.blob.is_file())

        status, body = self.call(
            "POST", "/catalog/images/img-1/adult-review",
            {"state": "approved", "notes": "alias"}, self.overseer)
        self.assertEqual(status, 200, body)
        self.assertEqual(body["adult_review"]["state"], "passed")

        status, body = self.call(
            "POST", "/catalog/images/img-1/adult-review",
            {"state": "failed", "notes": "not adult"}, self.overseer)
        self.assertEqual(status, 200, body)
        self.assertEqual(body["adult_review"]["state"], "failed")
        stored = json.loads(self._row()["adult_review"])
        self.assertEqual(stored["state"], "failed")
        self.assertFalse(self.blob.exists())

    def test_partner_cannot_post_adult_review(self) -> None:
        status, _ = self.call(
            "POST", "/catalog/images/img-1/adult-review",
            {"state": "passed"}, self.partner)
        self.assertEqual(status, 403)
        self.assertIsNone(self._row()["adult_review"])

    def test_unknown_image_is_404(self) -> None:
        status, body = self.call(
            "POST", "/catalog/images/missing/adult-review",
            {"state": "rejected"}, self.overseer)
        self.assertEqual(status, 404, body)

    def test_failed_review_does_not_delete_a_blob_outside_hot(self) -> None:
        outside = self.root / "outside.bin"
        outside.write_bytes(b"keep")
        conn = sqlite3.connect(self.catalog)
        conn.execute("UPDATE images SET blob_path = ? WHERE id = 'img-1'", (str(outside),))
        conn.commit()
        conn.close()
        status, body = self.call(
            "POST", "/catalog/images/img-1/adult-review",
            {"state": "failed"}, self.overseer)
        self.assertEqual(status, 400, body)
        self.assertTrue(outside.is_file())
