"""Figure Lab's card reader: subjects and the trait map, from the cards only.

    echo '{"op": "subjects"}' | PYTHONPATH=control python3 -m src.dashboard.figure_lab.service --repo DIR
    echo '{"op": "traitmap", "x": "height_class", "y": "build", "split": "bust"}' | ...

It reads the cards with the cast suite's parser (:func:`src.dashboard.cast.parser.load_cast`,
which validates them first) and the allowed values with its schema reader
(:func:`src.dashboard.cast.schema.load_schema`). Like the cast service it runs in a subprocess,
under the repo's ``.venv`` when there is one, because the server's interpreter may lack PyYAML or
jsonschema. It writes nothing.

The answer is ``{"ok": true, "data": ...}`` or ``{"ok": false, "status": <HTTP>, "error": "<plain
words>"}`` on stdout, always with exit code 0. A null or TBD card value is ``null``; no value is
ever guessed, and no centimetre target is made up (cards hold none for bust, waist or hips).
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path
from urllib.parse import urlencode

CARDS_REL = "docs/design/characters"
SCHEMA_NAME = "_card.schema.json"
TARGETS = ("height_cm", "height_class", "build", "bust")
MAX_REQUEST = 4096


class Refusal(Exception):
    def __init__(self, status: int, message: str, **extra) -> None:
        super().__init__(message)
        self.status, self.message, self.extra = status, message, extra


def _decided(value):
    """A card value, or None for null, unset and the word TBD."""
    if value is None or (isinstance(value, str) and value.strip().upper() in ("", "TBD")):
        return None
    return value


def targets(record) -> dict:
    """What the card says about the figure: height in cm and the grades, never a made-up number."""
    out = {}
    for key in TARGETS:
        value = _decided(record.value(f"stats.{key}"))
        if key == "height_cm":
            usable = isinstance(value, (int, float)) and not isinstance(value, bool)
        else:
            usable = isinstance(value, str)
        out[key] = value if usable else None
    return out


def concepts(record) -> list[dict]:
    """The card's ``art.locks`` in order. The images are served by ``/cast/art`` with its tier rules."""
    art = record.value("art") or {}
    rows = []
    for index, lock in enumerate(art.get("locks") or []):
        if not isinstance(lock, dict):
            continue
        rows.append({"form": lock.get("form") or "base", "lock": index,
                     "expression": lock.get("expression"), "path": lock.get("path"),
                     "sha256": lock.get("sha256"),
                     "art_url": "/cast/art?" + urlencode({"id": record.base_id, "index": index})})
    return rows


def _head_heights(record) -> float | None:
    value = _decided(record.value("stats.head_heights"))
    if isinstance(value, (int, float)) and not isinstance(value, bool) and value > 0:
        return float(value)
    return None


def subjects(records) -> dict:
    """One subject per base card, in id order, with each form's own targets."""
    forms: dict[str, list] = {}
    for r in records:
        if r.is_form:
            forms.setdefault(r.base_id, []).append(
                {"id": r.form_id, "kind": r.form_kind, "label": r.label, "targets": targets(r)})
    rows = []
    for r in records:
        if r.is_form:
            continue
        row = {"id": r.id, "name": r.name, "category": r.category, "targets": targets(r),
               "concepts": concepts(r), "forms": forms.get(r.id, [])}
        hh = _head_heights(r)
        if hh is not None:
            row["head_heights"] = hh
        rows.append(row)
    return {"subjects": rows}


def axis(schema, name) -> tuple[str, tuple]:
    """``(dotted path, values in schema order)`` for a one-value enum field; ``stats.`` may be left out."""
    if not isinstance(name, str) or not name:
        raise Refusal(400, "axis fields must be named")
    path = name if "." in name else f"stats.{name}"
    found = schema.get(path)
    if found is None or found.kind != "enum" or not found.values:
        raise Refusal(400, f"{name!r} is not a one-value field of the card schema")
    return path, tuple(found.values)


def traitmap(records, schema, x="height_class", y="build", split=None) -> dict:
    """Base cards counted per x/y cell. A card that is null or TBD on either axis is ``unknown``."""
    x_path, xs = axis(schema, x)
    y_path, ys = axis(schema, y)
    if x_path == y_path:
        raise Refusal(400, "x and y must be different fields")
    s_path, ss = axis(schema, split) if split else (None, ())
    cells: dict[tuple, list] = {}
    unknown = []
    for r in records:
        if r.is_form:
            continue
        xv, yv = _decided(r.value(x_path)), _decided(r.value(y_path))
        if xv not in xs or yv not in ys:
            unknown.append(r.id)
            continue
        cells.setdefault((xv, yv), []).append(r)
    out_cells, empty = [], []
    for xv in xs:
        for yv in ys:
            held = cells.get((xv, yv))
            if not held:
                empty.append({"x": xv, "y": yv})
                continue
            cell = {"x": xv, "y": yv, "count": len(held), "ids": sorted(r.id for r in held)}
            if s_path:
                # An undecided split value is counted as "unknown", never put under a grade.
                counts: dict[str, int] = {}
                for r in held:
                    value = _decided(r.value(s_path))
                    key = value if value in ss else "unknown"
                    counts[key] = counts.get(key, 0) + 1
                cell["split"] = {k: counts[k] for k in (*ss, "unknown") if k in counts}
            out_cells.append(cell)
    answer = {"x": {"field": x_path.removeprefix("stats."), "values": list(xs)},
              "y": {"field": y_path.removeprefix("stats."), "values": list(ys)},
              "cells": out_cells, "empty": empty,
              "unknown": {"count": len(unknown), "ids": sorted(unknown)}}
    if s_path:
        answer["split"] = {"field": s_path.removeprefix("stats."), "values": list(ss)}
    return answer


def _load(repo: Path):
    from src.dashboard.cast.parser import load_cast
    from src.dashboard.cast.schema import load_schema

    cards = repo / CARDS_REL
    schema_path = cards / SCHEMA_NAME
    if not schema_path.is_file():
        raise Refusal(503, "this checkout has no character cards")
    return load_cast(cards, schema_path, include_forms=True), load_schema(schema_path)


def respond(request, repo: Path) -> dict:
    if not isinstance(request, dict) or request.get("op") not in ("subjects", "traitmap"):
        return {"ok": False, "status": 400, "error": "op must be subjects or traitmap"}
    try:
        from src.dashboard.cast.parser import InvalidCards

        try:
            records, schema = _load(repo)
            if request["op"] == "subjects":
                data = subjects(records)
            else:
                data = traitmap(records, schema, request.get("x") or "height_class",
                                request.get("y") or "build", request.get("split") or None)
        except InvalidCards as err:
            return {"ok": False, "status": 422, "error": f"{len(err.problems)} problem(s) in the cards",
                    "problems": err.problems}
        except Refusal as err:
            return {"ok": False, "status": err.status, "error": err.message, **err.extra}
    except ModuleNotFoundError as err:
        return {"ok": False, "status": 503,
                "error": f"{err.name} is not installed for the interpreter that reads the cards"}
    return {"ok": True, "data": data}


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(prog="figure-lab-cards", description=__doc__.splitlines()[0])
    ap.add_argument("--repo", required=True, help="checkout whose cards are read")
    repo = Path(ap.parse_args(argv).repo)
    text = sys.stdin.read(MAX_REQUEST + 1)
    try:
        if len(text) > MAX_REQUEST:
            raise ValueError("the request is too long")
        request = json.loads(text or "{}")
    except (ValueError, RecursionError) as err:
        answer = {"ok": False, "status": 400, "error": f"not JSON: {err}"}
    else:
        answer = respond(request, repo)
    sys.stdout.write(json.dumps(answer, ensure_ascii=False, allow_nan=False) + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
