#!/usr/bin/env python3
"""Local backups of the data Git does not hold: the CA store and Rogue Play's state.

Partners can write to this data through control, so a dated copy is how a mistake is undone.
SQLite files are copied with SQLite's backup API, because a plain copy of a WAL database misses
recent commits. Each run writes one ``.tar.gz`` (mode 0600) and reads it back. The copies stay on
this machine: they do not protect against losing the disk unless ``--dest`` is on another one.

Stdlib only and self-contained: ``install`` copies this one file out of the checkout, so the
daily timer keeps working whatever branch is checked out.

    python3 common/data_backup.py run     [--data DIR] [--ca DIR] [--dest DIR] [--keep N]
    python3 common/data_backup.py install [the same options] [--no-enable]

Restore: stop control, then unpack into an empty folder and copy back what you need.
"""

from __future__ import annotations

import argparse
import io
import json
import os
import re
import shutil
import sqlite3
import subprocess
import sys
import tarfile
import tempfile
from collections.abc import Iterator
from datetime import datetime
from pathlib import Path

FOLDERS = ("ca", "accounts", "dashboard", "media", "hot", "private")
# Rebuildable, or large and not written through control.
SKIP = ("ca/cache", "ca/sync/staging", "dashboard/thumbs", "private/refcand")
SQLITE_ENDINGS = (".db", ".sqlite", ".sqlite3")
SQLITE_SIDECARS = ("-wal", "-shm", "-journal")
ARCHIVE_NAME = re.compile(r"data-\d{8}-\d{6}\.tar\.gz")
UNIT = "agent-assistants-backup"


class BackupError(Exception):
    pass


def to_delete(names: list[str], keep: int) -> list[str]:
    """Which finished backups to remove, given their names oldest first (names sort by date).

    This is the retention policy, and the place to change it: it keeps the newest ``keep``
    and nothing older. ``keep`` of 0 removes nothing.
    """
    return names[:-keep] if keep > 0 else []


def sources(data: Path, ca: Path) -> list[tuple[str, Path]]:
    """``(name in the archive, folder)`` for everything that exists, including a note vault
    that was set to a folder outside these."""
    found = [(name, ca if name == "ca" else data / name) for name in FOLDERS]
    found = [(name, folder) for name, folder in found if folder.is_dir()]
    try:
        root = json.loads((ca / "vault.json").read_text(encoding="utf-8"))["root"]
        vault = Path(root).expanduser().resolve()
    except (OSError, ValueError, KeyError, TypeError):
        return found
    if vault.is_dir() and not any(vault.is_relative_to(folder.resolve()) for _, folder in found):
        found.append(("vault", vault))
    return found


def walk(name: str, folder: Path) -> Iterator[tuple[str, Path]]:
    """Regular files under ``folder``; symbolic links are never followed or stored."""
    for current, dirs, files in os.walk(folder):
        relative = Path(current).relative_to(folder)
        dirs[:] = sorted(d for d in dirs if (Path(name) / relative / d).as_posix() not in SKIP)
        for file in sorted(files):
            path = Path(current) / file
            if path.is_symlink() or not path.is_file() or file.endswith(SQLITE_SIDECARS):
                continue
            yield (Path(name) / relative / file).as_posix(), path


def copy_database(source: Path, target: Path, timeout: float = 30) -> None:
    """A consistent copy of a database that may be in use. Raises ``sqlite3.DatabaseError``.

    Cloud sync copies ``hub.db`` with this too. ``timeout`` is how long to wait for a lock.
    """
    reader = sqlite3.connect(f"{source.resolve().as_uri()}?mode=ro", uri=True, timeout=timeout)
    writer = sqlite3.connect(target)
    try:
        # backup() retries a locked source for ever; a read gives up after the timeout, and its
        # transaction keeps the source readable until the copy is done.
        reader.execute("BEGIN")
        reader.execute("SELECT count(*) FROM sqlite_master").fetchone()
        reader.backup(writer)
        try:
            verdict = writer.execute("PRAGMA quick_check(1)").fetchone()[0]
        except sqlite3.OperationalError as exc:
            if "no such module" not in str(exc):  # a virtual table whose extension is not loaded
                raise
            verdict = "ok"
        if verdict != "ok":
            raise BackupError(f"{source} failed SQLite's check: {verdict}")
    finally:
        writer.close()
        reader.close()


def content(path: Path, staging: Path) -> bytes:
    if not path.name.endswith(SQLITE_ENDINGS):
        return path.read_bytes()
    target = staging / "database"
    target.unlink(missing_ok=True)
    try:
        copy_database(path, target)
    except sqlite3.DatabaseError as exc:
        if "not a database" not in str(exc):
            raise BackupError(f"{path}: {exc}") from exc
        return path.read_bytes()
    return target.read_bytes()


def write_archive(partial: Path, found: list[tuple[str, Path]], staging: Path) -> tuple[int, list[str]]:
    count, unread = 0, []
    with tarfile.open(partial, "w:gz") as tar:
        for name, folder in found:
            for arcname, path in walk(name, folder):
                try:
                    status = path.stat()
                    data = content(path, staging)
                except FileNotFoundError:
                    continue  # a temporary file that went away while we walked
                except (OSError, BackupError) as exc:
                    unread.append(f"{arcname}: {exc}")
                    continue
                info = tarfile.TarInfo(arcname)
                info.size, info.mtime = len(data), int(status.st_mtime)
                info.mode = status.st_mode & 0o777  # control refuses an accounts file not 0600
                tar.addfile(info, io.BytesIO(data))
                count += 1
    return count, unread


def read_back(archive: Path) -> int:
    with tarfile.open(archive, "r:gz") as tar:
        members = 0
        for member in tar:
            stream = tar.extractfile(member)
            while stream.read(1 << 20):
                pass
            members += 1
    return members


def run(data: Path, ca: Path, dest: Path, keep: int, now: datetime | None = None) -> tuple[Path, int, list[str]]:
    found = sources(data, ca)
    real_dest = dest.resolve()
    if any(real_dest.is_relative_to(folder.resolve()) for _, folder in found):
        raise BackupError(f"{dest} is inside the data being backed up")
    dest.mkdir(parents=True, exist_ok=True, mode=0o700)
    stamp = (now or datetime.now()).strftime("%Y%m%d-%H%M%S")
    final = dest / f"data-{stamp}.tar.gz"
    with tempfile.TemporaryDirectory(prefix=".partial-", dir=dest) as temp:
        partial = Path(temp) / "archive"
        count, unread = write_archive(partial, found, Path(temp))
        if count == 0:
            raise BackupError(f"nothing to back up under {data} and {ca}")
        partial.chmod(0o600)
        if read_back(partial) != count:
            raise BackupError("the archive does not read back with every file")
        os.replace(partial, final)
    # A run that could not read everything must not push complete backups out.
    if not unread:
        finished = sorted(p.name for p in dest.iterdir() if ARCHIVE_NAME.fullmatch(p.name))
        for name in to_delete(finished, keep):
            (dest / name).unlink()
    return final, count, unread


def quoted(value: object) -> str:
    text = str(value)
    if "\n" in text:
        raise BackupError("a path holds a line break")
    return '"' + text.replace("\\", "\\\\").replace('"', '\\"').replace("%", "%%") + '"'


def install(data: Path, ca: Path, dest: Path, keep: int, enable: bool) -> list[Path]:
    home = Path.home()
    library = Path(os.environ.get("XDG_DATA_HOME") or home / ".local/share") / "agent-assistants"
    units = Path(os.environ.get("XDG_CONFIG_HOME") or home / ".config") / "systemd/user"
    library.mkdir(parents=True, exist_ok=True)
    units.mkdir(parents=True, exist_ok=True)
    script = library / "data_backup.py"
    if Path(__file__).resolve() != script.resolve():
        shutil.copyfile(__file__, script)
    python = "/usr/bin/python3" if Path("/usr/bin/python3").exists() else sys.executable
    command = " ".join(
        [python, quoted(script), "run", "--data", quoted(data.resolve()), "--ca", quoted(ca.resolve()),
         "--dest", quoted(dest.resolve()), "--keep", str(keep)])
    service = units / f"{UNIT}.service"
    timer = units / f"{UNIT}.timer"
    service.write_text(
        "[Unit]\nDescription=Back up Agent-Assistants and Rogue Play data\n\n"
        f"[Service]\nType=oneshot\nNice=10\nUMask=0077\nExecStart={command}\n", encoding="utf-8")
    timer.write_text(
        "[Unit]\nDescription=Daily data backup\n\n"
        "[Timer]\nOnCalendar=daily\nPersistent=true\nRandomizedDelaySec=15m\n\n"
        "[Install]\nWantedBy=timers.target\n", encoding="utf-8")
    if enable:
        for arguments in (["daemon-reload"], ["enable", "--now", timer.name]):
            subprocess.run(["systemctl", "--user", *arguments], check=True)
    return [script, service, timer]


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("command", choices=("run", "install"))
    parser.add_argument("--data", type=Path, help="data root (default: ROGUE_PLAY_DATA or ~/RoguePlay-Data)")
    parser.add_argument("--ca", type=Path, help="CA store (default: CA_HOME or <data>/ca)")
    parser.add_argument("--dest", type=Path, default=Path.home() / "RoguePlay-Backups")
    parser.add_argument("--keep", type=int, default=14, help="backups to keep; 0 keeps all")
    parser.add_argument("--no-enable", action="store_true", help="install: write the units only")
    args = parser.parse_args(argv)
    if args.keep < 0:
        parser.error("--keep cannot be negative")
    data = args.data or Path(os.environ.get("ROGUE_PLAY_DATA", "").strip() or "~/RoguePlay-Data").expanduser()
    ca = args.ca or Path(os.environ.get("CA_HOME", "").strip() or data / "ca")
    try:
        if args.command == "install":
            for path in install(data, ca, args.dest, args.keep, not args.no_enable):
                print(path)
            return 0
        archive, count, unread = run(data, ca, args.dest, args.keep)
    except (BackupError, OSError, sqlite3.Error, tarfile.TarError, subprocess.CalledProcessError) as exc:
        print(f"backup failed: {exc}", file=sys.stderr)
        return 1
    print(f"{archive} ({count} files, {archive.stat().st_size} bytes)")
    for line in unread:
        print(f"not backed up: {line}", file=sys.stderr)
    return 1 if unread else 0


if __name__ == "__main__":
    raise SystemExit(main())
