"""Read-only catalog aggregates for VIZ-STUDIO M3 Track B.

The live encrypted catalog is not opened here. Counts come from a synthetic
fixture with invented ids. Names never appear. Nothing is written.

Q2 Option B (keep, link, hide) would rewrite catalog rows, so this module
only lists review ids. Q4 returns aggregate counts. Cell data is inherited
through an existing game_inspirations link; a listing with no link has no cell.
"""
from __future__ import annotations

import json
from pathlib import Path

from .parser import Record
from .schema import SchemaInfo
from .studio_stats import TRAIT_SPLIT, TRAIT_X, TRAIT_Y, _decided, trait_map

HERE = Path(__file__).resolve().parent
FIXTURE = HERE / "library_fixture.json"
IMAGE_ROOT = HERE
CHARACTER_STATUSES = ("Concept", "Reference", "Archived", "Dropped", "Active")
GAME_STATUSES = ("Active", "Concept", "Archived")
DONOR_ROLES = ("body type", "face", "hair", "outfit", "palette")
WINDOWS_NOTE = (
    "Aggregate counts from the synthetic catalog fixture. "
    "The live catalog was not opened. Drill-down is later."
)


def load_fixture(path: Path | None = None) -> dict:
    data = json.loads((path or FIXTURE).read_text(encoding="utf-8"))
    if not isinstance(data, dict):
        raise ValueError("catalog fixture must be an object")
    return data


def image_bytes(image_id: str, fixture: dict | None = None) -> tuple[bytes, str] | None:
    """Return (bytes, content type) for a synthetic catalog image id."""
    data = fixture or load_fixture()
    rel = (data.get("images") or {}).get(image_id)
    if not isinstance(rel, str) or not rel or "/" in image_id or ".." in image_id:
        return None
    target = (IMAGE_ROOT / rel).resolve()
    root = IMAGE_ROOT.resolve()
    if not target.is_relative_to(root) or not target.is_file():
        return None
    raw = target.read_bytes()
    if raw.startswith(b"\x89PNG\r\n\x1a\n"):
        return raw, "image/png"
    if raw.startswith(b"\xff\xd8\xff"):
        return raw, "image/jpeg"
    return None


def _characters(data: dict) -> list[dict]:
    return [row for row in data.get("listings") or []
            if isinstance(row, dict) and row.get("kind") == "character"]


def _card_cells(records: list[Record]) -> dict[str, tuple]:
    cells = {}
    for record in records:
        if record.is_form:
            continue
        cells[record.id] = (
            _decided(record, TRAIT_X),
            _decided(record, TRAIT_Y),
            _decided(record, TRAIT_SPLIT),
        )
    return cells


def _inherit_cells(data: dict, records: list[Record]) -> dict[str, dict]:
    """Give a listing a cell only through a game_inspirations link to a card."""
    games = {row["id"]: row for row in data.get("games") or [] if isinstance(row, dict)}
    cards = _card_cells(records)
    inherited: dict[str, dict] = {}
    for link in data.get("inspirations") or []:
        if not isinstance(link, dict):
            continue
        listing_id = link.get("character")
        game = games.get(link.get("game"))
        if not listing_id or game is None:
            continue
        card_id = game.get("card")
        cell = cards.get(card_id)
        if not cell or cell[0] is None or cell[1] is None:
            inherited.setdefault(listing_id, {
                "listing": listing_id, "cell": None, "via": game.get("id"),
                "reason": "linked card has no decided height class and build",
            })
            continue
        inherited[listing_id] = {
            "listing": listing_id,
            "cell": {"x": cell[0], "y": cell[1], "split": cell[2]},
            "via": game.get("id"),
            "role": link.get("role"),
            "reason": "inherited through game_inspirations",
        }
    return inherited


def migration_review(data: dict | None = None) -> dict:
    """Q2 Option B review lists. Does not apply the migration."""
    data = data or load_fixture()
    listings = _characters(data)
    games = [row for row in data.get("games") or [] if isinstance(row, dict)]
    linked = {link.get("character") for link in data.get("inspirations") or []
              if isinstance(link, dict) and link.get("character")}
    active = sorted(row["id"] for row in listings if row.get("status") == "Active")
    archived = sorted(row["id"] for row in listings if row.get("status") == "Archived")
    unlinked_refs = sorted(
        row["id"] for row in listings
        if row.get("status") == "Reference" and row["id"] not in linked
    )
    return {
        "option": "B",
        "action": "keep, link, and hide",
        "applied": False,
        "reason": (
            "Applying Option B would rewrite catalog rows (keep the listing, "
            "add a game link, hide it from Characters). Review lists only."
        ),
        "game_characters_keep_own_set": list(GAME_STATUSES),
        "characters_after": ["Concept", "Reference", "Archived", "Dropped"],
        "active_to_review": active,
        "archived_to_review": archived,
        "reference_without_link": unlinked_refs,
        "game_ids": sorted(row["id"] for row in games),
        "counts": {
            "active": len(active),
            "archived": len(archived),
            "reference_without_link": len(unlinked_refs),
            "games": len(games),
        },
        "silent_changes": False,
    }


def _status_counts(listings: list[dict]) -> dict[str, int]:
    counts = {status: 0 for status in CHARACTER_STATUSES}
    for row in listings:
        status = row.get("status")
        if status in counts:
            counts[status] += 1
        else:
            counts["other"] = counts.get("other", 0) + 1
    return counts


def _flow(data: dict, listings: list[dict]) -> dict:
    sources = {row["id"]: row for row in data.get("sources") or [] if isinstance(row, dict)}
    by_source: dict[str, dict[str, int]] = {}
    for row in listings:
        source = row.get("source") or "sf-unknown"
        bucket = by_source.setdefault(source, {status: 0 for status in CHARACTER_STATUSES})
        status = row.get("status")
        if status in bucket:
            bucket[status] += 1
    edges = []
    for source, counts in sorted(by_source.items()):
        for status, count in counts.items():
            if count:
                edges.append({"from": source, "to": status, "count": count})
    games = [row for row in data.get("games") or [] if isinstance(row, dict)]
    linked_games = {link.get("game") for link in data.get("inspirations") or []
                    if isinstance(link, dict)}
    return {
        "sources": len(sources),
        "listings": len(listings),
        "edges": edges,
        "to_game": len(linked_games),
        "games": len(games),
        "dropped_present": any(row.get("status") == "Dropped" for row in listings),
        "note": "Dropped appears only after the status migration. Counts use kind=character.",
    }


def _bubbles(data: dict, listings: list[dict]) -> list[dict]:
    images = data.get("images") or {}
    by_source: dict[str, list[dict]] = {}
    for row in listings:
        by_source.setdefault(row.get("source") or "sf-unknown", []).append(row)
    games_for_source: dict[str, set] = {}
    listing_source = {row["id"]: row.get("source") for row in listings}
    for link in data.get("inspirations") or []:
        if not isinstance(link, dict):
            continue
        source = listing_source.get(link.get("character"))
        if source and link.get("game"):
            games_for_source.setdefault(source, set()).add(link["game"])
    bubbles = []
    for source, rows in sorted(by_source.items()):
        mix = _status_counts(rows)
        image_count = sum(len(row.get("images") or []) for row in rows)
        concepts = mix.get("Concept", 0)
        refs = mix.get("Reference", 0)
        converted = refs + mix.get("Archived", 0)
        bubbles.append({
            "id": source,
            "listings": len(rows),
            "images": image_count,
            "status_mix": mix,
            "saturation": len(games_for_source.get(source, ())),
            "yield_to_reference": (refs / len(rows)) if rows else 0.0,
            "unmined": concepts + mix.get("Archived", 0),
            "kept_images": sum(1 for row in rows for image in row.get("images") or []
                               if image in images),
            "converted": converted,
        })
    return bubbles


def _lineage(data: dict) -> list[dict]:
    assets = [row for row in data.get("assets") or [] if isinstance(row, dict)]
    links = [row for row in data.get("inspirations") or [] if isinstance(row, dict)]
    rows = []
    for game in data.get("games") or []:
        if not isinstance(game, dict):
            continue
        gid = game["id"]
        rows.append({
            "game": gid,
            "card": game.get("card"),
            "assets": [
                {"id": asset["id"], "kind": asset.get("kind"),
                 "version": asset.get("version"), "state": asset.get("state"),
                 "canonical": bool(asset.get("canonical"))}
                for asset in assets if asset.get("game") == gid
            ],
            "sources": [
                {"listing": link.get("character"), "image": link.get("ref"),
                 "role": link.get("role")}
                for link in links if link.get("game") == gid
            ],
        })
    return rows


def _coverage(records: list[Record], data: dict, repo: Path | None) -> dict:
    games = {row.get("card"): row for row in data.get("games") or [] if isinstance(row, dict)}
    linked_cards = set()
    for link in data.get("inspirations") or []:
        if not isinstance(link, dict):
            continue
        game = next((g for g in data.get("games") or []
                     if isinstance(g, dict) and g.get("id") == link.get("game")), None)
        if game and game.get("card"):
            linked_cards.add(game["card"])
    rows = []
    missing = {"refs": 0, "concept": 0, "model": 0}
    by_group = {"Staff": 0, "Enemies": 0, "Playable": 0, "other": 0}
    group_of = {"staff": "Staff", "playable": "Playable",
                "boss": "Enemies", "elite": "Enemies", "enemy": "Enemies"}
    for record in records:
        if record.is_form:
            continue
        art = record.value("art") or {}
        has_concept = bool(art.get("locks"))
        has_model = False
        if repo is not None:
            folder = repo / "game/art/models/characters" / record.base_id
            has_model = folder.is_dir() and any(folder.rglob("*.glb"))
        has_refs = record.id in linked_cards
        group = group_of.get(record.category, "other")
        by_group[group] = by_group.get(group, 0) + 1
        if not has_refs:
            missing["refs"] += 1
        if not has_concept:
            missing["concept"] += 1
        if not has_model:
            missing["model"] += 1
        rows.append({
            "id": record.id,
            "group": group,
            "refs": has_refs,
            "concept": has_concept,
            "model": has_model,
            "game": (games.get(record.id) or {}).get("id"),
        })
    return {
        "characters": rows,
        "missing": missing,
        "by_group": by_group,
        "note": (
            "UNIFIED-ASSET-DB already shows Game characters, versions, lineage "
            "and coverage on the References screen. This is the Cast summary. "
            "Refs need a catalog link. Rig and animations stay on that Coverage tab."
        ),
    }


def _donors(data: dict) -> dict:
    listings = {row["id"]: row for row in _characters(data)}
    used = {role: set() for role in DONOR_ROLES}
    unused = {role: [] for role in DONOR_ROLES}
    for link in data.get("inspirations") or []:
        if not isinstance(link, dict):
            continue
        role = link.get("role")
        listing = link.get("character")
        if role in used and listing:
            used[role].add(listing)
    for listing_id, row in listings.items():
        if row.get("status") not in {"Reference", "Archived", "Concept"}:
            continue
        for role in DONOR_ROLES:
            if listing_id not in used[role]:
                unused[role].append(listing_id)
    return {
        "roles": [
            {"role": role, "used": len(used[role]), "unused": len(unused[role]),
             "unused_ids": sorted(unused[role])}
            for role in DONOR_ROLES
        ],
        "note": "Donor lens uses game_inspirations roles. Counts and opaque ids only.",
    }


def _motifs(records: list[Record], data: dict) -> dict:
    cast_tags: dict[str, int] = {}
    for record in records:
        if record.is_form:
            continue
        for path in ("stats.features", "personality.traits", "preferences.romance_tags"):
            values = _decided(record, path) or []
            if isinstance(values, str):
                values = [values]
            if not isinstance(values, list):
                continue
            for tag in values:
                if isinstance(tag, str):
                    cast_tags[tag] = cast_tags.get(tag, 0) + 1
    library_tags: dict[str, int] = {}
    for row in _characters(data):
        for tag in row.get("tags") or []:
            if isinstance(tag, str):
                library_tags[tag] = library_tags.get(tag, 0) + 1
    motifs = sorted(set(cast_tags) | set(library_tags))
    rows = []
    for tag in motifs:
        supply = library_tags.get(tag, 0)
        use = cast_tags.get(tag, 0)
        rows.append({
            "motif": tag,
            "library": supply,
            "cast": use,
            "unmined": supply > 0 and use == 0,
        })
    return {
        "rows": rows,
        "unmined": [row["motif"] for row in rows if row["unmined"]],
        "note": "Card tags against reference tags. No embeddings.",
    }


def _brief_match(records: list[Record], schema: SchemaInfo, data: dict,
                 inherited: dict[str, dict], traits: dict | None = None) -> dict:
    wanted = traits or {}
    exploit, explore = [], []
    listings = _characters(data)
    cards = [r for r in records if not r.is_form]
    for record in cards:
        matched, missed, unknown = [], [], []
        for path, value in wanted.items():
            decided = _decided(record, path)
            if decided is None:
                unknown.append(path)
            elif decided == value:
                matched.append(path)
            else:
                missed.append(path)
        exploit.append({
            "id": record.id, "kind": "design",
            "matched": matched, "missed": missed, "unknown": unknown,
            "score": len(matched) - len(missed),
        })
    history = {row.get("listing"): row for row in data.get("history") or []
               if isinstance(row, dict)}
    for row in listings:
        cell = inherited.get(row["id"], {}).get("cell")
        matched, missed, unknown = [], [], []
        for path, value in wanted.items():
            axis = {"stats.height_class": "x", "stats.build": "y", "stats.bust": "split"}.get(path)
            if axis is None or cell is None:
                unknown.append(path)
            elif cell.get(axis) == value:
                matched.append(path)
            elif cell.get(axis) is None:
                unknown.append(path)
            else:
                missed.append(path)
        reward = 0
        past = history.get(row["id"]) or {}
        if past.get("current") == "Reference":
            reward = 1
        elif past.get("current") == "Dropped":
            reward = -1
        card = {
            "id": row["id"],
            "kind": "listing",
            "status": row.get("status"),
            "matched": matched,
            "missed": missed,
            "unknown": unknown,
            "cell": cell,
            "no_cell": cell is None,
            "reward": reward,
            "images": list(row.get("images") or []),
            "score": len(matched) - len(missed) + reward,
        }
        if row.get("status") in {"Reference", "Archived"}:
            exploit.append(card)
        elif row.get("status") == "Concept":
            explore.append(card)
    exploit.sort(key=lambda item: (-item["score"], item["id"]))
    explore.sort(key=lambda item: (-item["score"], item["id"]))
    return {
        "exploit": exploit,
        "explore": explore,
        "note": (
            "Unknown stays apart from a miss. Rewards come from status history. "
            "A listing with no inherited cell reports no_cell."
        ),
    }


def aggregates(records: list[Record], schema: SchemaInfo, repo: Path | None = None,
               fixture: dict | None = None, traits: dict | None = None) -> dict:
    data = fixture or load_fixture()
    listings = _characters(data)
    inherited = _inherit_cells(data, records)
    mapped = trait_map(records, schema)
    cells = []
    no_cell = []
    for row in listings:
        info = inherited.get(row["id"])
        if info and info.get("cell"):
            cells.append({
                "listing": row["id"],
                "status": row.get("status"),
                "x": info["cell"]["x"],
                "y": info["cell"]["y"],
                "via": info.get("via"),
            })
        else:
            no_cell.append({
                "listing": row["id"],
                "status": row.get("status"),
                "reason": (info or {}).get("reason") or "reference has no cell",
            })
    cell_counts: dict[tuple, dict[str, int]] = {}
    for item in cells:
        key = (item["x"], item["y"])
        bucket = cell_counts.setdefault(key, {"Reference": 0, "Archived": 0, "Concept": 0})
        if item["status"] in bucket:
            bucket[item["status"]] += 1
    overlay = []
    for cell in mapped["cells"] + [{"x": e["x"], "y": e["y"], "count": 0} for e in mapped["empty"]]:
        extra = cell_counts.get((cell["x"], cell["y"]), {})
        overlay.append({
            "x": cell["x"], "y": cell["y"],
            "game": cell.get("count", 0),
            "Reference": extra.get("Reference", 0),
            "Archived": extra.get("Archived", 0),
            "Concept": extra.get("Concept", 0),
        })
    unused_concepts = []
    for row in listings:
        if row.get("status") != "Concept":
            continue
        unused_concepts.append({
            "listing": row["id"],
            "source": row.get("source") or "sf-unknown",
            "no_cell": row["id"] not in inherited or not (inherited.get(row["id"]) or {}).get("cell"),
        })
    status = _status_counts(listings)
    decided_cells = sum(1 for row in overlay if row["game"] or row["Reference"] or row["Archived"])
    total_cells = max(len(overlay), 1)
    recent_refs = status.get("Reference", 0)
    recent_new = sum(1 for row in listings if row.get("source") == "sf-unused")
    gauges = {
        "coverage": round(decided_cells / total_cells, 4),
        "exploration_ratio": round(recent_new / max(len(listings), 1), 4),
        "concepts_waiting": status.get("Concept", 0),
        "references": recent_refs,
    }
    return {
        "live_catalog_opened": False,
        "source": "synthetic_fixture",
        "note": WINDOWS_NOTE,
        "counts": {
            "sources": len(data.get("sources") or []),
            "listings": len(listings),
            "games": len(data.get("games") or []),
            "images": len(data.get("images") or {}),
            "inspirations": len(data.get("inspirations") or []),
            "status": status,
        },
        "migration": migration_review(data),
        "cells": overlay,
        "inherited": cells,
        "no_cell": no_cell,
        "unused_concepts": unused_concepts,
        "flow": _flow(data, listings),
        "bubbles": _bubbles(data, listings),
        "lineage": _lineage(data),
        "versions": [
            {"id": asset["id"], "game": asset.get("game"), "kind": asset.get("kind"),
             "version": asset.get("version"), "state": asset.get("state"),
             "canonical": bool(asset.get("canonical"))}
            for asset in data.get("assets") or [] if isinstance(asset, dict)
        ],
        "coverage": _coverage(records, data, repo),
        "donors": _donors(data),
        "motifs": _motifs(records, data),
        "matcher": _brief_match(records, schema, data, inherited, traits),
        "gauges": gauges,
        "images": sorted((data.get("images") or {}).keys()),
        "m4": _m4(records, schema, data, inherited, repo),
    }


def _m4(records: list[Record], schema: SchemaInfo, data: dict,
        inherited: dict[str, dict], repo: Path | None) -> dict:
    from . import m4_stats, studio_stats

    payload = m4_stats.bundle(records, schema, data, inherited, repo)
    if repo is not None:
        payload["trajectories"] = studio_stats.trajectories(
            records, schema, repo, repo / "docs/design/characters")
    else:
        payload["trajectories"] = {
            "characters": [],
            "missing_history": [r.id for r in records if not r.is_form],
            "note": "Card git history is missing, so trajectories are not drawn.",
        }
    payload["lines"] = [
        payload["near_miss"]["note"],
        payload["pairwise"]["note"],
        payload["constellation"]["note"],
        payload["calibration"]["note"],
        payload["reasons"]["note"],
        payload["set_completion"]["note"],
        payload["contrasts"]["note"],
        payload["recipe"]["note"],
        payload["source_loss"]["note"],
        payload["freshness"]["note"],
        payload["scenario"]["note"],
        payload["trajectories"]["note"],
        payload["measured_refs"]["note"],
        payload["shape_lookalikes"]["note"],
        payload["stylisation"]["note"],
    ]
    return payload
