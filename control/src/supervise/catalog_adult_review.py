"""Persist an overseer adult-appearance review on a catalog image row.

The HTTP process never imports the pipeline. The catalog broker currently has no
write for this field, so this helper updates ``catalog.sqlite3`` directly.
"""

from __future__ import annotations

import json
import os
import sqlite3
from datetime import UTC, datetime
from pathlib import Path
from typing import Any

from src.shared.errors import JobError
from src.shared.paths import data_root

_STATE_ALIASES = {
    "passed": "passed",
    "failed": "failed",
    "approved": "passed",
    "rejected": "failed",
}
_CATALOG_NAME = "catalog.sqlite3"


def catalog_index_path() -> Path:
    """``$ROGUE_PLAY_HOT/catalog/index/catalog.sqlite3``, matching the pipeline catalog."""
    hot = Path(os.environ.get("ROGUE_PLAY_HOT") or (data_root() / "hot")).expanduser().resolve()
    return hot / "catalog" / "index" / _CATALOG_NAME


def normalize_state(raw: object) -> str:
    if not isinstance(raw, str) or not raw.strip():
        raise JobError("state must be passed or failed")
    state = _STATE_ALIASES.get(raw.strip().lower())
    if state is None:
        raise JobError("state must be passed or failed")
    return state


def record_adult_review(
    image_id: str,
    *,
    state: object,
    notes: object = "",
    reviewer: str = "overseer",
    catalog_path: Path | None = None,
) -> dict[str, Any]:
    """Write ``adult_review`` on the catalog row. Failed reviews delete the blob."""
    if not isinstance(image_id, str) or not image_id or "/" in image_id or len(image_id) > 256:
        raise JobError("catalog image not found", 404)
    canonical = normalize_state(state)
    if notes is None:
        notes_text = ""
    elif isinstance(notes, str):
        notes_text = notes
    else:
        raise JobError("notes must be a string")
    path = Path(catalog_path) if catalog_path is not None else catalog_index_path()
    if not path.is_file():
        raise JobError("catalog storage unavailable", 503)
    review = {
        "state": canonical,
        "at": datetime.now(UTC).isoformat(),
        "by": reviewer or "overseer",
        "notes": notes_text,
    }
    try:
        conn = sqlite3.connect(path)
        conn.row_factory = sqlite3.Row
        try:
            row = conn.execute(
                "SELECT id, adult_review, blob_path FROM images WHERE id = ?",
                (image_id,),
            ).fetchone()
            if row is None:
                raise JobError("catalog image not found", 404)
            conn.execute(
                "UPDATE images SET adult_review = ? WHERE id = ?",
                (json.dumps(review, separators=(",", ":")), image_id),
            )
            conn.commit()
            blob_path = row["blob_path"]
        finally:
            conn.close()
    except JobError:
        raise
    except sqlite3.Error as exc:
        raise JobError("catalog storage unavailable", 503) from exc
    if canonical == "failed" and isinstance(blob_path, str) and blob_path.strip():
        hot = path.parent.parent.parent.resolve()
        blob = Path(blob_path).expanduser()
        if not blob.is_absolute():
            blob = hot / blob
        try:
            resolved = blob.resolve()
        except OSError as exc:
            raise JobError("catalog blob could not be deleted", 503) from exc
        if not resolved.is_relative_to(hot):
            raise JobError("catalog blob path is outside catalog storage", 400)
        try:
            if resolved.is_file():
                resolved.unlink()
        except OSError as exc:
            raise JobError("catalog blob could not be deleted", 503) from exc
    return {"id": image_id, "adult_review": review}
