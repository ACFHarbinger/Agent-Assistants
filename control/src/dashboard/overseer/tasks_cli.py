"""CLI subcommands for overseer dashboard tasks."""

from __future__ import annotations

import argparse
import json
import sys
import time
from pathlib import Path
from typing import Any

from src.dashboard.overseer import notes, tasks
from src.shared.errors import JobError


def _print(payload: Any) -> int:
    print(json.dumps(payload, ensure_ascii=False, indent=2))
    return 0


def _clip(text: str, width: int) -> str:
    if len(text) <= width:
        return text
    if width <= 1:
        return text[:width]
    return text[: width - 1] + "…"


def _wants_table(args: argparse.Namespace) -> bool:
    if getattr(args, "as_json", False):
        return False
    if getattr(args, "as_table", False):
        return True
    return bool(sys.stdout.isatty())


def _add_format_flags(parser: argparse.ArgumentParser) -> None:
    fmt = parser.add_mutually_exclusive_group()
    fmt.add_argument(
        "--json",
        action="store_true",
        dest="as_json",
        help="Print JSON even when stdout is a terminal",
    )
    fmt.add_argument(
        "--table",
        action="store_true",
        dest="as_table",
        help="Print human table even when stdout is piped",
    )


def _print_table(payload: dict[str, Any]) -> int:
    rows = payload.get("tasks") or []
    headers = ("STATUS", "BY", "TITLE", "ID")
    body: list[tuple[str, str, str, str]] = []
    for row in rows:
        body.append(
            (
                str(row.get("status") or ""),
                str(row.get("created_by") or ""),
                str(row.get("title") or ""),
                str(row.get("id") or ""),
            )
        )
    widths = [len(h) for h in headers]
    for line in body:
        for i, cell in enumerate(line):
            widths[i] = max(widths[i], len(cell))
    widths[2] = min(widths[2], 48)
    fmt = "  ".join(f"{{:{w}}}" for w in widths)
    print(fmt.format(*headers))
    print(fmt.format(*("-" * w for w in widths)))
    if not body:
        print("(no tasks)")
    for status, created_by, title, ident in body:
        print(fmt.format(status, created_by, _clip(title, widths[2]), ident))
    print(
        f"pending {payload.get('pending', 0)}  "
        f"unread {payload.get('unread', 0)}  "
        f"open {payload.get('open', 0)}"
    )
    return 0


def _print_task_table(row: dict[str, Any]) -> int:
    fields: list[tuple[str, str]] = [
        ("ID", str(row.get("id") or "")),
        ("STATUS", str(row.get("status") or "")),
        ("BY", str(row.get("created_by") or "")),
        ("CREATED", str(row.get("created_at") or "")),
        ("READ", str(row.get("read_at") or "unread")),
        ("TITLE", str(row.get("title") or "")),
    ]
    if row.get("where"):
        fields.append(("WHERE", str(row["where"])))
    if row.get("link"):
        fields.append(("LINK", str(row["link"])))
    if row.get("description"):
        fields.append(("DESC", str(row["description"])))
    key_w = max(len(k) for k, _ in fields)
    for key, val in fields:
        print(f"{key:<{key_w}}  {val}")
    items = row.get("items") or []
    if items:
        print("ITEMS")
        for item in items:
            wt = item.get("worktree", "")
            rt = item.get("root", "")
            pt = item.get("path", "")
            print(f"  {wt}:{rt}:{pt}" if rt else f"  {wt}:{pt}")
    attachments = row.get("attachments") or []
    if attachments:
        print("ATTACHMENTS")
        for att in attachments:
            print(f"  {att.get('name', '')} ({att.get('bytes', 0)} bytes)")
    history = row.get("history") or []
    if history:
        print("HISTORY")
        for ev in history:
            note = f"  {ev['note']}" if ev.get("note") else ""
            print(f"  {ev.get('at', '')}  {ev.get('status', '')}{note}")
    if isinstance(row.get("doc"), dict):
        done = (row.get("answers") or {}).get("submitted_at")
        print(f"ANSWERS  {done or 'not yet'}")
        summary = notes.summary(row)
        if summary:
            print(summary)
    return 0


def add_cli_parsers(sub: argparse._SubParsersAction) -> None:
    task = sub.add_parser("task", help="Overseer dashboard tasks (works without the dashboard server)")
    task_sub = task.add_subparsers(dest="task_command", required=True)
    add = task_sub.add_parser("add", help="Create a pending overseer task")
    add.add_argument("--title", required=True)
    add.add_argument("--description", required=True)
    add.add_argument("--where", default="")
    add.add_argument("--link", default="")
    add.add_argument("--by", required=True, dest="created_by", help="Your agent name, stored as created_by")
    add.add_argument(
        "--item",
        action="append",
        default=[],
        help="Related file: worktree:path (repeatable). Example: art-lab:game/art/concepts/mob-1/a.png",
    )
    add.add_argument(
        "--markdown-file",
        default="",
        help="Attach a markdown note; ```ask blocks become the overseer's answer board",
    )
    add.add_argument(
        "--attach",
        action="append",
        default=[],
        metavar="FILE",
        help="Copy FILE into the task's storage under the data root (repeatable). The task is created "
             "only if every file copies and verifies. An image in --markdown-file that names FILE shows the copy",
    )
    ans = task_sub.add_parser("answers", help="Print the overseer's answers to a note task")
    ans.add_argument("id")
    ans.add_argument("--json", action="store_true", dest="as_json")
    listed = task_sub.add_parser("list", help="List tasks, newest first")
    listed.add_argument("--status", default="", help="pending, in_progress, done, rejected (comma-separated)")
    listed.add_argument("--open", action="store_true", help="Only pending and in-progress tasks")
    _add_format_flags(listed)
    show = task_sub.add_parser("show", help="Show one task by id")
    show.add_argument("id")
    _add_format_flags(show)
    wait = task_sub.add_parser("wait", help="Wait until a task reaches done or rejected")
    wait.add_argument("id")
    wait.add_argument("--timeout", type=float, default=None, help="Seconds to wait before timing out")
    wait.add_argument("--interval", type=float, default=0.25, help="Polling interval in seconds")
    _add_format_flags(wait)
    update_p = task_sub.add_parser("update", help="Change status, add a note, or mark read")
    update_p.add_argument("id")
    update_p.add_argument("--status", choices=tasks.STATUSES, default=None)
    update_p.add_argument("--note", default="")
    update_p.add_argument("--read", action="store_true")
    update_p.add_argument("--unread", action="store_true")


def run_cli(args: argparse.Namespace) -> int:
    command = args.task_command
    if command == "answers":
        row = tasks.get_task(args.id)
        if not isinstance(row.get("doc"), dict):
            raise JobError("this task has no note")
        if args.as_json:
            return _print({"answers": row.get("answers"), "questions": row["doc"]["questions"]})
        done = (row.get("answers") or {}).get("submitted_at")
        print(f"submitted: {done or 'not yet'}")
        print(notes.summary(row))
        return 0
    if command == "add":
        note = Path(args.markdown_file) if args.markdown_file else None
        markdown = note.read_text(encoding="utf-8") if note else None
        return _print(
            tasks.create(
                args.title,
                args.description,
                where=args.where,
                link=args.link,
                created_by=args.created_by,
                items=args.item,
                markdown=markdown,
                attachments=args.attach,
                markdown_base=note.resolve().parent if note else None,
            )
        )
    if command == "list":
        payload = tasks.list_tasks(args.status or None, open_only=bool(args.open))
        if _wants_table(args):
            return _print_table(payload)
        return _print(payload)
    if command == "show":
        row = tasks.get_task(args.id)
        if _wants_table(args):
            return _print_task_table(row)
        return _print(row)
    if command == "wait":
        if args.timeout is not None and args.timeout < 0:
            raise JobError("timeout must be non-negative")
        if args.interval <= 0:
            raise JobError("interval must be positive")
        deadline = None if args.timeout is None else time.monotonic() + args.timeout
        while True:
            row = tasks.get_task(args.id)
            status = str(row.get("status") or "")
            if status not in tasks.OPEN_STATUSES:
                if _wants_table(args):
                    _print_task_table(row)
                else:
                    _print(row)
                return 0 if status == "done" else 2
            if deadline is not None:
                remaining = deadline - time.monotonic()
                if remaining <= 0:
                    print(
                        f"error: timed out waiting for task {args.id} (status: {status})",
                        file=sys.stderr,
                    )
                    return 124
                time.sleep(min(args.interval, remaining))
            else:
                time.sleep(args.interval)
    read = True if args.read else False if args.unread else None
    return _print(tasks.update(args.id, status=args.status, note=args.note, read=read))
