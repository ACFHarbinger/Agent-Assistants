"""Advisory training report card: did it learn, is it overfitting, what to try next.

Each answer carries its threshold, its source and clickable evidence. Missing
validation loss is reported as ``no validation loss logged``. A colour is never
green when the data for that answer is missing. The card does not pick a
checkpoint; the overseer does.
"""

from __future__ import annotations

import json
import math
from pathlib import Path
from statistics import mean

from src.dashboard.bench.training import _run_dir, _safe_file, read_metrics
from src.shared.errors import JobError

LEARN_GREEN = 0.50
LEARN_YELLOW = 0.20
OVERFIT_GAP = 0.20
SMOOTH_WINDOW = 5
NO_VAL = "no validation loss logged"
ADVISORY = "advisory; the overseer picks the checkpoint"


def _finite(value) -> bool:
    try:
        return type(value) in (int, float) and math.isfinite(value)
    except OverflowError:
        return False


def _above(value: float, threshold: float) -> bool:
    return value > threshold and not math.isclose(value, threshold, rel_tol=1e-12)


def _series(rows: list[dict], key: str) -> list[tuple[int, float]]:
    # A resumed run may log the same step again. Use its last finite observation.
    out = {}
    for row in rows:
        step = row.get("step")
        if type(step) is int and 0 <= step <= 2**63 - 1 and _finite(row.get(key)):
            out[step] = float(row[key])
    return sorted(out.items())


def _train_series(rows: list[dict]) -> tuple[str, list[tuple[int, float]]]:
    for key in ("train_loss", "loss"):
        pts = _series(rows, key)
        if pts:
            return key, pts
    return "train_loss", []


def _smooth(values: list[float], window: int = SMOOTH_WINDOW) -> list[float]:
    out = []
    for i in range(len(values)):
        chunk = values[max(0, i - window + 1) : i + 1]
        out.append(mean(chunk))
    return out


def _drop(first: float, last: float) -> float | None:
    if first == 0.0:
        return None
    return (first - last) / abs(first)


def _slope(pts: list[tuple[int, float]]) -> float:
    n = len(pts)
    if n < 3:
        return 0.0
    mx = sum(p[0] for p in pts) / n
    my = sum(p[1] for p in pts) / n
    den = sum((p[0] - mx) ** 2 for p in pts)
    if den == 0.0:
        return 0.0
    return sum((p[0] - mx) * (p[1] - my) for p in pts) / den


def _chip(kind: str, label: str, step: int | None, value: float | None, source: str) -> dict:
    chip = {"id": kind if step is None else f"{kind}@{step}", "label": label, "source": source}
    if step is not None:
        chip["step"] = step
    if value is not None:
        chip["value"] = value
    return chip


def _answer(*, question: str, answer: str, colour: str, threshold: str, source: str,
            evidence: list[dict], detail: str) -> dict:
    if colour == "green" and not evidence:
        colour = "abstain"
        answer = "insufficient evidence; capture these"
    return {
        "question": question,
        "answer": answer,
        "colour": colour,
        "threshold": threshold,
        "source": source,
        "evidence": evidence,
        "detail": detail,
        "advisory": True,
    }


def learned_answer(rows: list[dict]) -> dict:
    key, pts = _train_series(rows)
    threshold = (
        f"smoothed {key} drop above {LEARN_GREEN:.0%} green, "
        f"{LEARN_YELLOW:.0%} to {LEARN_GREEN:.0%} yellow"
    )
    source = f"metrics.jsonl {key}"
    if len(pts) < 2:
        evidence = [_chip(key, f"{key} missing or too short", None, None, source)]
        return _answer(
            question="did it learn",
            answer="insufficient evidence; capture these",
            colour="abstain",
            threshold=threshold,
            source=source,
            evidence=evidence,
            detail=f"need at least two {key} points",
        )
    values = [v for _, v in pts]
    smooth = _smooth(values)
    drop = _drop(smooth[0], smooth[-1])
    evidence = [
        _chip(key, f"first {key}", pts[0][0], pts[0][1], source),
        _chip(key, f"last {key}", pts[-1][0], pts[-1][1], source),
        _chip("smooth_first", "smoothed first", pts[0][0], smooth[0], source),
        _chip("smooth_last", "smoothed last", pts[-1][0], smooth[-1], source),
    ]
    if drop is None or not _finite(drop):
        return _answer(
            question="did it learn",
            answer="insufficient evidence; capture these",
            colour="abstain",
            threshold=threshold,
            source=source,
            evidence=evidence,
            detail="smoothed drop is undefined",
        )
    evidence.append(_chip("drop", "smoothed drop", None, drop, source))
    if _above(drop, LEARN_GREEN):
        colour, answer = "green", "yes"
    elif not _above(LEARN_YELLOW, drop):
        colour, answer = "yellow", "partly"
    else:
        colour, answer = "red", "no"
    return _answer(
        question="did it learn",
        answer=answer,
        colour=colour,
        threshold=threshold,
        source=source,
        evidence=evidence,
        detail=f"smoothed drop {drop:.4f}",
    )


def overfit_answer(rows: list[dict]) -> dict:
    train_key, train = _train_series(rows)
    val = _series(rows, "val_loss")
    threshold = f"train/validation gap above {OVERFIT_GAP:.2f}, or validation rising while train falls"
    source = f"metrics.jsonl val_loss and {train_key}"
    if not val:
        evidence = [_chip("val_loss", NO_VAL, None, None, source)]
        return _answer(
            question="is it overfitting",
            answer=NO_VAL,
            colour="abstain",
            threshold=threshold,
            source=source,
            evidence=evidence,
            detail=NO_VAL,
        )
    last_val_step, last_val = val[-1]
    train_at = [p for p in train if p[0] <= last_val_step]
    if not train_at:
        evidence = [
            _chip("val_loss", "last val_loss", val[-1][0], val[-1][1], source),
            _chip(train_key, f"{train_key} missing", None, None, source),
        ]
        return _answer(
            question="is it overfitting",
            answer="insufficient evidence; capture these",
            colour="abstain",
            threshold=threshold,
            source=source,
            evidence=evidence,
            detail=f"{train_key} missing at or before validation step {last_val_step}",
        )
    last_train_step, last_train = train_at[-1]
    gap = last_val - last_train
    if not _finite(gap):
        return _answer(
            question="is it overfitting", answer="insufficient evidence; capture these",
            colour="abstain", threshold=threshold, source=source, evidence=[],
            detail="validation gap is outside the numeric range",
        )
    evidence = [
        _chip("val_loss", "last val_loss", last_val_step, last_val, source),
        _chip(train_key, f"last {train_key}", last_train_step, last_train, source),
        _chip("gap", "val minus train", last_val_step, gap, source),
    ]
    tail_n = max(5, len(val) // 5)
    val_tail = val[-tail_n:]
    rising = False
    if len(val_tail) >= 5:
        lo, hi = val_tail[0][0], val_tail[-1][0]
        train_tail = [p for p in train if lo <= p[0] <= hi]
        val_slope = _slope(val_tail)
        rising = len(train_tail) >= 5 and _slope(train_tail) < 0 < val_slope
        if _finite(val_slope):
            evidence.append(_chip("val_slope", "late val slope", hi, val_slope, source))
    if _above(gap, OVERFIT_GAP):
        colour, answer = "red", "yes"
        detail = f"gap {gap:.4f} above {OVERFIT_GAP:.2f}"
    elif rising:
        colour, answer = "yellow", "maybe"
        detail = "val_loss rising while train_loss falls"
    else:
        colour, answer = "green", "no"
        detail = f"gap {gap:.4f} at or below {OVERFIT_GAP:.2f}"
    return _answer(
        question="is it overfitting",
        answer=answer,
        colour=colour,
        threshold=threshold,
        source=source,
        evidence=evidence,
        detail=detail,
    )


def next_answer(learned: dict, overfit: dict) -> dict:
    threshold = "dataset first; capture missing curves before any other change"
    source = "the other two answers"
    evidence = [
        {"id": "learned", "label": learned["answer"], "source": learned["source"]},
        {"id": "overfit", "label": overfit["answer"], "source": overfit["source"]},
    ]
    if learned["colour"] == "abstain":
        answer = "insufficient evidence; capture these"
        detail = "log train_loss for more than one step"
        colour = "abstain"
    elif overfit["answer"] == NO_VAL:
        answer = "log validation loss"
        detail = NO_VAL
        colour = "abstain"
    elif overfit["colour"] == "abstain":
        answer = "capture aligned training and validation loss"
        detail = overfit["detail"]
        colour = "abstain"
    elif learned["colour"] == "red":
        answer = "check the dataset first"
        detail = "smoothed train loss did not drop by 20%"
        colour = "yellow"
    elif overfit["colour"] in ("red", "yellow"):
        answer = "check the dataset first"
        detail = "add data or stop earlier; then re-read the curves"
        colour = "yellow"
    else:
        answer = "inspect checkpoint samples"
        detail = "curves look usable; the overseer still picks"
        colour = "green"
    if colour == "green" and (learned["colour"] != "green" or overfit["colour"] != "green"):
        colour = "yellow"
    return _answer(
        question="what to try next",
        answer=answer,
        colour=colour,
        threshold=threshold,
        source=source,
        evidence=evidence,
        detail=detail,
    )


def card_from_rows(rows: list[dict], *, name: str = "") -> dict:
    learned = learned_answer(rows)
    overfit = overfit_answer(rows)
    nxt = next_answer(learned, overfit)
    answers = [learned, overfit, nxt]
    for item in answers:
        if item["colour"] == "green" and not item["evidence"]:
            item["colour"] = "abstain"
    return {
        "name": name,
        "advisory": True,
        "picks_winner": False,
        "note": ADVISORY,
        "answers": answers,
        "learned": learned,
        "overfit": overfit,
        "next": nxt,
    }


def read_run_rows(folder: Path) -> list[dict]:
    metrics = folder / "metrics.jsonl"
    if not metrics.is_file():
        raise JobError(f"no metrics.jsonl in {folder.name!r}", 404)
    rows, _bad = read_metrics(metrics)
    return rows


def card_from_folder(folder: Path, *, name: str = "") -> dict:
    return card_from_rows(read_run_rows(folder), name=name or folder.name)


def card_for_run(name: str) -> dict:
    run = _run_dir(name)
    metrics_path = _safe_file(run, "metrics.jsonl")
    if metrics_path is None:
        raise JobError(f"no training run {name!r}", 404)
    rows, _bad = read_metrics(metrics_path)
    meta_file = _safe_file(run, "meta.json")
    meta = {}
    if meta_file is not None:
        try:
            loaded = json.loads(meta_file.read_text(encoding="utf-8"))
        except (OSError, ValueError, UnicodeError):
            loaded = {}
        if isinstance(loaded, dict):
            meta = loaded
    card = card_from_rows(rows, name=name)
    card["meta"] = {k: meta[k] for k in ("kind", "status", "synthetic", "base_model") if k in meta}
    return card


def fixture_root() -> Path:
    return Path(__file__).resolve().parent / "fixtures"
