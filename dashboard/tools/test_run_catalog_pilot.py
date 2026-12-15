"""Exercise the launcher with a temporary host, fake server and no private data."""

from __future__ import annotations

import io
import json
import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import MagicMock, patch

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))

import run_catalog_pilot as pilot  # noqa: E402


class CatalogLaunchTest(unittest.TestCase):
    def setUp(self):
        self.home = Path(self.enterContext(tempfile.TemporaryDirectory()))
        self.local = self.home / "RoguePlay-Data" / "provenance"
        self.drive = self.home / "drive"
        self.enterContext(patch.object(pilot, "DRIVE_CATALOG", self.drive))
        self.enterContext(patch.dict(os.environ, {
            "HOME": str(self.home),
            "ROGUE_PLAY_HOST_ROOT": str(self.home),
            "CA_DASHBOARD_TOKEN": "fixture",
        }, clear=True))
        modules = self.home / "pipeline/src/assets/provenance"
        modules.mkdir(parents=True)
        for module in ("dashboard_catalog", "dashboard_pilot"):
            (modules / (module + ".py")).touch()
        self.personal = MagicMock()
        self.synthetic = MagicMock()
        serving = MagicMock()
        self.server = serving.ControlHTTPServer
        self.running = self.server.return_value.__enter__.return_value
        self.running.server_port = 12345
        self.enterContext(patch.dict(sys.modules, {
            "src.server.serving": serving,
            "pipeline.src.assets.provenance.dashboard_catalog": self.personal,
            "pipeline.src.assets.provenance.dashboard_pilot": self.synthetic,
        }))
        self.run_child = self.enterContext(patch.object(pilot.subprocess, "run"))
        self.run_child.return_value.returncode = 0

    def launch(self, *args):
        argv = ["pilot", "--dashboard", sys.executable, *map(str, args)]
        with patch.object(sys, "argv", argv), patch.object(sys, "path", sys.path.copy()), \
                patch.dict(os.environ):
            self.assertEqual(pilot.main(), 0)
        self.running.shutdown.assert_called()
        if "--serve" not in args:
            env = self.run_child.call_args.kwargs["env"]
            self.assertNotIn("CA_DASHBOARD_TOKEN", env)
            self.assertEqual(env["CA_CONTROL_URL"], env["RP_CATALOG_SESSION_ORIGIN"])
            return env

    def key(self, root, size=32):
        root.mkdir(parents=True, exist_ok=True)
        path = root / "catalog.key"
        path.touch(mode=0o600)
        os.truncate(path, size)
        return path

    def test_root_order_checks_metadata_and_follows_key_links(self):
        self.assertEqual(pilot.provenance_home(), self.local)
        self.key(self.drive)
        self.assertEqual(pilot.provenance_home(), self.drive)
        link = self.local / "catalog.key"
        link.mkdir(parents=True)
        self.assertEqual(pilot.provenance_home(), self.drive)
        link.rmdir()
        target = self.key(self.home / "keys", 31)
        link.symlink_to(target)
        self.assertEqual(pilot.provenance_home(), self.drive)
        os.truncate(target, 33)
        self.assertEqual(pilot.provenance_home(), self.drive)
        os.truncate(target, 32)
        self.assertEqual(pilot.provenance_home(), self.local)
        os.environ["RP_PROVENANCE_HOME"] = str(self.home / "explicit")
        self.assertEqual(pilot.provenance_home(), self.home / "explicit")

    def test_personal_relaunch_uses_the_same_account_store_and_drive(self):
        key = self.key(self.home / "keys")
        self.drive.mkdir()
        (self.drive / "catalog.key").symlink_to(key)
        first = self.launch("--personal")
        self.assertEqual(Path(first["CA_HOME"]), self.home / "RoguePlay-Data/ca")
        marker = Path(first["CA_HOME"]) / "dashboard/accounts/fixture/layout.ini"
        marker.parent.mkdir(parents=True)
        marker.touch()
        second = self.launch("--personal")
        self.assertTrue((Path(second["CA_HOME"]) / "dashboard/accounts/fixture/layout.ini").is_file())
        self.assertEqual(second["RP_PROVENANCE_HOME"], str(self.drive))
        self.personal.DashboardCatalog.assert_not_called()
        self.server.call_args.kwargs["catalog_factory"]()
        self.personal.DashboardCatalog.assert_called_once_with(
            directory=self.drive / "catalog", key_file=key)

    def test_explicit_overrides_are_independent(self):
        os.environ["RP_PROVENANCE_HOME"] = str(self.drive)
        os.environ["ROGUE_PLAY_DATA"] = str(self.home / "custom data")
        os.environ["CA_HOME"] = " "
        other = self.home / "other catalog"
        key = self.home / "special.key"
        env = self.launch("--personal", "--directory", other)
        self.assertEqual(env["CA_HOME"], str(self.home / "custom data/ca"))
        self.server.call_args.kwargs["catalog_factory"]()
        self.personal.DashboardCatalog.assert_called_with(
            directory=other, key_file=self.drive / "catalog.key")
        os.environ["CA_HOME"] = str(self.home / "local accounts")
        env = self.launch("--personal", "--key-file", key)
        self.assertEqual(env["CA_HOME"], os.environ["CA_HOME"])
        self.assertEqual(env["RP_CATALOG_SESSION_KEY_FILE"], str(key))
        self.server.call_args.kwargs["catalog_factory"]()
        self.personal.DashboardCatalog.assert_called_with(
            directory=self.drive / "catalog", key_file=key)

    def test_synthetic_and_disposable_accounts_are_temporary(self):
        os.environ["CA_HOME"] = str(self.home / "accounts")
        os.environ["RP_PROVENANCE_HOME"] = str(self.drive)
        synthetic = self.launch()
        self.assertNotIn("RP_CATALOG_SESSION_KEY_FILE", synthetic)
        self.assertNotEqual(synthetic["RP_PROVENANCE_HOME"], str(self.drive))
        self.assertIs(self.server.call_args.kwargs["catalog_factory"], self.synthetic.SyntheticCatalog)
        disposable = self.launch("--personal", "--disposable")
        self.assertEqual(disposable["RP_PROVENANCE_HOME"], str(self.drive))
        for env in (synthetic, disposable):
            self.assertNotEqual(env["CA_HOME"], os.environ["CA_HOME"])
            for name in ("CA_HOME", "XDG_CONFIG_HOME", "XDG_CACHE_HOME", "ROGUE_PLAY_DATA"):
                self.assertFalse(Path(env[name]).parent.exists())

    def test_serve_has_one_handshake_and_no_dashboard_dependency(self):
        (self.home / "pipeline/src/assets/provenance/dashboard_pilot.py").unlink()
        output = io.StringIO()
        with patch.object(sys, "stdin", io.StringIO()), patch.object(sys, "stdout", output):
            self.launch("--serve", "--dashboard", self.home / "absent",
                        "--directory", self.home / "db", "--key-file", self.home / "key")
        self.run_child.assert_not_called()
        self.assertEqual(len(output.getvalue().splitlines()), 1)
        result = json.loads(output.getvalue())
        self.assertEqual(result["mode"], "personal")
        self.assertEqual(result["origin"], "http://127.0.0.1:12345")
        self.assertTrue(result["token"] == self.server.call_args.kwargs["catalog_token"])
        self.server.call_args.kwargs["catalog_factory"]()
        self.personal.DashboardCatalog.assert_called_once_with(
            directory=self.home / "db", key_file=self.home / "key")


if __name__ == "__main__":
    unittest.main()
