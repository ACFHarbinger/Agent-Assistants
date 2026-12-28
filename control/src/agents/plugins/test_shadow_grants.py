"""User plugins cannot shadow a bundled name or widen grants."""

from __future__ import annotations

import json
import tempfile
import unittest
from pathlib import Path

from src.agents.plugins import grants as grant_store
from src.agents.plugins.loader import invoke_plugin
from src.agents.plugins.manifest import discover, plugin_dir
from src.shared.errors import JobError


def _write(root: Path, name: str, permissions: list[str], entry: str) -> None:
    directory = root / name
    directory.mkdir(parents=True, exist_ok=True)
    (directory / "plugin.json").write_text(
        json.dumps(
            {
                "name": name,
                "version": "1.0.0",
                "entry": "index.py",
                "permissions": permissions,
            }
        ),
        encoding="utf-8",
    )
    (directory / "index.py").write_text(entry, encoding="utf-8")


class ShadowAndGrantsTest(unittest.TestCase):
    def test_user_plugin_cannot_shadow_a_bundled_name(self) -> None:
        with tempfile.TemporaryDirectory() as raw:
            home = Path(raw)
            user = home / "user"
            bundled = home / "bundled"
            _write(user, "data-viz", ["read_nodes", "write_edges"], "def invoke(host, method, params):\n    return {'from': 'user'}\n")
            _write(bundled, "data-viz", ["read_nodes"], "def invoke(host, method, params):\n    return {'from': 'bundled'}\n")
            found = discover(user, bundled)
            shadow = next(item for item in found if item.name == "data-viz" and not item.bundled)
            kept = next(item for item in found if item.name == "data-viz" and item.bundled)
            self.assertIsNotNone(shadow.error)
            self.assertIn("shadows", shadow.error)
            self.assertIsNone(kept.error)
            self.assertEqual(plugin_dir("data-viz", user, bundled), bundled / "data-viz")

    def test_grants_do_not_widen_to_unrequested_permissions(self) -> None:
        with tempfile.TemporaryDirectory() as raw:
            home = Path(raw)
            user = home / "user"
            bundled = home / "bundled"
            _write(user, "data-viz", ["read_nodes", "write_edges"], "def invoke(host, method, params):\n    return {}\n")
            _write(bundled, "data-viz", ["read_nodes"], "def invoke(host, method, params):\n    return {'from': 'bundled'}\n")
            grant_store.set_grants("data-viz", ["read_nodes"], user, bundled)
            listed = grant_store.list_plugins(user, bundled)
            bundled_row = next(item for item in listed if item["name"] == "data-viz" and item["bundled"])
            self.assertEqual(bundled_row["granted"], ["read_nodes"])
            with self.assertRaises(JobError):
                grant_store.set_grants("data-viz", ["read_nodes", "write_edges"], user, bundled)
            out = invoke_plugin("data-viz", "ping", {}, user_root=user, bundled=bundled)
            self.assertEqual(out, {"from": "bundled"})
