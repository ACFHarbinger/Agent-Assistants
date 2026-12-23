"""The data backup, on throwaway folders only."""

from __future__ import annotations

import json
import os
import sqlite3
import tarfile
import tempfile
import unittest
from datetime import datetime
from pathlib import Path
from unittest import mock

from common import data_backup


class DataBackupTest(unittest.TestCase):
    def setUp(self) -> None:
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.data = self.root / "data"
        self.ca = self.data / "ca"
        self.dest = self.root / "backups"
        self.write("ca/settings.toml", "a = 1\n")

    def write(self, relative: str, text: str) -> Path:
        path = self.data / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")
        return path

    def backup(self, keep: int = 14, second: int = 0) -> tuple[Path, int, list[str]]:
        return data_backup.run(self.data, self.ca, self.dest, keep, datetime(2026, 1, 2, 3, 4, second))

    def names(self, archive: Path) -> set[str]:
        with tarfile.open(archive) as tar:
            return set(tar.getnames())

    def extract(self, archive: Path) -> Path:
        target = self.root / "restored"
        with tarfile.open(archive) as tar:
            tar.extractall(target, filter="data")
        return target

    def test_rows_still_in_the_write_ahead_log_are_in_the_copy(self) -> None:
        writer = sqlite3.connect(self.ca / "hub.db")
        self.addCleanup(writer.close)
        writer.execute("PRAGMA journal_mode=WAL")
        writer.execute("PRAGMA wal_autocheckpoint=0")
        writer.execute("CREATE TABLE notes (body TEXT)")
        writer.execute("INSERT INTO notes VALUES ('kept')")
        writer.commit()

        archive, _, unread = self.backup()

        self.assertEqual(unread, [])
        self.assertNotIn("ca/hub.db-wal", self.names(archive))
        copy = sqlite3.connect(self.extract(archive) / "ca" / "hub.db")
        self.addCleanup(copy.close)
        self.assertEqual(copy.execute("SELECT body FROM notes").fetchall(), [("kept",)])

    def test_a_locked_database_is_an_error_not_an_endless_wait(self) -> None:
        holder = sqlite3.connect(self.ca / "hub.db", isolation_level=None)
        self.addCleanup(holder.close)
        holder.execute("CREATE TABLE notes (body TEXT)")
        holder.execute("BEGIN EXCLUSIVE")

        with self.assertRaisesRegex(sqlite3.OperationalError, "database is locked"):
            data_backup.copy_database(self.ca / "hub.db", self.root / "copy", timeout=0.02)

    def test_skips_caches_large_folders_and_links_and_keeps_modes(self) -> None:
        accounts = self.write("ca/control/accounts.json", "{}")
        accounts.chmod(0o600)
        self.write("ca/cache/x", "x")
        self.write("private/refcand/big.png", "x")
        self.write("private/playtests/notes.txt", "x")
        self.write("agent-scratch/junk", "x")
        os.symlink(self.root, self.data / "ca" / "outside")

        archive, _, _ = self.backup()

        self.assertEqual(
            self.names(archive), {"ca/settings.toml", "ca/control/accounts.json", "private/playtests/notes.txt"})
        self.assertEqual(archive.stat().st_mode & 0o777, 0o600)
        self.assertEqual((self.extract(archive) / "ca/control/accounts.json").stat().st_mode & 0o777, 0o600)

    def test_a_vault_outside_the_data_is_included(self) -> None:
        vault = self.root / "notes"
        vault.mkdir()
        (vault / "one.md").write_text("# one", encoding="utf-8")
        self.write("ca/vault.json", json.dumps({"root": str(vault)}))

        archive, _, _ = self.backup()

        self.assertIn("vault/one.md", self.names(archive))

    def test_keeps_the_newest_and_leaves_other_files(self) -> None:
        self.dest.mkdir()
        (self.dest / "mine.tar.gz").write_text("not a backup", encoding="utf-8")
        for second in range(4):
            self.backup(keep=2, second=second)

        self.assertEqual(
            sorted(p.name for p in self.dest.iterdir()),
            ["data-20260102-030402.tar.gz", "data-20260102-030403.tar.gz", "mine.tar.gz"])

    def test_an_unreadable_file_is_reported_and_nothing_is_removed(self) -> None:
        self.backup(keep=1, second=0)
        real = data_backup.content

        def refuse(path: Path, staging: Path) -> bytes:
            if path.name == "locked":
                raise PermissionError("denied")
            return real(path, staging)

        self.write("ca/locked", "x")
        with mock.patch.object(data_backup, "content", refuse):
            _, _, unread = self.backup(keep=1, second=1)

        self.assertEqual(unread, ["ca/locked: denied"])
        self.assertEqual(len(list(self.dest.iterdir())), 2)

    def test_refuses_to_write_inside_the_data_or_to_back_up_nothing(self) -> None:
        with self.assertRaisesRegex(data_backup.BackupError, "inside the data"):
            data_backup.run(self.data, self.ca, self.ca / "backups", 14)
        with self.assertRaisesRegex(data_backup.BackupError, "nothing to back up"):
            data_backup.run(self.root / "none", self.root / "none/ca", self.dest, 14)

    def test_install_writes_the_units_and_a_script_that_runs(self) -> None:
        env = {"XDG_DATA_HOME": str(self.root / "share"), "XDG_CONFIG_HOME": str(self.root / "config")}
        with mock.patch.dict(os.environ, env):
            script, service, timer = data_backup.install(self.data, self.ca, self.dest, 7, enable=False)

        self.assertEqual(script.read_bytes(), Path(data_backup.__file__).read_bytes())
        self.assertIn(f'"{script}" run --data "{self.data}"', service.read_text(encoding="utf-8"))
        self.assertIn("Persistent=true", timer.read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
