"""What ``GetPendingWakes`` may show of a wake: pending wakes joined to their messages, with
gated and private content withheld and previews sanitized."""

from __future__ import annotations

import re
from pathlib import Path

from src.agents.store._sql import load_sql
from src.agents.store.wakes import list_wakes

_SQL = load_sql("wake_preview", sql_dir=Path(__file__).resolve().parent / "sql")

MAX_MESSAGE_PREVIEW_CHARS = 200

_MD_LINK_RE = re.compile(r"\[([^\[\]]+)\]\((?:https?://|mailto:|file://)[^)\s]+\)")
_PRIVATE_RE = re.compile(r"(?i)\b(?:private|gated)\s*[:\]]|^(?:private|gated)$")
_WAKE_ROUTE_RE = re.compile(
    r"^(?:tagged send: (?:channel|tagged|team):[A-Za-z0-9_.:-]+|(?:schedule|task) [A-Za-z0-9_.-]+)"
)
_CREDENTIAL_RE = re.compile(
    r"(?i)-----BEGIN [A-Z0-9 ]*PRIVATE KEY-----|://[^/\s@]+@|[?&](?:key|auth|signature|sig)="
    r"|\b(?:Bearer|Basic)\s+[A-Za-z0-9._~+/=-]+"
)
_KV_SECRET_RE = re.compile(
    r"(?i)(?:\b|_)(?:api[_-]?key|access[_-]?token|refresh[_-]?token|auth[_-]?token|pairing[_-]?token|"
    r"secret[_-]?key|client[_-]?secret|private[_-]?key|password|passwd|secret|token|authorization|cookie)"
    r"[\"']?\s*[:=]"
)
_KNOWN_SECRET_RE = re.compile(
    r"\b(?:sk-(?:proj-|ant-|live-|test-)?[A-Za-z0-9_-]{12,}"
    r"|ya29\.[A-Za-z0-9._-]{10,}"
    r"|AIza[0-9A-Za-z_-]{20,}"
    r"|gh[pousr]_[A-Za-z0-9]{16,}"
    r"|github_pat_[A-Za-z0-9_]{20,}"
    r"|xox[baprs]-[A-Za-z0-9-]{10,}"
    r"|(?:AKIA|ASIA)[0-9A-Z]{16}"
    r"|eyJ[A-Za-z0-9_-]{10,}\.[A-Za-z0-9_-]{10,}\.[A-Za-z0-9_-]{10,})\b"
)
_WS_CONTROL_RE = re.compile(r"[\r\n\t\v\f]+")
_STRIP_CONTROL_RE = re.compile(r"[\x00-\x1f\x7f-\x9f\u200b-\u200f\u202a-\u202e\u2066-\u2069\ufeff]")
_CODE_FENCE_RE = re.compile(r"```[A-Za-z0-9_+-]*")
_COLLAPSE_WS_RE = re.compile(r"\s+")


def _clean_agent_id(value: str | None) -> str | None:
    if not isinstance(value, str) or not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._/-]{0,63}", value):
        return None
    return None if _KNOWN_SECRET_RE.search(value) else value


def _plain_text(text: str) -> str:
    cleaned = _STRIP_CONTROL_RE.sub("", _WS_CONTROL_RE.sub(" ", text))
    cleaned = _CODE_FENCE_RE.sub(" ", cleaned).replace("`", "")
    cleaned = _MD_LINK_RE.sub(r"\1", cleaned)
    return _COLLAPSE_WS_RE.sub(" ", cleaned).strip()


def sanitize_message_preview(text: str | None, max_len: int = MAX_MESSAGE_PREVIEW_CHARS) -> str | None:
    """Return a plain-text, secret-redacted, length-capped preview for ``PendingWakesList``."""
    if not isinstance(text, str) or max_len <= 0:
        return None
    cleaned = _plain_text(text)
    if not cleaned or _PRIVATE_RE.search(cleaned):
        return None
    # A quoted or wrapped credential can span several words. Withhold the entire
    # preview instead of trying to guess where its value ends.
    if any(pattern.search(cleaned) for pattern in (_CREDENTIAL_RE, _KV_SECRET_RE, _KNOWN_SECRET_RE)):
        cleaned = "[REDACTED]"
    if len(cleaned) > max_len:
        if max_len <= 3:
            return cleaned[:max_len]
        return cleaned[:max_len - 3].rstrip() + "..."
    return cleaned


def pending_wakes_payload(hub) -> list[dict]:
    """Pending wakes enriched with optional ``from_agent`` and ``message_preview`` joined by ``message_id``."""
    wakes = list_wakes(hub, None, True)
    message_ids = list({
        wake["message_id"]
        for wake in wakes
        if isinstance(wake.get("message_id"), str) and wake["message_id"].strip()
    })
    messages_by_id: dict[str, tuple[str, str, str | None, str | None]] = {}
    if message_ids:
        placeholders = ",".join("?" for _ in message_ids)
        # A second wake must not bypass an existing gate, even if the gated
        # wake is older than list_wakes' 100-row window.
        rows = hub.conn.execute(
            _SQL["pending_wake_messages"].format(placeholders=placeholders),
            message_ids,
        ).fetchall()
        messages_by_id = {row[0]: row[1:] for row in rows}
    out: list[dict] = []
    for wake in wakes:
        entry = dict(wake)
        out.append(entry)
        # Android falls back to displaying reason when message_preview is absent.
        reason = sanitize_message_preview(wake["reason"])
        entry["reason"] = reason
        if not wake["message_id"]:
            continue
        message = messages_by_id.get(wake["message_id"])
        if (message is None or message[1] != wake["target_agent"]
                or _PRIVATE_RE.search(_plain_text(message[2] or ""))
                or _PRIVATE_RE.search(_plain_text(wake["reason"] or ""))):
            entry["reason"] = None
            continue
        raw_from, _, _, raw_body = message
        from_agent = _clean_agent_id(raw_from)
        if from_agent is not None:
            entry["from_agent"] = from_agent
        if wake["requires_human_gate"] or raw_body is None:
            route = _WAKE_ROUTE_RE.match(reason or "")
            entry["reason"] = route.group() if route else None
            continue
        preview = sanitize_message_preview(raw_body)
        if preview is not None:
            entry["message_preview"] = preview
        else:
            entry["reason"] = None
    return out
