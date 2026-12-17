"""Curation sets. Files move between inbox, kept, and rejected.

Nothing staged is deleted; ``add_frames`` only takes back its own stills on a failed add.
"""

from __future__ import annotations

import hashlib
import json
import os
import re
import shutil
import threading
import uuid
from datetime import UTC, datetime

from src.artlab.png_edit import decode_png, edit_png
from src.dashboard.review import set_coverage, set_quality
from src.shared.errors import JobError
from src.shared.paths import data_root

_LOCK = threading.Lock()
_SET = re.compile(r"^[a-z0-9][a-z0-9-]{0,48}$")
_IMAGE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9_.-]{0,64}\.png$")
_BUCKETS = ("inbox", "kept", "rejected")


def _now() -> str:
    return datetime.now(UTC).strftime("%Y-%m-%dT%H:%M:%SZ")


def _root():
    path = data_root() / "dashboard" / "sets"
    path.mkdir(parents=True, exist_ok=True)
    return path


def _folder(set_id: str):
    if not _SET.fullmatch(set_id or ""):
        raise JobError("unknown set", 404)
    folder = (_root() / set_id).resolve()
    if folder.parent != _root().resolve():
        raise JobError("unknown set", 404)
    if not (folder / "set.json").is_file():
        raise JobError("unknown set", 404)
    return folder


def _slug(name: str) -> str:
    slug = re.sub(r"[^a-z0-9]+", "-", name.lower()).strip("-")
    return slug[:40] or "set"


def _check_name(image: str) -> str:
    if not isinstance(image, str) or not _IMAGE.fullmatch(image):
        raise JobError("image name is not a png token")
    return image


def _meta_path(folder, image: str):
    return folder / "meta" / f"{image[:-4]}.json"


def _load_meta(folder, image: str) -> dict:
    path = _meta_path(folder, image)
    if not path.is_file():
        return {"caption": "", "tags": [], "sha256": "", "width": None, "height": None, "overseer_rating": None}
    return json.loads(path.read_text(encoding="utf-8"))


def _save_meta(folder, image: str, meta: dict) -> None:
    path = _meta_path(folder, image)
    path.parent.mkdir(parents=True, exist_ok=True)
    # Atomic: a unique temp file in the same folder, then os.replace. A reader sees
    # the old caption or the new one, never half of either.
    temporary = path.with_name(f".{path.name}.{os.getpid()}-{uuid.uuid4().hex[:8]}.tmp")
    try:
        temporary.write_text(json.dumps(meta, indent=2) + "\n", encoding="utf-8")
        os.replace(temporary, path)
    finally:
        if temporary.exists():
            temporary.unlink()


def _find(folder, image: str) -> tuple[str, object]:
    for bucket in _BUCKETS:
        path = folder / bucket / image
        if path.is_file():
            return bucket, path
    raise JobError("unknown image", 404)


def _public_image(folder, image: str, bucket: str) -> dict:
    meta = _load_meta(folder, image)
    return {
        "name": image,
        "bucket": bucket,
        "caption": meta.get("caption") or "",
        "tags": list(meta.get("tags") or []),
        "width": meta.get("width"),
        "height": meta.get("height"),
        "sha256": meta.get("sha256") or "",
        "overseer_rating": meta.get("overseer_rating"),
    }


def list_sets() -> list[dict]:
    found = []
    with _LOCK:
        for entry in sorted(_root().iterdir()):
            record_path = entry / "set.json"
            if not _SET.fullmatch(entry.name) or not record_path.is_file():
                continue
            record = json.loads(record_path.read_text(encoding="utf-8"))
            counts = {bucket: len(list((entry / bucket).glob("*.png"))) if (entry / bucket).is_dir() else 0 for bucket in _BUCKETS}
            found.append({"id": record["id"], "name": record["name"], "created": record["created"], "counts": counts})
    return found


def create_set(name: str) -> dict:
    if not isinstance(name, str) or not name.strip() or len(name) > 48:
        raise JobError("set name is empty")
    base = _slug(name)
    with _LOCK:
        set_id = base
        counter = 2
        while (_root() / set_id).exists():
            set_id = f"{base}-{counter}"
            counter += 1
            if not _SET.fullmatch(set_id):
                set_id = uuid.uuid4().hex[:12]
                break
        folder = _root() / set_id
        for bucket in _BUCKETS:
            (folder / bucket).mkdir(parents=True)
        (folder / "meta").mkdir()
        record = {"id": set_id, "name": name.strip(), "created": _now()}
        (folder / "set.json").write_text(json.dumps(record, indent=2) + "\n", encoding="utf-8")
    return record


def get_set(set_id: str) -> dict:
    with _LOCK:
        folder = _folder(set_id)
        record = json.loads((folder / "set.json").read_text(encoding="utf-8"))
        images = []
        for bucket in _BUCKETS:
            for path in sorted((folder / bucket).glob("*.png")):
                if _IMAGE.fullmatch(path.name):
                    images.append(_public_image(folder, path.name, bucket))
        record["images"] = images
        return record


def add_image(set_id: str, data: bytes, name: str | None = None) -> dict:
    try:
        width, height, _bpp, _rows = decode_png(data)
    except ValueError as exc:
        raise JobError(str(exc)) from exc
    image = _check_name(name) if name else f"img-{uuid.uuid4().hex[:8]}.png"
    with _LOCK:
        folder = _folder(set_id)
        for bucket in _BUCKETS:
            if (folder / bucket / image).exists():
                raise JobError("an image with that name is already in the set")
        (folder / "inbox" / image).write_bytes(data)
        _save_meta(
            folder,
            image,
            {
                "caption": "",
                "tags": [],
                "sha256": hashlib.sha256(data).hexdigest(),
                "width": width,
                "height": height,
                "overseer_rating": None,
            },
        )
        return _public_image(folder, image, "inbox")


def image_bytes(set_id: str, image: str, bucket: str) -> bytes:
    image = _check_name(image)
    if bucket not in _BUCKETS:
        raise JobError("unknown bucket")
    with _LOCK:
        path = _folder(set_id) / bucket / image
        if not path.is_file():
            raise JobError("unknown image", 404)
        return path.read_bytes()


def move_image(set_id: str, image: str, destination: str) -> dict:
    image = _check_name(image)
    if destination not in _BUCKETS:
        raise JobError("unknown bucket")
    with _LOCK:
        folder = _folder(set_id)
        bucket, path = _find(folder, image)
        target = folder / destination / image
        if bucket != destination:
            if target.exists():
                raise JobError("an image with that name is already in the set")
            shutil.move(path, target)
        return _public_image(folder, image, destination)


def set_caption(set_id: str, image: str, text: str) -> dict:
    image = _check_name(image)
    if not isinstance(text, str) or len(text) > 4000:
        raise JobError("caption is too long")
    with _LOCK:
        folder = _folder(set_id)
        bucket, _path = _find(folder, image)
        meta = _load_meta(folder, image)
        meta["caption"] = text
        _save_meta(folder, image, meta)
        return _public_image(folder, image, bucket)


def set_tags(set_id: str, image: str, tags: object) -> dict:
    image = _check_name(image)
    if not isinstance(tags, list) or len(tags) > 40:
        raise JobError("tags must be a short list")
    clean = []
    for tag in tags:
        if not isinstance(tag, str) or not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9 _-]{0,32}", tag):
            raise JobError("a tag is not a short token")
        clean.append(tag.strip())
    with _LOCK:
        folder = _folder(set_id)
        bucket, _path = _find(folder, image)
        meta = _load_meta(folder, image)
        meta["tags"] = clean
        _save_meta(folder, image, meta)
        return _public_image(folder, image, bucket)


def rate_image(set_id: str, image: str, overseer_rating: object) -> dict:
    image = _check_name(image)
    if isinstance(overseer_rating, bool) or not isinstance(overseer_rating, int) or not 1 <= overseer_rating <= 5:
        raise JobError("overseer rating must be an integer from 1 to 5")
    with _LOCK:
        folder = _folder(set_id)
        bucket, _path = _find(folder, image)
        meta = _load_meta(folder, image)
        meta["overseer_rating"] = overseer_rating
        _save_meta(folder, image, meta)
        return _public_image(folder, image, bucket)


def edit_image(set_id: str, image: str, bucket: str, *, x=None, y=None, w=None, h=None, rotate_degrees=None) -> dict:
    image = _check_name(image)
    if bucket not in _BUCKETS:
        raise JobError("unknown bucket")
    wants_crop = any(value is not None for value in (x, y, w, h))
    if wants_crop and any(value is None for value in (x, y, w, h)):
        raise JobError("crop needs x, y, w, and h")
    if not wants_crop and rotate_degrees is None:
        raise JobError("edit needs a crop or a rotation")
    with _LOCK:
        folder = _folder(set_id)
        path = folder / bucket / image
        if not path.is_file():
            raise JobError("unknown image", 404)
        original = folder / "meta" / f"{image[:-4]}.original.png"
        if not original.is_file():
            original.write_bytes(path.read_bytes())
        try:
            box = (int(x), int(y), int(w), int(h)) if wants_crop else None
            degrees = int(rotate_degrees) if rotate_degrees is not None else None
            # Keeps the source's ComfyUI prompt/workflow chunks (Dark Star adjust.py).
            encoded, width, height = edit_png(path.read_bytes(), box=box, degrees=degrees)
        except (ValueError, TypeError) as exc:
            raise JobError(str(exc)) from exc
        path.write_bytes(encoded)
        meta = _load_meta(folder, image)
        meta.update({"sha256": hashlib.sha256(encoded).hexdigest(), "width": width, "height": height})
        _save_meta(folder, image, meta)
        return _public_image(folder, image, bucket)


def undo_image(set_id: str, image: str, bucket: str) -> dict:
    image = _check_name(image)
    if bucket not in _BUCKETS:
        raise JobError("unknown bucket")
    with _LOCK:
        folder = _folder(set_id)
        path = folder / bucket / image
        original = folder / "meta" / f"{image[:-4]}.original.png"
        if not path.is_file() or not original.is_file():
            raise JobError("image has no original", 404)
        data = original.read_bytes()
        path.write_bytes(data)
        width, height, _bpp, _rows = decode_png(data)
        meta = _load_meta(folder, image)
        meta.update({"sha256": hashlib.sha256(data).hexdigest(), "width": width, "height": height})
        _save_meta(folder, image, meta)
        return _public_image(folder, image, bucket)


def _soft_variance(path) -> float | None:
    """Laplacian variance of one set PNG, or None when it cannot be decoded."""
    try:
        width, height, bpp, rows = decode_png(path.read_bytes())
    except (OSError, ValueError):
        return None
    return set_quality.laplacian_variance(width, height, bpp, rows)


# Soft-image check ported from Project-Dark-Star control/src/datasets/warn.py at 7d720ab.
def warnings(set_id: str) -> dict:
    """Missing caption, duplicate, short side, and soft (blurry) images. Read only."""
    with _LOCK:
        folder = _folder(set_id)
        found = []
        pending = []
        digests: dict[str, str] = {}
        for bucket in _BUCKETS:
            for path in sorted((folder / bucket).glob("*.png")):
                meta = _load_meta(folder, path.name)
                caption = str(meta.get("caption") or "")
                if not caption.strip():
                    found.append({"image": path.name, "bucket": bucket, "code": "missing_caption", "message": "caption is empty"})
                digest = str(meta.get("sha256") or "")
                if digest and digest in digests:
                    found.append({"image": path.name, "bucket": bucket, "code": "duplicate", "message": f"same pixels as {digests[digest]}"})
                elif digest:
                    digests[digest] = path.name
                width = meta.get("width") or 0
                height = meta.get("height") or 0
                if isinstance(width, int) and isinstance(height, int) and min(width, height) < 256:
                    found.append({"image": path.name, "bucket": bucket, "code": "short_side", "message": "short side is under 256"})
                pending.append((bucket, path))
    # Decoding every PNG is slow (~0.4 s at 1024px), so it runs after the lock is released.
    # A file moved meanwhile cannot be read and gets no soft entry.
    for bucket, path in pending:
        variance = _soft_variance(path)
        if variance is not None and set_quality.is_soft(variance):
            limit = set_quality.LAPLACIAN_VARIANCE_MIN
            message = f"laplacian variance {variance:.1f} is below {limit:.0f}"
            found.append({"image": path.name, "bucket": bucket, "code": "soft", "message": message})
    return {"warnings": found}


def set_crop_of(set_id: str, image: str, parent: str | None) -> dict:
    """Record that ``image`` is a crop of ``parent`` (another file in the set), or clear the record."""
    image = _check_name(image)
    if parent is not None:
        parent = _check_name(parent)
        if parent == image:
            raise JobError("an image cannot be a crop of itself")
    with _LOCK:
        folder = _folder(set_id)
        bucket, path = _find(folder, image)
        meta = _load_meta(folder, image)
        if parent is None:
            meta.pop("crop_of", None)
        else:
            _parent_bucket, parent_path = _find(folder, parent)
            digest = hashlib.sha256(parent_path.read_bytes()).hexdigest()
            if digest == hashlib.sha256(path.read_bytes()).hexdigest():
                raise JobError("those two files are the same bytes; a copy is not a crop")
            meta["crop_of"] = digest
        _save_meta(folder, image, meta)
        return _public_image(folder, image, bucket)


# Aspect buckets ported from Project-Dark-Star control/src/datasets/diversity.py at 7d720ab.
def diversity(set_id: str) -> dict:
    """Coverage per area. ``tags`` counts accepted tags on kept images only. Read only."""
    with _LOCK:
        folder = _folder(set_id)
        records = []
        for bucket in _BUCKETS:
            for path in sorted((folder / bucket).glob("*.png")):
                meta = _load_meta(folder, path.name)
                records.append({
                    "bucket": bucket,
                    **{key: meta.get(key) for key in
                       ("sha256", "crop_of", "tags", "draft_tags", "width", "height")},
                })
    picks = data_root() / "dashboard" / "best_of_four" / "picks.jsonl"
    return set_coverage.report(records, set_coverage.pick_exposures(picks))


# Ported from Project-Dark-Star control/src/datasets/agent_api.py (stamp_directory) at 7d720ab.
def revision(set_id: str) -> dict:
    """A stamp of the set folder listing. Any move, caption or edit changes it. Read only."""
    with _LOCK:
        folder = _folder(set_id)
        return {"id": set_id, "revision": set_quality.revision_stamp(set_quality.listing(folder))}
