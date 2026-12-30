"""HITL-DASH hints, not solutions (#657).

Cross marks an issue as his own and writes the fix. Agents may give a hint
or review his diff. Agents must never write the fix, patch the file, or
replace his attempt. The hint stays hidden until Cross asks for it. A
rejected attempt is returned unchanged.

The review and hint generator is deterministic and local. It may point at a
failing check, a missing test, or a contradiction. It never emits a unified
diff, a replacement file, or a code patch.

Store: ``$ROGUE_PLAY_DATA/dashboard/hints/store.json``.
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
_ID = re.compile(r"^[a-z0-9][a-z0-9_-]{0,63}$")
NOTICE = (
    "Hints, not solutions. Cross marks an item as his and writes the fix. "
    "Agents may hint or review his diff. Agents never write the fix, patch "
    "the file, or replace his attempt. The hint stays hidden until Cross asks."
)
_FORBIDDEN_KEYS = frozenset({
    "patch", "autofix", "auto_fix", "replacement", "solution", "agent_fix",
    "rewrite", "apply_patch", "fixed_diff", "suggested_patch",
})
_PATCH_MARKERS = (
    "diff --git",
    "\n--- ",
    "\n+++ ",
    "\n@@ ",
    "*** Begin Patch",
    "<<<<<<<",
    ">>>>>>>",
    "```diff",
)
_REFUSE = (
    "agents never write the fix, patch the file, or replace Cross's attempt"
)


def _now() -> str:
    return datetime.now(UTC).replace(microsecond=0).isoformat().replace("+00:00", "Z")


def _store_path() -> Path:
    folder = data_root() / "dashboard" / "hints"
    folder.mkdir(parents=True, exist_ok=True)
    return folder / "store.json"


def _empty() -> dict:
    return {"items": []}


def _load() -> dict:
    path = _store_path()
    if not path.is_file():
        return _empty()
    try:
        value = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise JobError(f"hints store is unreadable: {exc}", 500) from exc
    if not isinstance(value, dict):
        raise JobError("hints store must be an object", 500)
    items = value.get("items") if isinstance(value.get("items"), list) else []
    return {"items": items}


def _save(store: dict) -> None:
    path = _store_path()
    temporary = path.with_suffix(".json.tmp")
    temporary.write_text(json.dumps(store, indent=2) + "\n", encoding="utf-8")
    temporary.replace(path)


def _require_id(raw: object, label: str = "id") -> str:
    if not isinstance(raw, str) or not _ID.fullmatch(raw):
        raise JobError(f"{label} must be a lowercase id (letters, digits, _ or -)")
    return raw


def _require_attempt(raw: object) -> str:
    if not isinstance(raw, str):
        raise JobError("attempt must be the diff Cross wrote")
    if len(raw) > 200_000:
        raise JobError("attempt is longer than 200000 characters")
    return raw


def _refuse_agent_fill(body: dict) -> None:
    hits = sorted(key for key in body if key in _FORBIDDEN_KEYS)
    if hits:
        raise JobError(_REFUSE + "; refused " + ", ".join(hits), 403)


def contains_patch(text: str) -> bool:
    """True when text looks like a unified diff, replacement, or code patch."""
    if not isinstance(text, str) or not text:
        return False
    padded = "\n" + text
    return any(marker in padded or marker in text for marker in _PATCH_MARKERS)


def _assert_no_patch(text: str, label: str) -> None:
    if contains_patch(text):
        raise JobError(f"{label} refused to emit a patch", 500)


def review_attempt(attempt: str) -> dict:
    """Deterministic local review. Findings only; never a patch."""
    findings: list[dict] = []
    lower = attempt.lower()
    if not attempt.strip():
        findings.append({
            "kind": "missing_attempt",
            "detail": "No attempt was submitted.",
        })
    else:
        if "test" not in lower:
            findings.append({
                "kind": "missing_test",
                "detail": "The attempt does not name a test.",
            })
        if "fail" in lower or "error:" in lower:
            findings.append({
                "kind": "failing_check",
                "detail": "The attempt names a failing check.",
            })
        if "all tests pass" in lower and "fail" in lower:
            findings.append({
                "kind": "contradiction",
                "detail": "The attempt says tests pass and also names a failure.",
            })
        looks_like_diff = ("---" in attempt or "+++" in attempt or "diff --git" in attempt)
        if looks_like_diff and "@@" not in attempt:
            findings.append({
                "kind": "missing_hunk",
                "detail": "The submitted diff has no hunk marker.",
            })
    review = {
        "findings": findings,
        "finding_count": len(findings),
        "patched": False,
        "contains_patch": False,
        "summary": (
            "Review of Cross's attempt. No patch is included."
            if findings else
            "No failing check, missing test, or contradiction was found."
        ),
    }
    blob = json.dumps(review, sort_keys=True)
    _assert_no_patch(blob, "review")
    _assert_no_patch(review["summary"], "review")
    for row in findings:
        _assert_no_patch(row["detail"], "review")
    return review


def hint_for(attempt: str, review: dict | None = None) -> str:
    """Deterministic local hint. Never a patch."""
    review = review if review is not None else review_attempt(attempt)
    kinds = {row["kind"] for row in review["findings"]}
    if "missing_attempt" in kinds:
        hint = "Submit the diff you wrote. A hint stays hidden until you ask."
    elif "contradiction" in kinds:
        hint = "The attempt contradicts itself about whether a check passed."
    elif "failing_check" in kinds:
        hint = "A failing check is named. Read that check before changing anything else."
    elif "missing_test" in kinds:
        hint = "A test for this change is not named in the attempt."
    elif "missing_hunk" in kinds:
        hint = "The submitted diff has no hunk to review."
    else:
        hint = "No failing check, missing test, or contradiction was found in the attempt."
    _assert_no_patch(hint, "hint")
    return hint


def _find(store: dict, item_id: str) -> dict | None:
    for row in store["items"]:
        if isinstance(row, dict) and row.get("id") == item_id:
            return row
    return None


def _public_item(item: dict) -> dict:
    hint_requested = bool(item.get("hint_requested"))
    review_requested = bool(item.get("review_requested"))
    out = {
        "id": item.get("id", ""),
        "title": item.get("title", ""),
        "marked_by": item.get("marked_by", ""),
        "attempt": item.get("attempt", ""),
        "status": item.get("status", "marked"),
        "hint_requested": hint_requested,
        "review_requested": review_requested,
        "hint_hidden": not hint_requested,
        "patched": False,
        "rewritten": False,
    }
    if hint_requested:
        hint = item.get("hint") if isinstance(item.get("hint"), str) else ""
        _assert_no_patch(hint, "hint")
        out["hint"] = hint
    if review_requested:
        review = item.get("review") if isinstance(item.get("review"), dict) else {}
        blob = json.dumps(review, sort_keys=True)
        _assert_no_patch(blob, "review")
        out["review"] = review
    return out


def _snapshot(store: dict) -> dict:
    return {
        "notice": NOTICE,
        "items": [_public_item(row) for row in store["items"] if isinstance(row, dict)],
        "patched": False,
        "autofixed": False,
        "rewritten": False,
    }


def snapshot() -> dict:
    with _LOCK:
        return _snapshot(_load())


def mark_item(body: dict) -> dict:
    _refuse_agent_fill(body)
    item_id = _require_id(body.get("id"))
    title_raw = body.get("title", item_id)
    if not isinstance(title_raw, str) or not title_raw.strip():
        raise JobError("title must be text Cross typed")
    title = title_raw.strip()
    if len(title) > 200:
        raise JobError("title is longer than 200 characters")
    with _LOCK:
        store = _load()
        existing = _find(store, item_id)
        if existing is None:
            store["items"].append({
                "id": item_id,
                "title": title,
                "marked_by": "cross",
                "attempt": "",
                "status": "marked",
                "hint_requested": False,
                "review_requested": False,
                "hint": "",
                "review": {},
                "updated_at": _now(),
            })
        else:
            existing["title"] = title
            existing["marked_by"] = "cross"
            existing["updated_at"] = _now()
        _save(store)
        return _snapshot(store)


def submit_attempt(body: dict) -> dict:
    _refuse_agent_fill(body)
    item_id = _require_id(body.get("id"))
    attempt = _require_attempt(body.get("attempt"))
    with _LOCK:
        store = _load()
        item = _find(store, item_id)
        if item is None:
            raise JobError("mark the item as yours before submitting a diff", 404)
        if item.get("marked_by") != "cross":
            raise JobError("only Cross's marked item can take an attempt")
        item["attempt"] = attempt
        item["status"] = "submitted"
        item["hint_requested"] = False
        item["review_requested"] = False
        item["hint"] = ""
        item["review"] = {}
        item["updated_at"] = _now()
        _save(store)
        snap = _snapshot(store)
        public = next(row for row in snap["items"] if row["id"] == item_id)
        if public["attempt"] != attempt:
            raise JobError("attempt store refused to rewrite Cross's diff", 500)
        return snap


def reject_attempt(body: dict) -> dict:
    _refuse_agent_fill(body)
    item_id = _require_id(body.get("id"))
    with _LOCK:
        store = _load()
        item = _find(store, item_id)
        if item is None:
            raise JobError("no marked item with that id", 404)
        attempt = item.get("attempt") if isinstance(item.get("attempt"), str) else ""
        item["status"] = "rejected"
        item["updated_at"] = _now()
        _save(store)
        stored = _find(_load(), item_id)
        returned = stored.get("attempt") if stored and isinstance(stored.get("attempt"), str) else ""
        if returned != attempt:
            raise JobError("rejected attempt was not returned unchanged", 500)
        return {
            "id": item_id,
            "attempt": returned,
            "rejected": True,
            "rewritten": False,
            "patched": False,
            "status": "rejected",
        }


def request_hint(body: dict) -> dict:
    _refuse_agent_fill(body)
    item_id = _require_id(body.get("id"))
    with _LOCK:
        store = _load()
        item = _find(store, item_id)
        if item is None:
            raise JobError("no marked item with that id", 404)
        attempt = item.get("attempt") if isinstance(item.get("attempt"), str) else ""
        review = review_attempt(attempt)
        hint = hint_for(attempt, review)
        item["hint"] = hint
        item["hint_requested"] = True
        item["updated_at"] = _now()
        _save(store)
        snap = _snapshot(store)
        public = next(row for row in snap["items"] if row["id"] == item_id)
        public["hint"] = hint
        public["hint_hidden"] = False
        public["hint_requested"] = True
        return snap


def request_review(body: dict) -> dict:
    _refuse_agent_fill(body)
    item_id = _require_id(body.get("id"))
    with _LOCK:
        store = _load()
        item = _find(store, item_id)
        if item is None:
            raise JobError("no marked item with that id", 404)
        attempt = item.get("attempt") if isinstance(item.get("attempt"), str) else ""
        before = attempt
        review = review_attempt(attempt)
        item["review"] = review
        item["review_requested"] = True
        item["updated_at"] = _now()
        if item.get("attempt") != before:
            raise JobError("review refused to rewrite Cross's attempt", 500)
        _save(store)
        return _snapshot(store)


def refuse_patch(_body: dict | None = None) -> dict:
    raise JobError(_REFUSE, 403)


def get_hints(_request: Request) -> dict:
    return snapshot()


def post_mark(request: Request) -> dict:
    return mark_item(request.body)


def post_attempt(request: Request) -> dict:
    return submit_attempt(request.body)


def post_reject(request: Request) -> dict:
    return reject_attempt(request.body)


def post_hint(request: Request) -> dict:
    return request_hint(request.body)


def post_review(request: Request) -> dict:
    return request_review(request.body)


def post_patch(request: Request) -> dict:
    _refuse_agent_fill(request.body)
    return refuse_patch(request.body)


def post_autofix(request: Request) -> dict:
    _refuse_agent_fill(request.body)
    return refuse_patch(request.body)


def post_apply(request: Request) -> dict:
    _refuse_agent_fill(request.body)
    return refuse_patch(request.body)
