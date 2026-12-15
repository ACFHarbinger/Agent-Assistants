"""Curation-set ingest: staging local folders and extracting video frames into inbox.

Nothing staged is deleted; ``add_frames`` only takes back its own stills on a failed add.
"""

from __future__ import annotations

import os
import shutil
import stat
import subprocess
import tempfile
from pathlib import Path

from src.dashboard.review import set_quality, sets
from src.shared.errors import JobError


def _local_path(raw: object, kind: str) -> Path:
    try:
        return set_quality.local_path(raw, kind)
    except set_quality.PathRefused as exc:
        raise JobError(str(exc), exc.status) from exc


# Ported from Project-Dark-Star control/src/datasets/stage.py at 7d720ab: copy a local
# folder into the set. Here it adds to an existing set's inbox and skips what it cannot take.
def stage_folder(set_id: str, folder: object) -> dict:
    """Copy regular PNGs from one local folder level into the set inbox.

    Each file goes through ``add_image``. Symlinks, non-images, PNGs the set cannot
    decode, and names already in the set are skipped and reported. A sibling
    ``<stem>.txt`` becomes the caption. The source is only read; nothing is deleted
    or overwritten.
    """
    source = _local_path(folder, "folder")
    if not source.is_dir():
        raise JobError("folder is not a directory")
    with sets._LOCK:
        sets._folder(set_id)
    added: list[dict] = []
    skipped: list[dict] = []
    for entry in sorted(source.iterdir(), key=lambda item: item.name):
        info = os.lstat(entry)
        suffix = entry.suffix.lower()
        if stat.S_ISLNK(info.st_mode):
            skipped.append({"name": entry.name, "reason": "symlink"})
            continue
        if not stat.S_ISREG(info.st_mode) or suffix != ".png":
            if suffix != ".txt":
                skipped.append({"name": entry.name, "reason": "not a png"})
            continue
        name = entry.name if sets._IMAGE.fullmatch(entry.name) else None
        try:
            image = sets.add_image(set_id, entry.read_bytes(), name)
        except (JobError, OSError) as exc:
            skipped.append({"name": entry.name, "reason": str(exc)})
            continue
        caption = entry.with_suffix(".txt")
        if caption.is_file() and not caption.is_symlink():
            try:
                text = caption.read_text(encoding="utf-8").strip()
                image = sets.set_caption(set_id, image["name"], text)
            except (JobError, OSError, UnicodeError):
                pass
        added.append({"source": entry.name, **image})
    return {"id": set_id, "added": added, "skipped": skipped}


def _run_ffmpeg(command: list[str]) -> subprocess.CompletedProcess:
    """One ffmpeg call, no shell, no hardware decode. A launch failure is a 502."""
    try:
        return subprocess.run(
            command, check=False, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, timeout=120
        )
    except (OSError, subprocess.TimeoutExpired) as exc:
        raise JobError("ffmpeg failed", 502) from exc


# Ported from Project-Dark-Star control/src/datasets/frames.py (extract_frames) at 7d720ab.
def add_frames(set_id: str, video: object, count: int = set_quality.DEFAULT_FRAMES) -> dict:
    """Extract ``count`` (1..40) PNG stills from one local video into the set inbox.

    URLs, symlinks, missing files and frame names already in the set are refused
    before ffmpeg runs (status 400/404). Stills go to a temp folder first and reach
    the inbox through ``add_image`` only after every ffmpeg call succeeded, so an
    ffmpeg failure (status 502/503) leaves the set as it was. The clip is not edited.
    """
    try:
        count = set_quality.check_frame_count(count)
    except ValueError as exc:
        raise JobError(str(exc)) from exc
    video_path = _local_path(video, "video")
    if not video_path.is_file():
        raise JobError("video is not a regular file")
    names = set_quality.frame_names(video_path.stem, count)
    with sets._LOCK:
        folder = sets._folder(set_id)
        for name in names:
            if any((folder / bucket / name).exists() for bucket in sets._BUCKETS):
                raise JobError(f"set already has {name}")
    ffmpeg = shutil.which("ffmpeg")
    if ffmpeg is None:
        raise JobError("ffmpeg is not on PATH", 503)
    probe = _run_ffmpeg([ffmpeg, "-nostdin", "-hide_banner", "-i", os.fspath(video_path)])
    duration = set_quality.parse_duration((probe.stderr or b"").decode("utf-8", errors="replace"))
    if duration is None:
        raise JobError("ffmpeg could not read the video", 502)
    stills: list[tuple[str, bytes]] = []
    with tempfile.TemporaryDirectory(prefix="rp-frames-") as scratch:
        for name, at in zip(names, set_quality.frame_times(duration, count)):
            dest = Path(scratch) / name
            done = _run_ffmpeg(set_quality.still_command(ffmpeg, video_path, at, dest))
            if done.returncode != 0 or not dest.is_file() or dest.stat().st_size == 0:
                raise JobError("ffmpeg failed", 502)
            stills.append((name, dest.read_bytes()))
    added: list[dict] = []
    try:
        for name, data in stills:
            added.append(sets.add_image(set_id, data, name))
    except JobError:
        # Take back only the stills this call put in the inbox.
        with sets._LOCK:
            folder = sets._folder(set_id)
            for image in added:
                (folder / "inbox" / image["name"]).unlink(missing_ok=True)
                sets._meta_path(folder, image["name"]).unlink(missing_ok=True)
        raise
    return {"id": set_id, "video": video_path.name, "count": len(added), "added": added}
