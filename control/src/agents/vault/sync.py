"""Hybrid vault sync. The file stays the write authority.

A poll is the always-on safety net (Second-Mind's 45s default). Tests kick
:func:`reconcile` directly. Own writes match ``note_digest`` and are left
untouched. A save whose base hash no longer matches the file opens a
side-by-side conflict instead of writing.
"""

from __future__ import annotations

import threading
import time
from dataclasses import dataclass
from pathlib import Path

from src.agents.knowledge.store import KnowledgeStore
from src.agents.knowledge.types import VaultConflict
from src.agents.vault import notes
from src.agents.vault.errors import conflict, invalid, io_error, not_found
from src.agents.vault.frontmatter import try_parse
from src.agents.vault.paths import checked_vault_path, markdown_files, parent_dir, sha256_hex, write_atomic

POLL_INTERVAL_SECS = 45.0
DEBOUNCE_SECS = 0.4


@dataclass
class ScanReport:
    reindexed: int = 0
    removed: int = 0
    ignored: int = 0

    def to_dict(self) -> dict:
        return {"reindexed": self.reindexed, "removed": self.removed, "ignored": self.ignored}


class EventBurst:
    """Collapses a burst of watcher events into one flush after ``window`` of quiet."""

    def __init__(self, window: float) -> None:
        self.window = window
        self.last: float | None = None
        self.pending = False

    def push(self, at: float) -> None:
        self.last = at
        self.pending = True

    def take_ready(self, now: float) -> bool:
        ready = self.pending and self.last is not None and (now - self.last) >= self.window
        if ready:
            self.pending = False
        return ready


def open_conflict(ks: KnowledgeStore, note_id: str, path: str, mine: str, theirs: str) -> None:
    ks.put_conflict(VaultConflict(id=note_id, path=path, mine=mine, theirs=theirs))


def clear_conflict(ks: KnowledgeStore, note_id: str) -> None:
    ks.clear_conflict(note_id)


def conflicts(ks: KnowledgeStore | None = None) -> list[dict]:
    ks = ks or notes.store()
    return [row.to_dict() for row in ks.list_conflicts()]


def reconcile(ks: KnowledgeStore | None = None) -> ScanReport:
    ks = ks or notes.store()
    with notes.LOCK:
        root = notes.vault_root(ks)
        open_ids = {row.id for row in ks.list_conflicts()}
        report = ScanReport()
        seen: set[str] = set()
        for relative in markdown_files(root):
            absolute = root / relative
            try:
                data = absolute.read_bytes()
            except OSError:
                report.ignored += 1
                continue
            digest = sha256_hex(data)
            try:
                raw = data.decode("utf-8")
            except UnicodeDecodeError:
                report.ignored += 1
                continue
            parsed = try_parse(raw)
            if parsed is None:
                found_id = notes.id_at_path(relative, ks)
                if found_id is None:
                    report.ignored += 1
                    continue
                seen.add(found_id)
                if found_id in open_ids:
                    continue
                if ks.get_digest(found_id) == digest:
                    continue
                notes.refresh_external(relative, raw, ks)
                report.reindexed += 1
                continue
            matter, _body = parsed
            note_id = matter.id
            seen.add(note_id)
            if note_id in open_ids:
                continue
            indexed = ks.get_note(note_id)
            if ks.get_digest(note_id) == digest and indexed is not None and indexed.path == relative:
                continue
            if notes.adopt_disk(relative, raw, ks):
                report.reindexed += 1
            else:
                report.ignored += 1
        for note in ks.list_notes():
            if note.id in seen or note.id in open_ids:
                continue
            if not (root / note.path).exists():
                notes.retract_indexed(note.id, ks)
                report.removed += 1
        return report


def resolve(note_id: str, choice: str, ks: KnowledgeStore | None = None) -> None:
    ks = ks or notes.store()
    if choice not in {"keep_mine", "keep_theirs", "keep_both"}:
        raise invalid(f"unknown conflict resolution `{choice}`")
    with notes.LOCK:
        row = ks.get_conflict(note_id)
        if row is None:
            raise not_found(f"no vault conflict for `{note_id}`")
        root = notes.vault_root(ks)
        absolute = checked_vault_path(root, row.path)
        try:
            current = absolute.read_text(encoding="utf-8")
        except OSError as exc:
            raise io_error(exc) from exc
        if current != row.theirs:
            open_conflict(ks, note_id, row.path, row.mine, current)
            raise conflict("file diverged again; review the refreshed conflict")
        if choice == "keep_mine":
            absolute.parent.mkdir(parents=True, exist_ok=True)
            write_atomic(absolute, row.mine)
            notes.adopt_disk(row.path, row.mine, ks)
        else:
            if absolute.is_file():
                raw = absolute.read_text(encoding="utf-8")
                notes.adopt_disk(row.path, raw, ks)
            else:
                write_atomic(absolute, row.theirs)
                notes.adopt_disk(row.path, row.theirs, ks)
            if choice == "keep_both":
                parsed = try_parse(row.mine)
                if parsed is None:
                    raise invalid("keep both needs Second-Mind frontmatter on the kept-mine side")
                matter, body = parsed
                listed = ks.list_notes()
                title = next((n.title for n in listed if n.id == note_id), "Recovered note")
                copy_title = f"{title} copy"
                directory = parent_dir(row.path)
                notes.create_node(
                    copy_title,
                    body,
                    directory or None,
                    list(matter.supertags),
                    ks,
                )
        clear_conflict(ks, note_id)


class VaultWatcher:
    """Poll-based folder watch. Linux inotify is not in the stdlib; this is SM's safety net."""

    def __init__(self, interval: float = POLL_INTERVAL_SECS, debounce: float = DEBOUNCE_SECS) -> None:
        self.interval = interval
        self.debounce = debounce
        self._stop = threading.Event()
        self._kick = threading.Event()
        self._thread: threading.Thread | None = None
        self._on_change = None

    def start(self, on_change=None) -> None:
        if self._thread is not None and self._thread.is_alive():
            return
        self._on_change = on_change
        self._stop.clear()
        self._thread = threading.Thread(target=self._loop, name="vault-sync", daemon=True)
        self._thread.start()

    def notify(self) -> None:
        self._kick.set()

    def stop(self) -> None:
        self._stop.set()
        self._kick.set()
        if self._thread is not None:
            self._thread.join(timeout=2.0)
            self._thread = None

    def _loop(self) -> None:
        while not self._stop.is_set():
            kicked = self._kick.wait(self.interval)
            self._kick.clear()
            if self._stop.is_set():
                return
            if kicked:
                burst = EventBurst(self.debounce)
                burst.push(time.monotonic())
                while not burst.take_ready(time.monotonic()):
                    if self._stop.wait(self.debounce):
                        return
                    if self._kick.is_set():
                        self._kick.clear()
                        burst.push(time.monotonic())
            try:
                report = reconcile()
            except Exception:
                continue
            if (report.reindexed or report.removed) and self._on_change is not None:
                self._on_change(report)


_WATCHER = VaultWatcher()


def watcher() -> VaultWatcher:
    return _WATCHER
