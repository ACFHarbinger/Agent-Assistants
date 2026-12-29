"""Find private training reviews and their relocated images without accepting file paths from clients.

ROGUE_PLAY_CAPTION_ROOTS can name one bundle or a path-separated set of parent folders.
ROGUE_PLAY_CAPTION_IMAGES redirects the selected set to a relocated training directory.
"""

from __future__ import annotations

import hashlib
import json
import os
from functools import lru_cache
from html.parser import HTMLParser
from pathlib import Path
from urllib.parse import unquote, urlsplit

from common.paths import data_root

from src.shared.errors import JobError


def _roots() -> dict[str, Path]:
    configured = os.environ.get("ROGUE_PLAY_CAPTION_ROOTS", "").strip()
    if configured:
        paths = [Path(p).expanduser() for p in configured.split(os.pathsep) if p]
        if not all(p.is_absolute() for p in paths):
            raise JobError("Caption review roots must be absolute directories.")
    else:
        root = data_root()
        paths = [root / "agent-scratch", root / "caption-reviews"]
    return {hashlib.sha256(os.fsencode(p.resolve())).hexdigest()[:16]: p.resolve() for p in paths}


def _discover(root: Path):
    # Avoid walking through unrelated training sets, checkpoints or build trees.
    yield root
    for child in root.iterdir():
        if child.is_symlink() or not child.is_dir():
            continue
        yield child
        review = child / "review"
        if not review.is_symlink() and review.is_dir():
            yield review
            yield from review.iterdir()
        ready = child / "ready"
        if ready.is_dir():
            yield ready


def bundles() -> dict:
    entries = []
    seen = set()
    for key, root in _roots().items():
        if not root.is_dir():
            continue
        for folder in _discover(root):
            file = folder / "captions.json"
            if folder in seen or folder.is_symlink() or file.is_symlink() or not file.is_file():
                continue
            seen.add(folder)
            rel = folder.relative_to(root)
            entries.append(
                {
                    "id": f"{key}/{rel.as_posix()}",
                    "label": " / ".join(rel.parts) or root.name,
                }
            )
    entries.sort(key=lambda e: (not e["id"].endswith("/ready"), e["label"].casefold()))
    return {"bundles": entries}


def select(bundle: str) -> Path:
    if isinstance(bundle, str) and "\0" not in bundle:
        key, _, rel = bundle.partition("/")
        root = _roots().get(key)
        if root and rel and not Path(rel).is_absolute() and ".." not in Path(rel).parts:
            folder = root / rel
            if (folder / "captions.json").is_file() and folder.resolve() == folder:
                return folder
    raise JobError("Select an available caption review bundle.", 404)


def read_file(path: Path, *, optional: bool = False) -> bytes | None:
    if path.is_symlink():
        raise JobError(f"Refusing a linked {path.name}.")
    if optional and not path.exists():
        return None
    if not path.is_file():
        raise JobError(f"Missing review file {path.name}.", 404)
    return path.read_bytes()


def parse_json(raw: bytes | None, name: str) -> dict:
    if raw is None:
        return {}
    try:
        value = json.loads(raw)
    except (ValueError, RecursionError):
        value = None
    if not isinstance(value, dict):
        raise JobError(f"Invalid {name}.")
    return value


class _Images(HTMLParser):
    """Legacy generators only recorded the source directory in local image links."""

    def __init__(self) -> None:
        super().__init__()
        self.paths: dict[str, Path] = {}

    def handle_starttag(self, tag: str, attrs: list) -> None:
        if tag != "img":
            return
        src = urlsplit(dict(attrs).get("src") or "")
        if src.scheme == "file" and not src.netloc:
            path = Path(unquote(src.path))
            if path.is_absolute() and "\0" not in str(path):
                self.paths[path.name] = path.parent


@lru_cache(maxsize=16)
def _legacy(page: Path, stamp: int) -> dict[str, Path]:
    parser = _Images()
    parser.feed(page.read_text(encoding="utf-8"))
    return parser.paths


def plan(folder: Path) -> dict:
    for source in (folder, folder.parent):
        path = source / "plan.json"
        if path.is_file():
            settings = parse_json(read_file(path), path.name)
            for key in ("images", "images_dir"):
                value = settings.get(key)
                if isinstance(value, str) and value:
                    settings[key] = str(source / Path(value).expanduser())
            return settings
    return {}


def _inside_bundle(folder: Path, directory: Path) -> Path:
    """Resolve ``directory`` and refuse it when it leaves the caption bundle folder."""
    root = folder.resolve()
    resolved = directory.expanduser().resolve()
    if resolved != root and root not in resolved.parents:
        raise JobError("Caption images must stay inside the review bundle.")
    return resolved


def images(folder: Path, review: dict, settings: dict, name: str) -> Path | None:
    configured = os.environ.get("ROGUE_PLAY_CAPTION_IMAGES", "").strip()
    if configured:
        directory = Path(configured).expanduser()
        if not directory.is_absolute():
            raise JobError("Set the caption image directory to an absolute path.")
        return directory
    for config in (review, settings):
        source = config.get("images") or config.get("images_dir")
        if isinstance(source, str) and source:
            return _inside_bundle(folder, folder / Path(source).expanduser())
    for directory in (folder / "images", folder.parent / "images"):
        if directory.is_dir():
            return directory
    page = folder / "captions.html"
    if not page.is_symlink() and page.is_file():
        return _legacy(page, page.stat().st_mtime_ns).get(name)
    return None
