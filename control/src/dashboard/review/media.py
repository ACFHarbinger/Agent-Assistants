"""Read-only browser for generated clips, stills, UI assets and 3D assets, plus the overseer's verdicts.

Five named roots, each one folder in the repo: ``clips`` (``temp/renders/clips``),
``concepts`` (``game/art/concepts``), ``ui`` (``game/art/ui``), ``models``
(``temp/renders/models``) and ``art_models`` (``game/art/models``). Nothing
outside a root is reachable, nothing is written to a root, and the only writes are the
verdict log and the overseer seen store under the data dir. A verdict is the overseer's call; the dashboard never makes one.

Environment overrides ``ROGUE_PLAY_MEDIA_CLIPS`` / ``_CONCEPTS`` / ``_UI`` / ``_MODELS`` / ``_ART_MODELS``
point a root somewhere else (tests, a second checkout) and still win over the worktree
selector. When those are unset, listings merge the selected read worktrees and
each item is tagged with its worktree id. Lookups take that id so the same
relative path in two trees does not collide.

One extra root lives outside the repo: ``outfits``, the outfit-mining full pass
(``~/.rp-staging/outfit-mining/fullpass``, or ``ROGUE_PLAY_MEDIA_OUTFITS``). It is the
same for every worktree, so its items carry no worktree id, and only its allowlisted
top-level folders (``curated`` and ``batches``) are reachable. ``igp`` works the same way
for the IGP benchmark candidate pools (``IGP/Candidates`` on the dataset volume).
"""

from __future__ import annotations

import fcntl
import hashlib
import json
import os
import re
import time
from contextlib import contextmanager
from pathlib import Path
from typing import Iterator

from common.paths import repo_root

from src.dashboard.files import worktrees
from src.dashboard.review import seen
from src.shared.errors import JobError
from src.shared.paths import data_root

_PART = re.compile(r"^[A-Za-z0-9][A-Za-z0-9._ ()-]{0,120}$")
_KINDS = {
    ".mp4": ("video", "video/mp4"),
    ".webm": ("video", "video/webm"),
    ".ogv": ("video", "video/ogg"),
    ".png": ("image", "image/png"),
    ".jpg": ("image", "image/jpeg"),
    ".jpeg": ("image", "image/jpeg"),
    ".webp": ("image", "image/webp"),
    ".svg": ("image", "image/svg+xml"),
    ".glb": ("model", "model/gltf-binary"),
}
_MAX = 500
_MARK_DIR_CAP = 20000
_VERDICTS = {"keep", "maybe", "reject"}
_RELATIVE = {
    "clips": ("temp", "renders", "clips"),
    "concepts": ("game", "art", "concepts"),
    "ui": ("game", "art", "ui"),
    "models": ("temp", "renders", "models"),
    "art_models": ("game", "art", "models"),
}
# Out-of-repo roots: id -> (default path, allowlisted top-level folders).
_EXTERNAL = {
    "outfits": (("~", ".rp-staging", "outfit-mining", "fullpass"), ("curated", "batches")),
    # IGP benchmark candidate pools on the dataset volume (or ROGUE_PLAY_MEDIA_IGP).
    "igp": (("/run/media/pkhunter/3d451180-2fa3-4340-a650-d16d05c4b491", "IGP"), ("Candidates",)),
}
ROOT_IDS = (*_RELATIVE, *_EXTERNAL)


def is_external(name: str) -> bool:
    return name in _EXTERNAL


def _external_root(name: str) -> Path:
    override = _env_root(name)
    if override is not None:
        return override
    parts = _EXTERNAL[name][0]
    return Path(*parts).expanduser().resolve()


def _fixed(name: str) -> bool:
    """True when a root is one folder for every worktree (external, or an env override)."""
    return is_external(name) or _env_root(name) is not None


def _env_root(name: str) -> Path | None:
    raw = os.environ.get(f"ROGUE_PLAY_MEDIA_{name.upper()}", "").strip()
    if not raw:
        return None
    return Path(raw).expanduser().resolve()


def roots_for(worktree_path: Path) -> dict[str, Path]:
    out: dict[str, Path] = {}
    for name, parts in _RELATIVE.items():
        override = _env_root(name)
        out[name] = override if override is not None else worktree_path.joinpath(*parts).resolve()
    return out


def roots() -> dict[str, Path]:
    """Default roots on the running checkout (or env overrides). Used for /media presence."""
    out = roots_for(repo_root())
    for name in _EXTERNAL:
        out[name] = _external_root(name)
    return out


def _read_ids() -> set[str]:
    return {ident for ident, _path in worktrees.read_paths()}


def _lookup_id(root_name: str, worktree_id: str | None) -> str | None:
    """Worktree id for a file lookup. An omitted id follows the listing read set."""
    if is_external(root_name) or _env_root(root_name) is not None:
        return None if is_external(root_name) else worktree_id
    if worktree_id:
        if worktree_id not in _read_ids():
            # A named allowlisted tree is an explicit ask (task links, /media/<id>).
            worktrees.path_for(worktree_id)
        return worktree_id
    trees = worktrees.read_paths()
    if len(trees) == 1:
        return trees[0][0]
    if len(trees) > 1:
        raise JobError("worktree is required")
    return None


def _tree_path(worktree_id: str | None) -> Path:
    """Resolve a file lookup. An omitted id follows the listing read set.

    A named known tree stays openable even when it is outside the current read
    set, so task links and Review nav can still reach it. Several selected read
    trees with no id must name a worktree instead of opening the write tree.
    """
    if worktree_id:
        return worktrees.path_for(worktree_id)
    trees = worktrees.read_paths()
    if len(trees) == 1:
        return trees[0][1]
    if len(trees) > 1:
        raise JobError("worktree is required")
    return worktrees.write_path()


def _root(name: str, worktree_id: str | None = None) -> Path:
    if is_external(name):
        return _external_root(name)
    if name not in _RELATIVE:
        raise JobError("unknown media root", 404)
    override = _env_root(name)
    if override is not None:
        return override
    return roots_for(_tree_path(worktree_id))[name]


def _resolve(root_name: str, rel: str, worktree_id: str | None = None) -> Path:
    return _resolve_under(_root(root_name, worktree_id), root_name, rel)


def _resolve_under(root: Path, root_name: str, rel: str) -> Path:
    text = rel or ""
    if text.startswith("/") or text.startswith("~"):
        raise JobError("invalid media path")
    parts = [p for p in text.split("/") if p]
    for part in parts:
        if not _PART.fullmatch(part):
            raise JobError("invalid media path")
    if is_external(root_name) and parts and parts[0] not in _EXTERNAL[root_name][1]:
        raise JobError("invalid media path")
    path = root.joinpath(*parts).resolve()
    if path != root and root not in path.parents:
        raise JobError("invalid media path")
    return path


def list_roots() -> dict:
    return {"roots": [{"id": name, "present": path.is_dir()} for name, path in roots().items()]}


def _empty_listing(root_name: str, rel: str, worktree_id: str | None) -> dict:
    base = "/".join(p for p in (rel or "").split("/") if p)
    return {"root": root_name, "path": base, "dirs": [], "files": [], "truncated": False,
            "worktree": worktree_id}


def _revision(stat: os.stat_result) -> str:
    """Cheap freshness token for listings. Only the rated file is hashed."""
    fields = (stat.st_dev, stat.st_ino, stat.st_size, stat.st_mtime_ns, stat.st_ctime_ns)
    return hashlib.blake2s(str(fields).encode(), digest_size=16).hexdigest()


def _matches(row: dict, revision: str, size: int, mtime: int) -> bool:
    if "revision" in row:
        return row["revision"] == revision
    # Old path-only reviews cannot prove content identity. Reject visible changes.
    return (row.get("size", size) == size and
            (not isinstance(row.get("ts"), (int, float)) or mtime <= row["ts"]))


def _matches_file(row: dict, path: Path) -> bool:
    try:
        stat = path.stat()
    except OSError:
        # Keep historical unsigned rows readable, even for retired paths.
        return "revision" not in row
    return _matches(row, _revision(stat), stat.st_size, int(stat.st_mtime))


def _list_one(root_name: str, rel: str, worktree_id: str | None) -> dict:
    if is_external(root_name):
        worktree_id = None
    path = _resolve(root_name, rel, worktree_id)
    if not path.is_dir():
        # Missing root or nested folder: empty listing, same as a tree that lacks the dir.
        return _empty_listing(root_name, rel, worktree_id)
    dirs: list[str] = []
    files: list[dict] = []
    for item in sorted(path.iterdir(), key=lambda p: p.name.lower()):
        if item.name.startswith(".") or item.is_symlink() or not _PART.fullmatch(item.name):
            continue
        if item.is_dir():
            if is_external(root_name) and not rel and item.name not in _EXTERNAL[root_name][1]:
                continue
            dirs.append(item.name)
        elif item.is_file() and item.suffix.lower() in _KINDS:
            if is_external(root_name) and not rel:
                continue
            stat = item.stat()
            entry = {
                "name": item.name,
                "kind": _KINDS[item.suffix.lower()][0],
                "size": stat.st_size,
                "mtime": int(stat.st_mtime),
                "revision": _revision(stat),
                "has_record": item.with_suffix(".take.json").is_file(),
            }
            if worktree_id:
                entry["worktree"] = worktree_id
            files.append(entry)
    base = "/".join(p for p in (rel or "").split("/") if p)
    truncated = len(files) > _MAX
    files = _mark_reviewed(root_name, base, files[:_MAX], worktree_id)
    return {"root": root_name, "path": base, "dirs": dirs, "files": files,
            "truncated": truncated, "worktree": worktree_id}


def list_dir(root_name: str, rel: str, worktree_id: str | None = None) -> dict:
    if root_name not in ROOT_IDS:
        raise JobError("unknown media root", 404)
    # Env overrides and external roots are one folder for every worktree; list it once.
    if _fixed(root_name):
        return _list_one(root_name, rel, None if is_external(root_name) else worktree_id)
    if worktree_id:
        try:
            return _list_one(root_name, rel, worktree_id)
        except JobError as exc:
            # A deleted worktree (task links still name art-lab) lists as empty, not 404.
            if exc.status == 404 and str(exc) == "unknown worktree":
                return _empty_listing(root_name, rel, worktree_id)
            raise
    trees = worktrees.read_paths()
    if len(trees) == 1:
        return _list_one(root_name, rel, trees[0][0])
    dirs: list[str] = []
    files: list[dict] = []
    truncated = False
    seen_dirs: set[str] = set()
    for ident, _path in trees:
        try:
            one = _list_one(root_name, rel, ident)
        except JobError as exc:
            # Skip only a missing folder or an unknown worktree. An invalid path stays an error.
            missing = str(exc) == "unknown folder" or (exc.status == 404 and str(exc) == "unknown worktree")
            if not missing:
                raise
            if rel:
                continue
            one = {"root": root_name, "path": "", "dirs": [], "files": [], "truncated": False,
                   "worktree": ident}
        for name in one["dirs"]:
            if name not in seen_dirs:
                seen_dirs.add(name)
                dirs.append(name)
        files.extend(one["files"])
        truncated = truncated or bool(one["truncated"])
    truncated = truncated or len(files) > _MAX
    files = files[:_MAX]
    base = "/".join(p for p in (rel or "").split("/") if p)
    return {"root": root_name, "path": base, "dirs": dirs, "files": files,
            "truncated": truncated, "worktree": None}


def file_info(root_name: str, rel: str, worktree_id: str | None = None) -> tuple[Path, str]:
    if root_name not in ROOT_IDS:
        raise JobError("unknown media root", 404)
    worktree_id = _lookup_id(root_name, worktree_id)
    path = _resolve(root_name, rel, worktree_id)
    kind = _KINDS.get(path.suffix.lower())
    if kind is None or not path.is_file() or path.is_symlink():
        raise JobError("unknown media file", 404)
    return path, kind[1]


def record(root_name: str, rel: str, worktree_id: str | None = None) -> dict:
    """The take record beside a clip, when there is one. Read as data, never executed."""
    path, _ = file_info(root_name, rel, worktree_id)
    sidecar = path.with_suffix(".take.json")
    out: dict = {"size": path.stat().st_size, "record": None}
    if worktree_id:
        out["worktree"] = worktree_id
    if sidecar.is_file() and sidecar.stat().st_size < 200_000:
        try:
            value = json.loads(sidecar.read_text(encoding="utf-8"))
            out["record"] = value if isinstance(value, dict) else None
        except (OSError, ValueError):
            out["record"] = None
    return out


def _log() -> Path:
    path = data_root() / "media" / "verdicts.jsonl"
    path.parent.mkdir(parents=True, exist_ok=True)
    return path


@contextmanager
def _locked_log() -> Iterator[Path]:
    """Exclusive flock on ``verdicts.lock``, the same pattern as ``seen.json``."""
    path = _log()
    lock_path = path.with_suffix(".lock")
    with lock_path.open("a+", encoding="utf-8") as lock:
        fcntl.flock(lock.fileno(), fcntl.LOCK_EX)
        try:
            yield path
        finally:
            fcntl.flock(lock.fileno(), fcntl.LOCK_UN)


def _load_rows_unlocked(path: Path) -> list[dict]:
    if not path.is_file():
        return []
    rows = []
    for line in path.read_text(encoding="utf-8").splitlines():
        try:
            row = json.loads(line)
        except ValueError:
            continue
        if isinstance(row, dict):
            rows.append(row)
    return rows


def _read_log() -> list[dict]:
    with _locked_log() as path:
        return _load_rows_unlocked(path)


def _norm_rel(rel: str) -> str:
    return "/".join(p for p in rel.split("/") if p)


def _row_matches_item(row: dict, root_name: str, rel: str, tree: str | None) -> bool:
    if row.get("root") != root_name:
        return False
    if str(row.get("path") or "") != rel:
        return False
    return str(row.get("worktree") or "") == str(tree or "")


def _latest_row(rows: list[dict], root_name: str, rel: str, tree: str | None) -> dict | None:
    latest = None
    for row in rows:
        if _row_matches_item(row, root_name, rel, tree):
            latest = row
    return latest


def _row_for_op(rows: list[dict], root_name: str, rel: str, tree: str | None, op_id: str) -> dict | None:
    found = None
    for row in rows:
        if _row_matches_item(row, root_name, rel, tree) and row.get("op_id") == op_id:
            found = row
    return found


def _previous_row(rows: list[dict], root_name: str, rel: str, tree: str | None, before: dict) -> dict | None:
    previous = None
    for row in rows:
        if row is before:
            break
        if _row_matches_item(row, root_name, rel, tree):
            previous = row
    return previous


def _append_row(path: Path, row: dict) -> dict:
    with path.open("a", encoding="utf-8") as handle:
        handle.write(json.dumps(row, ensure_ascii=False) + "\n")
    return row


def latest_verdicts(root_name: str, rel_dir: str = "", worktree_id: str | None = None) -> dict:
    """Newest verdict per file, for one root (optionally one folder and worktree)."""
    if root_name not in ROOT_IDS:
        raise JobError("unknown media root", 404)
    prefix = "/".join(p for p in (rel_dir or "").split("/") if p)
    latest: dict[tuple[str, str], dict] = {}
    for row in _read_log():
        if row.get("root") != root_name:
            continue
        rel = str(row.get("path") or "")
        if prefix and not (rel == prefix or rel.startswith(prefix + "/")):
            continue
        tree = str(row.get("worktree") or "")
        if worktree_id and tree and tree != worktree_id:
            continue
        latest[(tree, rel)] = row
    current = []
    directories: dict[str, Path] = {}
    for (tree, rel), row in latest.items():
        lookup_id = tree or worktree_id
        try:
            # Untagged historical rows have no tree. With several read trees and
            # no requested id, match the file in the read set instead of opening
            # the write tree or dropping the row.
            if (not lookup_id and not _fixed(root_name)
                    and len(worktrees.read_paths()) > 1):
                for ident, _path in worktrees.read_paths():
                    try:
                        candidate = _resolve(root_name, rel, ident)
                    except (JobError, OSError, RuntimeError):
                        continue
                    if _matches_file(row, candidate):
                        current.append(row)
                        break
                continue
            if tree not in directories:
                directories[tree] = _root(root_name, lookup_id)
            path = _resolve_under(directories[tree], root_name, rel)
        except (JobError, OSError, RuntimeError):
            continue
        if row.get("cleared") is True:
            continue
        if _matches_file(row, path):
            current.append(row)
    return {"root": root_name, "worktree": worktree_id, "verdicts": current}


def _pin_media_bytes(root_name: str, rel: str, tree: str | None, sha256: str | None,
                     revision: str | None) -> tuple[os.stat_result, str, str]:
    path, _ = file_info(root_name, rel, tree)
    # Pin the opened file and recheck the path after hashing. A stale preview or
    # a replacement mid-read must never stamp a rating onto different bytes.
    conflict = "Media changed. Reload the preview before rating it."
    try:
        with path.open("rb") as stream:
            stat = os.fstat(stream.fileno())
            token = _revision(stat)
            if revision is not None and revision != token:
                raise JobError(conflict, 409)
            digest = hashlib.file_digest(stream, "sha256").hexdigest()
            if token != _revision(path.stat()) or (sha256 is not None and sha256 != digest):
                raise JobError(conflict, 409)
    except OSError as exc:
        raise JobError(conflict, 409) from exc
    return stat, token, digest


def save_verdict(root_name: str, rel: str, verdict: str, note: str, watched_all: bool,
                 worktree_id: str | None = None, score: int | None = None, *,
                 wrong_for_character: bool | None = None, sha256: str | None = None,
                 revision: str | None = None, op_id: str | None = None,
                 cleared: bool = False, expect_op_id: str | None = None,
                 undo_of: str | None = None) -> dict:
    if undo_of:
        return undo_verdict(root_name, rel, worktree_id, undo_of, op_id,
                            sha256=sha256, revision=revision)
    if wrong_for_character is not None and type(wrong_for_character) is not bool:
        raise JobError("wrong_for_character must be a boolean")
    if cleared:
        if verdict not in ("", None) and verdict not in _VERDICTS:
            raise JobError("verdict must be keep, maybe or reject")
    elif verdict not in _VERDICTS:
        raise JobError("verdict must be keep, maybe or reject")
    if score is not None and (type(score) is not int or not 0 <= score <= 4):
        raise JobError("score must be an integer from 0 to 4")
    if len(note) > 2000:
        raise JobError("note is too long")
    if op_id is not None and (not isinstance(op_id, str) or not op_id or len(op_id) > 200):
        raise JobError("op_id must be a short string")
    if expect_op_id is not None and (not isinstance(expect_op_id, str) or not expect_op_id):
        raise JobError("expect_op_id must be a string")
    tree = pick_tree(root_name, worktree_id)
    stat, token, digest = _pin_media_bytes(root_name, rel, tree, sha256, revision)
    path_key = _norm_rel(rel)
    row = {
        "ts": int(time.time()),
        "root": root_name,
        "path": path_key,
        "size": stat.st_size,
        "sha256": digest,
        "revision": token,
        "watched_all": bool(watched_all),
        "note": note.strip(),
    }
    if cleared:
        row["cleared"] = True
    else:
        row["verdict"] = verdict
    if wrong_for_character is not None:
        row["wrong_for_character"] = wrong_for_character
    if score is not None:
        row["score"] = score
    if tree:
        row["worktree"] = tree
    if op_id:
        row["op_id"] = op_id
    with _locked_log() as log_path:
        rows = _load_rows_unlocked(log_path)
        latest = _latest_row(rows, root_name, path_key, tree)
        if expect_op_id is not None:
            if latest is None or latest.get("op_id") != expect_op_id:
                raise JobError("Another verdict changed this item.", 409)
        if op_id:
            prior = _row_for_op(rows, root_name, path_key, tree, op_id)
            if prior is not None:
                if latest is not None and latest.get("op_id") == op_id:
                    return latest
                raise JobError("A later verdict replaced this write.", 409)
        return _append_row(log_path, row)


def undo_verdict(root_name: str, rel: str, worktree_id: str | None, undo_of: str,
                 op_id: str | None = None, *, sha256: str | None = None,
                 revision: str | None = None) -> dict:
    """Append a superseding verdict that restores the row before ``undo_of``.

    If a later write replaced the bulk verdict, report the conflict and leave
    that later verdict in place. Replaying the same undo is idempotent.
    """
    if not isinstance(undo_of, str) or not undo_of:
        raise JobError("undo_of must be a string")
    if op_id is not None and (not isinstance(op_id, str) or not op_id or len(op_id) > 200):
        raise JobError("op_id must be a short string")
    tree = pick_tree(root_name, worktree_id)
    stat, token, digest = _pin_media_bytes(root_name, rel, tree, sha256, revision)
    path_key = _norm_rel(rel)
    with _locked_log() as log_path:
        rows = _load_rows_unlocked(log_path)
        latest = _latest_row(rows, root_name, path_key, tree)
        if op_id:
            prior_undo = _row_for_op(rows, root_name, path_key, tree, op_id)
            if prior_undo is not None:
                if latest is not None and latest.get("op_id") == op_id:
                    return latest
                raise JobError("A later verdict replaced this write.", 409)
        if latest is None or latest.get("op_id") != undo_of:
            raise JobError("Another verdict changed this item.", 409)
        previous = _previous_row(rows, root_name, path_key, tree, latest)
        row = {
            "ts": int(time.time()),
            "root": root_name,
            "path": path_key,
            "size": stat.st_size,
            "sha256": digest,
            "revision": token,
            "undo_of": undo_of,
        }
        if tree:
            row["worktree"] = tree
        if op_id:
            row["op_id"] = op_id
        if previous is None or previous.get("cleared") is True:
            row["cleared"] = True
            row["note"] = ""
            row["watched_all"] = False
        else:
            row["verdict"] = previous.get("verdict")
            row["note"] = str(previous.get("note") or "")
            row["watched_all"] = bool(previous.get("watched_all"))
            if "score" in previous:
                row["score"] = previous["score"]
            if "wrong_for_character" in previous:
                row["wrong_for_character"] = previous["wrong_for_character"]
            if previous.get("sha256"):
                row["sha256"] = previous["sha256"]
        return _append_row(log_path, row)


def pick_tree(root_name: str, worktree_id: str | None) -> str | None:
    """The worktree id a write is tagged with. External roots carry none."""
    if root_name not in ROOT_IDS:
        raise JobError("unknown media root", 404)
    if is_external(root_name):
        return None
    tree = worktree_id
    if not tree and _env_root(root_name) is None:
        trees = worktrees.read_paths()
        if len(trees) == 1:
            tree = trees[0][0]
        elif len(trees) > 1:
            raise JobError("worktree is required")
    return tree


def mark_seen(root_name: str, rel: str, worktree_id: str | None = None) -> dict:
    """Record that the overseer opened this media item. Idempotent. Packs are not a media root."""
    tree = pick_tree(root_name, worktree_id)
    file_info(root_name, rel, tree)
    rel = "/".join(p for p in rel.split("/") if p)
    return seen.mark(root_name, rel, tree)


_MARK_SEEN_CAP = _MARK_DIR_CAP


def _listing_children(root_name: str, rel: str, tree: str | None) -> tuple[list[str], list[str]] | None:
    """Folder children using the same name and symlink rules as ``_list_one``, without the listing cap."""
    path = _resolve(root_name, rel, tree)
    if not path.is_dir():
        return None
    dirs: list[str] = []
    files: list[str] = []
    try:
        items = sorted(path.iterdir(), key=lambda p: p.name.lower())
    except OSError:
        return dirs, files
    for item in items:
        if item.name.startswith(".") or item.is_symlink() or not _PART.fullmatch(item.name):
            continue
        if item.is_dir():
            if is_external(root_name) and not rel and item.name not in _EXTERNAL[root_name][1]:
                continue
            dirs.append(item.name)
        elif item.is_file() and item.suffix.lower() in _KINDS:
            if is_external(root_name) and not rel:
                continue
            files.append(item.name)
    return dirs, files


def _mark_dir_seen_one(root_name: str, base: str, tree: str | None, recursive: bool) -> tuple[int, int, int, bool]:
    _resolve(root_name, base, tree)  # a bad path is an error; a folder one worktree lacks is just skipped
    entries: list[tuple[str, str, str]] = []
    folders = 0
    capped = False
    queue = [base]
    while queue:
        if len(entries) >= _MARK_DIR_CAP:
            capped = True
            break
        rel = queue.pop()
        try:
            children = _listing_children(root_name, rel, tree)
        except JobError:
            if rel == base and not base:
                raise
            continue  # a worktree that lacks this folder is skipped
        if children is None:
            continue
        dirs, names = children
        folders += 1
        for name in names:
            if len(entries) >= _MARK_DIR_CAP:
                capped = True
                break
            rel_name = f"{rel}/{name}" if rel else name
            entries.append((root_name, rel_name, str(tree or "")))
        if capped:
            break
        if recursive:
            queue.extend(f"{rel}/{d}" if rel else d for d in dirs)
    if queue:
        capped = True
    return seen.mark_many(entries), len(entries), folders, capped


def mark_dir_seen(root_name: str, rel_dir: str, worktree_id: str | None = None, recursive: bool = True) -> dict:
    """Mark every media file in a folder (and its subfolders when ``recursive``) as seen. Idempotent.

    Without a worktree on a per-worktree root, every worktree's copy of the folder is marked, the same set
    the merged Review listing shows. Verdicts are never touched: seen only clears the New badge."""
    if root_name not in ROOT_IDS:
        raise JobError("unknown media root", 404)
    base = "/".join(p for p in (rel_dir or "").split("/") if p)
    if is_external(root_name) or _env_root(root_name) is not None:
        trees: list[str | None] = [None]
    elif worktree_id:
        trees = [worktree_id]
    else:
        ids = [ident for ident, _path in worktrees.read_paths()]
        trees = list(ids) if ids else [None]
    marked = files = folders = 0
    capped = False
    for tree in trees:
        m, f, d, hit_cap = _mark_dir_seen_one(root_name, base, tree, recursive)
        marked, files, folders = marked + m, files + f, folders + d
        capped = capped or hit_cap
    return {"root": root_name, "dir": base, "folders": folders, "files": files, "marked": marked,
            "truncated": capped, "capped": capped}


_UNREVIEWED_CAP = 8000


def _verdict_index(root_name: str) -> dict[tuple[str, str], dict]:
    latest: dict[tuple[str, str], dict] = {}
    for row in _read_log():
        if row.get("root") != root_name:
            continue
        rel = str(row.get("path") or "")
        tree = str(row.get("worktree") or "")
        latest[(tree, rel)] = row
    return latest


def _mark_reviewed(root_name: str, rel_dir: str, files: list[dict], worktree_id: str | None) -> list[dict]:
    latest = _verdict_index(root_name)
    opened = seen.index()
    prefix = "/".join(p for p in (rel_dir or "").split("/") if p)
    for entry in files:
        rel = f"{prefix}/{entry['name']}" if prefix else entry["name"]
        tree = str(entry.get("worktree") or worktree_id or "")
        prior = latest.get((tree, rel))
        entry["reviewed"] = (prior is not None and prior.get("cleared") is not True
                             and _matches(prior, entry["revision"], entry["size"], entry["mtime"]))
        if prior and entry["reviewed"]:
            for key in ("score", "wrong_for_character", "sha256"):
                if key in prior:
                    entry[key] = prior[key]
        entry["seen"] = (root_name, tree, rel) in opened
    return files


def _walk_media(root: Path, only: tuple[str, ...] | None = None):
    """Yield relative posix paths of media files under root, skipping hidden or unsafe names.

    ``only`` limits the walk to those top-level folders (external roots).
    """
    if not root.is_dir():
        return
    stack = [root / name for name in only] if only is not None else [root]
    while stack:
        current = stack.pop()
        try:
            items = list(current.iterdir())
        except OSError:
            continue
        for item in items:
            if item.name.startswith(".") or item.is_symlink() or not _PART.fullmatch(item.name):
                continue
            if item.is_dir():
                stack.append(item)
            elif item.is_file() and item.suffix.lower() in _KINDS:
                rel = item.relative_to(root).as_posix()
                yield rel


def unreviewed(worktree_id: str | None = None) -> dict:
    """Count media files the overseer has not opened and has not given a verdict.

    Pack stills under art_samples are view-only and are excluded: they have no
    verdict log and are not part of the unreviewed highlight.
    """
    if worktree_id:
        trees = [(worktree_id, None)]
    elif any(_env_root(name) is not None for name in _RELATIVE):
        trees = [(None, None)]
    else:
        trees = [(ident, None) for ident, _path in worktrees.read_paths()] or [(None, None)]

    latest: dict[tuple[str, str, str], dict] = {}
    for row in _read_log():
        root = str(row.get("root") or "")
        rel = str(row.get("path") or "")
        tree = str(row.get("worktree") or "")
        latest[(root, tree, rel)] = row
    opened = seen.index()

    by_root = {name: 0 for name in ROOT_IDS}
    by_worktree: dict[str, int] = {}
    scanned = 0
    truncated = False
    # External roots are counted once, with no worktree id, after the repo roots.
    plan = [(ident, name) for ident, _ in trees for name in _RELATIVE]
    plan += [(None, name) for name in _EXTERNAL]
    for ident, root_name in plan:
        if truncated:
            break
        try:
            root = _root(root_name, ident)
        except JobError:
            continue
        if not root.is_dir():
            continue
        only = _EXTERNAL[root_name][1] if is_external(root_name) else None
        for rel in _walk_media(root, only):
            scanned += 1
            if scanned > _UNREVIEWED_CAP:
                truncated = True
                break
            tree = ident or ""
            key = (root_name, tree, rel)
            if key in opened or (key in latest and _matches_file(latest[key], root / rel)):
                continue
            by_root[root_name] += 1
            key = tree or "default"
            by_worktree[key] = by_worktree.get(key, 0) + 1
    return {
        "total": sum(by_root.values()),
        "by_root": by_root,
        "by_worktree": by_worktree,
        "truncated": truncated,
        "worktree": worktree_id,
    }

