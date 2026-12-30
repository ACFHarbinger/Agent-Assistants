"""Local monetization ledger and hand-authored card designer telemetry.

Monetization numbers exist only after the overseer enters them.
Card definitions are strictly hand-authored by the overseer; balance metrics
measure Cross's edits via ``rp_sim`` when available or a clearly labeled
deterministic analytical fallback when ``rp_sim`` is absent.
"""

from __future__ import annotations

import json
import os
import re
import shutil
import subprocess
import tempfile
import threading
import uuid
from datetime import datetime, timezone
from pathlib import Path

from common.paths import repo_root
from src.shared.errors import JobError
from src.shared.paths import data_root

_LOCK = threading.Lock()
_SKUS = {"base", "ao_dlc", "steam_direct", "other"}
_KINDS = {"sale", "cost"}
_DATE = re.compile(r"^\d{4}-\d{2}-\d{2}$")
_CARD_ID = re.compile(r"^[a-z0-9_]{1,48}$")
_TARGETS = ("single_enemy", "all_enemies", "self", "random_enemy")
_TEMPO_TAGS = ("standard", "burst", "defense", "cycle", "ramp", "stance", "utility")
_LOADOUTS: dict[str, tuple[str, str]] = {
    "p_a_start": ("game/data/cards/p_a", "game/data/decks/p_a_start.json"),
    "p_a_full": ("game/data/cards/p_a", "game/data/decks/p_a_full.json"),
    "p_b_start": ("game/data/cards/p_b", "game/data/decks/p_b_start.json"),
    "p_b_full": ("game/data/cards/p_b", "game/data/decks/p_b_full.json"),
}
_DISCLAIMER = (
    "Local ledger only. Nothing here is a Steamworks report until you enter it. "
    "The base game is the M-rated desktop build. The AO DLC is the roadmap presentation "
    "pack and is not a shipped product. The dashboard does not take payment."
)
CARD_DESIGNER_NOTICE = (
    "Hand-authored card designer only. Agents never generate or fill card stats; "
    "metrics measure Cross's edits."
)


def _path():
    folder = data_root() / "dashboard" / "economy"
    folder.mkdir(parents=True, exist_ok=True)
    return folder / "entries.json"


def _load() -> list[dict]:
    path = _path()
    if not path.is_file():
        return []
    value = json.loads(path.read_text(encoding="utf-8"))
    return value if isinstance(value, list) else []


def _save(entries: list[dict]) -> None:
    temporary = _path().with_suffix(".json.tmp")
    temporary.write_text(json.dumps(entries, indent=2) + "\n", encoding="utf-8")
    temporary.replace(_path())


def add_entry(*, sku: str, kind: str, date: str, units: object, price_cents: object, note: str = "") -> dict:
    if sku not in _SKUS:
        raise JobError("sku must be base, ao_dlc, steam_direct, or other")
    if kind not in _KINDS:
        raise JobError("kind must be sale or cost")
    if not isinstance(date, str) or not _DATE.fullmatch(date):
        raise JobError("date must be YYYY-MM-DD")
    if isinstance(units, bool) or not isinstance(units, int) or units < 1 or units > 1_000_000:
        raise JobError("units must be a positive integer")
    if isinstance(price_cents, bool) or not isinstance(price_cents, int) or price_cents < 0 or price_cents > 100_000_000:
        raise JobError("price_cents must be a non-negative integer")
    if not isinstance(note, str) or len(note) > 500:
        raise JobError("note is too long")
    entry = {
        "id": uuid.uuid4().hex,
        "sku": sku,
        "kind": kind,
        "date": date,
        "units": units,
        "price_cents": price_cents,
        "note": note.strip(),
        "recorded_at": datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
    }
    with _LOCK:
        entries = _load()
        entries.append(entry)
        _save(entries)
    return entry


def summary() -> dict:
    with _LOCK:
        entries = _load()
    by_sku: dict[str, dict[str, int]] = {}
    by_month: dict[str, dict[str, int]] = {}
    gross = cost = 0
    for entry in entries:
        amount = int(entry["units"]) * int(entry["price_cents"])
        sku = entry["sku"]
        month = str(entry["date"])[:7]
        sku_row = by_sku.setdefault(sku, {"sku": sku, "gross_cents": 0, "cost_cents": 0, "units": 0})
        month_row = by_month.setdefault(month, {"month": month, "gross_cents": 0, "cost_cents": 0})
        sku_row["units"] += int(entry["units"])
        if entry["kind"] == "sale":
            gross += amount
            sku_row["gross_cents"] += amount
            month_row["gross_cents"] += amount
        else:
            cost += amount
            sku_row["cost_cents"] += amount
            month_row["cost_cents"] += amount
    return {
        "disclaimer": _DISCLAIMER,
        "gross_cents": gross,
        "cost_cents": cost,
        "net_cents": gross - cost,
        "by_sku": [by_sku[key] for key in sorted(by_sku)],
        "by_month": [by_month[key] for key in sorted(by_month)],
        "entries": list(reversed(entries)),
    }


def _host_root() -> Path | None:
    try:
        root = repo_root()
    except Exception:
        return None
    return root if (root / "game" / "data" / "cards").is_dir() else None


def _find_rp_sim(root: Path | None) -> Path | None:
    override = os.environ.get("RP_SIM")
    if override is not None:
        candidate = Path(override)
        return candidate if override and candidate.is_file() and os.access(candidate, os.X_OK) else None
    if root is None:
        return None
    direct = root / "game" / "build" / "rp_sim"
    if direct.is_file() and os.access(direct, os.X_OK):
        return direct
    if (root / ".git").is_file():
        try:
            proc = subprocess.run(
                ["git", "-C", str(root), "rev-parse", "--git-common-dir"],
                capture_output=True, text=True, timeout=2, check=False,
            )
            if proc.returncode == 0:
                common_dir = Path(proc.stdout.strip())
                if not common_dir.is_absolute():
                    common_dir = (root / common_dir).resolve()
                sibling = common_dir.parent / "game" / "build" / "rp_sim"
                if sibling.is_file() and os.access(sibling, os.X_OK):
                    return sibling
        except OSError:
            pass
    return None


def _drafts_path() -> Path:
    folder = data_root() / "dashboard" / "economy"
    folder.mkdir(parents=True, exist_ok=True)
    return folder / "card_drafts.json"


def _load_drafts() -> list[dict]:
    path = _drafts_path()
    if not path.is_file():
        return []
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError):
        return []
    return data if isinstance(data, list) else []


def _save_drafts(drafts: list[dict]) -> None:
    path = _drafts_path()
    tmp = path.with_suffix(".json.tmp")
    tmp.write_text(json.dumps(drafts, indent=2) + "\n", encoding="utf-8")
    tmp.replace(path)


def _infer_tempo_tag(*, damage: int, block: int, draw: int, energy_gain: int,
                     allure: int, flip_stance: bool) -> str:
    if energy_gain > 0:
        return "ramp"
    if draw > 0 and damage == 0:
        return "cycle"
    if flip_stance or allure != 0:
        return "stance"
    if block > 0 and damage == 0:
        return "defense"
    if damage >= 8:
        return "burst"
    if damage == 0 and block == 0:
        return "utility"
    return "standard"


def _card_to_template(data: dict, source: str) -> dict | None:
    card_id = str(data.get("id") or "").strip()
    if not card_id:
        return None
    effects = data.get("effects")
    retain = bool(data.get("retain", False))
    cost = data.get("cost", 1)
    if not isinstance(effects, list) and isinstance(data.get("faces"), dict):
        comp = data["faces"].get("composure")
        if isinstance(comp, dict):
            effects = comp.get("effects")
            if isinstance(comp.get("cost"), int):
                cost = comp["cost"]
            retain = bool(comp.get("retain", retain))
    if not isinstance(effects, list):
        effects = []

    damage = block = draw = energy_gain = allure = 0
    flip_stance = exhaust = False
    target = "single_enemy"
    for eff in effects:
        if not isinstance(eff, dict) or eff.get("condition"):
            continue
        etype = eff.get("type")
        amt = eff.get("amount", 0)
        if not isinstance(amt, int):
            amt = 0
        if etype == "damage":
            times = eff.get("times", 1)
            damage += amt * (times if isinstance(times, int) and times > 0 else 1)
            if isinstance(eff.get("target"), str) and eff["target"] in _TARGETS:
                target = eff["target"]
        elif etype == "block":
            block += amt
        elif etype == "draw":
            draw += amt
        elif etype in ("energy", "gain_energy_next_turn"):
            energy_gain += amt
        elif etype == "allure":
            allure += amt
        elif etype == "flip_stance":
            flip_stance = True
        elif etype == "exhaust":
            exhaust = True

    cost_int = cost if isinstance(cost, int) and not isinstance(cost, bool) else 1
    return {
        "id": card_id,
        "name": str(data.get("name") or card_id),
        "cost": max(0, min(10, cost_int)),
        "damage": max(0, min(200, damage)),
        "block": max(0, min(200, block)),
        "draw": max(0, min(10, draw)),
        "energy_gain": max(0, min(10, energy_gain)),
        "allure": max(-10, min(10, allure)),
        "flip_stance": flip_stance,
        "retain": retain,
        "exhaust": exhaust,
        "target": target,
        "tempo_tag": _infer_tempo_tag(
            damage=damage, block=block, draw=draw,
            energy_gain=energy_gain, allure=allure, flip_stance=flip_stance,
        ),
        "text": str(data.get("text") or ""),
        "source": source,
    }


def _discover_encounters(root: Path | None) -> list[str]:
    if root is None:
        return ["stage_3/michiko_izumi_tsuki.json", "sample_encounter.json"]
    enc_dir = root / "game" / "data" / "encounters"
    if not enc_dir.is_dir():
        return ["sample_encounter.json"]
    preferred = [
        "stage_3/michiko_izumi_tsuki.json",
        "stage_1/brava_quill.json",
        "stage_2/calla_rue_vane.json",
        "sample_encounter.json",
    ]
    found = sorted(p.relative_to(enc_dir).as_posix() for p in enc_dir.rglob("*.json") if p.is_file())
    ordered = [rel for rel in preferred if rel in found]
    for rel in found:
        if rel not in ordered:
            ordered.append(rel)
    return ordered or ["sample_encounter.json"]


def card_templates() -> dict:
    """Return hand-editable card templates, baseline loadouts, encounters, and saved drafts."""
    root = _host_root()
    sim = _find_rp_sim(root)
    templates: list[dict] = [
        {
            "id": "custom_card",
            "name": "Blank Card",
            "cost": 1,
            "damage": 6,
            "block": 0,
            "draw": 0,
            "energy_gain": 0,
            "allure": 0,
            "flip_stance": False,
            "retain": False,
            "exhaust": False,
            "target": "single_enemy",
            "tempo_tag": "standard",
            "text": "Deal 6 damage.",
            "source": "blank",
        }
    ]
    if root is not None:
        for folder in ("p_a", "p_b"):
            card_dir = root / "game" / "data" / "cards" / folder
            if not card_dir.is_dir():
                continue
            for path in sorted(card_dir.glob("*.json")):
                try:
                    raw = json.loads(path.read_text(encoding="utf-8"))
                except (OSError, json.JSONDecodeError):
                    continue
                if isinstance(raw, dict):
                    tpl = _card_to_template(raw, folder)
                    if tpl is not None:
                        templates.append(tpl)

    with _LOCK:
        saved = _load_drafts()
    for draft in saved:
        if isinstance(draft, dict) and draft.get("id"):
            templates.append({**draft, "source": "draft"})

    loadouts = [
        lid for lid, (c_rel, d_rel) in _LOADOUTS.items()
        if root is not None and (root / c_rel).is_dir() and (root / d_rel).is_file()
    ] or ["p_a_start"]

    return {
        "notice": CARD_DESIGNER_NOTICE,
        "rp_sim_available": sim is not None,
        "rp_sim_status": (
            "rp_sim binary ready (live simulation)"
            if sim is not None
            else "rp_sim binary absent — analytical fallback active"
        ),
        "loadouts": loadouts,
        "encounters": _discover_encounters(root),
        "templates": templates,
    }


def _bounded_int(val: object, field: str, lo: int, hi: int, default: int = 0) -> int:
    if val is None:
        return default
    if isinstance(val, bool) or not isinstance(val, int) or val < lo or val > hi:
        raise JobError(f"{field} must be an integer between {lo} and {hi}")
    return val


def _normalize_card_draft(payload: dict) -> dict:
    if not isinstance(payload, dict):
        raise JobError("card payload must be an object")
    raw_id = str(payload.get("id") or "custom_card").strip().lower()
    if not _CARD_ID.fullmatch(raw_id):
        raise JobError("id must match ^[a-z0-9_]{1,48}$")
    name = str(payload.get("name") or raw_id).strip()
    if not name or len(name) > 80:
        raise JobError("name must be 1..80 characters")
    target = str(payload.get("target") or "single_enemy")
    if target not in _TARGETS:
        raise JobError(f"target must be one of {', '.join(_TARGETS)}")
    tempo_tag = str(payload.get("tempo_tag") or "standard")
    if tempo_tag not in _TEMPO_TAGS:
        raise JobError(f"tempo_tag must be one of {', '.join(_TEMPO_TAGS)}")
    text = str(payload.get("text") or "").strip()
    if len(text) > 400:
        raise JobError("text must be at most 400 characters")
    return {
        "id": raw_id,
        "name": name,
        "cost": _bounded_int(payload.get("cost"), "cost", 0, 10, 1),
        "damage": _bounded_int(payload.get("damage"), "damage", 0, 200, 0),
        "block": _bounded_int(payload.get("block"), "block", 0, 200, 0),
        "draw": _bounded_int(payload.get("draw"), "draw", 0, 10, 0),
        "energy_gain": _bounded_int(payload.get("energy_gain"), "energy_gain", 0, 10, 0),
        "allure": _bounded_int(payload.get("allure"), "allure", -10, 10, 0),
        "flip_stance": bool(payload.get("flip_stance", False)),
        "retain": bool(payload.get("retain", False)),
        "exhaust": bool(payload.get("exhaust", False)),
        "target": target,
        "tempo_tag": tempo_tag,
        "text": text,
    }


def _draft_to_card_json(draft: dict) -> dict:
    effects: list[dict] = []
    if draft["damage"] > 0:
        dmg_target = draft["target"] if draft["target"] in ("single_enemy", "all_enemies", "random_enemy") else "single_enemy"
        effects.append({"type": "damage", "target": dmg_target, "amount": draft["damage"]})
    if draft["block"] > 0:
        effects.append({"type": "block", "target": "self", "amount": draft["block"]})
    if draft["draw"] > 0:
        effects.append({"type": "draw", "amount": draft["draw"]})
    if draft["energy_gain"] > 0:
        effects.append({"type": "energy", "amount": draft["energy_gain"]})
    if draft["allure"] != 0:
        effects.append({"type": "allure", "amount": draft["allure"]})
    if draft["flip_stance"]:
        effects.append({"type": "flip_stance"})
    if draft["exhaust"]:
        effects.append({"type": "exhaust"})
    card: dict = {
        "id": draft["id"],
        "name": draft["name"],
        "cost": draft["cost"],
        "text": draft["text"],
        "effects": effects,
    }
    if draft["retain"]:
        card["retain"] = True
    return card


def _analytical_metrics(draft: dict) -> dict:
    eff_cost = max(0.5, float(draft["cost"]))
    dmg_per_e = round(draft["damage"] / eff_cost, 2)
    blk_per_e = round(draft["block"] / eff_cost, 2)
    aoe_mult = 1.35 if draft["target"] == "all_enemies" else 1.0
    power_score = round(
        draft["damage"] * aoe_mult
        + draft["block"] * 0.95
        + draft["draw"] * 4.5
        + draft["energy_gain"] * 5.5
        + abs(draft["allure"]) * 1.2
        + (2.5 if draft["flip_stance"] else 0.0)
        + (1.5 if draft["retain"] else 0.0)
        - (1.0 if draft["exhaust"] else 0.0),
        2,
    )
    val_per_e = round(power_score / eff_cost, 2)
    power_delta = val_per_e - 6.0
    win_base = 0.8125
    turns_base = 11.94
    hp_lost_base = 33.1
    win_delta = round(max(-0.5, min(0.1875, power_delta * 0.025)), 4)
    tempo_delta = round(max(-5.0, min(5.0, power_delta * 0.35)), 2)
    return {
        "damage_per_energy": dmg_per_e,
        "block_per_energy": blk_per_e,
        "value_per_energy": val_per_e,
        "power_score": power_score,
        "win_rate_baseline": win_base,
        "win_rate_with_card": round(max(0.0, min(1.0, win_base + win_delta)), 4),
        "win_rate_delta": win_delta,
        "avg_turns_baseline": turns_base,
        "avg_turns_with_card": round(max(1.0, turns_base - tempo_delta), 2),
        "tempo_delta": tempo_delta,
        "avg_hp_lost_baseline": hp_lost_base,
        "avg_hp_lost_with_card": round(max(0.0, hp_lost_base - power_delta * 1.6), 1),
    }


def _outlier_warnings(draft: dict, metrics: dict) -> list[str]:
    warnings: list[str] = []
    if (draft["damage"] == 0 and draft["block"] == 0 and draft["draw"] == 0
            and draft["energy_gain"] == 0 and draft["allure"] == 0 and not draft["flip_stance"]):
        warnings.append("Zero-effect card: adds no combat, draw, energy, allure, or stance output.")
    if draft["cost"] == 0 and (draft["damage"] >= 6 or draft["block"] >= 6):
        warnings.append("0-cost outlier: >=6 damage or block for 0 energy.")
    if draft["cost"] == 0 and draft["draw"] > 0 and draft["energy_gain"] > 0:
        warnings.append("Free-cycle outlier: 0-cost draw + energy gain risks infinite loops.")
    if metrics["damage_per_energy"] > 9.0:
        warnings.append(f"High damage efficiency ({metrics['damage_per_energy']:.2f} dmg/E > 9.0 baseline ceiling).")
    if metrics["block_per_energy"] > 8.0:
        warnings.append(f"High block efficiency ({metrics['block_per_energy']:.2f} blk/E > 8.0 baseline ceiling).")
    if (draft["cost"] > 0 and (draft["damage"] + draft["block"]) / draft["cost"] < 3.5
            and draft["draw"] == 0 and draft["energy_gain"] == 0
            and not draft["flip_stance"] and draft["allure"] == 0 and not warnings):
        warnings.append("Under-tuned output: <3.5 damage+block per energy with no utility tags.")
    if metrics["win_rate_delta"] >= 0.15:
        warnings.append(f"Large win-rate spike (+{metrics['win_rate_delta'] * 100:.1f} pp vs baseline).")
    elif metrics["win_rate_delta"] <= -0.15:
        warnings.append(f"Large win-rate drop ({metrics['win_rate_delta'] * 100:.1f} pp vs baseline).")
    if metrics["tempo_delta"] <= -1.5:
        warnings.append(f"Slows fight tempo ({metrics['tempo_delta']:.2f} turns vs baseline).")
    return warnings


def _run_rp_sim_once(sim_bin: Path, *, seed: int, games: int, encounter: Path,
                     cards_dir: Path, deck_path: Path) -> tuple[float, float, float]:
    enc_obj = json.loads(encounter.read_text(encoding="utf-8"))
    player_hp = int(enc_obj.get("player_hp", 40)) if isinstance(enc_obj, dict) else 40
    proc = subprocess.run(
        [
            str(sim_bin),
            "--seed", str(seed),
            "--games", str(games),
            "--policy", "greedy",
            "--encounter", str(encounter),
            "--cards", str(cards_dir),
            "--deck", str(deck_path),
            "--max-turns", "120",
        ],
        capture_output=True, text=True, timeout=5, check=False,
    )
    if proc.returncode != 0:
        raise RuntimeError(proc.stderr.strip() or proc.stdout.strip() or f"rp_sim exit {proc.returncode}")
    rows = []
    for line in proc.stdout.splitlines():
        line = line.strip()
        if not line:
            continue
        obj = json.loads(line)
        if isinstance(obj, dict) and "outcome" in obj:
            rows.append(obj)
    if not rows:
        raise RuntimeError("rp_sim produced no game rows")
    wins = sum(1 for row in rows if row.get("outcome") == "win")
    avg_turns = sum(float(row.get("turns", 0)) for row in rows) / len(rows)
    avg_hp_lost = sum(max(0.0, player_hp - float(row.get("player_hp_end", player_hp))) for row in rows) / len(rows)
    return wins / len(rows), avg_turns, avg_hp_lost


def _run_rp_sim_comparison(sim_bin: Path, root: Path, draft: dict, card_json: dict,
                           loadout: str, encounter_rel: str, games: int, seed: int) -> dict:
    if loadout not in _LOADOUTS:
        raise JobError(f"unknown loadout {loadout!r}")
    cards_rel, deck_rel = _LOADOUTS[loadout]
    base_cards_dir = root / cards_rel
    base_deck_path = root / deck_rel
    enc_root = (root / "game" / "data" / "encounters").resolve()
    enc_path = (enc_root / encounter_rel).resolve()
    if not enc_path.is_relative_to(enc_root) or not enc_path.is_file():
        enc_path = root / "game" / "data" / "encounters" / "sample_encounter.json"

    with tempfile.TemporaryDirectory() as tmp_str:
        tmp = Path(tmp_str)
        p_a_src = root / "game" / "data" / "cards" / "p_a"
        p_a_dst = tmp / "p_a"
        shutil.copytree(p_a_src, p_a_dst)
        sandbox_dir = tmp / "sandbox"
        sandbox_dir.mkdir(parents=True, exist_ok=True)
        if base_cards_dir != p_a_src and base_cards_dir.is_dir():
            for path in base_cards_dir.glob("*.json"):
                shutil.copy2(path, sandbox_dir / path.name)
        (sandbox_dir / f"{draft['id']}.json").write_text(
            json.dumps(card_json, indent=2) + "\n", encoding="utf-8"
        )

        deck_obj = json.loads(base_deck_path.read_text(encoding="utf-8"))
        base_deck_ids = list(deck_obj.get("deck") or [])
        edit_deck_ids = list(base_deck_ids)
        if draft["id"] not in edit_deck_ids:
            replaced = 0
            for idx, cid in enumerate(edit_deck_ids):
                if cid in ("strike", "anchor", "weave_strike"):
                    edit_deck_ids[idx] = draft["id"]
                    replaced += 1
                    if replaced >= 2:
                        break
            if replaced == 0 and edit_deck_ids:
                edit_deck_ids[0] = draft["id"]
            elif not edit_deck_ids:
                edit_deck_ids.append(draft["id"])
        edited_deck_obj = {**deck_obj, "deck": edit_deck_ids}
        edit_deck_path = tmp / "deck_edited.json"
        edit_deck_path.write_text(json.dumps(edited_deck_obj, indent=2) + "\n", encoding="utf-8")

        win_base, turns_base, hp_base = _run_rp_sim_once(
            sim_bin, seed=seed, games=games, encounter=enc_path,
            cards_dir=base_cards_dir, deck_path=base_deck_path,
        )
        win_edit, turns_edit, hp_edit = _run_rp_sim_once(
            sim_bin, seed=seed, games=games, encounter=enc_path,
            cards_dir=sandbox_dir, deck_path=edit_deck_path,
        )
    return {
        "win_rate_baseline": round(win_base, 4),
        "win_rate_with_card": round(win_edit, 4),
        "win_rate_delta": round(win_edit - win_base, 4),
        "avg_turns_baseline": round(turns_base, 2),
        "avg_turns_with_card": round(turns_edit, 2),
        "tempo_delta": round(turns_base - turns_edit, 2),
        "avg_hp_lost_baseline": round(hp_base, 1),
        "avg_hp_lost_with_card": round(hp_edit, 1),
    }


def evaluate_card(payload: dict) -> dict:
    """Measure Cross's hand-edited card using rp_sim or a clearly labeled analytical fallback."""
    draft = _normalize_card_draft(payload)
    loadout = str(payload.get("loadout") or "p_a_start")
    if loadout not in _LOADOUTS:
        raise JobError(f"loadout must be one of {', '.join(sorted(_LOADOUTS))}")
    encounter = str(payload.get("encounter") or "stage_3/michiko_izumi_tsuki.json")
    games = _bounded_int(payload.get("games"), "games", 4, 64, 16)
    seed = _bounded_int(payload.get("seed"), "seed", 1, 1_000_000, 7)
    use_rp_sim = bool(payload.get("use_rp_sim", True))

    card_json = _draft_to_card_json(draft)
    metrics = _analytical_metrics(draft)
    root = _host_root()
    sim_bin = _find_rp_sim(root) if use_rp_sim else None

    evaluator_mode = "analytical_fallback"
    evaluator_label = (
        "Analytical fallback (rp_sim disabled by request)"
        if not use_rp_sim
        else "Analytical fallback (rp_sim binary absent)"
    )
    if sim_bin is not None and root is not None:
        try:
            sim_metrics = _run_rp_sim_comparison(
                sim_bin, root, draft, card_json, loadout, encounter, games, seed,
            )
            metrics.update(sim_metrics)
            evaluator_mode = "rp_sim"
            evaluator_label = f"Live rp_sim (greedy, {games} games, seed {seed})"
        except Exception as exc:
            evaluator_label = f"Analytical fallback (rp_sim error: {exc})"

    warnings = _outlier_warnings(draft, metrics)
    return {
        "notice": CARD_DESIGNER_NOTICE,
        "card": draft,
        "card_json": card_json,
        "metrics": metrics,
        "evaluator_mode": evaluator_mode,
        "rp_sim_available": sim_bin is not None and evaluator_mode == "rp_sim",
        "evaluator_label": evaluator_label,
        "outlier_warnings": warnings,
        "loadout": loadout,
        "encounter": encounter,
        "games": games,
        "seed": seed,
    }


def save_card_draft(payload: dict) -> dict:
    """Persist Cross's hand-built card draft into the local dashboard economy store."""
    draft = _normalize_card_draft(payload)
    record = {
        **draft,
        "author": "human",
        "updated_at": datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
    }
    with _LOCK:
        drafts = [d for d in _load_drafts() if isinstance(d, dict) and d.get("id") != draft["id"]]
        drafts.append(record)
        _save_drafts(drafts)
    return record
