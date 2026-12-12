"""FSRS-5 scheduling, local and offline. Port of ``review/fsrs.rs``."""

from __future__ import annotations

import math
from dataclasses import dataclass
from enum import Enum

DEFAULT_WEIGHTS: tuple[float, ...] = (
    0.40255, 1.18385, 3.173, 15.69105, 7.1949, 0.5345, 1.4604, 0.0046, 1.54575,
    0.1192, 1.01925, 1.9395, 0.11, 0.29605, 2.2698, 0.2315, 2.9898, 0.51655, 0.6621,
)

DECAY = -0.5
FACTOR = 19.0 / 81.0
DAY = 86_400.0
AGAIN_DELAY_SECS = 10.0 * 60.0
MAX_INTERVAL_DAYS = 36_500.0
MIN_STABILITY = 0.01


class CardState(Enum):
    NEW = "new"
    LEARNING = "learning"
    REVIEW = "review"
    RELEARNING = "relearning"

    @classmethod
    def parse(cls, value: str) -> CardState:
        for state in cls:
            if state.value == value:
                return state
        return cls.NEW


class Rating(Enum):
    AGAIN = 1
    HARD = 2
    GOOD = 3
    EASY = 4

    @classmethod
    def from_int(cls, value: int) -> Rating | None:
        try:
            return cls(value)
        except ValueError:
            return None

    def grade(self) -> float:
        return float(self.value)


RATINGS = (Rating.AGAIN, Rating.HARD, Rating.GOOD, Rating.EASY)


@dataclass
class Memory:
    state: CardState
    stability: float
    difficulty: float
    last_review: float | None

    @classmethod
    def new_card(cls) -> Memory:
        return cls(CardState.NEW, 0.0, 0.0, None)


@dataclass
class Outcome:
    rating: Rating
    memory: Memory
    due: float
    interval_days: float
    lapse: bool


def retrievability(elapsed_days: float, stability: float) -> float:
    if stability <= 0.0:
        return 0.0
    return (1.0 + FACTOR * max(elapsed_days, 0.0) / stability) ** DECAY


@dataclass
class Scheduler:
    weights: tuple[float, ...] = DEFAULT_WEIGHTS
    desired_retention: float = 0.9

    def w(self, index: int) -> float:
        return self.weights[index]

    def initial_stability(self, rating: Rating) -> float:
        return max(self.w(rating.value - 1), MIN_STABILITY)

    def initial_difficulty(self, rating: Rating) -> float:
        return min(max(self.raw_initial_difficulty(rating), 1.0), 10.0)

    def raw_initial_difficulty(self, rating: Rating) -> float:
        return self.w(4) - math.exp(self.w(5) * (rating.grade() - 1.0)) + 1.0

    def next_difficulty(self, difficulty: float, rating: Rating) -> float:
        delta = -self.w(6) * (rating.grade() - 3.0)
        damped = difficulty + delta * (10.0 - difficulty) / 9.0
        reverted = self.w(7) * self.raw_initial_difficulty(Rating.EASY) + (1.0 - self.w(7)) * damped
        return min(max(reverted, 1.0), 10.0)

    def recall_stability(self, d: float, s: float, r: float, rating: Rating) -> float:
        hard = self.w(15) if rating is Rating.HARD else 1.0
        easy = self.w(16) if rating is Rating.EASY else 1.0
        return s * (
            1.0
            + math.exp(self.w(8))
            * (11.0 - d)
            * s ** (-self.w(9))
            * (math.exp((1.0 - r) * self.w(10)) - 1.0)
            * hard
            * easy
        )

    def forget_stability(self, d: float, s: float, r: float) -> float:
        long_term = (
            self.w(11)
            * d ** (-self.w(12))
            * ((s + 1.0) ** self.w(13) - 1.0)
            * math.exp((1.0 - r) * self.w(14))
        )
        short_term_cap = s / math.exp(self.w(17) * self.w(18))
        return min(long_term, short_term_cap)

    def short_term_stability(self, s: float, rating: Rating) -> float:
        return s * math.exp(self.w(17) * (rating.grade() - 3.0 + self.w(18)))

    def interval_days(self, stability: float) -> float:
        raw = stability / FACTOR * (self.desired_retention ** (1.0 / DECAY) - 1.0)
        return min(max(round(raw), 1.0), MAX_INTERVAL_DAYS)

    def preview(self, memory: Memory, now: float) -> list[Outcome]:
        out = [self.next_memory(memory, now, rating) for rating in RATINGS]
        hard, good, easy = 1, 2, 3
        if out[hard].interval_days > 0.0 and out[good].interval_days > 0.0:
            out[hard].interval_days = min(out[hard].interval_days, out[good].interval_days)
            out[good].interval_days = max(out[good].interval_days, out[hard].interval_days + 1.0)
            out[easy].interval_days = max(out[easy].interval_days, out[good].interval_days + 1.0)
            for index in (hard, good, easy):
                out[index].due = now + out[index].interval_days * DAY
        return out

    def grade(self, memory: Memory, now: float, rating: Rating) -> Outcome:
        return self.preview(memory, now)[rating.value - 1]

    def next_memory(self, memory: Memory, now: float, rating: Rating) -> Outcome:
        if memory.state is CardState.NEW or memory.last_review is None:
            stability = self.initial_stability(rating)
            difficulty = self.initial_difficulty(rating)
            lapse = False
        else:
            elapsed = max((now - memory.last_review) / DAY, 0.0)
            s = max(memory.stability, MIN_STABILITY)
            d = min(max(memory.difficulty, 1.0), 10.0)
            next_d = self.next_difficulty(d, rating)
            if elapsed < 1.0:
                lapse = rating is Rating.AGAIN and memory.state is CardState.REVIEW
                stability, difficulty = self.short_term_stability(s, rating), next_d
            else:
                r = retrievability(elapsed, s)
                if rating is Rating.AGAIN:
                    stability = self.forget_stability(d, s, r)
                    difficulty = next_d
                    lapse = memory.state is CardState.REVIEW
                else:
                    stability = self.recall_stability(d, s, r, rating)
                    difficulty = next_d
                    lapse = False
        stability = min(max(stability, MIN_STABILITY), MAX_INTERVAL_DAYS)
        if rating is Rating.AGAIN:
            state = (
                CardState.LEARNING
                if memory.state in (CardState.NEW, CardState.LEARNING)
                else CardState.RELEARNING
            )
            interval_days, due = 0.0, now + AGAIN_DELAY_SECS
        else:
            days = self.interval_days(stability)
            state, interval_days, due = CardState.REVIEW, days, now + days * DAY
        return Outcome(
            rating=rating,
            memory=Memory(state, stability, difficulty, now),
            due=due,
            interval_days=interval_days,
            lapse=lapse,
        )
