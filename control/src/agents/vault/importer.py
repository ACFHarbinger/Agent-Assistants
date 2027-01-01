"""Import a Second-Mind vault folder, JSON fixture, or knowledge ``.db``.

No live ``second-mind.db`` is required. Tests use fixtures. Note bodies land as
Markdown files on disk; the vault index is rebuilt from those files.
"""

from __future__ import annotations

import json
import shutil
import uuid
from pathlib import Path

from src.agents.vault import frontmatter, notes
from src.agents.vault.errors import invalid, io_error
from src.agents.vault.frontmatter import Frontmatter
from src.agents.vault.paths import checked_vault_path, markdown_files, unique_path, write_atomic
from src.agents.vault.sync import reconcile


def import_source(path: Path, *, copy: bool = True) -> dict:
    """Import ``path`` into the configured vault.

    ``path`` may be a vault folder, a JSON fixture ``{notes: [...]}``, or a
    Cozo knowledge ``.db`` opened through ``src.knowledge.store``.
    """
    if not path.exists():
        raise invalid(f"import source `{path}` does not exist")
    if path.is_dir():
        if not copy:
            return adopt_vault_folder(path)
        return import_vault_folder(path, copy=True)
    if path.suffix.lower() == ".json":
        return import_json(path)
    if path.suffix.lower() in {".db", ".cozo"} or path.name.endswith(".db"):
        return import_db(path)
    raise invalid(f"import source `{path}` is not a vault folder, JSON fixture, or .db")


def adopt_vault_folder(folder: Path) -> dict:
    """Index ``folder`` in place. Files stay where they are."""
    from src.agents.vault import obsidian

    report = obsidian.adopt(folder)
    return {
        "kind": "vault",
        "copied": 0,
        "skipped": 0,
        "reindexed": report.indexed,
        "removed": 0,
        "notes": len(notes.list_nodes()),
        "unresolved": [row.to_dict() for row in report.unresolved],
    }


def import_vault_folder(folder: Path, *, copy: bool = True) -> dict:
    if not folder.is_dir():
        raise invalid(f"vault folder `{folder}` is not a directory")
    if not copy:
        return adopt_vault_folder(folder)
    root = notes.vault_root()
    copied = 0
    skipped = 0
    source = folder.resolve()
    dest = root.resolve()
    if source != dest:
        for relative in markdown_files(folder):
            src = folder / relative
            target = checked_vault_path(dest, relative)
            if target.exists():
                skipped += 1
                continue
            try:
                target.parent.mkdir(parents=True, exist_ok=True)
                checked_vault_path(dest, relative)
                shutil.copy2(src, target)
            except OSError as exc:
                raise io_error(exc) from exc
            copied += 1
    report = reconcile()
    indexed_foreign = _index_foreign_markdown(root)
    return {
        "kind": "vault",
        "copied": copied,
        "skipped": skipped,
        "reindexed": report.reindexed + indexed_foreign,
        "removed": report.removed,
        "notes": len(notes.list_nodes()),
    }


def import_json(path: Path) -> dict:
    try:
        payload = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as exc:
        raise invalid(f"JSON fixture `{path}` is unreadable: {exc}") from exc
    rows = payload.get("notes") if isinstance(payload, dict) else payload
    if not isinstance(rows, list):
        raise invalid("JSON fixture must be a list of notes or an object with a notes array")
    return _write_rows(rows, kind="json")


def import_db(path: Path) -> dict:
    sidecar = Path(str(path) + ".json")
    try:
        from src.knowledge import store
    except ImportError:
        store = None
    if store is not None:
        try:
            rows = store.list_notes(db=path, node_type=None)
        except Exception as exc:
            if sidecar.is_file():
                result = import_json(sidecar)
                result["kind"] = "db"
                result["source"] = "sidecar"
                return result
            raise invalid(f"could not read knowledge db `{path}`: {exc}") from exc
        if not isinstance(rows, list):
            raise invalid(f"knowledge db `{path}` did not return notes")
        return _write_rows(rows, kind="db")
    if sidecar.is_file():
        result = import_json(sidecar)
        result["kind"] = "db"
        result["source"] = "sidecar"
        return result
    raise invalid("knowledge store client is not available")


def write_store_bodies(*, db: str | Path | None = None) -> dict:
    """Write knowledge-store note bodies to Markdown files when the file is missing."""
    try:
        from src.knowledge import store
    except ImportError as exc:
        raise invalid("knowledge store client is not available") from exc
    try:
        rows = store.list_notes(db=db, node_type=None)
    except Exception as exc:
        raise invalid(f"could not read knowledge store: {exc}") from exc
    return _write_rows(rows, kind="store", overwrite=False)


def _write_rows(rows: list, *, kind: str, overwrite: bool = False) -> dict:
    root = notes.vault_root()
    written = 0
    skipped = 0
    titles: dict[str, str] = {}
    for row in rows:
        if not isinstance(row, dict):
            skipped += 1
            continue
        title = str(row.get("title") or "note").strip() or "note"
        body = str(row.get("body") or "")
        note_id = str(row.get("id") or "") or str(uuid.uuid4())
        relative = str(row.get("path") or "").strip()
        if not relative:
            relative = f"{_slug(title)}.md"
        if not relative.endswith(".md"):
            relative = f"{relative}.md"
        target = checked_vault_path(root, relative)
        if target.exists() and not overwrite:
            skipped += 1
            continue
        if target.exists() and overwrite:
            target = unique_path(root, relative)
            relative = str(target.relative_to(root)).replace("\\", "/")
        tags = row.get("supertags") if isinstance(row.get("supertags"), list) else []
        rendered = frontmatter.render(
            Frontmatter(id=note_id, supertags=[str(tag) for tag in tags]),
            body if body.endswith("\n") or body == "" else body + "\n",
        )
        try:
            target.parent.mkdir(parents=True, exist_ok=True)
            write_atomic(target, rendered)
        except OSError as exc:
            raise io_error(exc) from exc
        written += 1
        titles[note_id] = title
    report = reconcile()
    _restore_titles(titles)
    return {
        "kind": kind,
        "written": written,
        "skipped": skipped,
        "reindexed": report.reindexed,
        "notes": len(notes.list_nodes()),
    }


def _index_foreign_markdown(root: Path) -> int:
    """Index Markdown that has no Second-Mind frontmatter, as Obsidian adopt does."""
    from src.agents.vault import obsidian

    ks = notes.store()
    indexed = 0
    for relative in markdown_files(root):
        if ks.note_at_path(relative) is not None:
            continue
        absolute = root / relative
        try:
            raw = absolute.read_text(encoding="utf-8")
        except (OSError, UnicodeDecodeError):
            continue
        if frontmatter.try_parse(raw) is not None:
            continue
        obsidian.refresh(relative, raw, obsidian.describe(raw), ks)
        indexed += 1
    return indexed


def _restore_titles(titles: dict[str, str]) -> None:
    ks = notes.store()
    for note_id, title in titles.items():
        found = ks.get_note(note_id)
        if found is None or found.title == title:
            continue
        found.title = title
        found.search_text = f"{title}\n{found.search_text.split(chr(10), 1)[-1]}"
        ks.put_note(found)


def _slug(title: str) -> str:
    cleaned = "".join(ch.lower() if ch.isalnum() else "-" for ch in title).strip("-")
    return cleaned or "note"
