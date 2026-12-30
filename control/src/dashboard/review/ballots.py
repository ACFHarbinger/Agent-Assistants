"""Native Ballot & Review Hub backend (UI-OVERHAUL-02 / #637).

Discovers and serves local review ballots across four families without standalone HTML:
- ``card_bakeoff`` (#468/#469/#470: cfg, sampler, canvas, tags)
- ``identity_pilot`` (#477: rebuilt identity pilot)
- ``same_char_trial`` (#521: same-character 30-question trial)
- ``tag_proposals`` (#516: WD tag-proposal labeling)
- ``answer_first`` (#642 / HITL-DASH: answer-before-reveal design questions, reviews, and plans)

Source manifests are read-only. Human votes append to local JSONL logs under
``$ROGUE_PLAY_DATA/ballots/votes/<slug>.jsonl`` and can be exported to replay JSON under
``$ROGUE_PLAY_DATA/ballots/exports/<slug>.answers.json``.
"""

from __future__ import annotations

import hashlib
import json
import os
import re
import tempfile
import threading
from datetime import UTC, datetime
from pathlib import Path
from typing import Any

from common.paths import data_root

from src.shared.errors import JobError
from src.shared.request import Request

_LOCK = threading.Lock()
_SLUG_RE = re.compile(r"^[a-z0-9][a-z0-9-]{0,48}$")
_TYPES = {
    ".png": ("image/png", (b"\x89PNG\r\n\x1a\n",)),
    ".jpg": ("image/jpeg", (b"\xff\xd8\xff",)),
    ".jpeg": ("image/jpeg", (b"\xff\xd8\xff",)),
    ".webp": ("image/webp", (b"RIFF",)),
    ".gif": ("image/gif", (b"GIF87a", b"GIF89a")),
    ".bmp": ("image/bmp", (b"BM",)),
}

_CARD_TARGETS: dict[str, tuple[str, str]] = {
    "anchor": ("anchor and shield", "sapphire"),
    "block": ("layered shield and seams", "steel blue"),
    "break_point": ("split gem", "gold below and crimson above"),
    "cross": ("crossed blades and shield", "sapphire and crimson"),
    "draw": ("fan of three cards", "amber"),
    "energy": ("glowing crystal orb", "amber"),
    "focus": ("crosshair rings and center dot", "muted gold"),
    "hold_back": ("rope and locking bar", "sapphire"),
}

_KIND_META: dict[str, dict[str, str]] = {
    "card_bakeoff": {"label": "Card-Screen Bake-Off", "issue": "#468/#469/#470"},
    "identity_pilot": {"label": "Identity Pilot", "issue": "#477"},
    "same_char_trial": {"label": "Same-Character Trial", "issue": "#521"},
    "tag_proposals": {"label": "Tag-Proposal Labeling", "issue": "#516"},
    "answer_first": {"label": "Answer-First Design Gate", "issue": "#642"},
}

_VALID_CHOICES: dict[str, frozenset[str]] = {
    "card_bakeoff": frozenset({"A", "B", "tie"}),
    "identity_pilot": frozenset({"same", "different", "uncertain"}),
    "same_char_trial": frozenset({"same", "different", "uncertain"}),
    "tag_proposals": frozenset({"accurate", "inaccurate", "uncertain"}),
    "answer_first": frozenset({"mine", "adopt", "synthesize"}),
}


def _slugify(raw: str) -> str:
    slug = re.sub(r"[^a-z0-9]+", "-", raw.lower()).strip("-")
    if not slug:
        slug = "ballot"
    return slug[:48].rstrip("-") or "ballot"


def _source_roots() -> list[Path]:
    configured = os.environ.get("ROGUE_PLAY_BALLOT_ROOTS", "").strip()
    if configured:
        roots = [Path(p).expanduser() for p in configured.split(os.pathsep) if p.strip()]
        if not all(p.is_absolute() for p in roots):
            raise JobError("ROGUE_PLAY_BALLOT_ROOTS entries must be absolute paths.", 400)
        return [p.resolve() for p in roots]
    root = data_root()
    return [
        (root / "ballots" / "sources").resolve(),
        (root / "agent-scratch").resolve(),
    ]


def _votes_dir() -> Path:
    return (data_root() / "ballots" / "votes").resolve()


def _exports_dir() -> Path:
    return (data_root() / "ballots" / "exports").resolve()


def _safe_json(path: Path) -> Any | None:
    try:
        if path.is_symlink() or not path.is_file():
            return None
        return json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return None


def _resolve_image(base: Path, ref: Any) -> Path | None:
    if not isinstance(ref, str) or not ref.strip() or "\0" in ref:
        return None
    candidate = Path(ref)
    if not candidate.is_absolute():
        candidate = base / candidate
    try:
        resolved = candidate.resolve()
    except OSError:
        return None
    if resolved.is_file() and resolved.suffix.lower() in _TYPES:
        return resolved
    return None


def _parse_card_key(path: Path, data: dict[str, Any]) -> dict[str, Any] | None:
    pairs = data.get("pairs")
    if not isinstance(pairs, list) or not pairs:
        return None
    arm = path.name.removesuffix(".key.json")
    review_dir = path.parent / "review"
    items: list[dict[str, Any]] = []
    for row in pairs:
        if not isinstance(row, dict):
            continue
        slot = str(row.get("id") or "").strip()
        if not slot:
            continue
        img_a = _resolve_image(review_dir, f"{slot}A.png")
        img_b = _resolve_image(review_dir, f"{slot}B.png")
        brief = str(row.get("brief") or row.get("shot") or "")
        targets = None
        if arm == "tags" and brief in _CARD_TARGETS:
            prop, colour = _CARD_TARGETS[brief]
            targets = {"prop": prop, "colour": colour}
        # Never expose new_side or recipes in blind items.
        items.append({
            "item_id": slot,
            "label": f"Pair {len(items) + 1}",
            "targets": targets,
            "image_a_path": img_a,
            "image_b_path": img_b,
        })
    if not items:
        return None
    sheet_id = str(data.get("id") or arm)
    return {
        "kind": "card_bakeoff",
        "arm": arm,
        "sheet_id": sheet_id,
        "title": f"Card Screen Bake-Off ({arm})",
        "issue": _KIND_META["card_bakeoff"]["issue"],
        "source_path": str(path),
        "items": items,
    }


def _normalize_proposals(raw: Any) -> list[dict[str, str]]:
    if not isinstance(raw, list):
        return []
    out: list[dict[str, str]] = []
    for idx, entry in enumerate(raw):
        if not isinstance(entry, dict):
            continue
        answer = str(entry.get("answer") or entry.get("summary") or entry.get("proposal") or "").strip()
        rationale = str(entry.get("rationale") or entry.get("reasoning") or "").strip()
        if not answer and not rationale:
            continue
        out.append({
            "option_id": str(entry.get("option_id") or entry.get("id") or f"opt-{idx + 1}"),
            "agent": str(entry.get("agent") or entry.get("author") or entry.get("model") or f"Agent {idx + 1}"),
            "answer": answer,
            "rationale": rationale,
        })
    return out


def _parse_explicit_ballot(path: Path, data: dict[str, Any]) -> dict[str, Any] | None:
    kind = data.get("kind")
    if kind not in _KIND_META:
        return None
    raw_items = data.get("items")
    if not isinstance(raw_items, list):
        return None
    base = path.parent
    ballot_af = (
        kind == "answer_first"
        or bool(data.get("answer_first"))
        or str(data.get("mode") or "").strip() == "answer_first"
    )
    items: list[dict[str, Any]] = []
    for idx, row in enumerate(raw_items):
        if not isinstance(row, dict):
            continue
        item_id = str(row.get("item_id") or row.get("id") or f"item-{idx + 1}").strip()
        if not item_id:
            continue
        img_a = _resolve_image(base, row.get("image_a") or row.get("left") or row.get("lock"))
        img_b = _resolve_image(base, row.get("image_b") or row.get("right") or row.get("view_path"))
        item_af = (
            ballot_af
            or bool(row.get("answer_first"))
            or str(row.get("mode") or "").strip() == "answer_first"
        )
        proposals = _normalize_proposals(
            row.get("agent_proposals") or row.get("agent_answers") or row.get("proposals")
        )
        # Never pre-fill human_answer from a source manifest; Cross must write his own.
        item: dict[str, Any] = {
            "item_id": item_id,
            "label": str(row.get("label") or f"Item {idx + 1}"),
            "image_a_path": img_a,
            "image_b_path": img_b,
            "answer_first": item_af,
            "category": str(row.get("category") or ""),
            "prompt": str(row.get("prompt") or row.get("question") or ""),
            "context": str(row.get("context") or row.get("background") or ""),
            "_agent_proposals": proposals,
        }
        for key in ("targets", "stratum", "split", "sheet", "view", "lock_sha256",
                    "view_sha256", "tag", "field", "slot", "score", "checked"):
            if key in row:
                item[key] = row[key]
        items.append(item)
    return {
        "kind": kind,
        "arm": str(data.get("arm") or ""),
        "sheet_id": str(data.get("id") or path.stem),
        "title": str(data.get("title") or _KIND_META[kind]["label"]),
        "issue": str(data.get("issue") or _KIND_META[kind]["issue"]),
        "answer_first": ballot_af,
        "source_path": str(path),
        "items": items,
    }


def _parse_identity_pilot(path: Path, data: dict[str, Any]) -> dict[str, Any] | None:
    pairs = data.get("pairs")
    if not isinstance(pairs, list):
        return None
    base = path.parent
    items: list[dict[str, Any]] = []
    for idx, row in enumerate(pairs):
        if not isinstance(row, dict):
            continue
        left = row.get("left")
        right = row.get("right")
        if not left and not right:
            continue
        item_id = str(row.get("id") if row.get("id") is not None else f"pair-{idx}")
        items.append({
            "item_id": item_id,
            "label": f"Pair {item_id} ({row.get('stratum', 'identity')})",
            "stratum": str(row.get("stratum") or ""),
            "split": str(row.get("split") or ""),
            "image_a_path": _resolve_image(base, left),
            "image_b_path": _resolve_image(base, right),
        })
    return {
        "kind": "identity_pilot",
        "arm": "identity",
        "sheet_id": str(data.get("id") or path.stem),
        "title": str(data.get("title") or "Rebuilt Identity Pilot"),
        "issue": _KIND_META["identity_pilot"]["issue"],
        "source_path": str(path),
        "items": items,
    }


def _parse_same_char_trial(path: Path, data: list[Any]) -> dict[str, Any] | None:
    base = path.parent
    items: list[dict[str, Any]] = []
    for sheet_row in data:
        if not isinstance(sheet_row, dict) or not isinstance(sheet_row.get("views"), list):
            continue
        sheet = str(sheet_row.get("sheet") or "")
        lock_path = _resolve_image(base, sheet_row.get("lock"))
        lock_sha = str(sheet_row.get("lock_sha256") or "")
        for view in sheet_row["views"]:
            if not isinstance(view, dict):
                continue
            item_id = str(view.get("id") or f"{sheet}:{len(items)}")
            items.append({
                "item_id": item_id,
                "label": f"{sheet} · {view.get('view', 'view')}",
                "sheet": sheet,
                "view": str(view.get("view") or ""),
                "lock_sha256": lock_sha,
                "view_sha256": str(view.get("sha256") or ""),
                "image_a_path": lock_path,
                "image_b_path": _resolve_image(base, view.get("path")),
            })
    if not items:
        return None
    return {
        "kind": "same_char_trial",
        "arm": "same_char",
        "sheet_id": path.stem,
        "title": "Same-Character 30-Question Trial",
        "issue": _KIND_META["same_char_trial"]["issue"],
        "source_path": str(path),
        "items": items,
    }


def _parse_tag_proposals(path: Path, data: Any) -> dict[str, Any] | None:
    rows = data if isinstance(data, list) else (data.get("sheets") if isinstance(data, dict) else None)
    if not isinstance(rows, list):
        return None
    base = path.parent
    items: list[dict[str, Any]] = []
    for row in rows:
        if not isinstance(row, dict) or not isinstance(row.get("suggestions"), list):
            continue
        sheet = str(row.get("sheet") or "")
        lock_path = _resolve_image(base, row.get("lock"))
        for sug in row["suggestions"]:
            if not isinstance(sug, dict) or not sug.get("tag"):
                continue
            tag = str(sug["tag"])
            field = str(sug.get("field") or "")
            slot = str(sug.get("slot") or "")
            score = float(sug.get("score") or 0.0)
            checked = bool(sug.get("checked", score >= 0.35))
            item_id = f"{sheet}:{field}:{tag}"
            items.append({
                "item_id": item_id,
                "label": f"{sheet} · {tag}",
                "sheet": sheet,
                "tag": tag,
                "field": field,
                "slot": slot,
                "score": round(score, 4),
                "checked": checked,
                "image_a_path": lock_path,
                "image_b_path": None,
            })
    if not items:
        return None
    return {
        "kind": "tag_proposals",
        "arm": "tags",
        "sheet_id": path.stem,
        "title": "Tag-Proposal Labeling",
        "issue": _KIND_META["tag_proposals"]["issue"],
        "source_path": str(path),
        "items": items,
    }


def _candidate_files(root: Path) -> list[Path]:
    found: list[Path] = []
    if not root.is_dir():
        return found
    # Bounded depth walk (max 3 levels) so we never scan deep checkpoints or caches.
    queue: list[tuple[Path, int]] = [(root, 0)]
    while queue:
        folder, depth = queue.pop(0)
        try:
            entries = sorted(folder.iterdir(), key=lambda p: p.name)
        except OSError:
            continue
        for entry in entries:
            if entry.is_symlink():
                continue
            if entry.is_dir():
                if depth < 3 and entry.name not in {".git", "node_modules", "__pycache__", "build"}:
                    queue.append((entry, depth + 1))
            elif entry.is_file() and entry.suffix == ".json":
                name = entry.name
                if name.endswith((".key.json", ".ballot.json")) or name in {
                    "ballot.json",
                    "answer_first.json",
                    "design_ballot.json",
                    "identity.json",
                    "identity_pilot.json",
                    "same_char_trial.json",
                    "same_character.json",
                    "identity_trial.json",
                    "tags.json",
                    "ca-tags.json",
                    "tag_proposals.json",
                }:
                    found.append(entry)
    return found


def _parse_file(path: Path) -> dict[str, Any] | None:
    data = _safe_json(path)
    if data is None:
        return None
    name = path.name
    if isinstance(data, dict) and data.get("kind") in _KIND_META:
        return _parse_explicit_ballot(path, data)
    if name.endswith(".key.json") and isinstance(data, dict):
        return _parse_card_key(path, data)
    if name in {"identity.json", "identity_pilot.json"} and isinstance(data, dict):
        return _parse_identity_pilot(path, data)
    if name in {"same_char_trial.json", "same_character.json", "identity_trial.json"} and isinstance(data, list):
        return _parse_same_char_trial(path, data)
    if name in {"tags.json", "ca-tags.json", "tag_proposals.json"}:
        return _parse_tag_proposals(path, data)
    return None


def _discover_all() -> dict[str, dict[str, Any]]:
    ballots: dict[str, dict[str, Any]] = {}
    seen_paths: set[Path] = set()
    for root in _source_roots():
        for path in _candidate_files(root):
            resolved = path.resolve()
            if resolved in seen_paths:
                continue
            seen_paths.add(resolved)
            parsed = _parse_file(resolved)
            if parsed is None:
                continue
            base_slug = _slugify(f"{parsed['kind'].replace('_', '-')}-{parsed['arm'] or resolved.stem}")
            slug = base_slug
            if slug in ballots:
                suffix = hashlib.sha256(str(resolved).encode("utf-8")).hexdigest()[:6]
                slug = _slugify(f"{base_slug[:40]}-{suffix}")
            parsed["slug"] = slug
            ballots[slug] = parsed
    return ballots


def _load_records(slug: str) -> tuple[dict[str, dict[str, Any]], dict[str, dict[str, Any]]]:
    path = _votes_dir() / f"{slug}.jsonl"
    answers: dict[str, dict[str, Any]] = {}
    votes: dict[str, dict[str, Any]] = {}
    if not path.is_file():
        return answers, votes
    try:
        for line in path.read_text(encoding="utf-8").splitlines():
            line = line.strip()
            if not line:
                continue
            try:
                rec = json.loads(line)
            except ValueError:
                continue
            if not isinstance(rec, dict) or not isinstance(rec.get("item_id"), str):
                continue
            item_id = rec["item_id"]
            human_answer = str(rec.get("human_answer") or "").strip()
            if human_answer:
                answers[item_id] = rec
            if str(rec.get("choice") or "").strip():
                votes[item_id] = rec
    except OSError:
        return answers, votes
    return answers, votes


def _load_votes(slug: str) -> dict[str, dict[str, Any]]:
    return _load_records(slug)[1]


def _public_item(
    item: dict[str, Any],
    vote: dict[str, Any] | None,
    answer_rec: dict[str, Any] | None = None,
) -> dict[str, Any]:
    out = {
        k: v
        for k, v in item.items()
        if k not in {"image_a_path", "image_b_path", "_agent_proposals"}
    }
    out["has_image_a"] = item.get("image_a_path") is not None
    out["has_image_b"] = item.get("image_b_path") is not None
    is_af = bool(item.get("answer_first"))
    proposals = list(item.get("_agent_proposals") or [])
    saved_answer = str(
        (answer_rec or {}).get("human_answer") or (vote or {}).get("human_answer") or ""
    ).strip()
    revealed = (not is_af) or bool(saved_answer)
    out["answer_first"] = is_af
    out["revealed"] = revealed
    out["sealed_proposal_count"] = len(proposals)
    if is_af:
        out["human_answer"] = saved_answer
        out["agent_proposals"] = proposals if revealed else []
    elif proposals:
        out["agent_proposals"] = proposals
    out["vote"] = vote
    return out


def _status_for(voted: int, total: int) -> str:
    if total == 0:
        return "empty"
    if voted == 0:
        return "pending"
    if voted >= total:
        return "complete"
    return "in_progress"


def list_ballots(_req: Request | None = None) -> dict[str, Any]:
    """GET /ballots — list all discovered ballot packs across all 4 families."""
    discovered = _discover_all()
    rows: list[dict[str, Any]] = []
    by_kind: dict[str, dict[str, Any]] = {
        kind: {
            "kind": kind,
            "label": meta["label"],
            "issue": meta["issue"],
            "ballots": 0,
            "total_items": 0,
            "voted_items": 0,
        }
        for kind, meta in _KIND_META.items()
    }
    for slug, pack in sorted(discovered.items()):
        votes = _load_votes(slug)
        total = len(pack["items"])
        valid_ids = {item["item_id"] for item in pack["items"]}
        voted = sum(1 for item_id in votes if item_id in valid_ids)
        row = {
            "slug": slug,
            "kind": pack["kind"],
            "kind_label": _KIND_META[pack["kind"]]["label"],
            "arm": pack["arm"],
            "title": pack["title"],
            "issue": pack["issue"],
            "total": total,
            "voted": voted,
            "remaining": max(0, total - voted),
            "status": _status_for(voted, total),
        }
        rows.append(row)
        summary = by_kind[pack["kind"]]
        summary["ballots"] += 1
        summary["total_items"] += total
        summary["voted_items"] += voted
    return {
        "ballots": rows,
        "families": list(by_kind.values()),
        "total_ballots": len(rows),
    }


def get_ballot(slug: str) -> dict[str, Any]:
    """GET /ballots/{slug} — load items and saved votes for one ballot."""
    if not _SLUG_RE.fullmatch(slug):
        raise JobError("Invalid ballot slug.", 400)
    discovered = _discover_all()
    pack = discovered.get(slug)
    if pack is None:
        raise JobError(f"Ballot not found: {slug}", 404)
    answers, votes = _load_records(slug)
    items = [
        _public_item(item, votes.get(item["item_id"]), answers.get(item["item_id"]))
        for item in pack["items"]
    ]
    voted = sum(1 for item in items if item["vote"] is not None)
    total = len(items)
    return {
        "slug": slug,
        "kind": pack["kind"],
        "kind_label": _KIND_META[pack["kind"]]["label"],
        "arm": pack["arm"],
        "sheet_id": pack["sheet_id"],
        "title": pack["title"],
        "issue": pack["issue"],
        "answer_first": bool(pack.get("answer_first")),
        "total": total,
        "voted": voted,
        "remaining": max(0, total - voted),
        "status": _status_for(voted, total),
        "items": items,
    }


def get_image(slug: str, query: dict[str, list[str]]) -> tuple[bytes, str]:
    """GET /ballots/{slug}/image?item=<id>&side=a|b — serve a ballot item image."""
    if not _SLUG_RE.fullmatch(slug):
        raise JobError("Invalid ballot slug.", 400)
    item_id = (query.get("item") or [""])[0].strip()
    side = (query.get("side") or ["a"])[0].strip().lower()
    if not item_id or side not in {"a", "b"}:
        raise JobError("Query parameters 'item' and 'side' (a or b) are required.", 400)
    discovered = _discover_all()
    pack = discovered.get(slug)
    if pack is None:
        raise JobError(f"Ballot not found: {slug}", 404)
    target = next((it for it in pack["items"] if it["item_id"] == item_id), None)
    if target is None:
        raise JobError(f"Ballot item not found: {item_id}", 404)
    path: Path | None = target.get(f"image_{side}_path")
    if path is None or not path.is_file():
        raise JobError(f"Image not available for {item_id} side {side}.", 404)
    ext = path.suffix.lower()
    if ext not in _TYPES:
        raise JobError("Unsupported image type.", 400)
    content_type, magics = _TYPES[ext]
    try:
        raw = path.read_bytes()
    except OSError as exc:
        raise JobError(f"Could not read ballot image ({exc.strerror}).", 500) from exc
    if not any(raw.startswith(m) for m in magics):
        raise JobError("Image header does not match file extension.", 400)
    return raw, content_type


def record_vote(slug: str, body: dict[str, Any]) -> dict[str, Any]:
    """POST /ballots/{slug}/vote — persist answer-first submission or validated vote."""
    if not _SLUG_RE.fullmatch(slug):
        raise JobError("Invalid ballot slug.", 400)
    if not isinstance(body, dict):
        raise JobError("Vote body must be a JSON object.", 400)
    discovered = _discover_all()
    pack = discovered.get(slug)
    if pack is None:
        raise JobError(f"Ballot not found: {slug}", 404)
    item_id = str(body.get("item_id") or "").strip()
    target = next((it for it in pack["items"] if it["item_id"] == item_id), None)
    if target is None:
        raise JobError(f"Unknown ballot item: {item_id}", 400)
    kind = pack["kind"]
    reviewer = str(body.get("reviewer") or "").strip()[:80]
    action = str(body.get("action") or "").strip().lower()
    human_answer = str(body.get("human_answer") or "").strip()[:4000]
    choice = str(body.get("choice") or body.get("pick") or "").strip()
    is_af = bool(target.get("answer_first"))

    if action == "answer" or (not choice and "human_answer" in body):
        if not human_answer:
            raise JobError("Answer must not be empty.", 400)
        answer_record: dict[str, Any] = {
            "ts": datetime.now(UTC).isoformat(timespec="seconds"),
            "slug": slug,
            "kind": kind,
            "item_id": item_id,
            "event": "answer",
            "human_answer": human_answer,
            "reviewer": reviewer,
        }
        with _LOCK:
            vdir = _votes_dir()
            vdir.mkdir(parents=True, exist_ok=True)
            vfile = vdir / f"{slug}.jsonl"
            with vfile.open("a", encoding="utf-8") as fh:
                fh.write(json.dumps(answer_record, sort_keys=True) + "\n")
            answers, votes = _load_records(slug)

        valid_ids = {it["item_id"] for it in pack["items"]}
        voted = sum(1 for k in votes if k in valid_ids)
        total = len(pack["items"])
        public_item = _public_item(target, votes.get(item_id), answers.get(item_id))
        return {
            "ok": True,
            "slug": slug,
            "revealed": public_item["revealed"],
            "item": public_item,
            "voted": voted,
            "total": total,
            "remaining": max(0, total - voted),
            "status": _status_for(voted, total),
        }

    if choice not in _VALID_CHOICES[kind]:
        allowed = ", ".join(sorted(_VALID_CHOICES[kind]))
        raise JobError(f"Invalid choice '{choice}' for {kind}; expected one of: {allowed}.", 400)

    if is_af:
        with _LOCK:
            existing_answers, existing_votes = _load_records(slug)
        prior_answer = str(
            (existing_answers.get(item_id) or {}).get("human_answer")
            or (existing_votes.get(item_id) or {}).get("human_answer")
            or ""
        ).strip()
        effective_answer = human_answer or prior_answer
        if not effective_answer:
            raise JobError(
                "Submit a non-empty answer first before recording a vote.", 400
            )
    else:
        effective_answer = ""

    note = str(body.get("note") or "").strip()[:500]
    record: dict[str, Any] = {
        "ts": datetime.now(UTC).isoformat(timespec="seconds"),
        "slug": slug,
        "kind": kind,
        "item_id": item_id,
        "choice": choice,
        "reviewer": reviewer,
        "note": note,
    }
    if effective_answer:
        record["human_answer"] = effective_answer
    if kind == "card_bakeoff" and pack["arm"] == "tags":
        recall: dict[str, str] = {}
        for key in ("Aprop", "Acolour", "Bprop", "Bcolour"):
            val = str(body.get(key) or "").strip().lower()
            if val in {"yes", "no"}:
                recall[key] = val
        if recall:
            record["recall"] = recall
    if kind == "tag_proposals" and "include_in_draft" in body:
        record["include_in_draft"] = bool(body["include_in_draft"])

    with _LOCK:
        vdir = _votes_dir()
        vdir.mkdir(parents=True, exist_ok=True)
        vfile = vdir / f"{slug}.jsonl"
        with vfile.open("a", encoding="utf-8") as fh:
            fh.write(json.dumps(record, sort_keys=True) + "\n")
        answers, votes = _load_records(slug)

    valid_ids = {it["item_id"] for it in pack["items"]}
    voted = sum(1 for k in votes if k in valid_ids)
    total = len(pack["items"])
    public_item = _public_item(target, votes.get(item_id), answers.get(item_id))
    return {
        "ok": True,
        "slug": slug,
        "revealed": public_item["revealed"],
        "item": public_item,
        "vote": record,
        "voted": voted,
        "total": total,
        "remaining": max(0, total - voted),
        "status": _status_for(voted, total),
    }


def export_ballot(slug: str) -> dict[str, Any]:
    """POST /ballots/{slug}/export — write deduplicated votes in replay JSON format."""
    if not _SLUG_RE.fullmatch(slug):
        raise JobError("Invalid ballot slug.", 400)
    discovered = _discover_all()
    pack = discovered.get(slug)
    if pack is None:
        raise JobError(f"Ballot not found: {slug}", 404)
    votes = _load_votes(slug)
    kind = pack["kind"]
    payload: Any
    if kind == "card_bakeoff":
        vote_map: dict[str, dict[str, Any]] = {}
        for item in pack["items"]:
            rec = votes.get(item["item_id"])
            if rec is None:
                continue
            entry: dict[str, Any] = {"pick": rec["choice"]}
            if isinstance(rec.get("recall"), dict):
                entry.update(rec["recall"])
            vote_map[item["item_id"]] = entry
        payload = {"id": pack["sheet_id"], "votes": vote_map}
    elif kind == "same_char_trial":
        answers: dict[str, bool] = {}
        for item in pack["items"]:
            rec = votes.get(item["item_id"])
            if rec is None or rec["choice"] == "uncertain":
                continue
            answers[item["item_id"]] = rec["choice"] == "same"
        payload = answers
    elif kind == "identity_pilot":
        rows = []
        for item in pack["items"]:
            rec = votes.get(item["item_id"])
            same = None
            if rec is not None and rec["choice"] in {"same", "different"}:
                same = rec["choice"] == "same"
            rows.append({
                "id": item["item_id"],
                "stratum": item.get("stratum", ""),
                "split": item.get("split", ""),
                "same": same,
            })
        payload = {"id": pack["sheet_id"], "pairs": rows}
    elif kind == "answer_first":
        answers_rec, _ = _load_records(slug)
        exported_answers: dict[str, dict[str, Any]] = {}
        for item in pack["items"]:
            rec = votes.get(item["item_id"])
            ans = answers_rec.get(item["item_id"])
            human_ans = str(
                (ans or {}).get("human_answer") or (rec or {}).get("human_answer") or ""
            ).strip()
            if not human_ans and rec is None:
                continue
            exported_answers[item["item_id"]] = {
                "prompt": item.get("prompt", ""),
                "human_answer": human_ans,
                "choice": rec["choice"] if rec else "",
                "note": rec.get("note", "") if rec else "",
                "reviewer": (rec or ans or {}).get("reviewer", ""),
            }
        payload = {"id": pack["sheet_id"], "answers": exported_answers}
    else:  # tag_proposals
        labels = {}
        draft_choices = {}
        for item in pack["items"]:
            rec = votes.get(item["item_id"])
            if rec is None:
                continue
            labels[item["item_id"]] = rec["choice"]
            if "include_in_draft" in rec:
                draft_choices[item["item_id"]] = bool(rec["include_in_draft"])
        payload = {
            "id": pack["sheet_id"],
            "labels": labels,
            "draft_choices": draft_choices,
        }

    with _LOCK:
        edir = _exports_dir()
        edir.mkdir(parents=True, exist_ok=True)
        out_path = edir / f"{slug}.answers.json"
        fd, tmp_name = tempfile.mkstemp(dir=edir, prefix=f".{slug}.", suffix=".tmp")
        try:
            with os.fdopen(fd, "w", encoding="utf-8") as fh:
                json.dump(payload, fh, indent=2, sort_keys=True)
                fh.write("\n")
            os.replace(tmp_name, out_path)
        except Exception:
            if os.path.exists(tmp_name):
                os.unlink(tmp_name)
            raise

    valid_ids = {it["item_id"] for it in pack["items"]}
    voted = sum(1 for k in votes if k in valid_ids)
    return {
        "ok": True,
        "slug": slug,
        "kind": kind,
        "voted": voted,
        "total": len(pack["items"]),
        "export_path": str(out_path),
    }
