"""Coverage of a curation set, counted apart for kept, rejected and unreviewed work.

Coverage is the tags a person set on kept images. Tagger or model output (``draft_tags``)
has its own column and adds nothing. An exact copy adds a file and no view. A crop joins
its parent's family only where the link is recorded (``crop_of``), and a view with no
recorded link stays unresolved. A comparison is counted only where a logged review showed
two or more of the set's images together. Nothing here writes.
"""

from __future__ import annotations

import json
from collections import Counter
from collections.abc import Collection, Iterable, Mapping
from pathlib import Path
from typing import Any

from src.dashboard.review import set_quality

AREAS = ("inbox", "kept", "rejected")


def _aspects(rows: Iterable[Mapping[str, Any]]) -> dict[str, int]:
    counts = {"square": 0, "portrait": 0, "landscape": 0}
    for row in rows:
        shape = set_quality.aspect_bucket(row.get("width"), row.get("height"))
        if shape is not None:
            counts[shape] += 1
    return counts


def _digest(row: Mapping[str, Any], key: str = "sha256") -> str:
    return str(row.get(key) or "")


def _families(rows: Iterable[Mapping[str, Any]]) -> dict[str, str]:
    """Digest -> family root, for every digest that a recorded crop link touches."""
    parent: dict[str, str] = {}

    def root(value: str) -> str:
        parent.setdefault(value, value)
        while parent[value] != value:
            parent[value] = parent[parent[value]]
            value = parent[value]
        return value

    for row in rows:
        child, source = _digest(row), _digest(row, "crop_of")
        if child and source and child != source:
            low, high = sorted((root(child), root(source)))
            parent[high] = low
    return {value: root(value) for value in parent}


def _area(rows: list[Mapping[str, Any]], family: Mapping[str, str]) -> dict[str, Any]:
    # One entry per distinct image: copies of the same bytes share their tags.
    views: dict[tuple[str, str], tuple[set[str], set[str]]] = {}
    for index, row in enumerate(rows):
        digest = _digest(row)
        key = ("sha256", digest) if digest else ("file", str(index))
        accepted, drafts = views.setdefault(key, (set(), set()))
        accepted.update(str(tag) for tag in row.get("tags") or [])
        drafts.update(str(tag) for tag in row.get("draft_tags") or [])
    tags: Counter[str] = Counter()
    draft_tags: Counter[str] = Counter()
    for accepted, drafts in views.values():
        tags.update(accepted)
        draft_tags.update(drafts)
    digests = {value for kind, value in views if kind == "sha256"}
    documented = {family[value] for value in digests if value in family}
    linked = sum(1 for value in digests if value in family)
    return {
        "files": len(rows),
        "unique_sha": len(digests),
        "tags": dict(sorted(tags.items())),
        "draft_tags": dict(sorted(draft_tags.items())),
        "families": {"documented": len(documented), "unresolved": len(views) - linked},
        "aspects": _aspects(rows),
    }


def report(records: Iterable[Mapping[str, Any]],
           exposures: Iterable[Collection[str]] = ()) -> dict[str, Any]:
    """Coverage of ``records`` (one per file, each with a ``bucket``).

    ``exposures`` holds one collection of image digests per logged review. The top-level
    ``images``, ``unique_sha`` and ``aspects`` describe the whole archive; ``tags`` is
    coverage, so it holds the accepted tags of kept images only.
    """
    rows = list(records)
    for row in rows:
        if row.get("bucket") not in AREAS:
            raise ValueError(f"bucket must be one of {', '.join(AREAS)}")
    family = _families(rows)
    areas = {area: _area([row for row in rows if row["bucket"] == area], family)
             for area in AREAS}
    digests = {_digest(row) for row in rows} - {""}
    return {
        "images": len(rows),
        "buckets": {area: areas[area]["files"] for area in AREAS},
        "unique_sha": len(digests),
        "tags": dict(areas["kept"]["tags"]),
        "aspects": _aspects(rows),
        "areas": areas,
        "known_comparisons": sum(1 for shown in exposures if len(digests & set(shown)) >= 2),
    }


def pick_exposures(path: Path) -> list[set[str]]:
    """The image digests shown together on each logged best-of-four sheet. Missing log: none."""
    if not path.is_file():
        return []
    found = []
    for line in path.read_text(encoding="utf-8").splitlines():
        try:
            row = json.loads(line)
        except ValueError:
            continue
        candidates = row.get("candidates") if isinstance(row, dict) else None
        if not isinstance(candidates, list):
            continue
        shown = {value for c in candidates if isinstance(c, dict)
                 and isinstance(value := c.get("image_sha256"), str) and value}
        if shown:
            found.append(shown)
    return found
