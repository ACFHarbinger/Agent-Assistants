"""Three-way tree reconcile and the journal append merge (``merge.rs``, ``journal.rs``).

Independent paths and proven journal/markdown appends apply on their own. Everything else is
staged under ``sync/conflicts/<slug>/`` (``reason.txt``, ``path.txt``, ``created_at.txt`` and
the ``base``/``local``/``remote`` copies that exist). Live ``hub.db`` is never replaced, and is
only read through SQLite (``copy_hub_db``). ``fixtures/golden/sync/merge_cases.json`` records every rule.
"""

from __future__ import annotations

import shutil
import sqlite3
import tempfile
from pathlib import Path

from common.data_backup import SQLITE_SIDECARS, BackupError, copy_database

from src.agents.store.clock import now_rfc3339
from src.agents.store.hub import BUSY_TIMEOUT_MS
from src.agents.sync.errors import invalid, io_error
from src.agents.sync.types import (
    SyncResult, classify, default_policy, is_live_db, is_unsafe_relative, may_upload, path_sort_key,
    read_optional, sha256_hex, walk_files, write_file,
)

LIVE_DB_WARNING = "live hub.db was not replaced"
_SQLITE_HEADER = b"SQLite format 3\x00"
# Header fields a copy gets from the SQLite that wrote it, not from its rows: the change counter,
# the schema cookie, and the version-valid-for and library version numbers.
_COPY_FIELDS = ((24, 28), (40, 44), (92, 100))


def copy_hub_db(home: Path, target: Path) -> None:
    """A consistent copy of the live ``hub.db`` at ``target``, with the rows still in its log.

    Never a plain read of a database: that misses the log, and closing the file would drop the
    locks this process's own connections hold on it. A file that is not a database at all is
    copied as it is. A locked or damaged database is an error, never a plain copy.
    """
    source = home / "hub.db"
    try:
        target.parent.mkdir(parents=True, exist_ok=True)
        for suffix in ("", *SQLITE_SIDECARS):
            target.with_name(target.name + suffix).unlink(missing_ok=True)
        try:
            copy_database(source, target, BUSY_TIMEOUT_MS / 1000)
        except BackupError as error:
            raise invalid("hub.db is damaged: SQLite's check failed") from error
        except sqlite3.Error as error:
            if getattr(error, "sqlite_errorcode", None) != sqlite3.SQLITE_NOTADB:
                raise invalid(f"hub.db could not be copied: {error}") from error
            data = source.read_bytes()
            if data.startswith(_SQLITE_HEADER):
                raise invalid("hub.db is damaged: file is not a database") from error
            target.write_bytes(data)
    except OSError as error:
        raise io_error(error) from error


def _read_local(home: Path, relative: str) -> bytes | None:
    """``read_optional`` of a live file; ``hub.db`` is read from a consistent copy."""
    if relative != "hub.db":
        return read_optional(home / relative)
    if not (home / relative).is_file():
        return None
    staging = home / "sync" / "staging"
    try:
        staging.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="hub-", dir=staging) as temp:
            copy = Path(temp) / relative
            copy_hub_db(home, copy)
            return copy.read_bytes()
    except OSError as error:
        raise io_error(error) from error


def _db_hash(data: bytes) -> str:
    """The hash of a database copy, the same for two copies of the same pages."""
    if data.startswith(_SQLITE_HEADER):
        blank = bytearray(data)
        for start, end in _COPY_FIELDS:
            blank[start:end] = bytes(end - start)
        data = bytes(blank)
    return sha256_hex(data)


def append_merge(base: bytes, local: bytes, remote: bytes) -> bytes | None:
    """Both sides must still start with the ancestor; then local, then remote's new tail."""
    if not local.startswith(base) or not remote.startswith(base):
        return None
    local_tail, remote_tail = local[len(base):], remote[len(base):]
    if local_tail == remote_tail:
        return local
    return local + remote_tail


def skip_merge(relative: str) -> bool:
    if relative in ("hub.db-wal", "hub.db-shm"):
        return True
    return not may_upload(default_policy(classify(relative)))


def collect_mergeable(root: Path) -> list[str]:
    """Every mergeable file under ``root``, in ``PathBuf`` order."""
    files = {relative for relative in walk_files(Path(root)) if not skip_merge(relative)}
    return sorted(files, key=path_sort_key)


def remember_base(home: Path) -> None:
    """Copy the mergeable files of ``home`` to ``sync/staging/base`` (the next merge's base)."""
    home = Path(home)
    hub_db = _read_local(home, "hub.db")  # first: a locked database must not cost the old base
    dest = home / "sync" / "staging" / "base"
    if dest.exists():
        try:
            shutil.rmtree(dest)
        except OSError as error:
            raise io_error(error) from error
    for relative in collect_mergeable(home):
        if relative != "hub.db":
            copy_file(home, dest, relative)
        elif hub_db is not None:
            write_relative(dest, relative, hub_db)


def copy_file(source: Path, dest: Path, relative: str) -> None:
    src = source / relative
    if not src.is_file():
        return
    try:
        data = src.read_bytes()
    except OSError as error:
        raise io_error(error) from error
    write_relative(dest, relative, data)


def write_relative(root: Path, relative: str, data: bytes) -> None:
    if is_unsafe_relative(relative):
        raise invalid("merge path is not relative")
    path = root / relative
    try:
        path.parent.mkdir(parents=True, exist_ok=True)
    except OSError as error:
        raise io_error(error) from error
    write_file(path, data)


def _decide(relative: str, local: Path, base: Path, remote: Path) -> tuple[str, object]:
    """``(action, detail)``: keep, apply-remote, write (merged bytes) or conflict (reason)."""
    if is_live_db(relative):
        remote_bytes = read_optional(remote / relative)
        if remote_bytes is None:
            return "keep", None
        local_bytes = _read_local(local, relative)
        if local_bytes is None or _db_hash(local_bytes) != _db_hash(remote_bytes):
            return "conflict", "hub-db-divergence"
        return "keep", None
    base_b = read_optional(base / relative)
    local_b = read_optional(local / relative)
    remote_b = read_optional(remote / relative)
    if local_b == remote_b:
        return "keep", None
    if (local_b is None) != (remote_b is None) and base_b is not None:
        return "conflict", "delete-confirm"
    if local_b is None and remote_b is not None:
        return "apply-remote", None
    if base_b is not None and local_b is not None and remote_b is not None:
        if local_b == base_b and remote_b != base_b:
            return "apply-remote", None
        if remote_b == base_b and local_b != base_b:
            return "keep", None
        if local_b != remote_b:
            if classify(relative) in ("private_journal", "markdown_export"):
                merged = append_merge(base_b, local_b, remote_b)
                return ("write", merged) if merged is not None else ("conflict", "journal-rewrite")
            return "conflict", "same-path-edit"
    return "keep", None


def stage_conflict(local: Path, base: Path, remote: Path, relative: str, reason: str) -> None:
    """Write the conflict directory. Files already there and not rewritten are left as they are."""
    slug = relative.replace("/", "__").replace("\\", "__")
    dest = local / "sync" / "conflicts" / slug
    try:
        dest.mkdir(parents=True, exist_ok=True)
    except OSError as error:
        raise io_error(error) from error
    write_file(dest / "reason.txt", reason.encode("utf-8"))
    write_file(dest / "path.txt", relative.encode("utf-8"))
    write_file(dest / "created_at.txt", now_rfc3339().encode("utf-8"))
    for side, data in (("base", read_optional(base / relative)), ("local", _read_local(local, relative)),
                       ("remote", read_optional(remote / relative))):
        if data is not None:
            write_file(dest / side, data)


def reconcile(local: Path, base: Path, remote: Path) -> SyncResult:
    """Three-way merge of ``remote`` into ``local`` against ``base``."""
    local, base, remote = Path(local), Path(base), Path(remote)
    paths = set(collect_mergeable(local)) | set(collect_mergeable(base)) | set(collect_mergeable(remote))
    result = SyncResult()
    for relative in sorted(paths, key=path_sort_key):
        action, detail = _decide(relative, local, base, remote)
        if action == "apply-remote":
            copy_file(remote, local, relative)
            result.downloaded += 1
        elif action == "write":
            write_relative(local, relative, detail)
            result.downloaded += 1
        elif action == "conflict":
            stage_conflict(local, base, remote, relative, detail)
            result.conflicts += 1
    result.warnings.append(LIVE_DB_WARNING)
    return result
