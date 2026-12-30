"""M-UX-30 (#60) local store helpers for dataset verdicts and review time.

Reads the same JSONL files the Dataset screen writes under
``$ROGUE_PLAY_DATA/dashboard/dataset/``. Does not change the catalog schema.
"""

from __future__ import annotations

import json
from collections import defaultdict
from datetime import date, timedelta
from pathlib import Path

from src.shared.paths import data_root

VERDICTS = ("Better", "Same", "Worse", "Unsure")


def store_dir(root: Path | None = None) -> Path:
    return (root or data_root()) / "dashboard" / "dataset"


def _read_jsonl(path: Path) -> list[dict]:
    if not path.is_file():
        return []
    rows = []
    for line in path.read_text(encoding="utf-8").splitlines():
        if not line.strip():
            continue
        item = json.loads(line)
        if isinstance(item, dict):
            rows.append(item)
    return rows


def load_verdicts(root: Path | None = None) -> list[dict]:
    return _read_jsonl(store_dir(root) / "verdicts.jsonl")


def load_review_spans(root: Path | None = None) -> list[dict]:
    return _read_jsonl(store_dir(root) / "review_time.jsonl")


def verdict_history_citation(history: list[dict]) -> str:
    if not history:
        return "verdict history: none"
    parts = [f"{row.get('field', '')}={row.get('verdict', '')}" for row in history]
    return "verdict history: " + " ".join(parts)


def journal_row_citing_history(row_id: str, history: list[dict]) -> str:
    citation = verdict_history_citation(history)
    return f"| {row_id} | dataset | 1 | {citation} | — | — | pending | — |"


def structural_suggestion(history: list[dict], field: str) -> str | None:
    consecutive = 0
    for row in reversed(history):
        if row.get("field") != field:
            continue
        if row.get("verdict") == "Same":
            consecutive += 1
            if consecutive >= 2:
                return (
                    f"Repeated Same on {field}: try a structural change "
                    "(set composition, caption scheme or split), not another single-field nudge."
                )
        else:
            break
    return None


def _ended_date(span: dict) -> date | None:
    raw = str(span.get("ended_at") or "")
    if len(raw) < 10:
        return None
    try:
        return date.fromisoformat(raw[:10])
    except ValueError:
        return None


def sum_review_ms_for_week(spans: list[dict], week_end: str) -> dict[str, int]:
    end = date.fromisoformat(week_end)
    start = end - timedelta(days=6)
    totals: dict[str, int] = defaultdict(int)
    for span in spans:
        ended = _ended_date(span)
        if ended is None or ended < start or ended > end:
            continue
        asset = str(span.get("asset") or "")
        if not asset:
            continue
        totals[asset] += int(span.get("duration_ms") or 0)
    return dict(totals)


def finding_cards(warnings: list[dict]) -> list[dict]:
    """One card per server warning. Select only when the warning names an image."""
    cards = []
    for warning in warnings:
        image = str(warning.get("image") or "")
        card = {
            "image": image,
            "bucket": str(warning.get("bucket") or ""),
            "code": str(warning.get("code") or ""),
            "message": str(warning.get("message") or ""),
            "action": "select" if image else "",
            "select_images": [image] if image else [],
        }
        cards.append(card)
    return cards
