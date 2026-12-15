"""Review queue: FSRS cards, resurface, unblock. Port of ``review/mod.rs``."""

from __future__ import annotations

import hashlib
import math
from dataclasses import dataclass
from datetime import UTC
from time import time as wall_time
from uuid import UUID

from src.agents.planner.errors import invalid
from src.agents.planner.store import (
    KnowledgeStore,
)
from src.agents.review.fsrs import (
    DAY,
    DEFAULT_WEIGHTS,
    CardState,
)

PREF_DESIRED_RETENTION = "review.desired_retention"
PREF_NEW_PER_DAY = "review.new_per_day"
PREF_REVIEWS_PER_DAY = "review.reviews_per_day"
PREF_LEECH_LAPSES = "review.leech_lapses"
PREF_RESURFACE_AFTER_DAYS = "review.resurface_after_days"
PREF_RESURFACE_PER_DAY = "review.resurface_per_day"
PREF_STRICT = "review.strict"
PREF_DAILY_TARGET = "review.daily_target"
PREF_REMINDER_TIME = "review.reminder_time"
PREF_REMINDED_DAY = "review.reminded_day"


def local_day(at: float, utc_offset_secs: int) -> int:
    return math.floor((at + utc_offset_secs) / DAY)


def day_start(at: float, utc_offset_secs: int) -> float:
    return local_day(at, utc_offset_secs) * DAY - utc_offset_secs


def local_offset_secs(now: float) -> int:
    from datetime import datetime

    try:
        local = datetime.fromtimestamp(math.floor(now))
        utc = datetime.fromtimestamp(math.floor(now), UTC).replace(tzinfo=None)
        return int((local - utc).total_seconds())
    except (OverflowError, OSError, ValueError):
        return 0


@dataclass
class ReviewSettings:
    desired_retention: float = 0.90
    new_per_day: int = 20
    reviews_per_day: int = 200
    leech_lapses: int = 8
    resurface_after_days: int = 30
    resurface_per_day: int = 5
    strict: bool = False
    daily_target: int = 20
    reminder_time: str | None = "09:00"

    def validate(self) -> None:
        if not (0.70 <= self.desired_retention <= 0.99):
            raise invalid("desired retention must be between 0.70 and 0.99")
        def rng(name: str, value: int, low: int, high: int) -> None:
            if not low <= value <= high:
                raise invalid(f"{name} must be between {low} and {high}")

        rng("new cards per day", self.new_per_day, 0, 9999)
        rng("reviews per day", self.reviews_per_day, 0, 9999)
        rng("leech threshold", self.leech_lapses, 1, 99)
        rng("resurface delay", self.resurface_after_days, 1, 3650)
        rng("resurfaced notes per day", self.resurface_per_day, 0, 999)
        rng("daily target", self.daily_target, 0, 9999)
        if self.reminder_time is not None and parse_hhmm(self.reminder_time) is None:
            raise invalid("reminder time must be HH:MM")

    def as_dict(self) -> dict:
        return {
            "desired_retention": self.desired_retention,
            "new_per_day": self.new_per_day,
            "reviews_per_day": self.reviews_per_day,
            "leech_lapses": self.leech_lapses,
            "resurface_after_days": self.resurface_after_days,
            "resurface_per_day": self.resurface_per_day,
            "strict": self.strict,
            "daily_target": self.daily_target,
            "reminder_time": self.reminder_time,
        }


def parse_hhmm(value: str) -> int | None:
    parts = value.strip().split(":")
    if len(parts) != 2 or len(parts[0]) != 2 or len(parts[1]) != 2:
        return None
    try:
        hours, minutes = int(parts[0]), int(parts[1])
    except ValueError:
        return None
    if not (0 <= hours < 24 and 0 <= minutes < 60):
        return None
    return hours * 60 + minutes


def _int_pref(store: KnowledgeStore, key: str, fallback: int) -> int:
    raw = store.get_preference(key)
    if raw is None:
        return fallback
    try:
        return int(raw)
    except ValueError:
        return fallback


def get_settings(store: KnowledgeStore) -> ReviewSettings:
    d = ReviewSettings()
    reminder = store.get_preference(PREF_REMINDER_TIME)
    if reminder is None:
        reminder_time = d.reminder_time
    elif reminder == "":
        reminder_time = None
    else:
        reminder_time = reminder
    retention = store.get_preference(PREF_DESIRED_RETENTION)
    try:
        desired = d.desired_retention if retention is None else float(retention)
    except ValueError:
        desired = d.desired_retention
    settings = ReviewSettings(
        desired_retention=desired,
        new_per_day=_int_pref(store, PREF_NEW_PER_DAY, d.new_per_day),
        reviews_per_day=_int_pref(store, PREF_REVIEWS_PER_DAY, d.reviews_per_day),
        leech_lapses=_int_pref(store, PREF_LEECH_LAPSES, d.leech_lapses),
        resurface_after_days=_int_pref(store, PREF_RESURFACE_AFTER_DAYS, d.resurface_after_days),
        resurface_per_day=_int_pref(store, PREF_RESURFACE_PER_DAY, d.resurface_per_day),
        strict=store.get_preference(PREF_STRICT) == "true",
        daily_target=_int_pref(store, PREF_DAILY_TARGET, d.daily_target),
        reminder_time=reminder_time,
    )
    try:
        settings.validate()
        return settings
    except Exception:  # noqa: BLE001
        return d


def set_settings(store: KnowledgeStore, settings: ReviewSettings) -> None:
    settings.validate()
    pairs = [
        (PREF_DESIRED_RETENTION, str(settings.desired_retention)),
        (PREF_NEW_PER_DAY, str(settings.new_per_day)),
        (PREF_REVIEWS_PER_DAY, str(settings.reviews_per_day)),
        (PREF_LEECH_LAPSES, str(settings.leech_lapses)),
        (PREF_RESURFACE_AFTER_DAYS, str(settings.resurface_after_days)),
        (PREF_RESURFACE_PER_DAY, str(settings.resurface_per_day)),
        (PREF_STRICT, str(settings.strict).lower()),
        (PREF_DAILY_TARGET, str(settings.daily_target)),
        (PREF_REMINDER_TIME, "" if settings.reminder_time is None else settings.reminder_time.strip()),
    ]
    for key, value in pairs:
        store.set_preference(key, value)


def load_weights(store: KnowledgeStore) -> tuple[float, ...]:
    stored = store.review_weights.get("default")
    if stored is not None and len(stored) == 19:
        return tuple(stored)
    return DEFAULT_WEIGHTS



LANE_RANK = {"recall": 0, "unblock": 1, "resurface": 2}


def _today_grades(store: KnowledgeStore, since: float) -> dict[str, int]:
    counts: dict[str, int] = {}
    for row in store.review_logs:
        if row.at >= since:
            counts[row.state_before] = counts.get(row.state_before, 0) + 1
    return counts


def _recall_lane(store, settings, now, today_end, grades) -> list[dict]:
    from src.agents.review.cards import _card_dict

    learning, reviews, new = [], [], []
    titles: dict[UUID, str | None] = {}
    for card in store.review_cards.values():
        state = store.review_state[card.id]
        if state.suspended or not card.starred:
            continue
        if state.buried_until is not None and state.buried_until > now:
            continue
        if card.note_id not in titles:
            titles[card.note_id] = store.note_title(card.note_id)
        if titles[card.note_id] is None:
            continue
        row = _card_dict(card, state)
        cs = CardState.parse(state.state)
        if cs is CardState.NEW:
            new.append(row)
        elif cs is CardState.REVIEW and state.due < today_end:
            reviews.append(row)
        elif cs in (CardState.LEARNING, CardState.RELEARNING) and state.due <= now:
            learning.append(row)
    learning.sort(key=lambda c: (c["due"], c["id"]))
    reviews.sort(key=lambda c: (c["due"], c["id"]))
    new.sort(key=lambda c: (c["created_at"], c["id"]))
    reviewed = grades.get("review", 0)
    introduced = grades.get("new", 0)
    reviews = reviews[: max(settings.reviews_per_day - reviewed, 0)]
    new = new[: max(settings.new_per_day - introduced, 0)]
    items = []
    for card in learning + reviews + new:
        items.append(_item("recall", UUID(card["id"]), UUID(card["note_id"]),
                           titles[UUID(card["note_id"])] or "", card["front"], card["back"],
                           card["anchor_slug"], card["due"], card["state"], card["leech"], None, None, ""))
    return items


def _resurface_lane(store, settings, now, today_start) -> list[dict]:
    seen_today = sum(
        1 for row in store.resurface.values()
        if row.last_seen_at is not None and row.last_seen_at >= today_start
    )
    room = max(settings.resurface_per_day - seen_today, 0)
    if room == 0:
        return []
    delay = settings.resurface_after_days * DAY
    items = []
    for note in store.live_notes():
        row = store.resurface.get(note.id)
        buried = None if row is None else row.buried_until
        if buried is not None and buried > now:
            continue
        last_seen = None if row is None else row.last_seen_at
        touched = note.updated_at if last_seen is None else max(last_seen, note.updated_at)
        due = touched + delay
        if due > now:
            continue
        items.append(_item("resurface", note.id, note.id, note.title, "", "", "", due, None, False, None, None, ""))
    items.sort(key=lambda i: (i["due"], i["id"]))
    return items[:room]


def _unblock_lane(store, now) -> list[dict]:
    items = []
    for row in store.revisits.values():
        if row.dismissed_at is not None or (row.buried_until is not None and row.buried_until > now):
            continue
        title = store.note_title(row.idea_id)
        target_title = store.note_title(row.target_id)
        if title is None or target_title is None:
            continue
        items.append(_item("unblock", row.id, row.idea_id, title, "", "", "", row.created_at,
                           None, False, row.target_id, target_title, row.reason))
    items.sort(key=lambda i: (i["due"], i["id"]))
    return items


def _item(lane, iid, note_id, title, front, back, slug, due, card_state, leech, target_id, target_title, reason):
    return {
        "lane": lane,
        "id": str(iid),
        "note_id": str(note_id),
        "title": title,
        "front": front,
        "back": back,
        "anchor_slug": slug,
        "due": due,
        "card_state": card_state,
        "leech": leech,
        "target_id": None if target_id is None else str(target_id),
        "target_title": target_title,
        "reason": reason,
    }


def _shuffle_key(item_id: str, day: int) -> int:
    h = hashlib.sha256()
    h.update(UUID(item_id).bytes)
    h.update(day.to_bytes(8, "little", signed=True))
    return int.from_bytes(h.digest()[:8], "little")


def order_items(items: list[dict], order: str, day: int) -> None:
    if order == "lane":
        items.sort(key=lambda i: (LANE_RANK.get(i["lane"], 9), i["due"], i["id"]))
    elif order == "shuffle":
        items.sort(key=lambda i: _shuffle_key(i["id"], day))
    else:
        items.sort(key=lambda i: (i["due"], i["id"]))


def get_queue(store: KnowledgeStore, query: dict | None, now: float, utc_offset_secs: int) -> dict:
    if not math.isfinite(now):
        raise invalid("time must be finite")
    query = query or {}
    settings = get_settings(store)
    today_start = day_start(now, utc_offset_secs)
    today_end = today_start + DAY
    grades = _today_grades(store, today_start)
    recall = _recall_lane(store, settings, now, today_end, grades)
    resurface = _resurface_lane(store, settings, now, today_start)
    unblock = _unblock_lane(store, now)
    strict = None
    if settings.strict:
        overdue = sum(
            1 for item in recall
            if item["card_state"] == "review" and item["due"] < today_start
        )
        strict = {
            "due_recall": len(recall),
            "due_resurface": len(resurface),
            "due_unblock": len(unblock),
            "overdue": overdue,
            "reviewed_today": sum(grades.values()),
            "daily_target": settings.daily_target,
        }
    lanes = query.get("lanes")
    wanted = lambda lane: not lanes or lane in lanes
    items = []
    for lane, lane_items in (("recall", recall), ("resurface", resurface), ("unblock", unblock)):
        if wanted(lane):
            items.extend(lane_items)
    order_items(items, query.get("order") or "due", local_day(now, utc_offset_secs))
    return {"items": items, "strict": strict}


def get_status(store: KnowledgeStore, now: float, utc_offset_secs: int) -> dict | None:
    if not get_settings(store).strict:
        return None
    return get_queue(store, {}, now, utc_offset_secs)["strict"]


def reminder_notice(store: KnowledgeStore, now: float, utc_offset_secs: int) -> dict | None:
    settings = get_settings(store)
    minute = parse_hhmm(settings.reminder_time or "") if settings.reminder_time else None
    if minute is None or not settings.strict:
        return None
    today = local_day(now, utc_offset_secs)
    if now < day_start(now, utc_offset_secs) + minute * 60.0:
        return None
    reminded = store.get_preference(PREF_REMINDED_DAY)
    if reminded is not None:
        try:
            if int(reminded) == today:
                return None
        except ValueError:
            pass
    status = get_status(store, now, utc_offset_secs)
    if status is None:
        return None
    if status["due_recall"] == 0 or status["reviewed_today"] >= max(status["daily_target"], 1):
        return None
    cards = "1 card is" if status["due_recall"] == 1 else f"{status['due_recall']} cards are"
    return {"title": "Review", "body": f"{cards} ready when you are."}


def deliver_reminder(store: KnowledgeStore, now: float, utc_offset_secs: int) -> dict | None:
    notice = reminder_notice(store, now, utc_offset_secs)
    if notice is None:
        return None
    store.set_preference(PREF_REMINDED_DAY, str(local_day(now, utc_offset_secs)))
    return notice


def now_seconds() -> float:
    return wall_time()
