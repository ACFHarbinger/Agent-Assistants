"""Outfit batch task creation and CLI subcommands for review metadata."""

from __future__ import annotations

import argparse
import json
import sys
from typing import Any

from src.dashboard.review import media, meta
from src.shared.errors import JobError


def batch_task(rel_dir: str, created_by: str = "rogue-play", *, dry_run: bool = False) -> dict:
    """File a dashboard task whose Go link opens Review on one outfit batch folder."""
    from src.dashboard.overseer import tasks

    rel_dir = meta._clean_rel(rel_dir)
    folder = media._resolve("outfits", rel_dir)
    if not folder.is_dir():
        raise JobError("unknown outfit batch folder", 404)
    listing = media.list_dir("outfits", rel_dir)
    images = [f["name"] for f in listing["files"] if f.get("kind") == "image"]
    if not images:
        raise JobError("no images in that folder")
    marks = {row["name"]: row for row in meta.badges("outfits", rel_dir)["files"]}
    t2 = [name for name in images if marks.get(name, {}).get("tier") == "T2"]
    school = [name for name in images if marks.get(name, {}).get("school_flag")]
    payload = meta._read_json(folder / "batch.json")
    batch = str(payload.get("batch")) if isinstance(payload, dict) and payload.get("batch") else folder.name

    def short(names: list[str]) -> str:
        return ", ".join(n.split("_", 1)[0] for n in names) or "none"

    description = (
        f"Outfit batch {batch}: {len(images)} images in outfits/{rel_dir}. "
        f"⚠ T2: {len(t2)} ({short(t2)}). School-uniform flag (warning only): {len(school)} ({short(school)}). "
        "Nothing was left out for being T2; the badges mark them. Give each image a verdict and, where useful, "
        "fix its characters, series, outfit concepts, tags, labels or tier in the metadata panel; your values win "
        "over the automatic ones and sync into the curated index."
    )
    link = f"#/review?library=outfits&dir={rel_dir}"
    task = {
        "title": f"Review outfit batch {batch}",
        "description": description,
        "where": f"Review / outfits / {rel_dir}",
        "link": link,
        "created_by": created_by,
    }
    if dry_run:
        return task
    return tasks.create(task["title"], task["description"], where=task["where"], link=link,
                        created_by=created_by)


def add_cli_parsers(sub: argparse._SubParsersAction) -> None:
    parser = sub.add_parser("meta", help="Review metadata overrides and outfit batch tasks")
    meta_sub = parser.add_subparsers(dest="meta_command", required=True)
    show = meta_sub.add_parser("show", help="Print automatic, manual and effective metadata for one item")
    show.add_argument("--root", required=True)
    show.add_argument("--path", required=True)
    show.add_argument("--worktree", default="")
    meta_sub.add_parser("sync", help="Export overseer overrides to the curated index and rebuild its query tables")
    meta_sub.add_parser("export", help="Print overseer overrides keyed by curated id")
    batch = meta_sub.add_parser("batch-task", help="File a Review task for one outfit batch folder")
    batch.add_argument("--dir", required=True, help="Folder under the outfits root, e.g. batches/batch-01")
    batch.add_argument("--by", default="rogue-play", dest="created_by")
    batch.add_argument("--dry-run", action="store_true")


def run_cli(args: argparse.Namespace) -> int:
    try:
        if args.meta_command == "show":
            payload: Any = meta.get(args.root, args.path, args.worktree or None)
        elif args.meta_command == "sync":
            payload = meta.sync_curated()
        elif args.meta_command == "export":
            payload = meta.curated_overrides()
        else:
            payload = batch_task(args.dir, args.created_by, dry_run=args.dry_run)
    except JobError as exc:
        print(json.dumps({"error": str(exc)}), file=sys.stderr)
        return 2
    print(json.dumps(payload, ensure_ascii=False, indent=2))
    return 0
