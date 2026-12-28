"""Dashboard config fallbacks when control/config/default.yaml is absent."""

from __future__ import annotations

import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from src import config


class ConfigFallbackTests(unittest.TestCase):
    def test_missing_default_yaml_falls_back_to_port_8878(self):
        with tempfile.TemporaryDirectory() as tmp:
            missing = Path(tmp) / "default.yaml"
            with patch.object(config, "config_path", return_value=missing):
                self.assertEqual(config.load_config()["port"], "8878")
                self.assertEqual(config.port(), 8878)

    def test_present_default_yaml_keeps_live_port(self):
        self.assertEqual(config.load_config()["port"], "8878")
        self.assertEqual(config.port(), 8878)


if __name__ == "__main__":
    unittest.main()
