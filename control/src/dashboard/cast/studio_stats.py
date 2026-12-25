"""VIZ-STUDIO M2–M4 Track B numbers from cards and files. Read-only.

B02 hollow rings for partial cards on the trait map.
B03 assets made before the card's current values.
B05 radar of a character against her nearest look-alikes.
B06 representation bars against an even spread (until a custom mix is set).
B07 trait map at a date, from card git history.
B31 design-space trajectories from card git history.
B38 optional circumference fields, only from accepted proposals.

Never writes a card. Never reads the catalog.
"""
from __future__ import annotations

import json
import subprocess
from datetime import UTC, datetime
from pathlib import Path

from .parser import Record
from .schema import SchemaInfo

TRAIT_X = "stats.height_class"
TRAIT_Y = "stats.build"
TRAIT_SPLIT = "stats.bust"
NA_VALUES = frozenset({"n/a", "none", "N/A"})
MODELS_REL = "game/art/models/characters"
EVEN_SPREAD_LABEL = "Compared against an even spread. No custom mix is set."
RADAR_AXES = (
    ("stats.height_class", "height class"),
    ("stats.build", "build"),
    ("stats.bust", "bust"),
    ("stats.height_cm", "height"),
)


def _decided(record: Record, path: str):
    state, value = record.state(path)
    if state != "value" or value is None:
        return None
    return value


def _is_na(value) -> bool:
    return isinstance(value, str) and value in NA_VALUES


def _axis_values(schema: SchemaInfo, path: str) -> tuple:
    found = schema.get(path)
    if found is None:
        return ()
    return tuple(v for v in found.values if v is not None)


def trait_map(records: list[Record], schema: SchemaInfo, x: str = TRAIT_X, y: str = TRAIT_Y,
              split: str | None = TRAIT_SPLIT) -> dict:
    """Height class × build, with hollow rings for partial cards on empty cells.

    A complete occupant has both axes decided and not n/a. A partial card matches a cell
    when every axis it has decided equals that cell. Possible matches are listed per cell
    and never summed across cells. Explicit n/a stays in its own bucket.
    """
    xs, ys = _axis_values(schema, x), _axis_values(schema, y)
    ss = _axis_values(schema, split) if split else ()
    occupied: dict[tuple, list[Record]] = {}
    unknown, na_rows, partial = [], [], []
    for record in records:
        if record.is_form:
            continue
        xv, yv = _decided(record, x), _decided(record, y)
        if _is_na(xv) or _is_na(yv) or (split and _is_na(_decided(record, split))):
            na_rows.append(record)
        if xv in xs and yv in ys:
            occupied.setdefault((xv, yv), []).append(record)
            continue
        if xv is None or yv is None or xv not in xs or yv not in ys:
            unknown.append(record)
            if xv is None or yv is None:
                partial.append(record)

    cells, empty, rings = [], [], []
    for xv in xs:
        for yv in ys:
            held = occupied.get((xv, yv), [])
            if held:
                cell = {"x": xv, "y": yv, "count": len(held), "ids": sorted(r.id for r in held)}
                if split:
                    counts: dict[str, int] = {}
                    for record in held:
                        value = _decided(record, split)
                        key = "n/a" if _is_na(value) else (value if value in ss else "unknown")
                        counts[key] = counts.get(key, 0) + 1
                    cell["split"] = {k: counts[k] for k in (*ss, "n/a", "unknown") if k in counts}
                cells.append(cell)
                continue
            empty.append({"x": xv, "y": yv})
            matches = []
            for record in partial:
                rx, ry = _decided(record, x), _decided(record, y)
                if rx is not None and rx != xv:
                    continue
                if ry is not None and ry != yv:
                    continue
                if rx is None and ry is None:
                    continue
                settle = []
                if rx is None:
                    settle.append(x)
                if ry is None:
                    settle.append(y)
                if split and _decided(record, split) is None:
                    settle.append(split)
                matches.append({"id": record.id, "label": record.label, "settle": settle})
            if matches:
                rings.append({
                    "x": xv, "y": yv,
                    "possible": matches,
                    "possible_count": len(matches),
                    "settle": sorted({field for row in matches for field in row["settle"]}),
                })
    answer = {
        "x": {"field": x, "values": list(xs)},
        "y": {"field": y, "values": list(ys)},
        "cells": cells,
        "empty": empty,
        "rings": rings,
        "unknown": {"count": len(unknown), "ids": sorted(r.id for r in unknown)},
        "na": {"count": len(na_rows), "ids": sorted({r.id for r in na_rows})},
        "note": "Possible matches on hollow rings are listed per cell and are not summed.",
    }
    if split:
        answer["split"] = {"field": split, "values": list(ss)}
    return answer


def representation(records: list[Record], schema: SchemaInfo, mix: dict | None = None) -> dict:
    """Mirrored bars of observed share minus the target mix.

    Until Cross sets a custom mix, the target is an even spread over each field's
    allowed values, and the answer says so.
    """
    base = [r for r in records if not r.is_form]
    n = len(base)
    custom = bool(mix)
    fields = []
    for field in schema.fields:
        if field.kind != "enum" or not field.values or field.path == "category":
            continue
        values = [v for v in field.values if v is not None]
        if len(values) < 2:
            continue
        counts = {v: 0 for v in values}
        ids = {v: [] for v in values}
        decided = 0
        for record in base:
            value = _decided(record, field.path)
            if value in counts:
                counts[value] += 1
                ids[value].append(record.id)
                decided += 1
        even = 1.0 / len(values)
        target = mix.get(field.path, {}) if custom else {}
        rows = []
        for value in values:
            share = (counts[value] / decided) if decided else 0.0
            want = float(target[value]) if value in target else even
            rows.append({
                "value": value,
                "count": counts[value],
                "share": round(share, 4),
                "target": round(want, 4),
                "delta": round(share - want, 4),
                "ids": ids[value],
            })
        fields.append({"path": field.path, "decided": decided, "n": n, "values": rows})
    return {
        "mix": "custom" if custom else "even_spread",
        "label": EVEN_SPREAD_LABEL if not custom else "Compared against the mix that was set.",
        "fields": fields,
    }


def _ordinal(value, allowed: tuple) -> float | None:
    if value is None or _is_na(value) or value not in allowed:
        return None
    if len(allowed) == 1:
        return 1.0
    return allowed.index(value) / (len(allowed) - 1)


def _height_score(value, heights: list[float]) -> float | None:
    if not isinstance(value, (int, float)):
        return None
    if not heights:
        return None
    lo, hi = min(heights), max(heights)
    if hi <= lo:
        return 0.5
    return (float(value) - lo) / (hi - lo)


def radar_profile(record: Record, schema: SchemaInfo, heights: list[float]) -> dict:
    axes = []
    for path, label in RADAR_AXES:
        if path == "stats.height_cm":
            score = _height_score(_decided(record, path), heights)
        else:
            score = _ordinal(_decided(record, path), _axis_values(schema, path))
        axes.append({"path": path, "label": label, "value": _decided(record, path), "score": score})
    return {"id": record.id, "label": record.label, "axes": axes}


def radar_overlay(record: Record, records: list[Record], schema: SchemaInfo, neighbours: list[dict],
                  limit: int = 3) -> dict:
    """One character's trait and size profile over her nearest look-alikes."""
    by_id = {r.id: r for r in records}
    heights = [h for r in records if not r.is_form
               for h in [_decided(r, "stats.height_cm")] if isinstance(h, (int, float))]
    subject = radar_profile(record, schema, heights)
    picked = []
    for row in neighbours[:limit]:
        other = by_id.get(row["id"])
        if other is None:
            continue
        profile = radar_profile(other, schema, heights)
        profile["score"] = row.get("score")
        picked.append(profile)
    mean_axes = []
    for i, axis in enumerate(subject["axes"]):
        scores = [p["axes"][i]["score"] for p in picked if p["axes"][i]["score"] is not None]
        mean_axes.append({
            "path": axis["path"],
            "label": axis["label"],
            "score": round(sum(scores) / len(scores), 4) if scores else None,
        })
    return {
        "subject": subject,
        "neighbours": picked,
        "neighbour_mean": mean_axes,
        "refs": [],
        "note": "Cards only. Reference overlays wait for measured or inherited data.",
    }


def _git(repo: Path, *args: str) -> str | None:
    try:
        proc = subprocess.run(
            ["git", "-C", str(repo), *args],
            capture_output=True, encoding="utf-8", timeout=20, check=False)
    except (OSError, subprocess.TimeoutExpired):
        return None
    if proc.returncode != 0:
        return None
    return proc.stdout


def _parse_when(text: str | None) -> datetime | None:
    if not text:
        return None
    raw = text.strip()
    if raw.endswith("Z"):
        raw = raw[:-1] + "+00:00"
    try:
        when = datetime.fromisoformat(raw)
    except ValueError:
        return None
    if when.tzinfo is None:
        when = when.replace(tzinfo=UTC)
    return when


def _file_when(repo: Path, rel: str) -> datetime | None:
    stamp = _git(repo, "log", "-1", "--format=%cI", "--", rel)
    when = _parse_when(stamp)
    if when is not None:
        return when
    path = repo / rel
    if path.is_file():
        return datetime.fromtimestamp(path.stat().st_mtime, tz=UTC)
    return None


def _file_commit(repo: Path, rel: str) -> str | None:
    out = _git(repo, "log", "-1", "--format=%H", "--", rel)
    return out.strip() if out else None


def _is_ancestor(repo: Path, older: str, newer: str) -> bool:
    if not older or not newer:
        return False
    try:
        proc = subprocess.run(
            ["git", "-C", str(repo), "merge-base", "--is-ancestor", older, newer],
            capture_output=True, timeout=10, check=False)
    except (OSError, subprocess.TimeoutExpired):
        return False
    return proc.returncode == 0


def _front_matter(text: str) -> dict:
    if not text.startswith("---"):
        return {}
    parts = text.split("---", 2)
    if len(parts) < 3:
        return {}
    try:
        import yaml
    except ModuleNotFoundError:
        return {}
    data = yaml.safe_load(parts[1]) or {}
    return data if isinstance(data, dict) else {}


def _walk(data: dict, prefix: str = "") -> dict:
    out = {}
    for key, value in data.items():
        path = f"{prefix}.{key}" if prefix else str(key)
        if isinstance(value, dict):
            out.update(_walk(value, path))
        else:
            out[path] = value
    return out


def _card_rel(cards_dir: Path, repo: Path, record: Record) -> str:
    path = Path(record.file)
    if path.is_absolute():
        try:
            return path.resolve().relative_to(repo.resolve()).as_posix()
        except ValueError:
            return path.name
    candidate = cards_dir / record.file
    if not candidate.is_file():
        matches = [found for found in cards_dir.rglob(path.name) if found.is_file()]
        if len(matches) == 1:
            candidate = matches[0]
    try:
        return candidate.resolve().relative_to(repo.resolve()).as_posix()
    except ValueError:
        return f"docs/design/characters/{record.file}"


def field_history(repo: Path, card_rel: str) -> dict[str, tuple[datetime, str]]:
    """When each card field last changed to its current value, from git history."""
    log = _git(repo, "log", "--follow", "--format=%H%x09%cI", "--", card_rel)
    if not log:
        return {}
    rows = []
    for line in log.splitlines():
        if "\t" not in line:
            continue
        commit, stamp = line.split("\t", 1)
        rows.append((commit, _parse_when(stamp)))
    rows.reverse()
    last_value: dict = {}
    changed_at: dict[str, tuple[datetime, str]] = {}
    for commit, when in rows:
        blob = _git(repo, "show", f"{commit}:{card_rel}")
        if blob is None or when is None:
            continue
        flat = _walk(_front_matter(blob))
        for path, value in flat.items():
            if path not in last_value or last_value[path] != value:
                last_value[path] = value
                changed_at[path] = (when, commit)
        for path in list(last_value):
            if path not in flat:
                last_value.pop(path, None)
    return changed_at


def _assets_for(repo: Path, record: Record) -> list[dict]:
    assets = []
    art = record.value("art") or {}
    for lock in art.get("locks") or []:
        rel = lock.get("path")
        if not rel:
            continue
        assets.append({"kind": "concept", "path": rel, "form": lock.get("form")})
    folder = repo / MODELS_REL / record.base_id
    if folder.is_dir():
        for path in sorted(folder.rglob("*.glb")):
            try:
                rel = path.resolve().relative_to(repo.resolve()).as_posix()
            except ValueError:
                continue
            assets.append({"kind": "model", "path": rel, "form": None})
    return assets


def card_drift(records: list[Record], repo: Path, cards_dir: Path) -> dict:
    """Assets whose date is before the card reached its current field values."""
    rows = []
    for record in records:
        if record.is_form:
            continue
        card_rel = _card_rel(cards_dir, repo, record)
        history = field_history(repo, card_rel)
        if not history:
            continue
        current_since = max(stamp for stamp, _commit in history.values())
        latest_card = _file_commit(repo, card_rel)
        drifted = []
        for asset in _assets_for(repo, record):
            when = _file_when(repo, asset["path"])
            if when is None:
                continue
            asset_commit = _file_commit(repo, asset["path"])
            changed = []
            for path, (stamp, commit) in history.items():
                if stamp > when or (stamp == when and asset_commit and
                                    _is_ancestor(repo, asset_commit, commit) and
                                    asset_commit != commit):
                    changed.append(path)
            changed.sort()
            older = when < current_since or (
                when == current_since and asset_commit and latest_card and
                _is_ancestor(repo, asset_commit, latest_card) and asset_commit != latest_card)
            if older and changed:
                drifted.append({
                    "kind": asset["kind"],
                    "path": asset["path"],
                    "made": when.isoformat(),
                    "fields_changed": changed,
                })
        if drifted:
            rows.append({
                "id": record.id,
                "label": record.label,
                "category": record.category,
                "card": card_rel,
                "card_current_since": current_since.isoformat(),
                "assets": drifted,
            })
    return {
        "count": len(rows),
        "characters": rows,
        "note": "An asset is listed when it was made before the card's current values. Cards are not written.",
    }


WINDOW_DAYS = {"1W": 7, "1M": 30, "3M": 90, "1Y": 365, "ALL": None}
CIRCUMFERENCE_KEYS = ("bust_cm", "waist_cm", "hips_cm", "underbust_cm")


def _card_at(repo: Path, card_rel: str, when: datetime) -> dict:
    log = _git(repo, "log", "--follow", "--format=%H%x09%cI", "--", card_rel)
    if not log:
        return {}
    chosen = None
    for line in log.splitlines():
        if "\t" not in line:
            continue
        commit, stamp = line.split("\t", 1)
        parsed = _parse_when(stamp)
        if parsed is not None and parsed <= when:
            chosen = commit
            break
    if chosen is None:
        return {}
    blob = _git(repo, "show", f"{chosen}:{card_rel}")
    return _front_matter(blob) if blob else {}


def _record_from_card(record: Record, data: dict) -> Record:
    merged = dict(record.data)
    if data:
        merged.update({k: v for k, v in data.items() if k in {"stats", "id", "name", "category"}})
        if isinstance(data.get("stats"), dict):
            merged["stats"] = data["stats"]
    return Record(record.id, record.base_id, record.name, record.label, record.category,
                  merged, record.file, record.form_id, record.form_kind, record.form_tier)


def trait_map_at(records: list[Record], schema: SchemaInfo, repo: Path, cards_dir: Path,
                 when: datetime | None = None) -> dict:
    """Trait map as the cards stood at ``when``. Read-only. ALL is the current cards."""
    if when is None:
        mapped = trait_map(records, schema)
        mapped["at"] = "ALL"
        mapped["note"] = (
            (mapped.get("note") or "") + " Map at a date uses card git history. Read-only."
        ).strip()
        return mapped
    dated = []
    missing = []
    for record in records:
        if record.is_form:
            continue
        card_rel = _card_rel(cards_dir, repo, record)
        data = _card_at(repo, card_rel, when)
        if not data:
            missing.append(record.id)
            dated.append(_record_from_card(record, {"stats": {}}))
            continue
        dated.append(_record_from_card(record, data))
    mapped = trait_map(dated, schema)
    mapped["at"] = when.isoformat()
    mapped["missing_history"] = missing
    mapped["note"] = (
        "Cells follow card git history at this date. A cell that was always empty "
        "is distinct from one just filled. Cards are not written."
    )
    return mapped


def trait_map_windows(records: list[Record], schema: SchemaInfo, repo: Path,
                      cards_dir: Path, now: datetime | None = None) -> dict:
    now = now or datetime.now(UTC)
    windows = {}
    for name, days in WINDOW_DAYS.items():
        when = None if days is None else datetime.fromtimestamp(now.timestamp() - days * 86400, tz=UTC)
        windows[name] = trait_map_at(records, schema, repo, cards_dir, when)
    return {
        "windows": windows,
        "control": list(WINDOW_DAYS),
        "note": "1W/1M/3M/1Y/ALL drives the map from card git history. Read-only.",
    }


def _studio_root() -> Path:
    env = __import__("os").environ.get("ROGUE_PLAY_DATA")
    if env:
        return Path(env) / "studio"
    return Path.home() / "RoguePlay-Data" / "studio"


def accepted_measurements(records: list[Record], studio: Path | None = None) -> dict:
    """B38: optional circumference fields, only from accepted proposals. Never writes a card."""
    root = (studio or _studio_root()) / "proposals"
    rows = []
    if root.is_dir():
        known = {r.id for r in records if not r.is_form}
        for folder in sorted(p for p in root.iterdir() if p.is_dir()):
            if folder.name not in known:
                continue
            for path in sorted(folder.glob("*.json")):
                try:
                    payload = json.loads(path.read_text(encoding="utf-8"))
                except (OSError, json.JSONDecodeError):
                    continue
                if not isinstance(payload, dict) or payload.get("state") != "accepted":
                    continue
                after = payload.get("after") if isinstance(payload.get("after"), dict) else {}
                found = {key: after[key] for key in CIRCUMFERENCE_KEYS if key in after}
                rows.append({
                    "id": folder.name,
                    "proposal": path.name,
                    "circumference": found,
                    "has_circumference": bool(found),
                })
    return {
        "accepted": rows,
        "count": len(rows),
        "fields": list(CIRCUMFERENCE_KEYS),
        "note": (
            "Optional circumference fields are read only from accepted proposals. "
            "Cards and the schema are not changed. Width and depth on a proposal "
            "are not treated as circumference."
        ),
    }


def trajectories(records: list[Record], schema: SchemaInfo, repo: Path, cards_dir: Path) -> dict:
    """B31: each card's height-class × build path from git history. Read-only."""
    rows = []
    missing = []
    for record in records:
        if record.is_form:
            continue
        card_rel = _card_rel(cards_dir, repo, record)
        log = _git(repo, "log", "--follow", "--format=%H%x09%cI", "--", card_rel)
        if not log:
            missing.append(record.id)
            continue
        path = []
        last = None
        commits = []
        for line in log.splitlines():
            if "\t" not in line:
                continue
            commit, stamp = line.split("\t", 1)
            commits.append((commit, stamp.strip()))
        commits.reverse()
        for commit, stamp in commits:
            blob = _git(repo, "show", f"{commit}:{card_rel}")
            if blob is None:
                continue
            stats = (_front_matter(blob).get("stats") or {})
            if not isinstance(stats, dict):
                continue
            cell = {
                "x": stats.get("height_class"),
                "y": stats.get("build"),
                "split": stats.get("bust"),
            }
            key = (cell["x"], cell["y"], cell["split"])
            if key == last:
                continue
            last = key
            path.append({"commit": commit[:12], "at": stamp, "cell": cell})
        if not path:
            missing.append(record.id)
            continue
        rows.append({"id": record.id, "path": path, "steps": len(path)})
    return {
        "characters": rows,
        "missing_history": missing,
        "note": (
            "Trajectories follow card git history. A card with no history is listed "
            "as missing. Cards are not written."
            if rows or missing else
            "Card git history is missing, so trajectories are not drawn."
        ),
    }
