"""Figure Lab's working store: landmark sets and proposals, outside the repo.

Root: ``$ROGUE_PLAY_DATA/studio``, else ``~/RoguePlay-Data/studio`` (``common.paths.data_root``).

- ``landmarks/<id>/<asset with ':' replaced by '__'>.json``: one landmark set per asset.
- ``proposals/<id>/<UTC stamp>-<n>.json``: one previewed adjustment for Overseer Cross to judge.

Every write is atomic: a hidden temp file in the same folder, then a rename (a new proposal is
published with a hard link, so two writers never share a name). The store holds working data
only, never a card value, and nothing here touches a card.

A proposal is ``draft``, ``submitted``, ``accepted`` or ``rejected`` (``PROPOSAL_TRANSITIONS``).
The route reaches ``draft`` -> ``submitted`` for any account, and ``submitted`` -> ``accepted``
or ``rejected`` only when the account role is overseer. Accepting a proposal returns a card
diff for review and does not change the card.

Every function raises :class:`Refused` with an HTTP status and plain words; stdlib only.
"""

from __future__ import annotations

import json
import math
import os
import re
import secrets
from collections.abc import Callable
from datetime import UTC, datetime
from pathlib import Path

from common.paths import data_root

STATES = ("draft", "submitted", "accepted", "rejected")
# The whole lifecycle. Cross moves a submitted proposal on, by hand, outside these routes.
PROPOSAL_TRANSITIONS: dict[str, frozenset[str]] = {
    "draft": frozenset({"submitted"}),
    "submitted": frozenset({"accepted", "rejected"}),
    "accepted": frozenset(),
    "rejected": frozenset(),
}
# Edges POST /figure-lab/proposals may take. Accept and reject need an overseer account.
ROUTE_TRANSITIONS = frozenset({("draft", "submitted")})
OVERSEER_TRANSITIONS = frozenset({("submitted", "accepted"), ("submitted", "rejected")})

BANDS = ("bust", "waist", "hips")
VIEWS = ("front", "side", "three-quarter", "back")
CONFIDENCES = ("good", "low", "unreliable")
SCALE_BASES = ("none", "card_height", "model_metres")
STATION_SOURCES = ("marked", "derived", "proxy")
DEFAULT_BAND_AT = {"bust": 0.72, "waist": 0.62, "hips": 0.52}

ID = re.compile(r"[a-z][a-z0-9_]{0,63}")
MAKER = re.compile(r"[a-z0-9]+(?:-[a-z0-9]+)*")
GLB_FILE = re.compile(r"[A-Za-z0-9][A-Za-z0-9_.-]{0,127}\.glb")
_FORM = r"[a-z][a-z0-9]*(?:_[a-z0-9]+)*"
CONCEPT_ASSET = re.compile(rf"concept:(?P<form>{_FORM}):(?P<lock>[0-9]{{1,4}}):(?P<view>{'|'.join(VIEWS)})")
MODEL_ASSET = re.compile(rf"model:(?P<maker>{MAKER.pattern}):(?P<file>{GLB_FILE.pattern})")
PROPOSAL = re.compile(r"(?P<stamp>[0-9]{8}T[0-9]{6}Z)-(?P<n>[1-9][0-9]{0,5})")
TOKEN = re.compile(r"[a-z][a-z0-9_-]{0,31}")
SHA256 = re.compile(r"[0-9a-f]{64}")
SOURCE = re.compile(r"[A-Za-z0-9_][A-Za-z0-9_./-]{0,255}")

NOTE_MAX = 2000
MAX_N = 999_999


class Refused(Exception):
    """A request the store will not carry out: ``status`` and a message in plain words."""

    def __init__(self, status: int, message: str) -> None:
        super().__init__(message)
        self.status = status
        self.message = message


def root() -> Path:
    """The store root, read per request (tests and a moved data root are honoured)."""
    return data_root() / "studio"


def now() -> datetime:
    return datetime.now(UTC)


def _iso(moment: datetime) -> str:
    return moment.strftime("%Y-%m-%dT%H:%M:%SZ")


# --- validation ---------------------------------------------------------------------------


def _bad(message: str) -> Refused:
    return Refused(400, message)


def check_id(value) -> str:
    if not isinstance(value, str) or not ID.fullmatch(value):
        raise _bad("id must be a character id: lower-case letters, digits and _")
    return value


def check_asset(value) -> re.Match:
    """The parsed asset key, ``concept:<form>:<lock>:<view>`` or ``model:<maker>:<file>.glb``."""
    found = None
    if isinstance(value, str):
        found = CONCEPT_ASSET.fullmatch(value) or MODEL_ASSET.fullmatch(value)
    if found is None:
        raise _bad("asset must be concept:<form>:<lock>:<view> or model:<maker>:<file>.glb, "
                   f"with view one of {', '.join(VIEWS)}")
    return found


def _keys(body: dict, where: str, allowed: tuple, required: tuple = ()) -> None:
    if not isinstance(body, dict):
        raise _bad(f"{where} must be an object")
    unknown = sorted(str(k) for k in body if k not in allowed)
    if unknown:
        raise _bad(f"{where} has unknown keys: {', '.join(unknown)}")
    missing = [k for k in required if k not in body]
    if missing:
        raise _bad(f"{where} needs {', '.join(missing)}")


def _number(value, name: str, low: float, high: float, *, open_low: bool = False,
            open_high: bool = False) -> float:
    if isinstance(value, bool) or not isinstance(value, (int, float)) or not math.isfinite(value):
        raise _bad(f"{name} must be a finite number")
    if value < low or value > high or (open_low and value == low) or (open_high and value == high):
        raise _bad(f"{name} must be between {low} and {high}")
    return value


def _text(value, name: str, limit: int) -> str:
    if not isinstance(value, str) or len(value) > limit:
        raise _bad(f"{name} must be text of at most {limit} characters")
    if any("\ud800" <= c <= "\udfff" for c in value):
        raise _bad(f"{name} is not valid Unicode")
    return value


def _choice(value, name: str, choices: tuple) -> str:
    if value not in choices:
        raise _bad(f"{name} must be one of {', '.join(choices)}")
    return value


def _fractions(value, name: str, *, required: bool) -> dict:
    """``{bust, waist, hips}`` heights as fractions of the figure's height, strictly inside 0..1."""
    _keys(value, name, BANDS, BANDS if required else ())
    return {band: _number(value[band], f"{name}.{band}", 0, 1, open_low=True, open_high=True)
            for band in BANDS if band in value}


# --- files --------------------------------------------------------------------------------


def _inside(path: Path) -> Path:
    base = root().resolve()
    if not path.resolve().is_relative_to(base):
        raise Refused(400, "that path leaves the studio store")
    return path


def _temp(folder: Path, name: str) -> Path:
    # Hidden and not .json: a listing never reads a half-written file.
    return folder / f".{name}.{os.getpid()}.{secrets.token_hex(4)}.tmp"


def _encode(record: dict) -> bytes:
    return (json.dumps(record, indent=2, ensure_ascii=False, allow_nan=False) + "\n").encode("utf-8")


def _write_atomic(path: Path, record: dict) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    partial = _temp(path.parent, path.name)
    try:
        with open(partial, "wb") as handle:
            handle.write(_encode(record))
            handle.flush()
            os.fsync(handle.fileno())
        os.replace(partial, path)
    finally:
        partial.unlink(missing_ok=True)


def _read(path: Path) -> dict:
    try:
        value = json.loads(path.read_text(encoding="utf-8"))
    except FileNotFoundError:
        raise Refused(404, "nothing is stored there") from None
    except (OSError, ValueError) as exc:
        raise Refused(500, f"a stored file cannot be read: {type(exc).__name__}") from None
    if not isinstance(value, dict):
        raise Refused(500, "a stored file is not a JSON object")
    return value


# --- landmarks ----------------------------------------------------------------------------

LANDMARK_KEYS = ("id", "asset", "view", "frame", "bands", "placed", "updated",
                 # Optional, for staleness and the measuring pitfalls (Codex review F7, F8).
                 "sha256", "image_size", "source", "root", "tool_version", "heel_offset", "yaw",
                 "pose", "form", "station_source", "confidence", "notes")


def landmark_path(cid: str, asset: str) -> Path:
    check_id(cid)
    check_asset(asset)
    return _inside(root() / "landmarks" / cid / (asset.replace(":", "__") + ".json"))


def landmark_stale(record: dict, sha256: str | None, width=None, height=None) -> str:
    """Plain words when stored marks must not be reused; empty when they may."""
    why = []
    stored = record.get("sha256")
    if isinstance(stored, str) and isinstance(sha256, str) and sha256 and stored != sha256:
        why.append("stale marks: the stored sha256 does not match this asset")
    size = record.get("image_size")
    if isinstance(size, dict) and width and height:
        if size.get("width") != width or size.get("height") != height:
            why.append("stale marks: the stored image size does not match")
    return "; ".join(why)


def get_landmarks(cid, asset, sha256=None, width=None, height=None) -> dict:
    if cid is None or asset is None:
        raise _bad("id and asset are required")
    path = landmark_path(check_id(cid), check_asset(asset).group(0))
    if not path.is_file():
        raise Refused(404, f"no landmarks are stored for {cid} {asset}")
    record = _read(path)
    reason = landmark_stale(record, sha256, width, height)
    if reason:
        record = {**record, "stale": True, "stale_reason": reason}
    return record


def check_landmarks(body: dict) -> dict:
    """The landmark set as it will be stored, without ``updated``; raises Refused(400)."""
    _keys(body, "the body", LANDMARK_KEYS, ("id", "asset", "view", "frame"))
    cid = check_id(body["id"])
    asset = check_asset(body["asset"])
    view = _choice(body["view"], "view", VIEWS)
    if asset.group(0).startswith("concept:") and asset.group("view") != view:
        raise _bad(f"view {view!r} differs from the view in the asset key ({asset.group('view')!r})")
    frame = body["frame"]
    _keys(frame, "frame", ("centre_x", "floor_y", "crown_y"), ("centre_x", "floor_y", "crown_y"))
    frame = {k: _number(frame[k], f"frame.{k}", -1e6, 1e6) for k in ("centre_x", "floor_y", "crown_y")}
    if asset.group(0).startswith("concept:") and not frame["floor_y"] > frame["crown_y"]:
        raise _bad("on an image the floor row lies below the crown row: floor_y > crown_y")
    if frame["floor_y"] == frame["crown_y"]:
        raise _bad("floor_y and crown_y must differ")
    placed = body.get("placed", [])
    if not isinstance(placed, list) or len(placed) > 64 or not all(
            isinstance(p, str) and TOKEN.fullmatch(p) for p in placed) or len(set(placed)) != len(placed):
        raise _bad("placed must be a list of distinct names such as crown, floor, waist")
    record = {"id": cid, "asset": asset.group(0), "view": view, "frame": frame,
              "bands": _fractions(body.get("bands", {}), "bands", required=False), "placed": placed}
    if "sha256" in body:
        if not isinstance(body["sha256"], str) or not SHA256.fullmatch(body["sha256"]):
            raise _bad("sha256 must be 64 lower-case hex digits")
        record["sha256"] = body["sha256"]
    if "image_size" in body:
        size = body["image_size"]
        _keys(size, "image_size", ("width", "height"), ("width", "height"))
        for key in ("width", "height"):
            if isinstance(size[key], bool) or not isinstance(size[key], int) or not 0 < size[key] <= 100_000:
                raise _bad(f"image_size.{key} must be a whole number of pixels")
        record["image_size"] = {"width": size["width"], "height": size["height"]}
    if "source" in body:
        source = body["source"]
        if not isinstance(source, str) or not SOURCE.fullmatch(source) or ".." in source.split("/"):
            raise _bad("source must be a path relative to the declared root, without ..")
        record["source"] = source
    if "root" in body:
        if not isinstance(body["root"], str) or not TOKEN.fullmatch(body["root"]):
            raise _bad("root must be a short declared root such as repo or studio")
        record["root"] = body["root"]
    if "tool_version" in body:
        record["tool_version"] = _text(body["tool_version"], "tool_version", 64)
    if "heel_offset" in body:
        record["heel_offset"] = _number(body["heel_offset"], "heel_offset", -1e6, 1e6)
    if "yaw" in body:
        record["yaw"] = _number(body["yaw"], "yaw", -180, 180)
    if "pose" in body:
        if not isinstance(body["pose"], str) or not TOKEN.fullmatch(body["pose"]):
            raise _bad("pose must be a short name such as front-neutral")
        record["pose"] = body["pose"]
    if "form" in body:
        if not isinstance(body["form"], str) or not TOKEN.fullmatch(body["form"]):
            raise _bad("form must be a short name such as base")
        record["form"] = body["form"]
    if "station_source" in body:
        record["station_source"] = _choice(body["station_source"], "station_source", STATION_SOURCES)
    if "confidence" in body:
        record["confidence"] = _choice(body["confidence"], "confidence", CONFIDENCES)
    if "notes" in body:
        record["notes"] = _text(body["notes"], "notes", NOTE_MAX)
    return record


def save_landmarks(body: dict, known_ids: Callable[[], set[str]]) -> dict:
    """Validate, check the id names a card (``known_ids`` is asked only then), store atomically."""
    record = check_landmarks(body)
    if record["id"] not in known_ids():
        raise Refused(404, f"no character card has the id {record['id']!r}")
    record["updated"] = _iso(now())
    _write_atomic(landmark_path(record["id"], record["asset"]), record)
    return record


# --- proposals ----------------------------------------------------------------------------

PROPOSAL_KEYS = ("id", "asset", "note", "profile", "before", "after",
                 # M2 replay shot: camera, stations, excluded spans, crop, asset hashes.
                 "shot",
                 # Set by the server whatever the body says.
                 "state", "created")
SHOT_KEYS = ("camera_preset", "station_fractions", "excluded_spans", "crop",
             "image_sha256", "mesh_sha256")
CAMERA_PRESETS = ("front", "side", "back", "three-quarter-left", "three-quarter-right")
PROFILE_KEYS = ("height_scale", "falloff", "band_at", "bands")
READING_KEYS = ("width_cm", "depth_cm", "width_units", "depth_units", "confidence", "reasons",
                "scale_basis", "station_source")


def _profile(value) -> dict:
    _keys(value, "profile", PROFILE_KEYS, PROFILE_KEYS)
    bands = value["bands"]
    _keys(bands, "profile.bands", BANDS, BANDS)
    scaled = {}
    for band in BANDS:
        _keys(bands[band], f"profile.bands.{band}", ("width", "depth"), ("width", "depth"))
        scaled[band] = {k: _number(bands[band][k], f"profile.bands.{band}.{k}", 0.5, 2.0)
                        for k in ("width", "depth")}
    return {"height_scale": _number(value["height_scale"], "profile.height_scale", 0.5, 2.0),
            "falloff": _number(value["falloff"], "profile.falloff", 0, 0.5, open_low=True),
            "band_at": _fractions(value["band_at"], "profile.band_at", required=True),
            "bands": scaled}


def _readings(value, name: str) -> dict:
    """``before`` / ``after``: per band readings, plus optional ratios and a scale basis."""
    _keys(value, name, (*BANDS, "ratios", "scale_basis"))
    out: dict = {}
    for band in BANDS:
        if band not in value:
            continue
        reading = value[band]
        where = f"{name}.{band}"
        _keys(reading, where, READING_KEYS)
        row: dict = {}
        for key in ("width_cm", "depth_cm", "width_units", "depth_units"):
            if key in reading:
                row[key] = None if reading[key] is None else _number(reading[key], f"{where}.{key}", 0, 1e6)
        if "confidence" in reading:
            row["confidence"] = _choice(reading["confidence"], f"{where}.confidence", CONFIDENCES)
        if "scale_basis" in reading:
            row["scale_basis"] = _choice(reading["scale_basis"], f"{where}.scale_basis", SCALE_BASES)
        if "station_source" in reading:
            row["station_source"] = _choice(reading["station_source"], f"{where}.station_source",
                                            STATION_SOURCES)
        if "reasons" in reading:
            reasons = reading["reasons"]
            if not isinstance(reasons, list) or len(reasons) > 16:
                raise _bad(f"{where}.reasons must be a list of at most 16 lines")
            row["reasons"] = [_text(r, f"{where}.reasons", 300) for r in reasons]
        out[band] = row
    # A length in cm needs a scale (card_height or model_metres); without one only ratios stand.
    block_basis = _choice(value["scale_basis"], f"{name}.scale_basis", SCALE_BASES) \
        if "scale_basis" in value else None
    for band, row in out.items():
        has_cm = any(row.get(key) is not None for key in ("width_cm", "depth_cm"))
        if has_cm and "none" in (row.get("scale_basis"), block_basis):
            raise _bad(f"{name}.{band}: width_cm/depth_cm need a scale basis of card_height or "
                       "model_metres")
    if "ratios" in value:
        ratios = value["ratios"]
        if not isinstance(ratios, dict) or len(ratios) > 8 or not all(
                isinstance(k, str) and TOKEN.fullmatch(k) for k in ratios):
            raise _bad(f"{name}.ratios must map short names such as waist_to_hips to numbers")
        out["ratios"] = {k: _number(v, f"{name}.ratios.{k}", 0, 100) for k, v in ratios.items()}
    if block_basis is not None:
        out["scale_basis"] = block_basis
    return out


def _shot(value) -> dict:
    _keys(value, "shot", SHOT_KEYS)
    out: dict = {}
    if "camera_preset" in value:
        out["camera_preset"] = _choice(value["camera_preset"], "shot.camera_preset", CAMERA_PRESETS)
    if "station_fractions" in value:
        out["station_fractions"] = _fractions(value["station_fractions"], "shot.station_fractions",
                                              required=True)
    if "excluded_spans" in value:
        spans = value["excluded_spans"]
        if not isinstance(spans, list) or len(spans) > 16 or not all(
                isinstance(s, str) and TOKEN.fullmatch(s) for s in spans):
            raise _bad("shot.excluded_spans must be a list of short names")
        out["excluded_spans"] = list(spans)
    if "crop" in value:
        out["crop"] = _text(value["crop"], "shot.crop", 64)
    for key in ("image_sha256", "mesh_sha256"):
        if key in value:
            if not isinstance(value[key], str) or not SHA256.fullmatch(value[key]):
                raise _bad(f"shot.{key} must be 64 lower-case hex digits")
            out[key] = value[key]
    return out


def replay_proposal(record: dict, image_sha256: str | None = None,
                    mesh_sha256: str | None = None) -> dict:
    """Whether a stored proposal's shot can be replayed against the current hashes."""
    shot = record.get("shot") if isinstance(record.get("shot"), dict) else {}
    if shot.get("image_sha256") and image_sha256 and shot["image_sha256"] != image_sha256:
        return {"can_replay": False,
                "reason": "the art has changed since this proposal; the shot cannot be replayed"}
    if shot.get("mesh_sha256") and mesh_sha256 and shot["mesh_sha256"] != mesh_sha256:
        return {"can_replay": False,
                "reason": "the mesh has changed since this proposal; the shot cannot be replayed"}
    return {"can_replay": True, "reason": ""}


def check_proposal(body: dict) -> dict:
    """The proposal as it will be stored, without the fields the server sets; raises Refused(400)."""
    _keys(body, "the body", PROPOSAL_KEYS, ("id", "asset", "profile"))
    record = {"id": check_id(body["id"]), "asset": check_asset(body["asset"]).group(0),
              "note": _text(body.get("note", ""), "note", NOTE_MAX),
              "profile": _profile(body["profile"]),
              "before": _readings(body.get("before", {}), "before"),
              "after": _readings(body.get("after", {}), "after")}
    if "shot" in body:
        record["shot"] = _shot(body["shot"])
    return record


def _proposal_dir(cid: str) -> Path:
    return _inside(root() / "proposals" / check_id(cid))


def create_proposal(body: dict, known_ids: Callable[[], set[str]], by: str | None = None) -> dict:
    """Store a new proposal. ``state`` is ``draft`` and ``created`` is now, whatever the body says."""
    record = check_proposal(body)
    if record["id"] not in known_ids():
        raise Refused(404, f"no character card has the id {record['id']!r}")
    moment = now()
    stamp = moment.strftime("%Y%m%dT%H%M%SZ")
    record.update(state="draft", created=_iso(moment))
    if by:
        record["by"] = by
    folder = _proposal_dir(record["id"])
    folder.mkdir(parents=True, exist_ok=True)
    partial = _temp(folder, stamp)
    try:
        for n in range(1, MAX_N + 1):
            name = f"{stamp}-{n}"
            stored = {"proposal": name, **record}
            with open(partial, "wb") as handle:
                handle.write(_encode(stored))
                handle.flush()
                os.fsync(handle.fileno())
            try:
                os.link(partial, folder / f"{name}.json")  # fails, never overwrites, when taken
            except FileExistsError:
                continue
            except OSError:
                # e.g. a filesystem without hard links: say so, do not fall back to overwriting.
                raise Refused(500, "the studio store cannot publish a proposal here") from None
            return stored
    finally:
        partial.unlink(missing_ok=True)
    raise Refused(503, "too many proposals in one second")


def list_proposals(cid) -> dict:
    if cid is None:
        raise _bad("id is required")
    folder = _proposal_dir(check_id(cid))
    found = []
    if folder.is_dir():
        for path in folder.iterdir():
            match = PROPOSAL.fullmatch(path.stem)
            if path.suffix != ".json" or not match or not path.is_file():
                continue
            try:
                found.append(((match["stamp"], int(match["n"])), _read(_inside(path))))
            except Refused:
                continue  # unreadable by hand edit or symlink outside store: left out, not a failure of the listing
    return {"proposals": [record for _, record in sorted(found, key=lambda pair: pair[0])]}


def submit_proposal(body: dict) -> dict:
    """``{"id", "proposal", "state": "submitted"}``: the one move this route makes."""
    _keys(body, "the body", ("id", "proposal", "state"), ("id", "proposal", "state"))
    cid = check_id(body["id"])
    name = body["proposal"]
    if not isinstance(name, str) or not PROPOSAL.fullmatch(name):
        raise _bad("proposal must name a stored proposal, such as 20261216T183000Z-1")
    wanted = _choice(body["state"], "state", STATES)
    path = _inside(_proposal_dir(cid) / f"{name}.json")
    if not path.is_file():
        raise Refused(404, f"{cid} has no proposal {name}")
    record = _read(path)
    current = record.get("state")
    # Cross edits these files by hand; a state that is not one of ours is a conflict, not a crash.
    if not isinstance(current, str) or current not in PROPOSAL_TRANSITIONS:
        raise Refused(409, f"this proposal's state {current!r} is not one of {', '.join(STATES)}")
    if wanted in ("accepted", "rejected"):
        raise Refused(403, "only Overseer Cross sets accepted or rejected")
    if (current, wanted) not in ROUTE_TRANSITIONS or wanted not in PROPOSAL_TRANSITIONS.get(current, ()):
        raise Refused(409, f"this proposal is {current!r}; only draft -> submitted is possible here")
    record["state"] = wanted
    record["submitted"] = _iso(now())
    _write_atomic(path, record)
    return record


def _card_diff(record: dict) -> dict:
    """Old and new profile values for Cross to review. Never a card write."""
    profile = record.get("profile") if isinstance(record.get("profile"), dict) else {}
    fields = []
    identity = {"height_scale": 1.0}
    for key, new in (("height_scale", profile.get("height_scale", 1.0)),):
        if new != identity[key]:
            fields.append({"field": key, "old": identity[key], "new": new})
    bands = profile.get("bands") if isinstance(profile.get("bands"), dict) else {}
    for band in BANDS:
        row = bands.get(band) if isinstance(bands.get(band), dict) else {}
        for axis in ("width", "depth"):
            new = row.get(axis, 1.0)
            if new != 1.0:
                fields.append({"field": f"{band}.{axis}", "old": 1.0, "new": new})
    return {"id": record.get("id"), "fields": fields, "wrote_card": False,
            "note": "card diff for review; the card is not written"}


def decide_proposal(body: dict, account: dict | None) -> dict:
    """Overseer-only submitted -> accepted/rejected. Accept returns a card diff; no card write."""
    _keys(body, "the body", ("id", "proposal", "state"), ("id", "proposal", "state"))
    role = account.get("role") if isinstance(account, dict) else None
    if role != "overseer":
        raise Refused(403, "only Overseer Cross sets accepted or rejected")
    cid = check_id(body["id"])
    name = body["proposal"]
    if not isinstance(name, str) or not PROPOSAL.fullmatch(name):
        raise _bad("proposal must name a stored proposal, such as 20261216T183000Z-1")
    wanted = _choice(body["state"], "state", STATES)
    path = _inside(_proposal_dir(cid) / f"{name}.json")
    if not path.is_file():
        raise Refused(404, f"{cid} has no proposal {name}")
    record = _read(path)
    current = record.get("state")
    if not isinstance(current, str) or current not in PROPOSAL_TRANSITIONS:
        raise Refused(409, f"this proposal's state {current!r} is not one of {', '.join(STATES)}")
    if (current, wanted) not in OVERSEER_TRANSITIONS:
        raise Refused(409, f"this proposal is {current!r}; overseer moves are submitted -> accepted or rejected")
    record["state"] = wanted
    record["decided"] = _iso(now())
    record["by"] = account.get("name") if isinstance(account.get("name"), str) else "overseer"
    if wanted == "accepted":
        record["card_diff"] = _card_diff(record)
    _write_atomic(path, record)
    return record
