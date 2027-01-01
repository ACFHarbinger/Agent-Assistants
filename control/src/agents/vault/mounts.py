"""Virtual vault mounts (LAB-04). Another folder's Markdown appears as a vault folder.

Port of Second-Mind ``frontend/src-tauri/src/vault/mounts.rs``. The vault stays
the only writable root. Mounted files are read, never written. The mount index
is a rebuildable JSON file under ``CA_HOME``, kept apart from the vault note
index so vault sync cannot retract mounted pages. An unavailable mount keeps
its rows.
"""

from __future__ import annotations

import json
import uuid
from dataclasses import dataclass, field
from pathlib import Path

from src.agents.paths import data_root
from src.agents.vault import frontmatter, notes
from src.agents.vault.errors import VaultError, invalid, io_error, not_found
from src.agents.vault.markdown import hashtags
from src.agents.vault.obsidian import describe
from src.agents.vault.paths import markdown_files, sha256_hex

MOUNT_NAMESPACE = uuid.UUID("5ec0d313-1ab0-4a04-9d2e-6f756e747300")
INDEX_FILE = "vault_mounts.json"


@dataclass
class MountStatus:
    name: str
    path: str
    branch: str
    available: bool
    reason: str
    notes: int

    def to_dict(self) -> dict:
        return {
            "name": self.name,
            "path": self.path,
            "branch": self.branch,
            "available": self.available,
            "reason": self.reason,
            "notes": self.notes,
        }


@dataclass
class MountNote:
    id: str
    mount: str
    path: str
    title: str
    body: str
    supertags: list[str] = field(default_factory=list)
    links: list[str] = field(default_factory=list)
    sha256: str = ""

    def summary(self) -> dict:
        return {
            "id": self.id,
            "title": self.title,
            "path": f"{self.mount}/{self.path}",
            "mount": self.mount,
            "supertags": list(self.supertags),
            "links": list(self.links),
        }

    def to_note(self) -> notes.Note:
        return notes.Note(
            id=self.id,
            title=self.title,
            path=f"{self.mount}/{self.path}",
            body=self.body,
            supertags=list(self.supertags),
            links=list(self.links),
            sha256=self.sha256,
        )


@dataclass
class MountRefresh:
    reindexed: int = 0
    removed: int = 0
    status_changed: int = 0

    def changed(self) -> bool:
        return self.reindexed > 0 or self.removed > 0 or self.status_changed > 0

    def to_dict(self) -> dict:
        return {
            "reindexed": self.reindexed,
            "removed": self.removed,
            "status_changed": self.status_changed,
        }


def mount_note_id(mount: str, path: str) -> str:
    return str(uuid.uuid5(MOUNT_NAMESPACE, f"mount:{mount}/{path}"))


def current_branch(path: Path) -> str:
    try:
        directory = path.resolve()
    except OSError:
        return ""
    while True:
        dotgit = directory / ".git"
        if dotgit.is_dir():
            return _head_branch(dotgit)
        if dotgit.is_file():
            try:
                text = dotgit.read_text(encoding="utf-8")
            except OSError:
                return ""
            marker = text.strip()
            if not marker.startswith("gitdir:"):
                return ""
            gitdir = Path(marker.split(":", 1)[1].strip())
            if not gitdir.is_absolute():
                gitdir = directory / gitdir
            return _head_branch(gitdir)
        if directory.parent == directory:
            return ""
        directory = directory.parent


def _head_branch(gitdir: Path) -> str:
    try:
        head = (gitdir / "HEAD").read_text(encoding="utf-8").strip()
    except OSError:
        return ""
    if head.startswith("ref:"):
        reference = head[4:].strip()
        prefix = "refs/heads/"
        return reference.removeprefix(prefix)
    if not head:
        return ""
    return f"detached {head[:12]}"


def validate_name(name: str) -> str:
    name = name.strip()
    if (
        not name
        or name.startswith(".")
        or any(ch in name for ch in "/\\:\0")
        or any(ord(ch) < 32 for ch in name)
    ):
        raise invalid(f"mount name `{name}` must be one folder name")
    return name


def _overlaps(a: Path, b: Path) -> bool:
    try:
        a.relative_to(b)
        return True
    except ValueError:
        pass
    try:
        b.relative_to(a)
        return True
    except ValueError:
        return False


def _index_path() -> Path:
    return data_root() / INDEX_FILE


def _empty_index() -> dict:
    return {"mounts": [], "notes": []}


def load_index() -> dict:
    path = _index_path()
    if not path.is_file():
        return _empty_index()
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return _empty_index()
    if not isinstance(data, dict):
        return _empty_index()
    mounts = data.get("mounts") if isinstance(data.get("mounts"), list) else []
    notes_rows = data.get("notes") if isinstance(data.get("notes"), list) else []
    return {"mounts": mounts, "notes": notes_rows}


def save_index(data: dict) -> None:
    path = _index_path()
    try:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")
    except OSError as exc:
        raise io_error(exc) from exc


def _mount_rows(data: dict | None = None) -> list[dict]:
    rows = (data or load_index())["mounts"]
    return [row for row in rows if isinstance(row, dict) and row.get("name")]


def check_root_free(root: Path) -> None:
    """Refuse a vault root that overlaps a configured mount."""
    try:
        canonical = root.resolve()
    except OSError as exc:
        raise io_error(exc) from exc
    for row in _mount_rows():
        stored = Path(str(row.get("path") or ""))
        other = stored
        try:
            if stored.exists():
                other = stored.resolve()
        except OSError:
            other = stored
        if _overlaps(canonical, stored) or _overlaps(canonical, other):
            raise invalid(
                f"`{root}` overlaps the mount `{row.get('name')}`; "
                "the vault must be outside every mount"
            )


def list_mounts() -> list[MountStatus]:
    data = load_index()
    rows = sorted(_mount_rows(data), key=lambda row: str(row.get("name")))
    notes_rows = data["notes"]
    out: list[MountStatus] = []
    for row in rows:
        name = str(row.get("name"))
        count = sum(
            1 for note in notes_rows if isinstance(note, dict) and note.get("mount") == name
        )
        live = _live_status(row)
        out.append(
            MountStatus(
                name=name,
                path=str(row.get("path") or ""),
                branch=str(row.get("branch") or ""),
                available=live[0],
                reason=live[1],
                notes=count,
            )
        )
    return out


def add_mount(name: str, path: Path) -> MountStatus:
    name = validate_name(name)
    try:
        root = path.resolve()
    except OSError as exc:
        raise invalid(f"mount folder `{path}` does not exist") from exc
    if not root.is_dir():
        raise invalid(f"mount folder `{path}` is not a directory")
    data = load_index()
    existing = _mount_rows(data)
    if any(str(row.get("name")) == name for row in existing):
        raise invalid(f"a mount is already named `{name}`")
    for row in existing:
        other = Path(str(row.get("path") or ""))
        if _overlaps(root, other):
            raise invalid(f"`{root}` overlaps the mount `{row.get('name')}`")
    try:
        vault = notes.vault_root()
    except VaultError:
        vault = None
    if vault is not None:
        try:
            vault = vault.resolve()
        except OSError:
            pass
        if _overlaps(root, vault):
            raise invalid(f"`{root}` overlaps the vault; a mount must be outside it")
        if (vault / name).exists():
            raise invalid(f"the vault already has a top-level `{name}`")
    data["mounts"].append(
        {
            "name": name,
            "path": str(root),
            "branch": current_branch(root),
            "available": True,
            "reason": "",
        }
    )
    save_index(data)
    rebuild_mount(name)
    return next(row for row in list_mounts() if row.name == name)


def remove_mount(name: str) -> None:
    data = load_index()
    before = len(data["mounts"])
    data["mounts"] = [
        row for row in data["mounts"] if not (isinstance(row, dict) and row.get("name") == name)
    ]
    if len(data["mounts"]) == before:
        raise not_found(f"no vault mount `{name}`")
    data["notes"] = [
        row for row in data["notes"] if not (isinstance(row, dict) and row.get("mount") == name)
    ]
    save_index(data)


def rebuild_mount(name: str) -> MountStatus:
    data = load_index()
    row = next((item for item in _mount_rows(data) if item.get("name") == name), None)
    if row is None:
        raise not_found(f"no vault mount `{name}`")
    _reindex_row(data, row)
    save_index(data)
    return next(item for item in list_mounts() if item.name == name)


def refresh_mounts() -> MountRefresh:
    data = load_index()
    report = MountRefresh()
    for row in _mount_rows(data):
        before_available = bool(row.get("available", True))
        before_ids = {
            str(note.get("id"))
            for note in data["notes"]
            if isinstance(note, dict) and note.get("mount") == row.get("name")
        }
        changed = _reindex_row(data, row)
        after_ids = {
            str(note.get("id"))
            for note in data["notes"]
            if isinstance(note, dict) and note.get("mount") == row.get("name")
        }
        report.reindexed += changed
        report.removed += len(before_ids - after_ids)
        if bool(row.get("available", True)) != before_available:
            report.status_changed += 1
    save_index(data)
    return report


def _reindex_row(data: dict, row: dict) -> int:
    name = str(row.get("name"))
    root = Path(str(row.get("path") or ""))
    kept = [
        note for note in data["notes"] if not (isinstance(note, dict) and note.get("mount") == name)
    ]
    if not root.is_dir():
        row["available"] = False
        row["reason"] = "mount folder is missing"
        data["notes"] = kept + [
            note for note in data["notes"] if isinstance(note, dict) and note.get("mount") == name
        ]
        return 0
    row["available"] = True
    row["reason"] = ""
    row["branch"] = current_branch(root)
    indexed = 0
    fresh: list[dict] = []
    for relative in markdown_files(root):
        absolute = root / relative
        try:
            raw_bytes = absolute.read_bytes()
            raw = raw_bytes.decode("utf-8")
        except (OSError, UnicodeDecodeError):
            continue
        parsed = frontmatter.try_parse(raw)
        if parsed is not None:
            matter, body = parsed
            title = Path(relative).stem or "note"
            tags = list(matter.supertags)
            links = frontmatter.wikilinks(body)
        else:
            described = describe(raw)
            body = raw
            title = described.title or Path(relative).stem or "note"
            tags = list(described.tags) or hashtags(raw)
            links = list(described.links)
        fresh.append(
            {
                "id": mount_note_id(name, relative),
                "mount": name,
                "path": relative,
                "title": title,
                "body": body if parsed is not None else raw,
                "supertags": tags,
                "links": links,
                "sha256": sha256_hex(raw_bytes),
            }
        )
        indexed += 1
    data["notes"] = kept + fresh
    return indexed


def list_notes() -> list[MountNote]:
    data = load_index()
    available = {str(row.get("name")) for row in _mount_rows(data) if _live_status(row)[0]}
    out: list[MountNote] = []
    for row in data["notes"]:
        if not isinstance(row, dict) or row.get("mount") not in available:
            continue
        out.append(_note_from_row(row))
    out.sort(key=lambda note: (note.mount, note.path, note.id))
    return out


def get_note(note_id: str) -> MountNote | None:
    data = load_index()
    for row in data["notes"]:
        if isinstance(row, dict) and row.get("id") == note_id:
            mount = str(row.get("mount") or "")
            status = next((item for item in _mount_rows(data) if item.get("name") == mount), None)
            if status is None:
                return None
            live_ok, live_reason = _live_status(status)
            if not live_ok:
                raise invalid(f"mount `{mount}` is unavailable: {live_reason or 'missing'}")
            return _read_live(row, Path(str(status.get("path") or "")))
    return None


def is_mount_note(note_id: str) -> bool:
    return get_note_row(note_id) is not None


def get_note_row(note_id: str) -> dict | None:
    for row in load_index()["notes"]:
        if isinstance(row, dict) and row.get("id") == note_id:
            return row
    return None


def refuse_write(note_id: str) -> None:
    row = get_note_row(note_id)
    if row is not None:
        raise invalid(f"note `{note_id}` is on mount `{row.get('mount')}` and is read-only")


def _live_status(row: dict) -> tuple[bool, str]:
    root = Path(str(row.get("path") or ""))
    if not root.is_dir():
        return False, "mount folder is missing"
    return True, ""


def _note_from_row(row: dict) -> MountNote:
    return MountNote(
        id=str(row.get("id") or ""),
        mount=str(row.get("mount") or ""),
        path=str(row.get("path") or ""),
        title=str(row.get("title") or ""),
        body=str(row.get("body") or ""),
        supertags=list(row.get("supertags") or []),
        links=list(row.get("links") or []),
        sha256=str(row.get("sha256") or ""),
    )


def _read_live(row: dict, root: Path) -> MountNote:
    relative = str(row.get("path") or "")
    absolute = root / relative
    try:
        raw_bytes = absolute.read_bytes()
        raw = raw_bytes.decode("utf-8")
    except (OSError, UnicodeDecodeError) as exc:
        raise invalid(f"mount note `{relative}` is missing or unreadable: {exc}") from exc
    parsed = frontmatter.try_parse(raw)
    if parsed is not None:
        matter, body = parsed
        tags = list(matter.supertags)
        links = frontmatter.wikilinks(body)
        title = str(row.get("title") or Path(relative).stem)
    else:
        described = describe(raw)
        body = raw
        tags = list(described.tags)
        links = list(described.links)
        title = described.title or str(row.get("title") or Path(relative).stem)
    return MountNote(
        id=str(row.get("id") or ""),
        mount=str(row.get("mount") or ""),
        path=relative,
        title=title,
        body=body,
        supertags=tags,
        links=links,
        sha256=sha256_hex(raw_bytes),
    )
