"""Hand-written atlas editor (#649 / HITL-DASH).

Cross types every atlas entry and every manual link. The contradiction check
only flags mismatches. It never rewrites an entry, never invents a link, and
never writes canon lore under ``docs/design`` or the live catalog.

Store: ``$ROGUE_PLAY_DATA/dashboard/lore_editor/store.json``.
"""

from __future__ import annotations

import json
import re
import threading
from datetime import UTC, datetime
from pathlib import Path

from src.shared.errors import JobError
from src.shared.paths import data_root
from src.shared.request import Request

_LOCK = threading.Lock()
_ID = re.compile(r"^[a-z0-9][a-z0-9_-]{0,47}$")
_CLAIM = re.compile(
    r"^claim:\s*([a-z0-9][a-z0-9_-]{0,47})\.([a-z0-9][a-z0-9_-]{0,47})\s*=\s*(.+)$",
    re.IGNORECASE,
)
_OPPOSING = {
    frozenset({"allied_with", "enemy_of"}),
    frozenset({"allied_with", "at_war_with"}),
    frozenset({"trade_with", "embargo_on"}),
}
NOTICE = (
    "Hand-written atlas only. Cross types every entry and every manual link. "
    "The contradiction check flags mismatches and never rewrites an entry."
)
_FORBIDDEN_KEYS = frozenset({"rewrite", "autofill", "generate", "agent_text", "suggested_body"})


def _now() -> str:
    return datetime.now(UTC).replace(microsecond=0).isoformat().replace("+00:00", "Z")


def _store_path() -> Path:
    folder = data_root() / "dashboard" / "lore_editor"
    folder.mkdir(parents=True, exist_ok=True)
    return folder / "store.json"


def _empty() -> dict:
    return {"entries": [], "links": [], "flags": [], "checked_at": ""}


def _load() -> dict:
    path = _store_path()
    if not path.is_file():
        return _empty()
    try:
        value = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise JobError(f"lore editor store is unreadable: {exc}", 500) from exc
    if not isinstance(value, dict):
        raise JobError("lore editor store must be an object", 500)
    entries = value.get("entries") if isinstance(value.get("entries"), list) else []
    links = value.get("links") if isinstance(value.get("links"), list) else []
    flags = value.get("flags") if isinstance(value.get("flags"), list) else []
    checked_at = value.get("checked_at") if isinstance(value.get("checked_at"), str) else ""
    return {"entries": entries, "links": links, "flags": flags, "checked_at": checked_at}


def _save(store: dict) -> None:
    path = _store_path()
    temporary = path.with_suffix(".json.tmp")
    temporary.write_text(json.dumps(store, indent=2) + "\n", encoding="utf-8")
    temporary.replace(path)


def _require_id(raw: object, label: str) -> str:
    if not isinstance(raw, str) or not _ID.fullmatch(raw):
        raise JobError(f"{label} must be a lowercase id (letters, digits, _ or -)")
    return raw


def _require_text(raw: object, label: str, *, allow_empty: bool = False, limit: int = 8000) -> str:
    if not isinstance(raw, str):
        raise JobError(f"{label} must be text Cross typed")
    text = raw.replace("\r\n", "\n")
    if not allow_empty and not text.strip():
        raise JobError(f"{label} must be text Cross typed")
    if len(text) > limit:
        raise JobError(f"{label} is longer than {limit} characters")
    return text


def _refuse_agent_fill(body: dict) -> None:
    hits = sorted(key for key in body if key in _FORBIDDEN_KEYS)
    if hits:
        raise JobError("agents never write lore; refused " + ", ".join(hits))


def _snapshot(store: dict) -> dict:
    return {
        "notice": NOTICE,
        "entries": store["entries"],
        "links": store["links"],
        "flags": store["flags"],
        "checked_at": store["checked_at"],
        "rewritten": False,
        "canon_written": False,
    }


def _claims_in(entry: dict) -> list[dict]:
    body = entry.get("body") if isinstance(entry.get("body"), str) else ""
    found = []
    for index, line in enumerate(body.splitlines(), start=1):
        match = _CLAIM.fullmatch(line.strip())
        if not match:
            continue
        found.append({
            "entry_id": entry.get("id", ""),
            "subject": match.group(1).lower(),
            "predicate": match.group(2).lower(),
            "object": match.group(3).strip(),
            "line": index,
        })
    return found


def _norm(value: str) -> str:
    return " ".join(value.lower().split())


def find_contradictions(entries: list[dict], links: list[dict]) -> list[dict]:
    """Return flags only. Callers must not use this to rewrite entries."""
    flags: list[dict] = []
    ids = {row.get("id") for row in entries if isinstance(row, dict)}
    claims: list[dict] = []
    for entry in entries:
        if isinstance(entry, dict):
            claims.extend(_claims_in(entry))

    grouped: dict[tuple[str, str], list[dict]] = {}
    for claim in claims:
        grouped.setdefault((claim["subject"], claim["predicate"]), []).append(claim)
    for (subject, predicate), rows in grouped.items():
        objects = {_norm(row["object"]) for row in rows}
        if len(objects) < 2:
            continue
        flags.append({
            "kind": "claim_mismatch",
            "subject": subject,
            "predicate": predicate,
            "detail": (
                f"{subject}.{predicate} is written as "
                + " vs ".join(sorted({row["object"] for row in rows}))
            ),
            "entry_ids": sorted({row["entry_id"] for row in rows}),
            "rewritten": False,
        })

    pair_relations: dict[tuple[str, str], list[dict]] = {}
    for link in links:
        if not isinstance(link, dict):
            continue
        src = link.get("from_id", "")
        dst = link.get("to_id", "")
        relation = link.get("relation", "")
        if src not in ids or dst not in ids:
            flags.append({
                "kind": "missing_entry",
                "subject": src,
                "predicate": relation,
                "detail": f"manual link {src} -{relation}-> {dst} names an entry that is not in the atlas",
                "entry_ids": [item for item in (src, dst) if item],
                "rewritten": False,
            })
        pair = tuple(sorted((src, dst)))
        pair_relations.setdefault(pair, []).append(link)
        expected = None
        for claim in claims:
            if claim["subject"] == src and claim["predicate"] == f"link_{dst}":
                expected = claim
                break
            if claim["subject"] == src and claim["predicate"] == "relation" and _norm(claim["object"]) != _norm(relation):
                expected = claim
        if expected and _norm(expected["object"]) != _norm(relation) and expected["predicate"] != "relation":
            flags.append({
                "kind": "link_mismatch",
                "subject": src,
                "predicate": relation,
                "detail": (
                    f"manual link {src} -{relation}-> {dst} disagrees with "
                    f"{expected['entry_id']} claim {expected['subject']}.{expected['predicate']} = {expected['object']}"
                ),
                "entry_ids": [src, expected["entry_id"]],
                "rewritten": False,
            })
        elif expected and expected["predicate"] == "relation" and _norm(expected["object"]) != _norm(relation):
            flags.append({
                "kind": "link_mismatch",
                "subject": src,
                "predicate": relation,
                "detail": (
                    f"manual link {src} -{relation}-> {dst} disagrees with "
                    f"{expected['entry_id']} claim {expected['subject']}.relation = {expected['object']}"
                ),
                "entry_ids": [src, expected["entry_id"]],
                "rewritten": False,
            })

    for pair, rows in pair_relations.items():
        relations = {_norm(str(row.get("relation", ""))) for row in rows}
        for left in relations:
            for right in relations:
                if left >= right:
                    continue
                if frozenset({left, right}) in _OPPOSING:
                    flags.append({
                        "kind": "opposing_links",
                        "subject": pair[0],
                        "predicate": left,
                        "detail": f"manual links between {pair[0]} and {pair[1]} say both {left} and {right}",
                        "entry_ids": list(pair),
                        "rewritten": False,
                    })
    return flags


def snapshot() -> dict:
    with _LOCK:
        return _snapshot(_load())


def add_entry(body: dict) -> dict:
    _refuse_agent_fill(body)
    entry_id = _require_id(body.get("id"), "id")
    title = _require_text(body.get("title"), "title", limit=200)
    text = _require_text(body.get("body"), "body")
    with _LOCK:
        store = _load()
        kept = [row for row in store["entries"] if not (isinstance(row, dict) and row.get("id") == entry_id)]
        kept.append({
            "id": entry_id,
            "title": title.strip(),
            "body": text,
            "written_by": "cross",
            "updated_at": _now(),
        })
        store["entries"] = kept
        store["flags"] = []
        store["checked_at"] = ""
        _save(store)
        return _snapshot(store)


def add_link(body: dict) -> dict:
    _refuse_agent_fill(body)
    src = _require_id(body.get("from_id"), "from_id")
    dst = _require_id(body.get("to_id"), "to_id")
    relation = _require_id(body.get("relation"), "relation")
    note = _require_text(body.get("note", ""), "note", allow_empty=True, limit=500)
    if src == dst:
        raise JobError("a manual link needs two different entry ids")
    with _LOCK:
        store = _load()
        kept = [
            row for row in store["links"]
            if not (
                isinstance(row, dict)
                and row.get("from_id") == src
                and row.get("to_id") == dst
                and row.get("relation") == relation
            )
        ]
        kept.append({
            "from_id": src,
            "to_id": dst,
            "relation": relation,
            "note": note,
            "written_by": "cross",
            "updated_at": _now(),
        })
        store["links"] = kept
        store["flags"] = []
        store["checked_at"] = ""
        _save(store)
        return _snapshot(store)


def check() -> dict:
    with _LOCK:
        store = _load()
        before_entries = json.dumps(store["entries"], sort_keys=True)
        before_links = json.dumps(store["links"], sort_keys=True)
        flags = find_contradictions(store["entries"], store["links"])
        store["flags"] = flags
        store["checked_at"] = _now()
        after_entries = json.dumps(store["entries"], sort_keys=True)
        after_links = json.dumps(store["links"], sort_keys=True)
        if before_entries != after_entries or before_links != after_links:
            raise JobError("contradiction check refused to rewrite lore", 500)
        _save(store)
        result = _snapshot(store)
        result["flag_count"] = len(flags)
        return result


def get_editor(_request: Request) -> dict:
    return snapshot()


def post_entry(request: Request) -> dict:
    return add_entry(request.body)


def post_link(request: Request) -> dict:
    return add_link(request.body)


def post_check(_request: Request) -> dict:
    return check()
