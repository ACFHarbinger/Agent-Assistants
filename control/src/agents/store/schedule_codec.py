"""JSON codecs and field validation for Scheduled Goals (store/schedule)."""

from __future__ import annotations

import math

from src.agents.store.errors import invalid
from src.agents.store.jsontext import string_text, to_compact

U32_MAX = 2**32 - 1
U64_MAX = 2**64 - 1
I64_MIN, I64_MAX = -(2**63), 2**63 - 1


def struct_json(value: object) -> str:
    """Compact JSON that keeps dict order: serde's output for a struct (field order)."""
    if isinstance(value, dict):
        return "{" + ",".join(f"{string_text(k)}:{struct_json(v)}" for k, v in value.items()) + "}"
    if isinstance(value, list):
        return "[" + ",".join(struct_json(v) for v in value) + "]"
    return to_compact(value)


def _is_int(value: object) -> bool:
    return isinstance(value, int) and not isinstance(value, bool)


def _finite_f64(value: object) -> float | None:
    """The ``f64`` serde reads for a JSON number, or ``None`` where serde refuses it.

    serde_json has no NaN or Infinity and refuses a literal past the f64 range
    ("number out of range"); Python's ``json.loads`` accepts all three.
    """
    if not isinstance(value, (int, float)) or isinstance(value, bool):
        return None
    try:
        number = float(value)
    except OverflowError:
        return None
    return number if math.isfinite(number) else None


def _uint(value: object, label: str, top: int = U64_MAX) -> int:
    if not _is_int(value) or not 0 <= value <= top:
        raise invalid(f"{label} must be a whole number from 0 to {top}")
    return value


def _string(value: object, label: str) -> str:
    if not isinstance(value, str):
        raise invalid(f"{label} must be a string")
    return value


def target_from_json(value: object, label: str = "target") -> dict:
    """``ScheduleTarget``: ``{"kind": "agent", "agent_id"}`` or ``{"kind": "team"}``."""
    if not isinstance(value, dict):
        raise invalid(f"{label} must be an object")
    kind = value.get("kind")
    if kind == "agent":
        return {"kind": "agent", "agent_id": _string(value.get("agent_id"), f"{label}.agent_id")}
    if kind == "team":
        return {"kind": "team"}
    raise invalid(f"{label}.kind must be agent or team")


def check_from_json(value: object, label: str) -> object:
    """``GateCheck``: ``"exit_code_zero"`` or ``{"at_most": {"max": n}}``."""
    if value == "exit_code_zero":
        return "exit_code_zero"
    if isinstance(value, dict) and len(value) == 1 and isinstance(value.get("at_most"), dict):
        return {"at_most": {"max": _uint(value["at_most"].get("max"), f"{label}.at_most.max")}}
    raise invalid(f"{label} must be exit_code_zero or {{at_most: {{max}}}}")


def criterion_from_json(value: object, label: str = "gate criterion") -> dict:
    """``GateCriterion`` in serde's field order."""
    if not isinstance(value, dict):
        raise invalid(f"{label} must be an object")
    kind = value.get("kind")
    if kind == "command":
        args = value.get("args")
        if not isinstance(args, list) or not all(isinstance(a, str) for a in args):
            raise invalid(f"{label}.args must be a list of strings")
        return {
            "kind": "command",
            "program": _string(value.get("program"), f"{label}.program"),
            "args": list(args),
            "check": check_from_json(value.get("check"), f"{label}.check"),
        }
    if kind == "max_lines_per_file":
        globs = value.get("globs")
        if not isinstance(globs, list) or not all(isinstance(g, str) for g in globs):
            raise invalid(f"{label}.globs must be a list of strings")
        return {
            "kind": "max_lines_per_file",
            "max_lines": _uint(value.get("max_lines"), f"{label}.max_lines"),
            "globs": list(globs),
        }
    if kind == "min_tokens_written":
        return {"kind": "min_tokens_written", "min_tokens": _uint(value.get("min_tokens"), f"{label}.min_tokens")}
    raise invalid(f"{label}.kind must be command, max_lines_per_file or min_tokens_written")


def criteria_from_json(value: object, label: str = "gate_criteria") -> list[dict]:
    if not isinstance(value, list):
        raise invalid(f"{label} must be a list")
    return [criterion_from_json(item, f"{label}[{i}]") for i, item in enumerate(value)]


def budget_from_json(value: object, label: str = "budget") -> dict:
    """``BudgetPolicy`` with serde defaults; numbers become floats, as serde's ``f64``."""
    if not isinstance(value, dict):
        raise invalid(f"{label} must be an object")
    allowance = value.get("credit_allowance")
    allowance_f64 = None if allowance is None else _finite_f64(allowance)
    if allowance is not None and allowance_f64 is None:
        raise invalid(f"{label}.credit_allowance must be a finite number or null")
    spent = _finite_f64(value.get("credit_spent", 0.0))
    if spent is None:
        raise invalid(f"{label}.credit_spent must be a finite number")
    stop = value.get("stop_on_quota_exhausted", False)
    if not isinstance(stop, bool):
        raise invalid(f"{label}.stop_on_quota_exhausted must be a boolean")
    return {
        "credit_allowance": allowance_f64,
        "credit_spent": spent,
        "stop_on_quota_exhausted": stop,
    }


def baseline_from_json(value: object, label: str = "token_baseline") -> dict[str, int]:
    if not isinstance(value, dict) or not all(_is_int(v) and I64_MIN <= v <= I64_MAX for v in value.values()):
        raise invalid(f"{label} must map agent ids to integers")
    return dict(value)


def is_schedule_eligible_agent(agent_id: str) -> bool:
    """Standing-roster identities that can answer a dispatch: not ``system`` or ``human``."""
    return agent_id not in ("system", "human")
