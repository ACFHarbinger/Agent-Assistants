"""Q9 preference store. Proposal only: nothing is stored.

Pairwise picks, per-scorer likelihood scores, and pick/reject reasons would live
in new private-catalog tables after Overseer Cross accepts the schema. Until
then this module reads an empty synthetic store and refuses every write.
Wrong-for-this-character stays apart from weak-image.
"""
from __future__ import annotations

STORE_ACCEPTED = False
NOTE = (
    "The preference store is not accepted yet (Q9). Pairwise picks, scores and "
    "reasons are not stored in the live catalog or any committed store."
)


class StoreNotAccepted(RuntimeError):
    """Raised when a caller tries to persist a pick, score or reason."""


def empty_store() -> dict:
    return {
        "accepted": False,
        "pairwise": [],
        "scores": [],
        "reasons": [],
        "note": NOTE,
    }


def persist_pick(left: str, right: str, winner: str, **_extra) -> dict:
    raise StoreNotAccepted(
        "pairwise picks are not stored until the Q9 schema is accepted"
    )


def persist_score(item: str, scorer: str, score: float, **_extra) -> dict:
    raise StoreNotAccepted(
        "likelihood scores are not stored until the Q9 schema is accepted"
    )


def persist_reason(item: str, kind: str, reason: str, **_extra) -> dict:
    raise StoreNotAccepted(
        "pick and reject reasons are not stored until the Q9 schema is accepted"
    )
