"""Group decisions and edits for a private caption bundle.

Only captions and approvals come from the client. Image membership and checksums come
from the current manifest. An exception becomes a separate ordinary group on disk, so
the training tools can keep using the existing schema.
"""

from __future__ import annotations

import hashlib
import json
import os
import re
import subprocess
import tempfile
import threading
from contextlib import contextmanager
from pathlib import Path

from common.paths import repo_root

from src.agents import events
from src.dashboard.review import caption_bundles as bundles
from src.shared.errors import JobError
from src.shared.pipeline_python import resolve_pipeline_python
from src.shared.request import Request

_LOCK = threading.Lock()
_THUMBNAILS = threading.BoundedSemaphore(4)
_TYPES = {
    ".png": ("image/png", b"\x89PNG\r\n\x1a\n"),
    ".jpg": ("image/jpeg", b"\xff\xd8\xff"),
    ".jpeg": ("image/jpeg", b"\xff\xd8\xff"),
    ".webp": ("image/webp", b"RIFF"),
    ".gif": ("image/gif", (b"GIF87a", b"GIF89a")),
    ".bmp": ("image/bmp", b"BM"),
}


def _host():
    try:
        from host.src.review import caption_review
    except ImportError as exc:
        raise JobError("The host caption tools are unavailable.", 503) from exc
    return caption_review


@contextmanager
def _errors():
    try:
        yield
    except OSError as exc:
        raise JobError(f"Caption review could not access its files ({exc.strerror}).", 500) from exc
    except ValueError as exc:
        raise JobError("Invalid caption bundle or image.") from exc


def _text(value: object, label: str) -> str:
    if not isinstance(value, str) or not value.strip() or "\0" in value:
        raise JobError(f"{label} needs text.")
    return value


def _approval(row: dict) -> bool | None:
    if "approved" not in row or not isinstance(row["approved"], (bool, type(None))):
        raise JobError("Each decision must be approved, marked for revision or pending.")
    return row["approved"]


def _check_group(group: object, index: int) -> None:
    if (
        not isinstance(group, dict)
        or not isinstance(group.get("files"), list)
        or not group["files"]
    ):
        raise JobError(f"Group {index} needs a list of images.")
    _text(group.get("caption"), f"Group {index}")
    _approval(group)
    overrides = group.get("overrides", {})
    if not isinstance(overrides, dict) or any(name not in group["files"] for name in overrides):
        raise JobError(f"Group {index} contains an invalid image override.")
    for value in overrides.values():
        _text(value, f"Group {index} override")


def _manifest(folder: Path) -> tuple[dict, str]:
    raw = bundles.read_file(folder / "captions.json")
    data = bundles.parse_json(raw, "captions.json")
    _text(data.get("brief"), "Brief")
    _approval(data)
    groups = data.get("groups")
    hashes = data.get("sha256")
    if not isinstance(groups, list) or not groups or not isinstance(hashes, dict):
        raise JobError("Expected caption groups and image checksums.")
    stems = set()
    for i, group in enumerate(groups, 1):
        _check_group(group, i)
        if not isinstance(group.setdefault("warning", False), bool):
            raise JobError(f"Group {i} has an invalid warning flag.")
        for name in group["files"]:
            if (
                not isinstance(name, str)
                or not name
                or Path(name).name != name
                or "\\" in name
                or "\0" in name
                or Path(name).suffix.lower() not in _TYPES
            ):
                raise JobError(f"Group {i} contains an invalid image name.")
            stem = os.path.normcase(Path(name).stem)
            if stem in stems:
                raise JobError(f"Group {i} has a duplicate image or draft name.")
            stems.add(stem)
            checksum = hashes.get(name)
            if not isinstance(checksum, str) or not re.fullmatch("[0-9a-fA-F]{64}", checksum):
                raise JobError(f"Group {i} needs a valid image checksum.")
    if len(stems) != len(hashes):
        raise JobError("Image checksums and group membership differ.")
    return data, hashlib.sha256(raw).hexdigest()


def _updated(current: dict, body: dict) -> dict:
    groups = body.get("groups")
    if not isinstance(groups, list) or len(groups) != len(current["groups"]):
        raise JobError("Caption groups have changed. Reload the bundle.", 409)
    if body.get("sha256", current["sha256"]) != current["sha256"]:
        raise JobError("Image checksums are read-only.")
    edited = {
        **current,
        "brief": _text(body.get("brief"), "Brief"),
        "approved": _approval(body),
        "groups": [],
    }
    for i, (orig, row) in enumerate(zip(current["groups"], groups, strict=True), 1):
        _check_group(row, i)
        if row["files"] != orig["files"]:
            raise JobError(f"Group {i} image membership is read-only.")
        caption = row["caption"].strip()
        overrides = row.get("overrides", {})
        split: dict[str, list[str]] = {caption: []}
        for filename in orig["files"]:
            split.setdefault(overrides.get(filename, caption).strip(), []).append(filename)
        for text, names in split.items():
            if names:
                group = {**orig, "files": names, "caption": text, "approved": row["approved"]}
                group.pop("overrides", None)
                # Identify the original row if an exception is blocked before the split is saved.
                group["_label"] = f"Group {i}" + (f" · {names[0]}" if text != caption else "")
                edited["groups"].append(group)
    return edited


def _json(data: dict) -> bytes:
    return json.dumps(data, indent=2, allow_nan=False).encode("utf-8")


_CLIP_LIMIT = 75
_CLIP_FALLBACK = re.compile(
    r"'s|'t|'re|'ve|'m|'ll|'d|[^\W\d_]+|\d|[^\s\w]+|_+",
    re.IGNORECASE,
)


def _fallback_tokens(text: str) -> int:
    """CLIP pre-token count used only when the pipeline counter cannot run."""
    return len(_CLIP_FALLBACK.findall(" ".join(text.strip().split()).lower()))


def _token_audit(groups: list[dict]) -> dict:
    """Count CLIP tokens before a caption is saved or lengthened.

    Control never imports the pipeline package. The host checkout's
    ``pipeline.src.train.lora.caption_tokens`` is the counter; a documented
    regex fallback keeps standalone review counting when that module is absent.
    """
    try:
        env = os.environ.copy()
        root = repo_root()
        env["PYTHONPATH"] = str(root) + os.pathsep + env.get("PYTHONPATH", "")
        env["HF_HUB_OFFLINE"] = "1"
        env["TRANSFORMERS_OFFLINE"] = "1"
        proc = subprocess.run(
            [resolve_pipeline_python(), "-m", "pipeline.src.train.lora.caption_tokens"],
            cwd=root,
            input=json.dumps({"groups": groups}).encode(),
            capture_output=True,
            check=True,
            timeout=30,
            env=env,
        )
        report = json.loads(proc.stdout)
        if (
            isinstance(report, dict)
            and report.get("limit") == _CLIP_LIMIT
            and isinstance(report.get("rows"), list)
            and isinstance(report.get("over_75"), list)
        ):
            return report
    except (OSError, ValueError, subprocess.SubprocessError, json.JSONDecodeError):
        pass
    rows = []
    for index, group in enumerate(groups, 1):
        caption = str(group.get("caption", ""))
        tokens = _fallback_tokens(caption)
        rows.append(
            {
                "label": f"Group {index}",
                "caption": caption,
                "tokens": tokens,
                "limit": _CLIP_LIMIT,
                "over_75": tokens > _CLIP_LIMIT,
                "method": "clip-regex",
            }
        )
        overrides = group.get("overrides") or {}
        if isinstance(overrides, dict):
            for name, text in overrides.items():
                count = _fallback_tokens(str(text))
                rows.append(
                    {
                        "label": f"Group {index} · {name}",
                        "caption": str(text),
                        "tokens": count,
                        "limit": _CLIP_LIMIT,
                        "over_75": count > _CLIP_LIMIT,
                        "method": "clip-regex",
                    }
                )
    return {
        "limit": _CLIP_LIMIT,
        "method": "clip-regex",
        "rows": rows,
        "over_75": [row for row in rows if row["over_75"]],
    }


def _commit(folder: Path, changes: dict[Path, bytes], revision: str) -> None:
    """Stage private files on the same filesystem. Publish the manifest last.

    Readers serialize with writers. If an individual replace fails, restore all earlier
    files before handing control back to readers. Existing unchanged files stay in place.
    """
    with tempfile.TemporaryDirectory(dir=folder, prefix=".caption-") as stage:
        pending = []
        for i, (destination, data) in enumerate(changes.items()):
            previous = bundles.read_file(destination, optional=True)
            if (
                destination.name == "captions.json"
                and hashlib.sha256(previous or b"").hexdigest() != revision
            ):
                raise JobError("Captions changed during saving. Reload before saving.", 409)
            if previous == data:
                continue
            new = Path(stage) / f"{i}.new"
            new.write_bytes(data)
            new.chmod(0o600)
            backup = None
            if previous is not None:
                backup = Path(stage) / f"{i}.old"
                backup.write_bytes(previous)
                backup.chmod(destination.stat().st_mode & 0o777)
            pending.append((destination, new, backup))
        published = []
        try:
            for dest, new, backup in pending:
                os.replace(new, dest)
                published.append((dest, backup))
        except OSError:
            for dest, backup in reversed(published):
                if backup is None:
                    dest.unlink()
                else:
                    os.replace(backup, dest)
            raise


def _save(folder: Path, data: dict, revision: str, audit: dict, scan: dict | None) -> str:
    drafts = folder / "drafts"
    if drafts.is_symlink():
        raise JobError("Refusing a linked drafts folder.")
    drafts.mkdir(mode=0o700, exist_ok=True)
    changes = {}
    for group in data["groups"]:
        group.pop("_label")
        for name in group["files"]:
            changes[drafts / Path(name).with_suffix(".txt")] = (group["caption"] + "\n").encode()
    if scan is not None:
        audit["draft"] = scan
        changes[folder / "audit.json"] = _json(audit)
    raw = _json(data)
    changes[folder / "captions.json"] = raw
    _commit(folder, changes, revision)
    return hashlib.sha256(raw).hexdigest()


def _bundle(bundle: str, body: dict | None = None) -> dict:
    folder = bundles.select(bundle)
    data, revision = _manifest(folder)
    settings = bundles.plan(folder)
    trigger = data.get("trigger") or settings.get("trigger") or ""
    if not isinstance(trigger, str):
        raise JobError("Expected a text trigger.")
    trigger = trigger.strip()
    audit = bundles.parse_json(
        bundles.read_file(folder / "audit.json", optional=True), "audit.json"
    )
    notices = []
    images = bundles.images(folder, data, settings, data["groups"][0]["files"][0])
    if not images or not images.is_dir():
        notices.append("Images unavailable. Configure ROGUE_PLAY_CAPTION_IMAGES on the server.")
    if not trigger:
        notices.append("No trigger found. The audit cannot be refreshed.")
    tools = _host()
    if body is not None:
        if revision != body.get("revision"):
            raise JobError("Captions changed since loading. Reload before saving.", 409)
        data = _updated(data, body)
    try:
        if tools.brief_warning(data["brief"]):
            notices.append("The brief is flagged for review.")
        if body is not None:
            scan = tools.validate(data["groups"], trigger, data["brief"])
    except ValueError as exc:
        raise JobError(str(exc), 422) from exc
    tokens = _token_audit(data["groups"])
    over = tokens.get("over_75") or []
    if over:
        notices.append(
            f"{len(over)} caption{'s' if len(over) != 1 else ''} exceed 75 CLIP tokens."
        )
    if tokens.get("method") == "clip-regex":
        notices.append("CLIP token counts use the offline regex fallback.")
    if body is not None:
        revision = _save(folder, data, revision, audit, scan)
        events.publish("caption-review", {"bundle": bundle, "revision": revision})
    return {
        **data,
        "bundle": bundle,
        "revision": revision,
        "trigger": trigger,
        "images": str(images or ""),
        "audit": audit,
        "notices": notices,
        "token_audit": tokens,
    }


def discover(r: Request) -> dict:
    with _errors():
        return bundles.bundles()


def load(r: Request) -> dict:
    with _errors(), _LOCK:
        return _bundle(r.q("bundle"))


def save(r: Request) -> dict:
    if not isinstance(r.json, dict):
        raise JobError("Expected a caption review object.")
    with _errors(), _LOCK:
        return _bundle(r.body.get("bundle"), r.body)


def image(r: Request) -> tuple[bytes, str]:
    name = r.q("file")
    size = r.q("size", "thumb")
    if size not in ("thumb", "full"):
        raise JobError("Select thumb or full image size.")
    with _errors():
        folder = bundles.select(r.q("bundle"))
        data, _ = _manifest(folder)
        if name not in data["sha256"]:
            raise JobError("Unknown caption image.", 404)
        directory = bundles.images(folder, data, bundles.plan(folder), name)
        if not directory or not directory.is_dir():
            raise JobError("Training images unavailable. Check ROGUE_PLAY_CAPTION_IMAGES.", 404)
        raw = bundles.read_file(directory / name)
        if hashlib.sha256(raw).hexdigest() != data["sha256"][name].lower():
            raise JobError("Image differs from the training manifest.", 409)
        kind, magic = _TYPES[Path(name).suffix.lower()]
        if not raw.startswith(magic) or (kind == "image/webp" and raw[8:12] != b"WEBP"):
            raise JobError("Unsupported or incorrectly named training image.", 415)
        if size == "full":
            return raw, kind
        with _THUMBNAILS:
            try:
                return _host().thumbnail(raw), "image/png"
            except ValueError as exc:
                raise JobError(str(exc), 415) from exc
