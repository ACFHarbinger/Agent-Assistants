"""Files attached to overseer tasks, kept under the data root.

A task that points at a file in a worktree loses it when the worktree is cleaned up. An
attachment is a copy under ``<data root>/dashboard/attachments/<task id>/``, named
``<position>-<hash prefix>__<original name>``, so two files that share a name stay apart.

Publishing is all or nothing. :func:`stage` copies every file into a private folder and reads
each copy back against the hash of its source; any failure removes the folder. Only a complete
folder is renamed to the task's own (:meth:`Staged.publish`), and only then does the caller write
the task row. :meth:`Staged.discard` takes back either state.

A task row stores paths relative to the data root and note images as ``attachment:<position>``.
:func:`present` turns both into paths of this machine when a row is read, so the data root can
move and nothing stored has to change.
"""

from __future__ import annotations

import hashlib
import os
import re
import shutil
import stat
import uuid
from collections.abc import Sequence
from dataclasses import dataclass
from pathlib import Path
from urllib.parse import unquote, urlsplit

from src.shared.errors import JobError
from src.shared.paths import data_root

MAX_FILES = 100
_CHUNK = 1 << 20
_STORED = ("dashboard", "attachments")
_STAGING = ".staging"
_UNSAFE = re.compile(r"[^A-Za-z0-9._-]+")
_HASH_PREFIX = 16
# `![label](target)`; the target may be wrapped in <> when it holds spaces.
_IMAGE_REF = re.compile(r"!\[(?P<label>[^\]\n]*)\]\((?:<(?P<angle>[^>\n]+)>|(?P<plain>[^)\s]+))\)")
_STORED_REF = re.compile(r"!\[(?P<label>[^\]\n]*)\]\(attachment:(?P<position>[1-9][0-9]*)\)")


def root() -> Path:
    return data_root().joinpath(*_STORED)


def _safe_name(name: str) -> str:
    """``name`` as one path component of letters, digits, dot, dash and underscore."""
    cleaned = _UNSAFE.sub("_", name).strip("._") or "file"
    stem, dot, ext = cleaned.rpartition(".")
    if not dot or len(ext) > 16:
        return cleaned[:120]
    return f"{stem[:100]}.{ext}"


def _copy_hashed(source: Path, target: Path) -> tuple[str, int]:
    """Copy ``source`` to the new file ``target``; return the SHA-256 and size of what was read."""
    # O_NONBLOCK: opening a FIFO must fail the regular-file check, not wait for a writer.
    fd = os.open(source, os.O_RDONLY | os.O_NONBLOCK)
    with open(fd, "rb") as src:
        before = os.fstat(src.fileno())
        if not stat.S_ISREG(before.st_mode):
            raise JobError(f"attachment is not a regular file: {source}")
        digest = hashlib.sha256()
        size = 0
        out_fd = os.open(target, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
        with open(out_fd, "wb") as out:
            while chunk := src.read(_CHUNK):
                digest.update(chunk)
                size += len(chunk)
                out.write(chunk)
            out.flush()
            os.fsync(out.fileno())
        after = os.fstat(src.fileno())
        if (before.st_size, before.st_mtime_ns) != (after.st_size, after.st_mtime_ns) or size != after.st_size:
            raise JobError(f"attachment changed while it was being copied: {source}")
    return digest.hexdigest(), size


def _hash_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        while chunk := handle.read(_CHUNK):
            digest.update(chunk)
    return digest.hexdigest()


def _sync_dir(path: Path) -> None:
    fd = os.open(path, os.O_RDONLY | os.O_DIRECTORY)
    try:
        os.fsync(fd)
    finally:
        os.close(fd)


@dataclass
class _File:
    source: Path  # resolved, for matching note references
    name: str  # the source's own file name
    stored: str  # the file name inside the task's folder
    sha256: str
    size: int


@dataclass
class Staged:
    folder: Path  # where the copies are now: the staging folder, then the task's folder
    files: list[_File]

    def records(self, task_id: str) -> list[dict]:
        """The ``attachments`` value of the task row."""
        return [{"name": f.name, "sha256": f.sha256, "size": f.size,
                 "path": "/".join((*_STORED, task_id, f.stored))} for f in self.files]

    def link_markdown(self, markdown: str, base: Path | None) -> str:
        """``markdown`` with image references to an attached source pointing at its copy.

        A relative reference is looked for in ``base`` (the note's folder), then in the working
        folder. A reference that matches no attached file is left as it was.
        """
        by_source: dict[Path, int] = {}
        for position, item in enumerate(self.files, start=1):
            by_source.setdefault(item.source, position)

        def replace(match: re.Match[str]) -> str:
            raw = match.group("angle") or match.group("plain")
            if raw.startswith("file://"):
                raw = unquote(urlsplit(raw).path)
            target = Path(raw).expanduser()
            candidates = [target] if target.is_absolute() else [
                folder / target for folder in ([base] if base is not None else []) + [Path.cwd()]]
            for candidate in candidates:
                try:
                    position = by_source.get(candidate.resolve())
                except (OSError, ValueError):
                    continue
                if position is not None:
                    return f"![{match.group('label')}](attachment:{position})"
            return match.group(0)

        return _IMAGE_REF.sub(replace, markdown)

    def publish(self, task_id: str) -> None:
        final = root() / task_id
        os.rename(self.folder, final)
        self.folder = final
        _sync_dir(final.parent)

    def discard(self) -> None:
        shutil.rmtree(self.folder, ignore_errors=True)


def stage(sources: Sequence[str | os.PathLike[str]]) -> Staged:
    """Copy and verify every file in ``sources``. On any failure nothing is left behind."""
    if len(sources) > MAX_FILES:
        raise JobError(f"too many attachments (max {MAX_FILES})")
    folder = root() / _STAGING / uuid.uuid4().hex
    folder.mkdir(parents=True)
    staged = Staged(folder, [])
    try:
        for position, raw in enumerate(sources, start=1):
            given = Path(raw).expanduser()
            partial = folder / f"{position:02d}.partial"
            try:
                sha256, size = _copy_hashed(given, partial)
            except OSError as exc:
                raise JobError(f"attachment {position} ({given}) could not be copied: {exc.strerror or exc}") from exc
            stored = f"{position:02d}-{sha256[:_HASH_PREFIX]}__{_safe_name(given.name)}"
            os.rename(partial, folder / stored)
            staged.files.append(_File(given.resolve(), given.name, stored, sha256, size))
        # Read back the complete set under its final filenames. A later copy can
        # fail or damage an earlier one before the batch is ready for publication.
        for position, item in enumerate(staged.files, start=1):
            try:
                copied = _hash_file(folder / item.stored)
            except OSError as exc:
                raise JobError(f"attachment {position} ({item.name}) could not be verified: {exc}") from exc
            if copied != item.sha256:
                raise JobError(f"attachment {position} ({item.name}) did not verify: the copy differs from the source")
        _sync_dir(folder)
    except BaseException:
        staged.discard()
        raise
    return staged


def _local_file(record: object) -> Path | None:
    """The stored file of one ``attachments`` record, or None when its path is not one of ours."""
    if not isinstance(record, dict) or not isinstance(record.get("path"), str):
        return None
    parts = record["path"].split("/")
    if len(parts) != 4 or tuple(parts[:2]) != _STORED or any(p in ("", ".", "..") for p in parts):
        return None
    return data_root().joinpath(*parts)


def present(row: dict) -> dict:
    """``row`` as a client sees it: each attachment with ``file``, note images with real paths."""
    records = row.get("attachments")
    if not isinstance(records, list) or not records:
        return row
    files = [_local_file(record) for record in records]
    out = dict(row)
    out["attachments"] = [{**record, "file": str(path)} if path is not None else record
                          for record, path in zip(records, files)]
    doc = row.get("doc")
    if isinstance(doc, dict) and isinstance(doc.get("markdown"), str):
        def replace(match: re.Match[str]) -> str:
            position = int(match.group("position"))
            path = files[position - 1] if position <= len(files) else None
            if path is None:
                return match.group(0)
            # A file URL: the path may hold spaces or parentheses.
            return f"![{match.group('label')}]({path.as_uri()})"

        out["doc"] = {**doc, "markdown": _STORED_REF.sub(replace, doc["markdown"])}
    return out
