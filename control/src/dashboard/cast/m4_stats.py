"""VIZ-STUDIO M4 Track B numbers from cards, files and the synthetic fixture.

Read-only. The live catalog is not opened. Pairwise picks, scores and reasons
are not stored. Unknown stays apart from a miss. Names stay out: counts and
opaque ids only.
"""
from __future__ import annotations

from pathlib import Path

from .parser import Record
from .preference_store import NOTE as STORE_NOTE
from .preference_store import empty_store
from .schema import SchemaInfo
from .studio_stats import TRAIT_SPLIT, TRAIT_X, TRAIT_Y, _decided, trait_map

RECIPE_SLOTS = (
    ("body", "body type"),
    ("face_hair", "face"),
    ("outfit", "outfit"),
    ("palette", "palette"),
)
GROUP_OF = {"staff": "Staff", "playable": "Playable",
            "boss": "Enemies", "elite": "Enemies", "enemy": "Enemies"}


def _characters(data: dict) -> list[dict]:
    return [row for row in data.get("listings") or []
            if isinstance(row, dict) and row.get("kind") == "character"]


def _axis_cell(record: Record) -> dict | None:
    x, y, split = _decided(record, TRAIT_X), _decided(record, TRAIT_Y), _decided(record, TRAIT_SPLIT)
    if x is None or y is None:
        return None
    return {"x": x, "y": y, "split": split}


def near_miss(store: dict | None = None) -> dict:
    store = store or empty_store()
    return {
        "items": [],
        "empty": True,
        "store_accepted": False,
        "note": "Near-miss shelf is empty until a score store exists. " + STORE_NOTE,
        "wrong_for_character": [],
        "weak_image": [],
    }


def pairwise_pair(data: dict) -> dict:
    listings = [row["id"] for row in _characters(data)]
    left = listings[0] if listings else None
    right = listings[1] if len(listings) > 1 else None
    return {
        "left": left,
        "right": right,
        "winner": None,
        "persisted": False,
        "store_accepted": False,
        "note": (
            "A pair can be shown. A winner stays in this session only. "
            "The pick is not persisted. " + STORE_NOTE
        ),
    }


def constellation(store: dict | None = None) -> dict:
    store = store or empty_store()
    picks = store.get("pairwise") or []
    return {
        "links": [],
        "drawn": False,
        "pick_count": len(picks),
        "note": "There are no stored picks, so the constellation is not drawn. " + STORE_NOTE,
    }


def calibration(store: dict | None = None) -> dict:
    store = store or empty_store()
    scores = store.get("scores") or []
    return {
        "points": [],
        "plotted": False,
        "score_count": len(scores),
        "note": "No stored scores, so there is no calibration plot. " + STORE_NOTE,
    }


def reason_matrix(store: dict | None = None) -> dict:
    store = store or empty_store()
    reasons = store.get("reasons") or []
    return {
        "cells": [],
        "empty": True,
        "reason_count": len(reasons),
        "kinds": ["pick", "wrong_for_this_character", "weak_image"],
        "note": (
            "Reason matrix is empty until reasons can be stored. "
            "Wrong-for-this-character stays apart from weak-image. " + STORE_NOTE
        ),
    }


def _covered_roles(data: dict, game_id: str) -> set[str]:
    roles = set()
    for link in data.get("inspirations") or []:
        if isinstance(link, dict) and link.get("game") == game_id and link.get("role"):
            roles.add(link["role"])
    return roles


def _listing_once(data: dict) -> dict[str, dict]:
    """Count a ref once across direct character links and inherited image paths."""
    by_id = {row["id"]: row for row in _characters(data)}
    images = {}
    for row in _characters(data):
        for image in row.get("images") or []:
            images[image] = row["id"]
    seen = {}
    for link in data.get("inspirations") or []:
        if not isinstance(link, dict):
            continue
        listing = link.get("character") or images.get(link.get("ref"))
        if listing and listing in by_id and listing not in seen:
            seen[listing] = by_id[listing]
    for listing_id, row in by_id.items():
        seen.setdefault(listing_id, row)
    return seen


def set_completion(records: list[Record], data: dict, inherited: dict[str, dict],
                   pin: str | None = None) -> dict:
    games = [row for row in data.get("games") or [] if isinstance(row, dict)]
    pinned = pin or (games[0]["id"] if games else None)
    game = next((row for row in games if row.get("id") == pinned), None)
    card = next((r for r in records if game and r.id == game.get("card") and not r.is_form), None)
    wanted = []
    if card is not None:
        for path in (TRAIT_X, TRAIT_Y, TRAIT_SPLIT):
            value = _decided(card, path)
            if value is not None:
                wanted.append({"path": path, "value": value})
    covered = sorted(_covered_roles(data, pinned) if pinned else [])
    rows = []
    for listing_id, row in sorted(_listing_once(data).items()):
        cell = (inherited.get(listing_id) or {}).get("cell")
        matched, missed, unknown = [], [], []
        for item in wanted:
            axis = {TRAIT_X: "x", TRAIT_Y: "y", TRAIT_SPLIT: "split"}[item["path"]]
            if cell is None or cell.get(axis) is None:
                unknown.append(item["path"])
            elif cell.get(axis) == item["value"]:
                matched.append(item["path"])
            else:
                missed.append(item["path"])
        adds = [role for role in ("body type", "face", "hair", "outfit", "palette")
                if role not in covered]
        rows.append({
            "id": listing_id,
            "status": row.get("status"),
            "matched": matched,
            "missed": missed,
            "unknown": unknown,
            "adds_roles": adds,
            "no_cell": cell is None,
            "score": len(matched) - len(missed),
        })
    rows.sort(key=lambda item: (-item["score"], item["id"]))
    return {
        "pin": pinned,
        "covered_roles": covered,
        "wanted": wanted,
        "candidates": rows,
        "note": (
            "Set completion uses synthetic opaque ids and card traits. "
            "Unknown stays apart from a miss. A ref is counted once across "
            "direct and inherited paths."
        ),
    }


def contrasts(records: list[Record], schema: SchemaInfo, data: dict,
              inherited: dict[str, dict], subject: str | None = None) -> dict:
    mapped = trait_map(records, schema)
    cards = [r for r in records if not r.is_form]
    card = next((r for r in cards if r.id == subject), cards[0] if cards else None)
    cell = _axis_cell(card) if card is not None else None
    empty = {(row["x"], row["y"]) for row in mapped.get("empty") or []}
    picks = []
    for listing_id, info in sorted(inherited.items()):
        other = info.get("cell")
        if not other:
            continue
        opposite = cell is not None and (other.get("x") != cell["x"] or other.get("y") != cell["y"])
        adjacent_empty = (other.get("x"), other.get("y")) in empty
        if opposite or adjacent_empty:
            picks.append({
                "id": listing_id,
                "x": other.get("x"),
                "y": other.get("y"),
                "reason": "opposite cell" if opposite else "adjacent empty cell",
            })
    no_cell = sorted(
        row["id"] for row in _characters(data)
        if not (inherited.get(row["id"]) or {}).get("cell")
    )
    return {
        "subject": card.id if card is not None else None,
        "cell": cell,
        "picks": picks[:5],
        "unknown_no_cell": no_cell,
        "feeds_pairwise": False,
        "note": (
            "Contrasts use inherited cells and card traits. A listing with no "
            "cell stays unknown, not a miss. Pairwise picks are not stored."
        ),
    }


def recipe_mixer(records: list[Record], data: dict, inherited: dict[str, dict]) -> dict:
    games = [row for row in data.get("games") or [] if isinstance(row, dict)]
    game = games[0] if games else None
    slots = []
    links = [row for row in data.get("inspirations") or [] if isinstance(row, dict)]
    for slot, role in RECIPE_SLOTS:
        held = [link.get("character") or link.get("ref")
                for link in links if game and link.get("game") == game.get("id")
                and link.get("role") == role]
        slots.append({
            "slot": slot,
            "role": role,
            "filled": [item for item in held if item],
            "empty": not any(held),
        })
    card = next((r for r in records if game and r.id == game.get("card") and not r.is_form), None)
    return {
        "fork": game.get("id") if game else None,
        "slots": slots,
        "card": card.id if card is not None else None,
        "radar": "card traits only",
        "near_miss_swap": False,
        "note": (
            "Recipe mixer uses synthetic opaque ids. The near-miss shelf is empty, "
            "so a slot cannot be swapped from it. Blend radar waits for measured refs."
        ),
    }


def source_loss(data: dict) -> dict:
    listings = {row["id"]: row for row in _characters(data)}
    by_game: dict[str, list[dict]] = {}
    for link in data.get("inspirations") or []:
        if not isinstance(link, dict) or not link.get("game"):
            continue
        by_game.setdefault(link["game"], []).append(link)
    families = []
    for source in data.get("sources") or []:
        if not isinstance(source, dict):
            continue
        sid = source["id"]
        keep_other = 0
        lose_only = 0
        ambiguous = 0
        designs = 0
        for game_id, links in by_game.items():
            sources = set()
            unknown_credit = False
            for link in links:
                listing = listings.get(link.get("character"))
                if listing is None and link.get("ref"):
                    owners = [row for row in listings.values()
                              if link.get("ref") in (row.get("images") or [])]
                    if len(owners) == 1:
                        listing = owners[0]
                    elif len(owners) > 1:
                        unknown_credit = True
                if listing is None:
                    unknown_credit = True
                    continue
                sources.add(listing.get("source") or "sf-unknown")
            if sid not in sources:
                continue
            designs += 1
            if unknown_credit:
                ambiguous += 1
            elif len(sources - {sid}) >= 1:
                keep_other += 1
            else:
                lose_only += 1
        families.append({
            "id": sid,
            "designs": designs,
            "keep_another_source": keep_other,
            "lose_only_source": lose_only,
            "ambiguous": ambiguous,
        })
    return {
        "families": families,
        "note": "Source loss uses opaque sf-* ids and counts only. Ambiguous credits stay apart.",
    }


def freshness(records: list[Record], data: dict) -> dict:
    groups = sorted({GROUP_OF.get(r.category, "other") for r in records if not r.is_form})
    listings = _characters(data)
    listing_source = {row["id"]: row.get("source") or "sf-unknown" for row in listings}
    games = {row["id"]: row for row in data.get("games") or [] if isinstance(row, dict)}
    cards = {r.id: r for r in records if not r.is_form}
    tapped: dict[tuple[str, str], int] = {}
    for link in data.get("inspirations") or []:
        if not isinstance(link, dict):
            continue
        source = listing_source.get(link.get("character"))
        game = games.get(link.get("game"))
        if not source or game is None:
            continue
        card = cards.get(game.get("card"))
        group = GROUP_OF.get(card.category, "other") if card is not None else "other"
        tapped[(source, group)] = tapped.get((source, group), 0) + 1
    sources = [row["id"] for row in data.get("sources") or [] if isinstance(row, dict)]
    unused = []
    for source in sources:
        if not any(row.get("source") == source for row in listings):
            unused.append(source)
        elif not any(key[0] == source for key in tapped):
            unused.append(source)
    matrix = []
    for source in sources:
        for group in groups or ["other"]:
            matrix.append({
                "source": source,
                "group": group,
                "count": tapped.get((source, group), 0),
            })
    return {
        "sources": sources,
        "groups": groups,
        "matrix": matrix,
        "unused": unused,
        "note": "Freshness is a count matrix of opaque sf-* ids against cast groups.",
    }


def roster_scenario(records: list[Record], schema: SchemaInfo) -> dict:
    mapped = trait_map(records, schema)
    occupied = {(cell["x"], cell["y"]) for cell in mapped.get("cells") or []}
    empty = [{"x": row["x"], "y": row["y"]} for row in mapped.get("empty") or []]
    roles = {}
    for record in records:
        if record.is_form:
            continue
        group = GROUP_OF.get(record.category, "other")
        roles[group] = roles.get(group, 0) + 1
    return {
        "name": "current-cards",
        "temporary": True,
        "saved": False,
        "members": sorted(r.id for r in records if not r.is_form),
        "occupied_cells": len(occupied),
        "empty_cells": empty,
        "roles": roles,
        "unknown": mapped.get("unknown", {}).get("count", 0),
        "note": (
            "Roster scenario is temporary. Coverage, empty cells and roles come "
            "from cards. No card or catalog value is written."
        ),
    }


def measured_refs(data: dict) -> dict:
    images = data.get("images") or {}
    too_small = []
    missing = []
    root = Path(__file__).resolve().parent
    for image_id, rel in images.items():
        path = root / rel
        if not path.is_file():
            missing.append(image_id)
            continue
        raw = path.read_bytes()
        # Fixture stills are placeholders. A 2x2 PNG cannot yield proportions.
        if len(raw) < 200:
            too_small.append(image_id)
    return {
        "measured": [],
        "sidecar": None,
        "live_catalog_opened": False,
        "unmeasurable": too_small,
        "missing_files": missing,
        "note": (
            "No linked reference image can be measured without opening the live "
            "catalog. Synthetic fixture stills are placeholders, so proportions "
            "are not invented. B32 results were not written."
        ),
    }


def shape_lookalikes(repo: Path | None, records: list[Record]) -> dict:
    missing = []
    found = []
    if repo is None:
        return {
            "pairs": [],
            "missing_silhouettes": [r.id for r in records if not r.is_form],
            "note": "No checkout was given, so silhouettes were not scanned.",
        }
    art = repo / "game" / "art"
    silhouettes = list(art.rglob("*silhouette*")) if art.is_dir() else []
    by_id: dict[str, list[Path]] = {}
    for path in silhouettes:
        if path.suffix.lower() not in {".png", ".jpg", ".jpeg", ".webp"}:
            continue
        for record in records:
            if record.is_form:
                continue
            if record.base_id in path.parts or record.id in path.parts:
                by_id.setdefault(record.id, []).append(path)
    for record in records:
        if record.is_form:
            continue
        if record.id in by_id:
            found.append(record.id)
        else:
            missing.append(record.id)
    return {
        "pairs": [],
        "found": found,
        "missing_silhouettes": missing,
        "note": (
            "Shape look-alikes use silhouette files already on disk. "
            "Missing silhouettes are named by card id. No overlap score is invented."
        ),
    }


def radar_refs(record: Record, inherited: dict[str, dict], data: dict) -> dict:
    games = {row.get("card"): row.get("id") for row in data.get("games") or []
             if isinstance(row, dict)}
    game_id = games.get(record.id)
    refs = []
    skipped = []
    for link in data.get("inspirations") or []:
        if not isinstance(link, dict) or link.get("game") != game_id:
            continue
        listing = link.get("character")
        cell = (inherited.get(listing) or {}).get("cell") if listing else None
        if cell:
            refs.append({
                "id": listing,
                "x": cell.get("x"),
                "y": cell.get("y"),
                "split": cell.get("split"),
                "via": "inherited",
            })
        elif listing:
            skipped.append({"id": listing, "reason": "no inherited cell and not measured"})
    on_radar = bool(refs)
    return {
        "refs": refs,
        "skipped": skipped,
        "on_radar": on_radar,
        "note": (
            "Inherited refs are on the radar from linked card cells."
            if on_radar else
            "Refs are not on the radar yet. Measured proportions are missing, "
            "and unused listings have no inherited cell."
        ),
    }


def bundle(records: list[Record], schema: SchemaInfo, data: dict,
           inherited: dict[str, dict], repo: Path | None = None) -> dict:
    store = empty_store()
    return {
        "store": store,
        "near_miss": near_miss(store),
        "pairwise": pairwise_pair(data),
        "constellation": constellation(store),
        "calibration": calibration(store),
        "reasons": reason_matrix(store),
        "set_completion": set_completion(records, data, inherited),
        "contrasts": contrasts(records, schema, data, inherited),
        "recipe": recipe_mixer(records, data, inherited),
        "source_loss": source_loss(data),
        "freshness": freshness(records, data),
        "scenario": roster_scenario(records, schema),
        "measured_refs": measured_refs(data),
        "shape_lookalikes": shape_lookalikes(repo, records),
        "stylisation": {
            "used": False,
            "note": "B34 was not used. The anthropometric table licence was not checked.",
        },
        "lines": [],
    }
