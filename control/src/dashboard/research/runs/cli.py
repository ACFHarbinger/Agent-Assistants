"""CLI for listing and inspecting style-lab research runs."""

from __future__ import annotations

import argparse
import json
import sys

from src.shared.errors import JobError

from .runs import get_run, list_runs


def add_cli_parser(sub) -> None:
    p = sub.add_parser("research-runs", help="List or show style-lab research runs")
    p.add_argument("action", nargs="?", choices=("list", "show"), default="list")
    p.add_argument("run", nargs="?", help="run folder name for 'show'")
    p.add_argument("--prefix", default="", help="only runs whose name starts with this")


def run_cli(args) -> int:
    try:
        if args.action == "show":
            if not args.run:
                print("research-runs show needs a run name", file=sys.stderr)
                return 2
            print(json.dumps(get_run(args.run), ensure_ascii=False, indent=2))
            return 0
        print(json.dumps(list_runs(args.prefix), ensure_ascii=False, indent=2))
        return 0
    except JobError as exc:
        print(str(exc), file=sys.stderr)
        return 1


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(prog="python -m src.dashboard.research.runs")
    sub = parser.add_subparsers(dest="command", required=True)
    add_cli_parser(sub)
    return run_cli(parser.parse_args(["research-runs", *(argv if argv is not None else sys.argv[1:])]))
