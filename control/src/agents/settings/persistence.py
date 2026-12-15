"""Atomic TOML save, backups, restore, and quarantine for SettingsStore."""

from __future__ import annotations

import os
from datetime import UTC, datetime
from pathlib import Path

from src.agents.settings import persist
from src.agents.settings.model import SettingsError
from src.agents.settings.validation import validate_harness, validate_profile


class BackupNotFound(SettingsError):
    """The named backup is not a readable file in settings-backups/."""


class SettingsPersistence:
    """File-level persistence mixin for SettingsWrites / SettingsStore."""

    @property
    def home(self) -> Path:
        return self.path.parent  # type: ignore[attr-defined]

    def save(self) -> None:
        """Atomic save. Refuses to overwrite a file that did not load, so it can be inspected."""
        load = self.load  # type: ignore[attr-defined]
        if load.status in ("invalid", "unreadable"):
            raise SettingsError(
                f"refusing to overwrite unusable settings at {self.path}: {load.reason}",  # type: ignore[attr-defined]
                SettingsError.CONFLICT,
            )
        with persist.SAVE_LOCK:
            self._write_atomically(backup=True)

    def backup_file(self, name: str) -> Path:
        """The backup called ``name`` in ``settings-backups/``: a plain file name that
        ``list_backups`` would list, not a link that leaves the folder."""
        plain = (
            isinstance(name, str)
            and name.startswith("settings-")
            and name.endswith(".toml")
            and not any(ch in name for ch in "/\\\0")
        )
        if not plain:
            raise SettingsError("backup name must be a plain settings-*.toml file name")
        folder = os.path.realpath(self.home / persist.BACKUP_DIR)
        found = os.path.realpath(Path(folder) / name)
        if os.path.dirname(found) != folder:
            raise SettingsError("backup path must be inside the settings-backups directory")
        if not os.path.isfile(found):
            raise BackupNotFound(f"cannot read backup {name}: no such file")
        return Path(found)

    def restore_backup(self, name: str) -> None:
        """Replace ``settings.toml`` with the backup ``name`` (``restore_backup``, store/persistence.rs).

        Unlike Rust, which wrote the file without a backup, a file that loaded is copied to
        ``settings-backups/`` first, so a restore can be undone. A file that did not load is
        replaced as Rust did.
        """
        from src.agents.settings.store import INVALID, LOADED, SettingsStore

        source = self.backup_file(name)
        backup = SettingsStore.open(source)
        if backup.load.status != LOADED:
            reason = backup.load.reason or backup.load.status
            if backup.load.status == INVALID:
                raise SettingsError(reason.removeprefix("invalid settings: "))
            raise SettingsError(f"cannot read backup {name}: {reason}")
        backup.snapshot.validate()
        if backup.layout is None:
            raise SettingsError(
                f"cannot keep the layout of the backup: {backup.layout_error}", SettingsError.CONFLICT
            )
        self.snapshot = backup.snapshot  # type: ignore[attr-defined]
        self.workspaces = backup.workspaces  # type: ignore[attr-defined]
        self.profiles = backup.profiles  # type: ignore[attr-defined]
        self.harnesses = backup.harnesses  # type: ignore[attr-defined]
        self.document = backup.document  # type: ignore[attr-defined]
        self.layout = backup.layout  # type: ignore[attr-defined]
        self.layout_error = None  # type: ignore[attr-defined]
        with persist.SAVE_LOCK:
            self._write_atomically(backup=True)

    def quarantine_invalid_and_save(self) -> Path:
        """Move a file that did not load aside and write the defaults
        (``quarantine_invalid_and_save``, store/persistence.rs).

        The file becomes ``settings.toml.invalid.<YYYYMMDDTHHMMSSZ>`` beside it; a store whose
        file loaded refuses with a conflict. Answers the path of the moved file.
        """
        from src.agents.settings.store import INVALID, MISSING, UNREADABLE, LoadStatus

        if self.load.status not in (INVALID, UNREADABLE):  # type: ignore[attr-defined]
            raise SettingsError("quarantine is only for unusable settings files", SettingsError.CONFLICT)
        with persist.SAVE_LOCK:
            path: Path = self.path  # type: ignore[attr-defined]
            if path.exists():
                stamp = datetime.now(UTC).strftime("%Y%m%dT%H%M%SZ")
                moved = self.home / f"settings.toml.invalid.{stamp}"
                try:
                    os.rename(path, moved)
                except OSError as err:
                    raise persist.io_error(err) from None
            else:
                moved = path
            self.load = LoadStatus(MISSING)  # type: ignore[attr-defined]
            self._write_atomically(backup=False)
            return moved

    def list_backups(self) -> list[Path]:
        try:
            return persist.list_backups(self.home)
        except OSError as err:
            raise persist.io_error(err) from None

    def _write_atomically(self, backup: bool) -> None:
        from src.agents.settings.store import LOADED, LoadStatus

        self.snapshot.validate()  # type: ignore[attr-defined]
        for path, over in sorted(self.workspaces.items()):  # type: ignore[attr-defined]
            try:
                over.validate()
            except SettingsError as err:
                raise SettingsError(f"workspace {path}: {err}") from None
        for name in sorted(self.profiles):  # type: ignore[attr-defined]
            validate_profile(self.profiles[name])  # type: ignore[attr-defined]
        for harness in sorted(self.harnesses):  # type: ignore[attr-defined]
            validate_harness(self.harnesses[harness])  # type: ignore[attr-defined]
        layout = self._layout()
        persist.write_snapshot_fields(layout, self.snapshot)  # type: ignore[attr-defined]
        persist.write_workspace_fields(layout, self.workspaces)  # type: ignore[attr-defined]
        persist.write_profile_fields(layout, self.profiles)  # type: ignore[attr-defined]
        persist.write_harness_fields(layout, self.harnesses)  # type: ignore[attr-defined]
        text = layout.to_string()
        path: Path = self.path  # type: ignore[attr-defined]
        try:
            self.home.mkdir(parents=True, exist_ok=True)
            if backup and path.exists() and self.load.status == LOADED:  # type: ignore[attr-defined]
                persist.backup_current(self.home, path)
            persist.write_file(self.home, path, text)
        except OSError as err:
            raise persist.io_error(err) from None
        self.load = LoadStatus(LOADED)
        try:
            persist.prune_backups(self.home, self.snapshot.backup_retention)  # type: ignore[attr-defined]
        except OSError as err:
            raise persist.io_error(err) from None
