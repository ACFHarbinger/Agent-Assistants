"""HTTP for ``/ca/notes-export``."""

from __future__ import annotations

import tempfile
from pathlib import Path

from src.server import accounts
from support import ServerCase


class NotesExportRoutesTest(ServerCase):
    def setUp(self) -> None:
        super().setUp()
        self.overseer = accounts.bootstrap_overseer("cross")
        self.partner = accounts.save_account("pat", "partner")["token"]
        self.start()

    def test_partner_is_refused_on_writes(self) -> None:
        for path, body in (
            ("/ca/notes-export/note", {"id": "x", "format": "markdown", "vault_root": "/tmp"}),
            ("/ca/notes-export/scope", {"kind": "vault", "format": "markdown", "vault_root": "/tmp"}),
            ("/ca/notes-export/onnx-placeholder", {"path": "/tmp/x.onnx"}),
        ):
            status, _, payload = self.call("POST", path, body, token=self.partner)
            self.assertEqual((status, payload), (403, {"error": "overseer role required"}))

    def test_latex_support_and_markdown_note_export(self) -> None:
        status, _, payload = self.call("GET", "/ca/notes-export/latex-support", token=self.partner)
        self.assertEqual(status, 200)
        self.assertIn("pandoc", payload)
        with tempfile.TemporaryDirectory() as vault_tmp, tempfile.TemporaryDirectory() as out_tmp:
            root = Path(vault_tmp)
            (root / "Hello.md").write_text("---\nid: 11111111-1111-1111-1111-111111111111\n---\nHi\n")
            status, _, payload = self.call(
                "POST",
                "/ca/notes-export/note",
                {
                    "id": "11111111-1111-1111-1111-111111111111",
                    "format": "markdown",
                    "vault_root": str(root),
                    "directory": out_tmp,
                },
                token=self.overseer,
            )
            self.assertEqual(status, 200, payload)
            self.assertEqual(payload["notes"], 1)
            self.assertTrue(Path(payload["path"]).is_dir())
            status, _, payload = self.call(
                "POST",
                "/ca/notes-export/scope",
                {
                    "kind": "vault",
                    "format": "markdown",
                    "vault_root": str(root),
                    "directory": out_tmp,
                },
                token=self.overseer,
            )
            self.assertEqual(payload["notes"], 1)
            status, _, error = self.call(
                "POST",
                "/ca/notes-export/scope",
                {"kind": "project", "format": "markdown", "vault_root": str(root)},
                token=self.overseer,
            )
            self.assertEqual(status, 400)
            self.assertIn("note_ids", error["error"])

    def test_onnx_placeholder(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            dest = Path(tmp) / "model.onnx"
            status, _, payload = self.call(
                "POST",
                "/ca/notes-export/onnx-placeholder",
                {"path": str(dest)},
                token=self.overseer,
            )
            self.assertEqual(status, 200, payload)
            self.assertTrue(dest.is_file())
            self.assertIn("placeholder", dest.read_text())
