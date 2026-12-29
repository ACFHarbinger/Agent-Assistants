"""Weekly report assembled from the live dashboard telemetry store and ledger.

Numbers come only from those functions. An empty data directory stays at zero.
The ledger is not a Steamworks report and telemetry is local JSONL.
"""

from __future__ import annotations

import math

from src.dashboard.overseer.economy import summary
from src.dashboard.overseer.stats import current_report

_DISCLAIMER = (
    "The ledger is local and is not a Steamworks report. "
    "Telemetry is local JSONL. Nothing here is invented revenue."
)


def _rate(value: object) -> float | None:
    """Return a finite win rate, or None when the field is missing or unusable."""
    if value is None or value == "" or value is False:
        return None
    try:
        number = float(value)
    except (TypeError, ValueError):
        return None
    if not math.isfinite(number):
        return None
    return number


def _rate_text(value: float | None) -> str:
    if value is None:
        return "none"
    return f"{value:.4f}"


def _count(value: object) -> int:
    """Coerce a telemetry or ledger count. Empty stays 0; garbage does not raise."""
    if value is None or value == "" or value is False:
        return 0
    try:
        if isinstance(value, float) and not math.isfinite(value):
            return 0
        return int(value)
    except (TypeError, ValueError, OverflowError):
        if isinstance(value, str):
            try:
                parsed = float(value.strip())
            except ValueError:
                return 0
            if math.isfinite(parsed):
                try:
                    return int(parsed)
                except (ValueError, OverflowError):
                    return 0
        return 0


def weekly_report() -> dict:
    telemetry = current_report()
    ledger = summary()
    rows = ledger.get("entries")
    entry_count = len(rows) if isinstance(rows, list) else 0
    view = {
        "runs": _count(telemetry.get("runs")),
        "wins": _count(telemetry.get("wins")),
        "losses": _count(telemetry.get("losses")),
        "win_rate": _rate(telemetry.get("win_rate")),
        "events": _count(telemetry.get("events")),
        "source": str(telemetry.get("source") or "none"),
    }
    money = {
        "gross_cents": _count(ledger.get("gross_cents")),
        "cost_cents": _count(ledger.get("cost_cents")),
        "net_cents": _count(ledger.get("net_cents")),
        "entries": entry_count,
    }
    markdown = "\n".join(
        [
            "## Telemetry",
            "",
            f"- runs: {view['runs']}",
            f"- wins: {view['wins']}",
            f"- losses: {view['losses']}",
            f"- win_rate: {_rate_text(view['win_rate'])}",
            f"- events: {view['events']}",
            f"- source: {view['source']}",
            "",
            "## Ledger",
            "",
            f"- gross_cents: {money['gross_cents']}",
            f"- cost_cents: {money['cost_cents']}",
            f"- net_cents: {money['net_cents']}",
            f"- entries: {money['entries']}",
            "",
        ]
    )
    return {
        "telemetry": view,
        "ledger": money,
        "markdown": markdown,
        "disclaimer": _DISCLAIMER,
    }
