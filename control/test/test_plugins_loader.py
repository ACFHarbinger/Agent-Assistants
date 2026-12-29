"""Plugin discovery, grants and host checks. Port of Second-Mind ``plugins.rs`` tests."""

from __future__ import annotations

import json
from pathlib import Path

from src.agents.plugins import grants as grant_store
from src.agents.plugins.knowledge import FileVault
from src.agents.plugins.loader import invoke_plugin
from src.agents.plugins.manifest import MAX_ENTRY_BYTES, discover, plugins_root, read_entry
from src.agents.plugins.permissions import (
    PERM_QUERY_DATALOG,
    PERM_READ_NODES,
    is_known_permission,
)
from src.shared.errors import JobError

from support import TempHome

FIXTURE_ROOT = Path(__file__).resolve().parent / "fixtures" / "plugins"
REPO_PLUGINS = Path(__file__).resolve().parents[2] / "plugins"


def write_plugin(root: Path, name: str, manifest: dict, entry: str = "") -> None:
    directory = root / name
    directory.mkdir(parents=True, exist_ok=True)
    (directory / "plugin.json").write_text(json.dumps(manifest), encoding="utf-8")
    (directory / "index.py").write_text(entry, encoding="utf-8")


def manifest(name: str, permissions: list[str], entry: str = "index.py") -> dict:
    return {"name": name, "version": "1.0.0", "entry": entry, "permissions": permissions}


class DiscoverTest(TempHome):
    def test_plugins_root_is_under_ca_home(self) -> None:
        self.assertEqual(plugins_root(), self.home / "plugins")

    def test_discovers_the_example_fixture(self) -> None:
        plugins = discover(FIXTURE_ROOT, bundled=Path("/no-bundled"))
        hello = next(p for p in plugins if p.name == "hello-plugin")
        self.assertIsNone(hello.error)
        self.assertEqual(hello.manifest.entry, "hello.py")
        self.assertIn(PERM_READ_NODES, hello.manifest.permissions)
        source = read_entry(FIXTURE_ROOT, "hello-plugin")
        self.assertIn("def invoke", source)

    def test_missing_root_is_no_plugins(self) -> None:
        self.assertEqual(discover(self.home / "absent", bundled=Path("/no-bundled")), [])

    def test_invalid_manifests_are_listed_with_their_error(self) -> None:
        root = self.home / "plug"
        write_plugin(root, "good", manifest("good", ["read_nodes"]))
        write_plugin(root, "renamed", manifest("other", []))
        write_plugin(root, "greedy", manifest("greedy", ["filesystem"]))
        write_plugin(root, "broken", {})
        (root / "broken" / "plugin.json").write_text("{ not json", encoding="utf-8")
        write_plugin(root, "escape", {"name": "escape", "version": "1", "entry": "../x.py"})
        (root / "loose-file.py").write_text("", encoding="utf-8")
        plugins = discover(root, bundled=Path("/no-bundled"))
        names = [p.name for p in plugins]
        self.assertEqual(names, ["broken", "escape", "good", "greedy", "renamed"])
        for plugin in plugins:
            if plugin.name == "good":
                self.assertIsNotNone(plugin.manifest)
                self.assertIsNone(plugin.error)
            else:
                self.assertIsNone(plugin.manifest)
                self.assertIsNotNone(plugin.error)
        greedy = next(p for p in plugins if p.name == "greedy")
        self.assertIn("filesystem", greedy.error)

    def test_slot_permissions_name_known_slots(self) -> None:
        self.assertTrue(is_known_permission("ui_slot:editor:below-content"))
        self.assertFalse(is_known_permission("ui_slot:anywhere"))
        self.assertTrue(is_known_permission(PERM_QUERY_DATALOG))
        self.assertFalse(is_known_permission("network"))

    def test_entry_symlink_out_of_the_folder_is_refused(self) -> None:
        root = self.home / "plugins"
        plugin = root / "sneaky"
        plugin.mkdir(parents=True)
        (plugin / "plugin.json").write_text(json.dumps(manifest("sneaky", [])), encoding="utf-8")
        secret = self.home / "secret.py"
        secret.write_text("secret", encoding="utf-8")
        (plugin / "index.py").symlink_to(secret)
        with self.assertRaises(JobError) as caught:
            read_entry(root, "sneaky")
        self.assertIn("outside", str(caught.exception))
        with self.assertRaises(JobError):
            read_entry(root, "../sneaky")

    def test_reference_plugins_have_valid_manifests(self) -> None:
        plugins = discover(Path("/no-user"), bundled=REPO_PLUGINS)
        for name in ("data-viz", "paper-importer"):
            plugin = next((p for p in plugins if p.name == name), None)
            self.assertIsNotNone(plugin, name)
            self.assertIsNone(plugin.error, name)
            read_entry(REPO_PLUGINS, name)


class GrantsTest(TempHome):
    def test_grants_default_to_none_and_are_revocable(self) -> None:
        root = self.home / "plugins"
        write_plugin(root, "p", manifest("p", ["read_nodes", "query_datalog"]))
        listed = grant_store.list_plugins(root, bundled=Path("/no-bundled"))
        self.assertEqual(listed[0]["granted"], [])
        with self.assertRaises(JobError):
            grant_store.require_grant("p", PERM_READ_NODES, root, Path("/no-bundled"))
        granted = grant_store.set_grants("p", ["read_nodes"], root, Path("/no-bundled"))
        self.assertEqual(granted, ["read_nodes"])
        self.assertEqual(
            grant_store.list_plugins(root, bundled=Path("/no-bundled"))[0]["granted"],
            ["read_nodes"],
        )
        grant_store.require_grant("p", PERM_READ_NODES, root, Path("/no-bundled"))
        with self.assertRaises(JobError):
            grant_store.require_grant("p", PERM_QUERY_DATALOG, root, Path("/no-bundled"))
        grant_store.set_grants("p", [], root, Path("/no-bundled"))
        self.assertEqual(
            grant_store.list_plugins(root, bundled=Path("/no-bundled"))[0]["granted"], []
        )

    def test_unrequested_permissions_cannot_be_granted(self) -> None:
        root = self.home / "plugins"
        write_plugin(root, "p", manifest("p", ["read_nodes"]))
        with self.assertRaises(JobError):
            grant_store.set_grants("p", ["write_edges"], root, Path("/no-bundled"))

    def test_a_manifest_that_drops_a_permission_drops_its_grant(self) -> None:
        root = self.home / "plugins"
        write_plugin(root, "p", manifest("p", ["read_nodes", "write_edges"]))
        grant_store.set_grants("p", ["read_nodes", "write_edges"], root, Path("/no-bundled"))
        write_plugin(root, "p", manifest("p", ["read_nodes"]))
        self.assertEqual(
            grant_store.list_plugins(root, bundled=Path("/no-bundled"))[0]["granted"],
            ["read_nodes"],
        )


class InvokeTest(TempHome):
    def test_hello_plugin_runs_after_grant(self) -> None:
        user = plugins_root()
        grant_store.set_grants(
            "hello-plugin", ["read_nodes", "ui_slot:sidebar:bottom"],
            user, FIXTURE_ROOT,
        )
        store = FileVault(self.home / "vault")
        note = store._write_note({
            "id": "n1", "title": "Alpha", "path": "Alpha.md", "body": "hello",
            "supertags": [], "related": [], "might_unblock": [], "data_files": [],
        })
        out = invoke_plugin(
            "hello-plugin", "echo-node", {"id": "n1"},
            user_root=user, bundled=FIXTURE_ROOT, store=store,
        )
        self.assertEqual(out["title"], "Alpha")
        self.assertEqual(note["id"], "n1")
        with self.assertRaises(JobError):
            invoke_plugin(
                "hello-plugin", "ping", {},
                user_root=self.home / "empty", bundled=Path("/no-bundled"),
            )

    def test_invoke_refuses_an_oversized_entry(self) -> None:
        root = plugins_root()
        source = (
            "# " + ("a" * MAX_ENTRY_BYTES) + "\n"
            "def invoke(host, method, params):\n"
            "    return {'ok': True}\n"
        )
        write_plugin(root, "big", manifest("big", ["read_nodes"]), entry=source)
        grant_store.set_grants("big", ["read_nodes"], root, Path("/no-bundled"))
        with self.assertRaises(JobError) as caught:
            invoke_plugin(
                "big", "ping", {},
                user_root=root, bundled=Path("/no-bundled"),
            )
        self.assertIn("larger than", str(caught.exception))

    def test_invoke_refuses_an_entry_symlink_outside_the_folder(self) -> None:
        root = plugins_root()
        plugin = root / "sneaky"
        plugin.mkdir(parents=True)
        (plugin / "plugin.json").write_text(
            json.dumps(manifest("sneaky", ["read_nodes"])), encoding="utf-8",
        )
        outside = self.home / "outside.py"
        outside.write_text(
            "def invoke(host, method, params):\n    return {'leaked': True}\n",
            encoding="utf-8",
        )
        (plugin / "index.py").symlink_to(outside)
        grant_store.set_grants("sneaky", ["read_nodes"], root, Path("/no-bundled"))
        with self.assertRaises(JobError) as caught:
            invoke_plugin(
                "sneaky", "ping", {},
                user_root=root, bundled=Path("/no-bundled"),
            )
        self.assertIn("outside", str(caught.exception))
