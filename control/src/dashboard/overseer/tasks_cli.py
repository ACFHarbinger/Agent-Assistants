"""CLI subcommands for overseer dashboard tasks."""

from __future__ import annotations

import argparse
import json
from pathlib import Path
from typing import Any

from src.dashboard.overseer import notes, tasks
from src.shared.errors import JobError


def _print(payload: Any) -> int:
    print(json.dumps(payload, ensure_ascii=False, indent=2))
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
        return _print(tasks.list_tasks(args.status or None, open_only=bool(args.open)))
    read = True if args.read else False if args.unread else None
    return _print(tasks.update(args.id, status=args.status, note=args.note, read=read))
