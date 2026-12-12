"""Private cache boundary through the real HTTP handler using synthetic results."""

from __future__ import annotations

import http.client
import io
import tempfile
import threading
import unittest
from contextlib import closing, redirect_stderr
from http.server import ThreadingHTTPServer
from pathlib import Path
from unittest.mock import patch

from src.server.handler import ControlHandler
from src.shared.errors import JobError


class PrivateCacheTests(unittest.TestCase):
    def setUp(self):
        folder = self.enterContext(tempfile.TemporaryDirectory())
        self.preview = Path(folder, "preview.bin")
        self.preview.write_bytes(b"synthetic-preview")
        self.locked = True
        fixture = self

        class FixtureHandler(ControlHandler):
            def _dispatch_rp(self, method, path, parsed):
                if path == "/private/provenance/fault":
                    raise RuntimeError("synthetic-secret-diagnostic")
                if fixture.locked:
                    raise JobError("synthetic-secret-diagnostic", 423)
                if path.endswith("/preview"):
                    self._send_ranged(fixture.preview, "image/png", "public, max-age=3600",
                                      head_only=method == "HEAD")
                else:
                    self._send(200, {"fixture": "synthetic-catalog"})

        self.server = ThreadingHTTPServer(("127.0.0.1", 0), FixtureHandler)
        thread = threading.Thread(target=self.server.serve_forever, daemon=True)
        thread.start()
        self.addCleanup(self.server.server_close)
        self.addCleanup(thread.join)
        self.addCleanup(self.server.shutdown)

    def request(self, method, path, headers=None):
        with closing(http.client.HTTPConnection(*self.server.server_address[:2], timeout=3)) as connection:
            connection.request(method, path, headers=headers or {})
            response = connection.getresponse()
            return response.status, response.headers.get_all("Cache-Control"), response.read()

    def test_metadata_previews_ranges_preflight_and_lock(self):
        self.locked = False
        path = "/private/provenance/preview"
        for method, request_path, headers, expected in (
            ("GET", "/private/provenance?fixture=1", {}, 200),
            ("GET", path, {}, 200),
            ("HEAD", path, {}, 200),
            ("GET", path, {"Range": "bytes=0-1"}, 206),
            ("GET", path, {"Range": "bytes=999-"}, 416),
            ("OPTIONS", path, {}, 204),
        ):
            with self.subTest(method=method, headers=headers):
                status, cache, body = self.request(method, request_path, headers)
                self.assertEqual(status, expected)
                self.assertEqual(cache, ["private, no-store"])
                if method in {"HEAD", "OPTIONS"}:
                    self.assertEqual(body, b"")
        self.assertEqual(self.request("GET", "/fixture/preview")[1], ["public, max-age=3600"])
        self.locked = True
        status, cache, body = self.request("GET", path)
        self.assertEqual(status, 423)
        self.assertEqual(cache, ["private, no-store"])
        self.assertNotIn(b"synthetic-secret", body)

    def test_relock_reply_after_client_closed(self):
        handler_type = self.server.RequestHandlerClass
        handler = object.__new__(handler_type)
        handler.path = "/private/provenance/watch"
        handler.headers = {}
        for closed in (BrokenPipeError, ConnectionResetError):
            with self.subTest(closed=closed), patch.object(handler, "_send", side_effect=closed) as send:
                handler._dispatch("GET")
                self.assertEqual(send.call_args.args[0], 423)

    def test_private_faults_do_not_enter_diagnostics(self):
        logs = io.StringIO()
        with redirect_stderr(logs), patch("src.server.handler.routes.host_is_rogue_play", return_value=False):
            status, cache, body = self.request("GET", "/private/provenance/fault?label=synthetic-secret")
        self.assertEqual(status, 500)
        self.assertEqual(cache, ["private, no-store"])
        self.assertNotIn(b"synthetic-secret", body)
        self.assertNotIn("synthetic-secret", logs.getvalue())
