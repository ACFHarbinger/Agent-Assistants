"""RFC 5545 RRULE subset: parse, expand, completion scheduling.

Port of ``Second-Mind/frontend/src-tauri/src/recurrence``. Semantics are kept
exactly: the same supported parts, the same local-time matching, the same DST
gap walk, and the same exception / split / completion rules.
"""

from __future__ import annotations

from src.agents.recurrence.expand import expand, matches, next_completion, next_due, split_series
from src.agents.recurrence.rrule import parse_rrule
from src.agents.recurrence.types import (
    ByDay,
    ExceptionKind,
    Frequency,
    Occurrence,
    OccurrenceException,
    RecurrenceError,
    Rule,
    Series,
    TaskMode,
)

__all__ = [
    "ByDay",
    "ExceptionKind",
    "Frequency",
    "Occurrence",
    "OccurrenceException",
    "RecurrenceError",
    "Rule",
    "Series",
    "TaskMode",
    "expand",
    "matches",
    "next_completion",
    "next_due",
    "parse_rrule",
    "split_series",
]
