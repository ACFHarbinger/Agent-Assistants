"""Live Markdown vault. The file is the write authority for a note body.

Port of Second-Mind ``frontend/src-tauri/src/vault/mod.rs`` (create, update, get,
delete, move, list) against the knowledge-store interface instead of CozoDB.
"""

from __future__ import annotations

import json
import threading
import time
import uuid
from dataclasses import dataclass, field
from pathlib import Path

from src.agents import knowledge
from src.agents.knowledge.store import KnowledgeStore
from src.agents.paths import data_root
from src.agents.vault import frontmatter
from src.agents.vault.errors import VaultError, conflict, invalid, io_error
from src.agents.vault.markdown import hashtags
from src.agents.vault.paths import (
    checked_vault_path,
    join_relative,
    normalize_dir,
    parent_dir,
    relative_to,
    sha256_hex,
    unique_filename,
    unique_path,
)

VAULT_ROOT_KEY = "vault_root"
NOTE_TYPE = "note"
TRASH_DIR = ".trash"
ROOT_FILE = "vault.json"
LOCK = threading.RLock()


@dataclass
class Note:
    id: str
    title: str
    path: str
    body: str
    node_type: str = NOTE_TYPE
    supertags: list[str] = field(default_factory=list)
    links: list[str] = field(default_factory=list)
    concerns: list[str] = field(default_factory=list)
    might_unblock: list[str] = field(default_factory=list)
    related: list[str] = field(default_factory=list)
    might_unblock_anchors: list[str] = field(default_factory=list)
    outcome: str | None = None
    paper_path: str | None = None
    citation: str | None = None
    data_files: list[str] = field(default_factory=list)
    created_at: float = 0.0
    updated_at: float = 0.0
    sha256: str = ""

    def to_dict(self) -> dict:
        return {
            "id": self.id,
            "title": self.title,
            "path": self.path,
            "body": self.body,
            "node_type": self.node_type,
            "supertags": list(self.supertags),
            "links": list(self.links),
            "concerns": list(self.concerns),
            "might_unblock": list(self.might_unblock),
            "related": list(self.related),
            "might_unblock_anchors": list(self.might_unblock_anchors),
            "outcome": self.outcome,
            "paper_path": self.paper_path,
            "citation": self.citation,
            "data_files": list(self.data_files),
            "created_at": self.created_at,
            "updated_at": self.updated_at,
            "sha256": self.sha256,
        }


@dataclass
class NodeUpdate:
    title: str | None = None
    body: str | None = None
    supertags: list[str] | None = None
    concerns: list[str] | None = None
    might_unblock: list[str] | None = None
    related: list[str] | None = None
    base_sha256: str | None = None


def now() -> float:
    return time.time()


def store() -> KnowledgeStore:
    return knowledge.get_store()


def _root_file() -> Path:
    return data_root() / ROOT_FILE


def persist_root(root: Path) -> None:
    path = _root_file()
    try:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(json.dumps({"root": str(root)}, indent=2) + "\n", encoding="utf-8")
    except OSError as exc:
        raise io_error(exc) from exc


def load_persisted_root(ks: KnowledgeStore) -> None:
    if ks.get_setting(VAULT_ROOT_KEY):
        return
    path = _root_file()
    if not path.is_file():
        return
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return
    root = data.get("root") if isinstance(data, dict) else None
    if isinstance(root, str) and root:
        with LOCK:
            if not ks.get_setting(VAULT_ROOT_KEY):
                ks.set_setting(VAULT_ROOT_KEY, root)


def set_vault_root(root: Path, ks: KnowledgeStore | None = None) -> Path:
    from src.agents.vault import mounts

    ks = ks or store()
    with LOCK:
        if ks.list_conflicts():
            raise conflict("resolve open vault conflicts before setting the vault root")
        try:
            root.mkdir(parents=True, exist_ok=True)
            root = root.resolve()
        except OSError as exc:
            raise io_error(exc) from exc
        mounts.check_root_free(root)
        if ks.get_setting(VAULT_ROOT_KEY) != str(root):
            # Every indexed path is relative to the old root. Retire those
            # identities before any writer can use them in the new folder.
            for note in ks.list_notes():
                ks.retract_note(note.id)
            ks.set_setting(VAULT_ROOT_KEY, str(root))
        persist_root(root)
        return root


def vault_root(ks: KnowledgeStore | None = None) -> Path:
    ks = ks or store()
    load_persisted_root(ks)
    value = ks.get_setting(VAULT_ROOT_KEY)
    if not value:
        raise invalid("vault root is not configured")
    return Path(value)


def resolve_vault_path(relative: str, ks: KnowledgeStore | None = None) -> Path:
    return checked_vault_path(vault_root(ks), relative)


def create_node(
    title: str,
    body: str,
    directory: str | None = None,
    supertags: list[str] | None = None,
    ks: KnowledgeStore | None = None,
) -> Note:
    ks = ks or store()
    with LOCK:
        root = vault_root(ks)
        title = _codec()._clean_title(title)
        directory = normalize_dir(directory or "")
        filename = unique_filename(root, directory, title)
        relative = join_relative(directory, filename)
        created = now()
        note = Note(
            id=str(uuid.uuid4()),
            title=title,
            path=relative,
            body=body,
            supertags=list(supertags or []),
            links=frontmatter.wikilinks(body),
            created_at=created,
            updated_at=created,
        )
        note.sha256 = _codec()._write_and_index(ks, root, note)
        return note


def update_node(note_id: str, update: NodeUpdate, ks: KnowledgeStore | None = None) -> Note:
    from src.agents.vault import mounts

    mounts.refuse_write(note_id)
    ks = ks or store()
    with LOCK:
        root = vault_root(ks)
        summary = _codec()._load_summary(ks, note_id)
        absolute = checked_vault_path(root, summary.path)
        try:
            disk = absolute.read_bytes()
        except OSError as exc:
            raise invalid(f"note file `{summary.path}` is missing or unreadable: {exc}") from exc
        disk_hash = sha256_hex(disk)
        stored = ks.get_digest(note_id)
        if update.base_sha256 is not None:
            diverged = update.base_sha256 != disk_hash
        else:
            diverged = stored is not None and stored != disk_hash
        raw = disk.decode("utf-8")
        native = frontmatter.try_parse(raw) is not None
        if diverged:
            mine = _codec()._indexed_note(ks, summary)
            _codec()._apply_update(mine, update)
            mine_text = _codec()._render_note(mine) if native else mine.body
            from src.agents.vault import sync as vault_sync

            vault_sync.open_conflict(ks, note_id, summary.path, mine_text, raw)
            raise conflict(
                f"note `{note_id}` diverged from the vault file; resolve the conflict before writing"
            )
        note = _codec()._read_note(ks, root, note_id)
        if update.title is not None:
            title = _codec()._clean_title(update.title)
            if title != note.title:
                directory = parent_dir(note.path)
                filename = unique_filename(root, directory, title, note.path)
                new_relative = join_relative(directory, filename)
                source = checked_vault_path(root, note.path)
                dest = checked_vault_path(root, new_relative)
                try:
                    source.rename(dest)
                except OSError as exc:
                    raise io_error(exc) from exc
                note.path = new_relative
                note.title = title
        _codec()._apply_update(note, update)
        if update.body is not None:
            note.links = frontmatter.wikilinks(note.body)
            if not native:
                note.supertags = hashtags(note.body)
                note.links = frontmatter.wikilinks(note.body)
        note.updated_at = now()
        note.sha256 = _codec()._write_and_index(ks, root, note, native=native)
        return note


def move_node(note_id: str, directory: str, ks: KnowledgeStore | None = None) -> Note:
    from src.agents.vault import mounts

    mounts.refuse_write(note_id)
    ks = ks or store()
    with LOCK:
        root = vault_root(ks)
        note = _codec()._read_note(ks, root, note_id)
        directory = normalize_dir(directory)
        filename = Path(note.path).name
        if not filename:
            raise invalid(f"note `{note_id}` has no filename")
        new_relative = join_relative(directory, filename)
        if new_relative != note.path:
            dest = unique_path(root, new_relative)
            dest.parent.mkdir(parents=True, exist_ok=True)
            try:
                checked_vault_path(root, note.path).rename(dest)
            except OSError as exc:
                raise io_error(exc) from exc
            note.path = relative_to(root, dest)
            note.updated_at = now()
            _codec()._index_note(ks, note)
        return note


def get_node(note_id: str, ks: KnowledgeStore | None = None) -> Note:
    from src.agents.vault import mounts

    ks = ks or store()
    with LOCK:
        mounted = mounts.get_note(note_id)
        if mounted is not None:
            return mounted.to_note()
        return _codec()._read_note(ks, vault_root(ks), note_id)


def delete_node(note_id: str, ks: KnowledgeStore | None = None) -> dict:
    """Move the file into ``.trash/`` and drop the derived index (SM command behaviour)."""
    from src.agents.vault import mounts

    mounts.refuse_write(note_id)
    ks = ks or store()
    with LOCK:
        summary = _codec()._load_summary(ks, note_id)
        root = vault_root(ks)
        absolute = checked_vault_path(root, summary.path)
        trash_path = ""
        if absolute.is_file():
            dest = unique_path(root, join_relative(TRASH_DIR, Path(summary.path).name))
            dest.parent.mkdir(parents=True, exist_ok=True)
            try:
                absolute.rename(dest)
            except OSError as exc:
                raise io_error(exc) from exc
            trash_path = relative_to(root, dest)
        ks.retract_note(note_id)
        return {"id": note_id, "path": summary.path, "trash_path": trash_path}


def list_nodes(ks: KnowledgeStore | None = None) -> list[dict]:
    from src.agents.vault import mounts

    ks = ks or store()
    load_persisted_root(ks)
    rows = [note.summary() for note in ks.list_notes()]
    rows.extend(note.summary() for note in mounts.list_notes())
    return rows


def search_nodes(query: str, ks: KnowledgeStore | None = None) -> list[dict]:
    from src.agents.vault import mounts

    ks = ks or store()
    hits = [
        {"id": hit.id, "title": hit.title, "path": hit.path, "score": hit.score}
        for hit in ks.search_notes(query)
    ]
    needle = query.strip().lower()
    if needle:
        for note in mounts.list_notes():
            blob = f"{note.title}\n{note.body}".lower()
            if needle in blob:
                hits.append(
                    {
                        "id": note.id,
                        "title": note.title,
                        "path": f"{note.mount}/{note.path}",
                        "score": 1.0,
                    }
                )
    return hits


def backlinks(note_id: str, ks: KnowledgeStore | None = None) -> list[dict]:
    ks = ks or store()
    summary = _codec()._load_summary(ks, note_id)
    return [
        note.summary()
        for note in ks.list_notes()
        if note.id != note_id and summary.title in note.links
    ]


def adopt_disk(relative: str, raw: str, ks: KnowledgeStore | None = None) -> bool:
    ks = ks or store()
    parsed = frontmatter.try_parse(raw)
    if parsed is None:
        return False
    matter, body = parsed
    existing = ks.get_note(matter.id)
    created = existing.created_at if existing else now()
    title = existing.title if existing else (Path(relative).stem or "note")
    note = Note(
        id=matter.id,
        title=title,
        path=relative,
        body=body,
        supertags=list(matter.supertags),
        links=frontmatter.wikilinks(body),
        concerns=list(matter.concerns),
        might_unblock=list(matter.might_unblock),
        related=list(matter.related),
        might_unblock_anchors=list(matter.might_unblock_anchors),
        outcome=matter.outcome,
        paper_path=matter.paper_path,
        citation=matter.citation,
        data_files=list(matter.data_files),
        created_at=created,
        updated_at=now(),
        sha256=sha256_hex(raw.encode("utf-8")),
    )
    _codec()._index_note(ks, note)
    ks.put_digest(note.id, note.sha256)
    return True


def refresh_external(relative: str, raw: str, ks: KnowledgeStore | None = None) -> None:
    ks = ks or store()
    found = ks.note_at_path(relative)
    if found is None:
        return
    note = Note(
        id=found.id,
        title=found.title,
        path=relative,
        body=raw,
        supertags=hashtags(raw),
        links=frontmatter.wikilinks(raw),
        created_at=found.created_at,
        updated_at=now(),
        sha256=sha256_hex(raw.encode("utf-8")),
    )
    _codec()._index_note(ks, note)
    ks.put_digest(note.id, note.sha256)


def retract_indexed(note_id: str, ks: KnowledgeStore | None = None) -> None:
    (ks or store()).retract_note(note_id)


def id_at_path(path: str, ks: KnowledgeStore | None = None) -> str | None:
    found = (ks or store()).note_at_path(path)
    return None if found is None else found.id


def run_vault(work):
    """Run a vault function, turning :class:`VaultError` into the request error."""
    try:
        return work()
    except VaultError as err:
        raise err.job_error() from err


def _codec():
    from src.agents.vault import notes_codec

    return notes_codec
