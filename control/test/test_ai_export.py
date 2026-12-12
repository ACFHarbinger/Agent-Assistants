"""ONNX placeholder. Ports Second-Mind ``middleware/tests/test_ai_export.py``."""

from __future__ import annotations

import tempfile
import unittest
from pathlib import Path

from src.agents.ai_export import export_placeholder_onnx


class AiExportTest(unittest.TestCase):
    def test_export_placeholder(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            out = export_placeholder_onnx(Path(tmp) / "model.onnx")
            self.assertTrue(out.exists())
            self.assertIn("placeholder", out.read_text())
