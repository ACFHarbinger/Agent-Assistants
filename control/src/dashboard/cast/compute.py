"""Counts, age bands, coverage, diversity, TBD report and design suggestions."""
from __future__ import annotations

import math
import re
from collections import Counter
from statistics import mean, median

from .parser import NONE, TBD, UNSET, Record
from .schema import Field, SchemaInfo

# Gaps, crowding and design suggestions for these fields use the 5-year age-band
# chart, not the schema's decade labels ("40s", "50s").
AGE_BAND_FIELDS = frozenset({"apparent_age"})


def _cats(records: list[Record]) -> Counter:
    return Counter(r.category for r in records)


def _tokens(value):
    """Yield each countable token. A list or tuple is many values, never one combined key."""
    if value is None:
        return
    if isinstance(value, (list, tuple, set, frozenset)):
        if not value:
            yield NONE
            return
        for item in value:
            if item is None:
                continue
            yield item
        return
    yield value


def field_counts(records: list[Record], fld: Field) -> dict:
    """Count one field. TBD (null) and unset (key absent) are their own buckets, never dropped.

    Multi-value fields (tags, lists) count each token once per character, not the set as a whole.
    """
    n = len(records)
    buckets: dict = {v: [] for v in fld.values}
    tbd: list[Record] = []
    unset: list[Record] = []
    for r in records:
        state, value = r.state(fld.path)
        if state == "tbd":
            tbd.append(r)
        elif state == "unset":
            unset.append(r)
        else:
            seen = []
            for item in _tokens(value):
                if item in seen:
                    continue
                seen.append(item)
                buckets.setdefault(item, []).append(r)
    decided = n - len(tbd) - len(unset)

    def row(value, members):
        return {"value": value, "count": len(members), "share": round(len(members) / n, 4) if n else 0.0,
                "share_decided": round(len(members) / decided, 4) if decided else 0.0,
                "by_category": dict(_cats(members)), "ids": [m.id for m in members]}

    rows = [row(v, m) for v, m in buckets.items()]
    if fld.kind == "tags":
        rows.sort(key=lambda x: (-x["count"], str(x["value"])))
    return {"path": fld.path, "kind": fld.kind, "n": n, "decided": decided, "values": rows,
            "tbd": row(TBD, tbd), "unset": row(UNSET, unset)}


def entropy(counts: list[int], k: int | None = None) -> float | None:
    """Normalised Shannon entropy in [0, 1]; k is the number of possible values."""
    total = sum(counts)
    k = k if k is not None else len([c for c in counts if c])
    if total == 0 or k < 2:
        return None
    h = -sum(c / total * math.log(c / total) for c in counts if c)
    return round(h / math.log(k), 4)


def diversity(counts: dict, fld: Field, min_decided: int = 0) -> dict:
    """Score is None when too few characters have decided the field to say anything.

    Tag and multi fields use per-token counts from field_counts, so two characters
    who share a tag are alike on that tag even when the rest of their sets differ.
    """
    rows = [v for v in counts["values"] if v["value"] != NONE]
    k = len(fld.values) if fld.kind != "tags" else None
    score = entropy([v["count"] for v in rows], k) if counts["decided"] >= max(min_decided, 1) else None
    return {"path": fld.path, "score": score, "decided": counts["decided"], "possible": len(fld.values) or len(rows),
            "used": sum(1 for v in rows if v["count"])}


def coverage(counts: dict, fld: Field, cfg: dict) -> dict:
    """Gaps (allowed values nobody has) and crowding (values too many have)."""
    ignore = set(cfg.get("gap_ignore_values", []))
    judged = counts["decided"] >= cfg.get("min_decided", 0)
    gaps, crowded = [], []
    if fld.kind != "tags":
        gaps = [v["value"] for v in counts["values"] if v["count"] == 0 and v["value"] not in ignore]
    if judged and fld.path not in cfg.get("no_crowding_fields", []):
        for v in counts["values"]:
            if v["value"] in ignore or v["value"] == NONE:
                continue
            over_share = v["share_decided"] > cfg.get("max_share", 1)
            over_count = v["count"] > cfg.get("max_count", 10 ** 9)
            if over_share or over_count:
                crowded.append({"value": v["value"], "count": v["count"], "share": v["share_decided"],
                                "why": "share" if over_share else "count"})
    return {"path": fld.path, "judged": judged, "gaps": gaps, "crowded": crowded}


def _apparent_to_age(label: str | None, offsets: dict) -> int | None:
    if label is None:
        return None
    text = str(label)
    span = re.fullmatch(r"(\d+)[-–](\d+)", text)
    if span:
        return (int(span.group(1)) + int(span.group(2))) // 2
    m = re.fullmatch(r"(?:([a-z]+)-)?(\d+)s", text)
    if not m:
        return None
    return int(m.group(2)) + int(offsets.get(m.group(1) or "default", offsets.get("default", 5)))


def _numeric_age(record: Record, path: str) -> int | None:
    state, value = record.state(path)
    if state != "value" or value is None:
        return None
    try:
        return int(value)
    except (TypeError, ValueError):
        return None


def _stated_age(record: Record):
    """First numeric age the card states. `true_age` is optional and not required by the schema."""
    for path in ("true_age", "age"):
        value = _numeric_age(record, path)
        if value is not None:
            return value
    return None


def resolved_age(record: Record, offsets: dict, *, prefer_true: bool = True) -> tuple[int | None, bool]:
    """Numeric years, else an estimate from apparent_age (marked).

    prefer_true=True (the #429 default) is years lived: true_age, then age, then the band.
    prefer_true=False is the adult look: age, then the band, ignoring true_age.
    """
    if prefer_true:
        stated = _stated_age(record)
        if stated is not None:
            return stated, False
    else:
        look = _numeric_age(record, "age")
        if look is not None:
            return look, False
    est = _apparent_to_age(record.value("apparent_age"), offsets)
    return (est, True) if est is not None else (None, False)


def age_band_coverage(age: dict, cfg: dict, path: str = "apparent_age") -> dict:
    """Gaps and crowding over the same 5-year bands as the age chart."""
    ignore = set(cfg.get("gap_ignore_values", []))
    decided = sum(b["count"] for b in age["bands"])
    judged = decided >= cfg.get("min_decided", 0)
    gaps = [b["label"] for b in age["bands"] if b["count"] == 0 and b["label"] not in ignore]
    crowded = []
    if judged and path not in cfg.get("no_crowding_fields", []):
        for b in age["bands"]:
            if not b["count"] or b["label"] in ignore:
                continue
            share = round(b["count"] / decided, 4) if decided else 0.0
            over_share = share > cfg.get("max_share", 1)
            over_count = b["count"] > cfg.get("max_count", 10 ** 9)
            if over_share or over_count:
                crowded.append({"value": b["label"], "count": b["count"], "share": share,
                                "why": "share" if over_share else "count"})
    return {"path": path, "judged": judged, "gaps": gaps, "crowded": crowded}


def _band_list(lo: int, hi: int, width: int, overflow: list | None) -> list[dict]:
    edges = [lo] + [x for x in range((lo // width + 1) * width, hi, width)]
    bands = [{"lo": a, "hi": (b - 1), "label": f"{a}–{b - 1}", "count": 0, "estimated": 0,
              "by_category": {}, "ids": []}
             for a, b in zip(edges, edges[1:] + [hi + 1])]
    for pair in overflow or []:
        if not pair:
            continue
        start = int(pair[0])
        end = pair[1] if len(pair) > 1 else None
        if end is None:
            label, stop = f"{start}+", 10 ** 9
        else:
            stop = int(end)
            label = f"{start}–{stop}"
        bands.append({"lo": start, "hi": stop, "label": label, "count": 0, "estimated": 0,
                      "by_category": {}, "ids": []})
    return bands


def ages(records: list[Record], schema: SchemaInfo, cfg: dict, *, field: str = "age") -> dict:
    """5-year bands over the schema's age range. Apparent age stands in for a null age, and is marked.

    field='age' is the adult look (age, then the band). field='true_age' is years lived
    (true_age, then age, then the band) and appends overflow bands so centuries do not
    collapse into the last mortal band.
    """
    lo, hi = schema.age_min or 18, schema.age_max or 60
    width = int(cfg.get("band_width", 5))
    overflow = cfg.get("overflow") if field == "true_age" else None
    bands = _band_list(lo, hi, width, overflow)
    known: dict[str, list] = {}
    tbd: list[str] = []
    estimated: list[str] = []
    offsets = cfg.get("apparent_offsets", {})
    prefer_true = field == "true_age"
    for r in records:
        age, est = resolved_age(r, offsets, prefer_true=prefer_true)
        if age is None:
            tbd.append(r.id)
            continue
        if est:
            estimated.append(r.id)
        known.setdefault(r.category, []).append(age)
        band = next((b for b in bands if b["lo"] <= age <= b["hi"]), bands[-1])
        band["count"] += 1
        band["estimated"] += int(est)
        band["by_category"][r.category] = band["by_category"].get(r.category, 0) + 1
        band["ids"].append(r.id)

    def stats(values):
        return {"n": len(values), "mean": round(mean(values), 1), "median": median(values),
                "min": min(values), "max": max(values)} if values else {"n": 0}

    everyone = [a for v in known.values() for a in v]
    return {"field": field, "bands": bands, "overall": stats(everyone),
            "by_category": {c: stats(v) for c, v in sorted(known.items())},
            "estimated_ids": estimated, "tbd_ids": tbd,
            "empty_bands": [b["label"] for b in bands if not b["count"]]}


def _nulls(node, path: str = ""):
    if node is None:
        yield path
    elif isinstance(node, dict):
        for key, value in node.items():
            yield from _nulls(value, f"{path}.{key}" if path else key)
    elif isinstance(node, list):
        for i, value in enumerate(node):
            if isinstance(value, (dict, list)) or value is None:
                yield from _nulls(value, f"{path}[{i}]")


def tbd_report(records: list[Record], schema: SchemaInfo, cfg: dict, weights: dict) -> dict:
    """What is undecided (null, or named in `open`), ranked by how much it blocks the statistics."""
    ignore = tuple(cfg.get("ignore_paths", []))
    counted = {f.path for f in schema.fields} | {"age"}

    def weight(path: str) -> float:
        if path in weights:
            return weights[path]
        return cfg.get("default_weight", 1) if path in counted else cfg.get("prose_weight", 0.5)

    per_field: dict[str, dict] = {}
    per_char = []
    for r in records:
        if r.is_form:
            continue
        nulls = [p for p in _nulls(r.data) if not p.startswith(ignore)]
        if "age" in nulls and (r.value("apparent_age") is not None or r.value("true_age") is not None):
            nulls.remove("age")
        if "true_age" in nulls and (r.value("age") is not None or r.value("apparent_age") is not None):
            nulls.remove("true_age")
        listed = [p for p in (r.value("open") or []) if p not in nulls]
        paths = sorted(set(nulls) | set(listed))
        score = round(sum(weight(p) for p in paths), 2)
        per_char.append({"id": r.id, "label": r.label, "category": r.category, "count": len(paths), "score": score,
                         "null": sorted(nulls), "open_with_value": sorted(listed)})
        for p in paths:
            row = per_field.setdefault(p, {"path": p, "count": 0, "weight": weight(p), "ids": []})
            row["count"] += 1
            row["ids"].append(r.id)
    fields = sorted(per_field.values(), key=lambda x: (-x["count"] * x["weight"], x["path"]))
    for row in fields:
        row["score"] = round(row["count"] * row["weight"], 2)
    per_char.sort(key=lambda x: (-x["score"], x["id"]))
    return {"total": sum(c["count"] for c in per_char), "characters": per_char, "fields": fields}


def design_next(all_counts: dict, schema: SchemaInfo, cover: dict, age: dict, cfg: dict, cov_cfg: dict) -> dict:
    """Trait values a new character could take to raise diversity the most. No names are proposed."""
    skip = set(cfg.get("exclude_fields", [])) | set(cov_cfg.get("exclude_fields", []))
    ignore = set(cov_cfg.get("gap_ignore_values", []))
    take = []
    for fld in schema.fields:
        # Decade labels such as "40s" are not suggested; empty_age_bands uses the chart.
        if fld.kind != "enum" or fld.path in skip or fld.path in AGE_BAND_FIELDS:
            continue
        counts = all_counts[fld.path]
        rows = [v for v in counts["values"]]
        base = entropy([v["count"] for v in rows], len(fld.values)) or 0.0
        gains: dict[float, list] = {}
        for i, v in enumerate(rows):
            if v["value"] in ignore:
                continue
            bumped = [x["count"] + (1 if j == i else 0) for j, x in enumerate(rows)]
            gain = round((entropy(bumped, len(fld.values)) or 0.0) - base, 4)
            gains.setdefault(gain, []).append(v["value"])
        if gains:
            best = max(gains)
            if best > 0:
                unused = [v for v in gains[best] if next(x for x in rows if x["value"] == v)["count"] == 0]
                take.append({"path": fld.path, "values": gains[best], "gain": best, "unused": bool(unused),
                             "diversity": base})
    take.sort(key=lambda x: (-x["gain"], x["path"]))
    avoid = [{"path": p, **c} for p, cov in cover.items() if p not in skip for c in cov["crowded"]]
    avoid.sort(key=lambda x: (-x["share"], x["path"]))
    floor = cfg.get("min_age", 0)
    empty = [b["label"] for b in age["bands"] if not b["count"] and b["hi"] >= floor]
    return {"take": take[: cfg.get("top", 12)], "avoid": avoid, "empty_age_bands": empty}
