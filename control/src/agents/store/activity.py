"""Activity view and task timeline (``store/activity/``), read only.

``get_activity_view`` rolls tasks, work sessions and the remaining audit rows up into one
item each, newest first. ``get_task_timeline`` lists one task's creation, steps, messages,
wakes and matching audit rows in timestamp order. Timestamps compare as strings, as in Rust.
"""

from __future__ import annotations

import json
from pathlib import PurePosixPath

from src.agents.store._sql import load_sql
from src.agents.store.audit import list_audit_events
from src.agents.store.clock import now_rfc3339
from src.agents.store.hub import Hub
from src.agents.store.sessions import list_work_sessions
from src.agents.store.tasks import list_tasks
from src.agents.store.text import eq_ignore_ascii_case, rust_lines, trim

ACTIVE = frozenset({"pending", "running", "input_required", "auth_required"})
_META_TEXT = ("exe", "attribution", "agent", "task_id", "session_id", "work_session_id")
_SQL = load_sql("activity")


# ---------------------------------------------------------------------------- helpers


# char::is_whitespace (Unicode White_Space). Python's str.split() also splits on \x1c-\x1f.
_RUST_WHITESPACE = frozenset(
    "\t\n\x0b\x0c\r \x85\xa0\u1680\u2028\u2029\u202f\u205f\u3000"
    + "".join(chr(c) for c in range(0x2000, 0x200B))
)


def _split_whitespace(text: str) -> list[str]:
    """``str::split_whitespace``."""
    parts, current = [], []
    for ch in text:
        if ch in _RUST_WHITESPACE:
            if current:
                parts.append("".join(current))
                current = []
        else:
            current.append(ch)
    if current:
        parts.append("".join(current))
    return parts


def parse_process_meta(process_json: str) -> dict:
    """``ProcessJsonMeta``: every field None unless the JSON is an object of the right types."""
    empty = {key: None for key in ("cmdline", *_META_TEXT)}
    try:
        value = json.loads(process_json)
    except ValueError:
        return empty
    if not isinstance(value, dict):
        return empty
    for key in _META_TEXT:
        if value.get(key) is not None and not isinstance(value[key], str):
            return empty
    return {"cmdline": value.get("cmdline"), **{key: value.get(key) for key in _META_TEXT}}


def _slice_session_id(meta: dict) -> str | None:
    return meta["work_session_id"] or meta["session_id"] or None


def parse_cmdline(value: object) -> list[str]:
    if isinstance(value, list):
        return [item for item in value if isinstance(item, str)]
    if isinstance(value, str):
        return _split_whitespace(value)
    return []


def extract_commands_from_text(text: str, out: list[dict], timestamp: str) -> None:
    """``$ cmd`` lines, and ``> cargo|git|npm ...`` lines, as capture commands (deduped by text)."""
    for line in rust_lines(text):
        stripped = trim(line)
        command = None
        if stripped.startswith("$ "):
            command = trim(stripped[2:])
        elif stripped.startswith("> "):
            inner = trim(stripped[2:])
            if inner.startswith(("cargo ", "git ", "npm ")):
                command = inner
        if command and not any(existing["raw"] == command for existing in out):
            out.append({
                "cmdline": _split_whitespace(command),
                "raw": command,
                "exe": None,
                "observed_at": timestamp,
                "attribution": None,
                "source": "capture",
            })


def workspace_paths_overlap(left: str, right: str) -> bool:
    """Either path is the other or its child, component by component."""

    def normalized(path: str) -> str:
        return path if path == "/" else path.rstrip("/\\")

    def same_or_child(path: str, root: str) -> bool:
        return path == root or root == "/" or (path.startswith(root) and path[len(root):][:1] in ("/", "\\"))

    left, right = normalized(left), normalized(right)
    return same_or_child(left, right) or same_or_child(right, left)


def _file_touch(audit: dict) -> dict:
    return {
        "path": audit["path"],
        "operation": audit["operation"],
        "observed_at": audit["observed_at"],
        "content_hash": audit["content_hash"],
        "status": audit["status"],
    }


def _audit_command(audit: dict, meta: dict) -> dict | None:
    cmdline = parse_cmdline(meta["cmdline"]) if meta["cmdline"] is not None else []
    if not cmdline and meta["exe"] is None:
        return None
    return {
        "cmdline": cmdline,
        "raw": " ".join(cmdline) if cmdline else (meta["exe"] or ""),
        "exe": meta["exe"],
        "observed_at": audit["observed_at"],
        "attribution": meta["agent"] if meta["agent"] is not None else meta["attribution"],
        "source": "audit",
    }


def _item(
    item_id: str, kind: str, title: str, status: str, workspace: str | None, started: str, updated: str,
    agents: list[str], commands: list[dict], files: list[dict], messages: int, captures: int,
) -> dict:
    return {
        "id": item_id,
        "kind": kind,
        "title": title,
        "status": status,
        "workspace_path": workspace,
        "started_at": started,
        "updated_at": updated,
        "agents": agents,
        "commands": commands,
        "files": files,
        "message_count": messages,
        "capture_count": captures,
    }


# ---------------------------------------------------------------------------- activity view


def _task_items(hub: Hub, flt: dict, audits: list[dict], matches, matched: set[str]) -> list[dict]:
    items = []
    for task in list_tasks(hub):
        since, until, ws = flt.get("since"), flt.get("until"), flt.get("workspace_path")
        if since is not None and task["updated_at"] < since and task["created_at"] < since:
            continue
        if until is not None and task["created_at"] > until:
            continue
        if ws is not None and not (task["workspace_path"] is not None and workspace_paths_overlap(task["workspace_path"], ws)):
            continue
        agents = {s["agent"] for s in task["steps"] if trim(s["agent"])}
        agents.update(task["open_agents"])
        agents.update(task["pending_agents"])
        count = 0
        commands: list[dict] = []
        for from_a, to_a, body in hub.conn.execute(
            _SQL["list_task_messages_brief"], (task["id"],)
        ).fetchall():
            count += 1
            if trim(from_a) and from_a != "human":
                agents.add(from_a)
            if trim(to_a) and to_a != "team" and not to_a.startswith("session:"):
                agents.add(to_a)
            extract_commands_from_text(body, commands, task["created_at"])
        for (target,) in hub.conn.execute(
            _SQL["list_task_wake_targets"], (f"%task {task['id']}%",)
        ).fetchall():
            agents.add(target)
        names = sorted(agents)
        if not matches(names):
            continue
        files = []
        active = task["status"] in ACTIVE
        for audit in audits:
            meta = parse_process_meta(audit["process_json"])
            explicit = meta["task_id"] == task["id"]
            ws_match = task["workspace_path"] is not None and workspace_paths_overlap(task["workspace_path"], audit["root_path"])
            time_match = audit["observed_at"] >= task["created_at"] and (active or audit["observed_at"] <= task["updated_at"])
            if explicit or (ws_match and time_match):
                matched.add(audit["id"])
                files.append(_file_touch(audit))
                command = _audit_command(audit, meta)
                if command is not None:
                    commands.append(command)
        items.append(_item(
            task["id"], "task", task["title"], task["status"], task["workspace_path"], task["created_at"],
            task["updated_at"], names, commands, files, count, 0,
        ))
    return items


def _session_items(hub: Hub, flt: dict, audits: list[dict], matches, matched: set[str]) -> list[dict]:
    items = []
    for session in list_work_sessions(hub):
        since, until, ws = flt.get("since"), flt.get("until"), flt.get("workspace_path")
        if since is not None and session["created_at"] < since:
            continue
        if until is not None and session["created_at"] > until:
            continue
        agents = set(session["member_ids"])
        captures = 0
        commands: list[dict] = []
        latest = session["created_at"]
        for _id, _harness, agent_id, body, created_at in hub.conn.execute(
            _SQL["list_session_captures"],
            (session["id"],),
        ).fetchall():
            captures += 1
            if trim(agent_id):
                agents.add(agent_id)
            latest = max(latest, created_at)
            extract_commands_from_text(body, commands, created_at)
        count = 0
        for from_a, _to_a, body, created_at in hub.conn.execute(
            _SQL["list_session_messages"],
            (f"session:{session['id']}", f"channel:session:{session['id']}%"),
        ).fetchall():
            count += 1
            if trim(from_a) and from_a != "human":
                agents.add(from_a)
            latest = max(latest, created_at)
            extract_commands_from_text(body, commands, created_at)
        names = sorted(agents)
        if not matches(names):
            continue
        session_ws = None
        if session["workspace_id"] is not None:
            row = hub.conn.execute(_SQL["get_workspace_path"], (session["workspace_id"],)).fetchone()
            session_ws = None if row is None else row[0]
        if ws is not None and not (session_ws is not None and workspace_paths_overlap(session_ws, ws)):
            continue
        files = []
        for audit in audits:
            meta = parse_process_meta(audit["process_json"])
            explicit = _slice_session_id(meta) == session["id"]
            ws_match = session_ws is not None and workspace_paths_overlap(session_ws, audit["root_path"])
            if explicit or (ws_match and audit["observed_at"] >= session["created_at"]):
                matched.add(audit["id"])
                files.append(_file_touch(audit))
                command = _audit_command(audit, meta)
                if command is not None:
                    commands.append(command)
        items.append(_item(
            session["id"], "work_session", session["name"], "active", session_ws, session["created_at"], latest,
            names, commands, files, count, captures,
        ))
    return items


def _workspace_items(flt: dict, audits: list[dict], matches, matched: set[str]) -> list[dict]:
    groups: dict[str, list[dict]] = {}
    for audit in audits:
        if audit["id"] not in matched and audit["root_path"] != "settings":
            groups.setdefault(audit["root_path"], []).append(audit)
    items = []
    for root, events in groups.items():
        if flt.get("workspace_path") is not None and not workspace_paths_overlap(root, flt["workspace_path"]):
            continue
        files, commands, agents = [], [], set()
        first, last = now_rfc3339(), ""
        for audit in events:
            first = min(first, audit["observed_at"])
            last = max(last, audit["observed_at"])
            meta = parse_process_meta(audit["process_json"])
            if meta["agent"] is not None:
                agents.add(meta["agent"])
            files.append(_file_touch(audit))
            command = _audit_command(audit, meta)
            if command is not None:
                commands.append(command)
        names = sorted(agents)
        if not matches(names):
            continue
        name = PurePosixPath(root).name
        if name in ("", ".."):
            name = root
        items.append(_item(
            f"workspace:{root}", "workspace", f"Direct Workspace Activity ({name})", "observed", root, first, last,
            names, commands, files, 0, 0,
        ))
    return items


def get_activity_view(hub: Hub, flt: dict) -> list[dict]:
    """Tasks, work sessions and unmatched audit roots as activity items, newest first.

    ``flt`` holds ``agent``, ``since``, ``until``, ``kind`` (``all``, ``task``,
    ``work_session`` or ``workspace``), ``workspace_path`` and ``limit``; each may be None.
    """
    audits = list_audit_events(hub.conn)
    agent = trim(flt["agent"]) if flt.get("agent") is not None else ""

    def matches(names: list[str]) -> bool:
        return not agent or any(eq_ignore_ascii_case(name, agent) for name in names)

    kind = trim(flt["kind"]) if flt.get("kind") is not None else "all"
    matched: set[str] = set()
    items: list[dict] = []
    if kind in ("all", "task"):
        items.extend(_task_items(hub, flt, audits, matches, matched))
    if kind in ("all", "work_session"):
        items.extend(_session_items(hub, flt, audits, matches, matched))
    if kind in ("all", "workspace"):
        items.extend(_workspace_items(flt, audits, matches, matched))
    items.sort(key=lambda item: item["updated_at"], reverse=True)
    limit = flt.get("limit")
    return items[:limit] if limit is not None else items
