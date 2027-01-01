"""Review cards, grading, suspension, revisits, and bury operations."""

from __future__ import annotations

import math
from uuid import UUID, uuid4

from src.agents.planner.errors import invalid, not_found
from src.agents.planner.store import (
    KnowledgeStore,
    ResurfaceRow,
    ReviewCardRow,
    ReviewLogRow,
    ReviewStateRow,
    RevisitRow,
)
from src.agents.review.fsrs import DAY, CardState, Memory, Rating, Scheduler
from src.agents.review.queue import ReviewSettings, day_start, get_settings, load_weights


def _scheduler(store: KnowledgeStore, settings: ReviewSettings) -> Scheduler:
    return Scheduler(load_weights(store), settings.desired_retention)


def _card_dict(card: ReviewCardRow, state: ReviewStateRow) -> dict:
    return {
        "id": str(card.id),
        "note_id": str(card.note_id),
        "anchor_slug": card.anchor_slug,
        "starred": card.starred,
        "front": card.front,
        "back": card.back,
        "created_at": card.created_at,
        "updated_at": card.updated_at,
        "state": state.state,
        "stability": state.stability,
        "difficulty": state.difficulty,
        "due": state.due,
        "last_review": state.last_review,
        "reps": state.reps,
        "lapses": state.lapses,
        "suspended": state.suspended,
        "buried_until": state.buried_until,
        "leech": state.leech,
    }


def get_card(store: KnowledgeStore, card_id: UUID) -> dict:
    card = store.review_cards.get(card_id)
    state = store.review_state.get(card_id)
    if card is None or state is None:
        raise not_found(f"review card `{card_id}`")
    return _card_dict(card, state)


def list_cards_for_note(store: KnowledgeStore, note_id: UUID) -> list[dict]:
    cards = []
    for card in store.review_cards.values():
        if card.note_id == note_id:
            cards.append(get_card(store, card.id))
    cards.sort(key=lambda c: (c["anchor_slug"], c["created_at"]))
    return cards


def create_card(
    store: KnowledgeStore,
    note_id: UUID,
    now: float,
    anchor_slug: str | None = None,
    front: str | None = None,
    back: str | None = None,
) -> dict:
    if not math.isfinite(now):
        raise invalid("time must be finite")
    slug = (anchor_slug or "").strip()
    title = store.note_title(note_id)
    if title is None:
        raise not_found(f"note `{note_id}`")
    excerpt = ""
    if slug:
        found = store.anchor_excerpt(note_id, slug)
        if found is None:
            raise not_found(f"anchor `^{slug}` in note `{note_id}`")
        excerpt = found
    for existing in list_cards_for_note(store, note_id):
        if existing["anchor_slug"] == slug:
            return existing
    prompt = (front or "").strip() or title
    answer = (back or "").strip() or excerpt
    cid = uuid4()
    store.review_cards[cid] = ReviewCardRow(
        id=cid, note_id=note_id, anchor_slug=slug, starred=True,
        front=prompt, back=answer, created_at=now, updated_at=now,
    )
    store.review_state[cid] = ReviewStateRow(card_id=cid, due=now)
    return get_card(store, cid)


def update_card_text(store: KnowledgeStore, card_id: UUID, front: str, back: str, now: float) -> dict:
    card = store.review_cards.get(card_id)
    if card is None:
        raise not_found(f"review card `{card_id}`")
    card.front = front.strip()
    card.back = back.strip()
    card.updated_at = now
    return get_card(store, card_id)


def delete_card(store: KnowledgeStore, card_id: UUID) -> None:
    store.review_logs[:] = [row for row in store.review_logs if row.card_id != card_id]
    store.review_state.pop(card_id, None)
    store.review_cards.pop(card_id, None)


def list_cards(store: KnowledgeStore, note_id: UUID | None = None) -> list[dict]:
    if note_id is not None:
        return list_cards_for_note(store, note_id)
    cards = [get_card(store, cid) for cid in store.review_cards]
    cards.sort(key=lambda c: (c["note_id"], c["anchor_slug"], c["created_at"]))
    return cards


def resolve_grade_rating(
    rating: Rating | None,
    *,
    solver_passed: bool | None = None,
) -> Rating:
    """Apply the drill-grade rule (ev-af0dec8b2e71):

    - A solver fail (``solver_passed=False``) always forces ``Rating.AGAIN``.
    - A solver pass (``solver_passed=True``) requires ``Hard``, ``Good``, or
      ``Easy`` (``2..4``); ``Again`` or missing rating is rejected.
    - Non-drill cards (``solver_passed=None``) require an explicit rating.
    """
    if solver_passed is False:
        return Rating.AGAIN
    if solver_passed is True:
        if rating is None or rating is Rating.AGAIN:
            raise invalid("passed drill requires Hard, Good, or Easy (2..4)")
        return rating
    if rating is None:
        raise invalid("rating must be an integer from 1 to 4")
    return rating


def ensure_drill_family_cards(
    store: KnowledgeStore,
    note_id: UUID,
    drills: list[dict],
    now: float,
) -> list[dict]:
    """Ensure one review card per drill anchor inside one drill-family note."""
    created: list[dict] = []
    for drill in drills:
        slug = str(drill.get("anchor_slug") or drill.get("slug") or "").strip()
        if not slug:
            raise invalid("each drill requires a non-empty anchor_slug")
        front = drill.get("front")
        back = drill.get("back")
        if store.anchor_excerpt(note_id, slug) is None:
            excerpt = str(back or front or slug).strip()
            store.put_anchor(note_id, slug, excerpt)
        created.append(
            create_card(
                store,
                note_id,
                now,
                anchor_slug=slug,
                front=None if front is None else str(front),
                back=None if back is None else str(back),
            )
        )
    return created


def grade_card(
    store: KnowledgeStore,
    card_id: UUID,
    rating: Rating | None,
    now: float,
    *,
    solver_passed: bool | None = None,
) -> dict:
    if not math.isfinite(now):
        raise invalid("time must be finite")
    effective = resolve_grade_rating(rating, solver_passed=solver_passed)
    settings = get_settings(store)
    scheduler = _scheduler(store, settings)
    card = get_card(store, card_id)
    if card["suspended"]:
        raise invalid("a suspended card cannot be graded")
    memory = Memory(
        CardState.parse(card["state"]),
        card["stability"],
        card["difficulty"],
        card["last_review"],
    )
    outcome = scheduler.grade(memory, now, effective)
    elapsed_days = 0.0 if card["last_review"] is None else (now - card["last_review"]) / DAY
    lapses = card["lapses"] + int(outcome.lapse)
    became_leech = outcome.lapse and not card["leech"] and lapses >= settings.leech_lapses
    state = store.review_state[card_id]
    state.state = outcome.memory.state.value
    state.stability = outcome.memory.stability
    state.difficulty = outcome.memory.difficulty
    state.due = outcome.due
    state.last_review = now
    state.reps = card["reps"] + 1
    state.lapses = lapses
    state.suspended = card["suspended"] or became_leech
    state.buried_until = None
    state.leech = card["leech"] or became_leech
    store.review_logs.append(
        ReviewLogRow(
            id=uuid4(),
            card_id=card_id,
            rating=effective.value,
            at=now,
            state_before=card["state"],
            elapsed_days=elapsed_days,
            scheduled_days=outcome.interval_days,
            stability=state.stability,
            difficulty=state.difficulty,
        )
    )
    return {
        "card": get_card(store, card_id),
        "became_leech": became_leech,
        "effective_rating": effective.value,
        "forced_again": solver_passed is False,
    }


def preview_card(store: KnowledgeStore, card_id: UUID, now: float) -> list[dict]:
    settings = get_settings(store)
    scheduler = _scheduler(store, settings)
    card = get_card(store, card_id)
    memory = Memory(
        CardState.parse(card["state"]),
        card["stability"],
        card["difficulty"],
        card["last_review"],
    )
    return [
        {"rating": o.rating.value, "due": o.due, "interval_days": o.interval_days}
        for o in scheduler.preview(memory, now)
    ]


def suspend_card(store: KnowledgeStore, card_id: UUID) -> dict:
    get_card(store, card_id)
    store.review_state[card_id].suspended = True
    return get_card(store, card_id)


def unsuspend_card(store: KnowledgeStore, card_id: UUID) -> dict:
    get_card(store, card_id)
    store.review_state[card_id].suspended = False
    return get_card(store, card_id)


def list_suspended_cards(store: KnowledgeStore) -> list[dict]:
    cards = [
        get_card(store, cid)
        for cid, state in store.review_state.items()
        if state.suspended
    ]
    cards.sort(key=lambda c: (c["created_at"], c["id"]))
    return cards


def enqueue_revisit(store: KnowledgeStore, idea_id: UUID, target_id: UUID, reason: str, now: float) -> UUID:
    if idea_id == target_id:
        raise invalid("an idea cannot unblock itself")
    for row in store.revisits.values():
        if row.idea_id == idea_id and row.target_id == target_id:
            return row.id
    rid = uuid4()
    store.revisits[rid] = RevisitRow(rid, idea_id, target_id, reason.strip(), now)
    return rid


def list_revisits(store: KnowledgeStore) -> list[dict]:
    return [
        {
            "id": str(r.id),
            "idea_id": str(r.idea_id),
            "target_id": str(r.target_id),
            "reason": r.reason,
            "created_at": r.created_at,
            "dismissed_at": r.dismissed_at,
            "buried_until": r.buried_until,
        }
        for r in store.revisits.values()
    ]


def withdraw_revisit(store: KnowledgeStore, idea_id: UUID, target_id: UUID) -> None:
    drop = [
        rid for rid, row in store.revisits.items()
        if row.idea_id == idea_id and row.target_id == target_id and row.dismissed_at is None
    ]
    for rid in drop:
        store.revisits.pop(rid, None)


def dismiss_revisit(store: KnowledgeStore, revisit_id: UUID, now: float) -> None:
    row = store.revisits.get(revisit_id)
    if row is None:
        raise not_found(f"revisit `{revisit_id}`")
    row.dismissed_at = now


def mark_resurfaced_seen(store: KnowledgeStore, note_id: UUID, now: float) -> None:
    store.resurface[note_id] = ResurfaceRow(note_id, last_seen_at=now, buried_until=None)


def bury(store: KnowledgeStore, lane: str, item_id: UUID, now: float, utc_offset_secs: int) -> None:
    until = day_start(now, utc_offset_secs) + DAY
    if lane == "recall":
        get_card(store, item_id)
        store.review_state[item_id].buried_until = until
    elif lane == "resurface":
        prev = store.resurface.get(item_id)
        store.resurface[item_id] = ResurfaceRow(
            item_id,
            last_seen_at=None if prev is None else prev.last_seen_at,
            buried_until=until,
        )
    elif lane == "unblock":
        row = store.revisits.get(item_id)
        if row is None:
            raise not_found(f"revisit `{item_id}`")
        row.buried_until = until
    else:
        raise invalid(f"unknown lane `{lane}`")
