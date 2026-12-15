"""Curation-set promotion: copy kept images and captions into the ready training directory."""

from __future__ import annotations

import json
import os
import shutil
import subprocess
import sys

from common.paths import repo_root

from src.dashboard.review import sets
from src.shared.errors import JobError
from src.shared.paths import data_root


def _training_rows(files: list[str]) -> list[dict]:
    return [
        {
            "file": name,
            "source": "overseer",
            "licence": "overseer",
            "adult_only": True,
            "author": "overseer",
        }
        for name in files
    ]


def _promote_payload_bytes(staged: list[tuple], *, adult_confirmed: bool) -> int:
    """Bytes the ready-dir copy will add: image, caption, and optional manifest."""
    total = 0
    files: list[str] = []
    for path, caption in staged:
        total += path.stat().st_size
        total += len((caption + "\n").encode("utf-8"))
        files.append(path.name)
    if adult_confirmed:
        total += len((json.dumps(_training_rows(files), indent=2) + "\n").encode("utf-8"))
    return total


def _enforce_storage_guard(needed_bytes: int) -> None:
    """Refuse the copy when the hot-tier storage guard says no (#60).

    The control API does not import the pipeline package. The check runs in a
    short subprocess, the same boundary the catalog broker uses, and a tripped
    guard becomes HTTP 409. Any other failure refuses the copy as well.
    """
    if needed_bytes < 0:
        raise JobError("storage guard needed a negative size")
    script = (
        "import sys\n"
        "from pipeline.src.storage.tiers import BYTES_PER_GB, StorageGuardError, guard\n"
        "needed = int(sys.argv[1]) / BYTES_PER_GB\n"
        "try:\n"
        "    guard('hot', needed)\n"
        "except StorageGuardError as exc:\n"
        "    sys.stderr.write(str(exc))\n"
        "    raise SystemExit(3)\n"
    )
    root = str(repo_root())
    env = os.environ.copy()
    previous = env.get("PYTHONPATH", "")
    env["PYTHONPATH"] = root if not previous else root + os.pathsep + previous
    try:
        proc = subprocess.run(
            [sys.executable, "-c", script, str(int(needed_bytes))],
            cwd=root,
            env=env,
            capture_output=True,
            text=True,
            timeout=30,
            check=False,
        )
    except (OSError, subprocess.TimeoutExpired) as exc:
        raise JobError("storage guard could not be checked", 503) from exc
    if proc.returncode == 0:
        return
    if proc.returncode == 3:
        message = (proc.stderr or "storage guard tripped").strip()
        raise JobError(message[:500], 409)
    raise JobError("storage guard could not be checked", 503)


def promote(set_id: str, *, adult_confirmed: bool = False) -> dict:
    with sets._LOCK:
        folder = sets._folder(set_id)
        kept = sorted((folder / "kept").glob("*.png"))
        if not kept:
            raise JobError("nothing kept to promote")
        staged = []
        for path in kept:
            meta = sets._load_meta(folder, path.name)
            caption = str(meta.get("caption") or "")
            if not caption.strip():
                raise JobError(f"{path.name} has no caption")
            staged.append((path, caption))
        needed = _promote_payload_bytes(staged, adult_confirmed=adult_confirmed)
        _enforce_storage_guard(needed)
        ready = data_root() / "dashboard" / "ready" / set_id
        if ready.exists():
            shutil.rmtree(ready)
        ready.mkdir(parents=True)
        files = []
        for path, caption in staged:
            shutil.copy2(path, ready / path.name)
            (ready / f"{path.stem}.txt").write_text(caption + "\n", encoding="utf-8")
            files.append(path.name)
        wrote_manifest = False
        if adult_confirmed:
            body = json.dumps(_training_rows(files), indent=2) + "\n"
            (ready / "dataset_manifest.json").write_text(body, encoding="utf-8")
            wrote_manifest = True
        return {"ready_dir": str(ready), "files": files, "training_manifest": wrote_manifest}
