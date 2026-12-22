"""Overseer dashboard tasks and notifications.

The store lives under ``$ROGUE_PLAY_DATA/dashboard/tasks.json``. Agents add tasks
with the CLI even when the dashboard server is not running; the API uses the same
module. Writes take an exclusive file lock and replace the file atomically.

Files attached to a task are copied next to it first (see ``attachments``); the task
row is written only after every copy has verified.
"""

from __future__ import annotations

import fcntl
import json
import os
import re
import uuid
from collections.abc import Iterator, Sequence
from contextlib import contextmanager
from datetime import UTC, datetime
from pathlib import Path
from urllib.parse import parse_qs

from src.core.fsm import IllegalTransition, Machine
from src.dashboard.overseer import attachments as attachment_store
from src.dashboard.overseer import notes
from src.shared.errors import JobError
from src.shared.paths import data_root

STATUSES = ("pending", "in_progress", "done", "rejected")
OPEN_STATUSES = ("pending", "in_progress")
# The status table as a core.fsm Machine. No state is terminal: done and rejected may be
# reopened (-> pending). A same-status write is not a transition and never reaches the table.
TASK_MACHINE = Machine(
    name="task_board",
    states=STATUSES,
    initial="pending",
    terminal=(),
    transitions={
        "pending": ("in_progress", "done", "rejected"),
        "in_progress": ("done", "rejected", "pending"),
        "done": ("pending",),
        "rejected": ("pending",),
    },
)


def _apply_status(current: str, new: str) -> str:
    """The one place the status table is applied; raises the JobError the API and CLI show."""
    try:
        TASK_MACHINE.check(current, new)
    except IllegalTransition:
        raise JobError(f"cannot move a {current} task to {new}") from None
    return new

_TITLE = 200
_DESCRIPTION = 4000
_WHERE = 500
_LINK = 1024
_BY = 80
_NOTE = 2000
_PATH = 240
_TREE = 80
_ITEMS = 100
_BY_RE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9 ._-]{0,79}$")
_TREE_RE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9._-]{0,79}$")
_PATH_RE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9._ /()-]*$")
_ROUTE_RE = re.compile(r"^#/([a-z0-9-]*)(?:\?([^#]*))?$")
_ALLOWED_ROUTES = {
    "",
    "report",
    "stats",
    "economy",
    "review",
    "inspect",
    "blind",
    "jobs",
    "curate",
    "editor",
    "studio",
    "drafts",
    "library",
    "presets",
    "training",
    "provenance",
    "crawl",
    "search",
    "dataset",
    "tasks",
    "atlas",
    # aliases kept so older or hand-written links still validate
    "gallery",
    "media",
    "queue",
}

_MEDIA_ROOTS = {"concepts", "clips", "models", "ui", "art_models", "outfits"}

_ROOT_PREFIXES = (
    ("game/art/concepts/", "concepts"),
    ("game/art/ui/", "ui"),
    ("game/art/models/", "art_models"),
    ("temp/renders/clips/", "clips"),
    ("temp/renders/models/", "models"),
    ("concepts/", "concepts"),
    ("ui/", "ui"),
    ("art_models/", "art_models"),
    ("clips/", "clips"),
    ("models/", "models"),
    ("outfits/", "outfits"),
)


def _now() -> str:
    return datetime.now(UTC).strftime("%Y-%m-%dT%H:%M:%SZ")


def store_path() -> Path:
    path = data_root() / "dashboard" / "tasks.json"
    path.parent.mkdir(parents=True, exist_ok=True)
    return path


@contextmanager
def _locked() -> Iterator[Path]:
    path = store_path()
    lock_path = path.with_suffix(".lock")
    with lock_path.open("a+", encoding="utf-8") as lock:
        fcntl.flock(lock.fileno(), fcntl.LOCK_EX)
        try:
            yield path
        finally:
            fcntl.flock(lock.fileno(), fcntl.LOCK_UN)


def _unreadable(path: Path) -> JobError:
    return JobError(
        f"dashboard/{path.name} could not be read as a task list. It has not been changed: "
        "repair it or move it aside, then try again.",
        409,
    )


def _load(path: Path) -> list[dict]:
    """The stored rows. A store that exists but cannot be understood is refused, because
    an empty answer here would be written back over it by the next ``_save``."""
    if not path.is_file():
        return []
    try:
        text = path.read_text(encoding="utf-8")
        if not text.strip():
            return []
        raw = json.loads(text)
    except (OSError, ValueError) as exc:
        raise _unreadable(path) from exc
    if isinstance(raw, dict) and isinstance(raw.get("tasks"), list):
        rows = raw["tasks"]
    elif isinstance(raw, list):
        rows = raw
    else:
        raise _unreadable(path)
    return [row for row in rows if isinstance(row, dict) and row.get("id")]


def _save(path: Path, tasks: list[dict]) -> None:
    payload = json.dumps({"tasks": tasks}, ensure_ascii=False, indent=2) + "\n"
    tmp = path.with_suffix(".tmp")
    fd = os.open(str(tmp), os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    try:
        remaining = memoryview(payload.encode("utf-8"))
        while remaining:
            written = os.write(fd, remaining)
            if not written:
                raise OSError("task store write made no progress")
            remaining = remaining[written:]
        os.fsync(fd)
    finally:
        os.close(fd)
    os.replace(tmp, path)


def _clip(value: object, limit: int, field: str, required: bool = False) -> str:
    text = "" if value is None else str(value).strip()
    if required and not text:
        raise JobError(f"{field} is required")
    if len(text) > limit:
        raise JobError(f"{field} is too long (max {limit})")
    return text


def validate_link(link: str) -> str:
    """Accept only in-app hash routes. External URLs and javascript: are refused."""
    text = (link or "").strip()
    if not text:
        return ""
    if len(text) > _LINK:
        raise JobError(f"link is too long (max {_LINK})")
    lower = text.lower()
    if "javascript:" in lower or "data:" in lower or "vbscript:" in lower:
        raise JobError("link must be an in-app hash route")
    if "://" in text or text.startswith("//") or re.search(r"[a-z][a-z0-9+.-]*:", lower) and not text.startswith("#/"):
        raise JobError("link must be an in-app hash route")
    match = _ROUTE_RE.fullmatch(text)
    if not match:
        raise JobError("link must be an in-app hash route such as #/review?worktree=art-lab")
    route = match.group(1)
    if route not in _ALLOWED_ROUTES:
        raise JobError(f"unknown in-app route #/{route}" if route else "unknown in-app route")
    query = match.group(2) or ""
    if "javascript:" in query.lower() or "://" in query:
        raise JobError("link must be an in-app hash route")
    if query:
        parse_qs(query, keep_blank_values=True)
    return text


def parse_item(raw: str) -> dict:
    """Parse ``worktree:repo/relative/path`` or ``worktree:concepts:rel`` into a task item."""
    text = (raw or "").strip()
    if not text or ":" not in text:
        raise JobError("item must be worktree:path, e.g. art-lab:game/art/concepts/mob-1/a.png")
    tree, rest = text.split(":", 1)
    tree = tree.strip()
    rest = rest.strip().lstrip("/")
    if not _TREE_RE.fullmatch(tree):
        raise JobError("invalid worktree id in item")
    if not rest or ".." in rest.split("/") or rest.startswith("/") or "\\" in rest:
        raise JobError("invalid item path")
    # Short form: art-lab:concepts:mob-1/a.png
    short = rest.split(":", 1)
    if short[0] in _MEDIA_ROOTS and len(short) == 2 and short[1]:
        root, rel = short[0], short[1].lstrip("/")
    else:
        root = None
        rel = rest
        for prefix, name in _ROOT_PREFIXES:
            if rest.startswith(prefix):
                root = name
                rel = rest[len(prefix):]
                break
        if root is None:
            raise JobError(
                "item path must be under game/art/concepts, game/art/ui, game/art/models, "
                "temp/renders/clips, temp/renders/models, or outfits/"
            )
    rel = "/".join(p for p in rel.split("/") if p)
    if not rel or len(rel) > _PATH or not _PATH_RE.fullmatch(rel):
        raise JobError("invalid item path")
    return {"worktree": tree, "root": root, "path": rel}


def _items(raw: object) -> list[dict]:
    if raw is None:
        return []
    if not isinstance(raw, list):
        raise JobError("items must be a list")
    if len(raw) > _ITEMS:
        raise JobError(f"too many items (max {_ITEMS})")
    out: list[dict] = []
    for entry in raw:
        if isinstance(entry, str):
            out.append(parse_item(entry))
            continue
        if not isinstance(entry, dict):
            raise JobError("invalid item")
        tree = _clip(entry.get("worktree"), _TREE, "item worktree", required=True)
        if not _TREE_RE.fullmatch(tree):
            raise JobError("invalid worktree id in item")
        rel = "/".join(p for p in str(entry.get("path") or "").split("/") if p)
        root = str(entry.get("root") or "").strip()
        if root not in (_MEDIA_ROOTS | {""}):
            raise JobError("item root must be concepts, ui, art_models, clips, models or outfits")
        if not rel or len(rel) > _PATH or ".." in rel.split("/") or not _PATH_RE.fullmatch(rel):
            raise JobError("invalid item path")
        item = {"worktree": tree, "path": rel}
        if root:
            item["root"] = root
        out.append(item)
    return out


def link_from_items(items: list[dict]) -> str:
    """Build a Review deep link that filters to the given items."""
    if not items:
        return ""
    trees = []
    for item in items:
        tree = item["worktree"]
        if tree not in trees:
            trees.append(tree)
    roots = {item.get("root") or "" for item in items}
    roots.discard("")
    # The outfits root sits outside the repo and is the same for every worktree.
    parts = [] if roots == {"outfits"} else [f"worktree={','.join(trees)}"]
    if len(roots) == 1:
        root = next(iter(roots))
        parts.append(f"library={root}")
        parts.append("paths=" + ",".join(item["path"] for item in items))
    else:
        encoded = []
        for item in items:
            prefix = f"{item['root']}/" if item.get("root") else ""
            encoded.append(prefix + item["path"])
        parts.append("paths=" + ",".join(encoded))
    return "#/review?" + "&".join(parts)


def _history(status: str, note: str = "") -> dict:
    event = {"status": status, "at": _now()}
    if note:
        event["note"] = note
    return event


def create(
    title: str,
    description: str,
    *,
    where: str = "",
    link: str = "",
    created_by: str = "",
    items: object = None,
    markdown: object = None,
    attachments: Sequence[str | os.PathLike[str]] = (),
    markdown_base: Path | None = None,
) -> dict:
    """Create a pending task. ``attachments`` are local files to copy into the task's own folder;
    if any of them cannot be copied and verified, no task is created. Image references in
    ``markdown`` that name one of them (relative ones from ``markdown_base``) follow the copy."""
    title = _clip(title, _TITLE, "title", required=True)
    description = _clip(description, _DESCRIPTION, "description", required=True)
    where = _clip(where, _WHERE, "where")
    created_by = _clip(created_by, _BY, "created_by", required=True)
    if not _BY_RE.fullmatch(created_by):
        raise JobError("created_by must start with a letter or digit")
    item_rows = _items(items)
    doc = notes.make_doc(markdown) if markdown not in (None, "") else None
    ident = uuid.uuid4().hex
    if link:
        link = validate_link(link)
    elif doc is not None and not item_rows:
        link = f"#/tasks?open={ident}"
    else:
        link = link_from_items(item_rows)
    if link:
        link = validate_link(link)
    task = {
        "id": ident,
        "title": title,
        "description": description,
        "where": where,
        "link": link,
        "created_by": created_by,
        "created_at": _now(),
        "status": "pending",
        "history": [_history("pending")],
        "items": item_rows,
        "read_at": None,
    }
    staged = attachment_store.stage(attachments) if attachments else None
    published = False
    try:
        if staged is not None:
            task["attachments"] = staged.records(ident)
            if doc is not None:
                doc = {**doc, "markdown": staged.link_markdown(doc["markdown"], markdown_base)}
        if doc is not None:
            task["doc"] = doc
            task["answers"] = {"values": {}, "saved_at": None, "submitted_at": None}
        with _locked() as path:
            tasks = _load(path)
            if staged is not None:
                staged.publish(ident)
            tasks.append(task)
            _save(path, tasks)
            published = True
    except OSError as exc:
        if staged is None:
            raise
        raise JobError(f"the task and its attachments could not be stored: {exc}", 500) from exc
    finally:
        if staged is not None and not published:
            staged.discard()
    return attachment_store.present(task)


def list_tasks(status: str | None = None, *, open_only: bool = False) -> dict:
    wanted: set[str] | None = None
    if status:
        parts = [p.strip() for p in status.split(",") if p.strip()]
        for part in parts:
            if part not in STATUSES:
                raise JobError("status must be pending, in_progress, done or rejected")
        wanted = set(parts)
    if open_only:
        wanted = set(OPEN_STATUSES) if wanted is None else wanted & set(OPEN_STATUSES)
    with _locked() as path:
        tasks = _load(path)
    if wanted is not None:
        tasks = [row for row in tasks if row.get("status") in wanted]
    # Newest first.
    tasks = sorted(tasks, key=lambda row: str(row.get("created_at") or ""), reverse=True)
    tasks = [attachment_store.present(row) for row in tasks]
    unread = sum(1 for row in tasks if row.get("status") in OPEN_STATUSES and not row.get("read_at"))
    pending = sum(1 for row in tasks if row.get("status") == "pending")
    return {"tasks": tasks, "unread": unread, "pending": pending, "open": sum(1 for row in tasks if row.get("status") in OPEN_STATUSES)}


def get_task(task_id: str) -> dict:
    ident = (task_id or "").strip()
    with _locked() as path:
        for row in _load(path):
            if row.get("id") == ident:
                return attachment_store.present(row)
    raise JobError("unknown task", 404)


def update(task_id: str, *, status: str | None = None, note: str = "", read: bool | None = None) -> dict:
    ident = (task_id or "").strip()
    note = _clip(note, _NOTE, "note")
    if status is not None:
        status = str(status).strip()
        if status not in STATUSES:
            raise JobError("status must be pending, in_progress, done or rejected")
    if read is None and status is None and not note:
        raise JobError("nothing to update")
    with _locked() as path:
        tasks = _load(path)
        found = None
        for index, row in enumerate(tasks):
            if row.get("id") == ident:
                found = index
                break
        if found is None:
            raise JobError("unknown task", 404)
        row = dict(tasks[found])
        current = str(row.get("status") or "pending")
        if status is not None and status != current:
            _apply_status(current, status)
            history = list(row.get("history") or [])
            history.append(_history(status, note))
            row["history"] = history
            row["status"] = status
        elif note:
            history = list(row.get("history") or [])
            history.append(_history(current, note))
            row["history"] = history
        if read is True:
            row["read_at"] = row.get("read_at") or _now()
        elif read is False:
            row["read_at"] = None
        tasks[found] = row
        _save(path, tasks)
        return attachment_store.present(row)


def save_answers(task_id: str, answers: object, *, submit: bool = False) -> dict:
    """Store (and optionally submit) the overseer's answers to a note task."""
    ident = (task_id or "").strip()
    with _locked() as path:
        tasks = _load(path)
        for index, row in enumerate(tasks):
            if row.get("id") != ident:
                continue
            doc = row.get("doc")
            if not isinstance(doc, dict):
                raise JobError("this task has no note to answer")
            values = notes.clean_answers(list(doc.get("questions") or []), answers, submit=submit)
            stamp = _now()
            row = dict(row)
            previous = row.get("answers") or {}
            row["answers"] = {
                "values": values,
                "saved_at": stamp,
                "submitted_at": stamp if submit else previous.get("submitted_at"),
            }
            if submit:
                history = list(row.get("history") or [])
                if row.get("status") in OPEN_STATUSES:
                    history.append(_history("done", "Answered in the dashboard."))
                    row["status"] = "done"
                else:
                    history.append(_history(str(row.get("status") or "done"), "Answers updated."))
                row["history"] = history
                row["read_at"] = row.get("read_at") or stamp
            tasks[index] = row
            _save(path, tasks)
            return attachment_store.present(row)
    raise JobError("unknown task", 404)


def mark_all_read() -> dict:
    with _locked() as path:
        tasks = _load(path)
        stamp = _now()
        changed = 0
        for row in tasks:
            if row.get("status") in OPEN_STATUSES and not row.get("read_at"):
                row["read_at"] = stamp
                changed += 1
        if changed:
            _save(path, tasks)
    return list_tasks()
