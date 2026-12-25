"""``/figure-lab/*``: Figure Lab's subjects, models, landmarks, proposals and trait map.

The contract is ``dashboard/src/screens/figure_lab/README.md``; the rows are in
:mod:`src.server.rp_table`. Each function here returns ``(HTTP status, body, content type)``.
Every body is JSON except ``model``, which is the GLB's bytes. An error is ``{"error": "<plain
words>"}`` (a 422 also carries ``problems``).

- ``subjects`` and ``traitmap`` read the cards through :mod:`src.dashboard.figure_lab.service`
  in a subprocess, under the repo's ``.venv`` when there is one, as the cast routes do. The
  model list of each subject is added here.
- ``model`` serves ``game/art/models/characters/<id>/<maker>/<file>.glb`` only: the path is
  resolved (links followed) and must still lie inside ``characters/<id>/``; anything else is 404.
- ``landmarks`` and ``proposals`` read and write the studio store (:mod:`.store`), outside the
  repo. Nothing here writes a card, the schema, the catalog or a status. Concept images stay with
  ``/cast/art`` and its tier rules; this module adds no image route and no tier filter.

Stdlib only: the server imports this module.
"""

from __future__ import annotations

import json
import os
import re
import subprocess
import sys
from pathlib import Path
from urllib.parse import urlencode

from common.paths import repo_root

from src.dashboard.figure_lab import store

CONTROL = Path(__file__).resolve().parents[3]
MODULE = "src.dashboard.figure_lab.service"
TIMEOUT = 60
MODELS_REL = "game/art/models/characters"
LINEUP_REL = "game/art/models/characters/lineup_manifest.json"
CARDS_REL = "docs/design/characters"

_JSON = "application/json; charset=utf-8"
_GLB = "model/gltf-binary"
_AXIS = re.compile(r"[a-z][a-z0-9_.]{0,63}")
# A card's own top-level id line, in its front matter (form ids are indented).
_CARD_ID = re.compile(r"""^id:[ \t]*["']?([a-z][a-z0-9_]*)["']?[ \t]*(?:#.*)?$""", re.MULTILINE)


def _error(status: int, message: str, **extra) -> tuple[int, dict, str]:
    return status, {"error": message, **extra}, _JSON


def _first(query: dict[str, list[str]], key: str) -> str | None:
    return (query.get(key) or [None])[0]


# --- the card reader ----------------------------------------------------------------------


def python_command() -> list[str]:
    venv = repo_root() / ".venv/bin/python"
    return [str(venv) if venv.exists() else sys.executable, "-m", MODULE]


def run(request: dict, *, command: list[str] | None = None,
        timeout: float = TIMEOUT) -> tuple[int, dict]:
    """``(HTTP status, body)`` for one card-reader request; ``command`` replaces the interpreter (tests)."""
    cmd = [*(command or python_command()), "--repo", str(repo_root())]
    env = {**os.environ, "PYTHONIOENCODING": "utf-8", "PYTHONDONTWRITEBYTECODE": "1",
           "PYTHONPATH": str(CONTROL) + os.pathsep + os.environ.get("PYTHONPATH", "")}
    try:
        proc = subprocess.run(cmd, input=json.dumps(request), env=env, cwd=CONTROL,
                              capture_output=True, encoding="utf-8", timeout=timeout, check=False)
    except subprocess.TimeoutExpired:
        return 504, {"error": f"the card reader took more than {timeout} s"}
    except (OSError, UnicodeError) as exc:
        print(f"figure-lab: {exc}", file=sys.stderr)
        return 500, {"error": "the card reader could not be run"}
    try:
        answer = json.loads(proc.stdout)
    except (json.JSONDecodeError, TypeError):
        answer = None
    if proc.returncode != 0 or not isinstance(answer, dict) or not isinstance(answer.get("ok"), bool):
        # The traceback names local paths: it goes to the server's own log only.
        print(f"figure-lab: card reader exit {proc.returncode}\n{(proc.stderr or '')[-4000:]}",
              file=sys.stderr)
        return 500, {"error": "the card reader failed"}
    if answer["ok"]:
        return 200, answer.get("data") or {}
    status = answer.get("status")
    status = status if isinstance(status, int) and 400 <= status <= 599 else 500
    body = {"error": str(answer.get("error") or "the cards could not be read")}
    if isinstance(answer.get("problems"), list):
        body["problems"] = answer["problems"]
    return status, body


def card_ids(repo: Path | None = None) -> set[str]:
    """Ids of the base cards, from each card's front matter; stdlib, for checking a write's id.

    The full parse (with validation) is the card reader's; this only answers "is there a card".
    """
    cards = (repo or repo_root()) / CARDS_REL
    found: set[str] = set()
    if not cards.is_dir():
        return found
    for path in cards.rglob("*.md"):
        if path.name.startswith("_"):
            continue
        try:
            text = path.read_text(encoding="utf-8")
        except (OSError, UnicodeError):
            continue
        if not text.startswith("---"):
            continue
        match = _CARD_ID.search(text.split("---", 2)[1] if text.count("---") >= 2 else "")
        if match:
            found.add(match.group(1))
    return found


# --- models -------------------------------------------------------------------------------


def model_path(repo: Path, cid, maker, file) -> Path | None:
    """The GLB this request names, or None. Links are followed, then the result is checked again."""
    if not all(isinstance(v, str) for v in (cid, maker, file)):
        return None
    if not (store.ID.fullmatch(cid) and store.MAKER.fullmatch(maker) and store.GLB_FILE.fullmatch(file)):
        return None
    characters = (repo / MODELS_REL).resolve()
    own = (repo / MODELS_REL / cid).resolve()
    if own != characters / cid:  # a character folder that is a link to another is not hers
        return None
    target = (repo / MODELS_REL / cid / maker / file).resolve()
    if not target.is_relative_to(own) or target.suffix != ".glb" or not target.is_file():
        return None
    return target


def list_models(repo: Path, cid: str) -> list[dict]:
    """``<id>/<maker>/*.glb``: only files that ``model`` would serve."""
    folder = repo / MODELS_REL / cid
    if not store.ID.fullmatch(cid) or not folder.is_dir():
        return []
    rows = []
    for maker in sorted(p.name for p in folder.iterdir() if p.is_dir()):
        if not store.MAKER.fullmatch(maker):
            continue
        for file in sorted(p.name for p in (folder / maker).iterdir()):
            target = model_path(repo, cid, maker, file)
            if target is None:
                continue
            rows.append({"maker": maker, "file": file,
                         "url": "/figure-lab/model?" + urlencode({"id": cid, "maker": maker, "file": file}),
                         "bytes": target.stat().st_size})
    return rows


def model(query: dict[str, list[str]]) -> tuple[int, dict | bytes, str]:
    target = model_path(repo_root(), _first(query, "id"), _first(query, "maker"), _first(query, "file"))
    if target is None:
        return _error(404, "no such model: id, maker and file must name a .glb under "
                           f"{MODELS_REL}/<id>/")
    try:
        return 200, target.read_bytes(), _GLB
    except OSError:
        return _error(404, "that model cannot be read")


# --- cards: subjects and the trait map ----------------------------------------------------


def lineup_heights(repo: Path) -> dict[str, float]:
    """Lineup-table stature in cm, keyed by lower-case character name. Missing file: empty."""
    path = repo / LINEUP_REL
    if not path.is_file():
        return {}
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return {}
    out: dict[str, float] = {}
    for row in data.get("characters") or []:
        if not isinstance(row, dict):
            continue
        name = row.get("character")
        crown = row.get("body_crown_m")
        if isinstance(name, str) and isinstance(crown, (int, float)) and not isinstance(crown, bool):
            out[name.strip().lower()] = float(crown) * 100.0
    return out


def subjects(query: dict[str, list[str]]) -> tuple[int, dict, str]:
    status, answer = run({"op": "subjects"})
    if status != 200:
        return status, answer, _JSON
    repo = repo_root()
    lineup = lineup_heights(repo)
    for subject in answer.get("subjects", []):
        subject["models"] = list_models(repo, subject["id"])
        name = subject.get("name")
        card_h = (subject.get("targets") or {}).get("height_cm")
        lineup_h = lineup.get(name.strip().lower()) if isinstance(name, str) else None
        if lineup_h is not None:
            subject["lineup_height_cm"] = lineup_h
        if isinstance(card_h, (int, float)) and lineup_h is not None:
            subject["lineup_minus_card_cm"] = lineup_h - float(card_h)
    return 200, answer, _JSON


def traitmap(query: dict[str, list[str]]) -> tuple[int, dict, str]:
    request = {"op": "traitmap"}
    for key, default in (("x", "height_class"), ("y", "build"), ("split", None)):
        value = _first(query, key) or default
        if value is None:
            continue
        if not _AXIS.fullmatch(value):
            return _error(400, f"{key} must name a field of the card schema, such as height_class")
        request[key] = value
    status, answer = run(request)
    return status, answer, _JSON


# --- the studio store ---------------------------------------------------------------------


def _stored(call, *args) -> tuple[int, dict, str]:
    try:
        status, body = call(*args)
    except store.Refused as refused:
        return _error(refused.status, refused.message)
    return status, body, _JSON


def landmarks(query: dict[str, list[str]]) -> tuple[int, dict, str]:
    width = _first(query, "width")
    height = _first(query, "height")
    w = int(width) if isinstance(width, str) and width.isdigit() else None
    h = int(height) if isinstance(height, str) and height.isdigit() else None
    return _stored(lambda: (200, store.get_landmarks(_first(query, "id"), _first(query, "asset"),
                                                     _first(query, "sha256"), w, h)))


def save_landmarks(body: dict | None) -> tuple[int, dict, str]:
    return _stored(lambda: (200, store.save_landmarks(body if isinstance(body, dict) else None,
                                                      card_ids)))


def proposals(query: dict[str, list[str]]) -> tuple[int, dict, str]:
    return _stored(lambda: (200, store.list_proposals(_first(query, "id"))))


def post_proposal(body: dict | None, account: dict | None = None) -> tuple[int, dict, str]:
    """A body with ``proposal`` asks to submit that draft, or for Cross to accept or reject it.

    Accepting returns a card diff for review. Nothing here writes a card.
    """
    if isinstance(body, dict) and "proposal" in body:
        state = body.get("state")
        if state in ("accepted", "rejected"):
            return _stored(lambda: (200, store.decide_proposal(body, account)))
        return _stored(lambda: (200, store.submit_proposal(body)))
    by = account.get("name") if isinstance(account, dict) else None
    return _stored(lambda: (201, store.create_proposal(body if isinstance(body, dict) else None,
                                                       card_ids, by if isinstance(by, str) else None)))
