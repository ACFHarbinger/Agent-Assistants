"""Desktop notification, state persistence, and scheduled-goal calendar entries for reminders."""

from __future__ import annotations

import json
import shutil
from pathlib import Path

from src.agents.reminders import (
    FILE_NAME,
    INTENSITIES,
    CalendarEntry,
    Notice,
    Reminder,
    State,
    _finite,
)
from src.agents.store.hub import Hub
from src.agents.store.journal import io_error
from src.agents.store.jsontext import to_compact


def notification_permission() -> str:
    """``granted``, ``denied``, or ``unknown``. notify-send is the Linux stand-in for zbus."""
    if shutil.which("notify-send"):
        return "granted"
    return "unknown"


def show_desktop(notice: Notice) -> None:
    """Show one notice through notify-send. Failures are ignored so a missing
    notification service cannot block delivery records."""
    import subprocess

    path = shutil.which("notify-send")
    if not path:
        return
    try:
        subprocess.run(
            [path, "--", notice.title, notice.body],
            check=False,
            timeout=5,
            capture_output=True,
            stdin=subprocess.DEVNULL,
        )
    except (OSError, subprocess.TimeoutExpired):
        return


def status_error(enabled: bool, probe: str | None, last_error: str | None) -> str | None:
    if not enabled:
        return None
    if probe:
        return probe
    return last_error


def state_path(data_dir: Path) -> Path:
    return Path(data_dir) / FILE_NAME


def load_state(data_dir: Path) -> State:
    path = state_path(data_dir)
    if not path.is_file():
        return State()
    try:
        raw = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return State()
    if not isinstance(raw, dict):
        return State()
    intensity = raw.get("intensity")
    if intensity not in INTENSITIES:
        intensity = "normal"
    items = []
    for row in raw.get("items") or []:
        if not isinstance(row, dict):
            continue
        try:
            items.append(
                Reminder(
                    id=str(row["id"]),
                    node_id=str(row["node_id"]),
                    anchor=str(row["anchor"]),
                    offset_min=int(row["offset_min"]),
                )
            )
        except (KeyError, TypeError, ValueError):
            continue
    deliveries: set[tuple[str, str]] = set()
    for row in raw.get("deliveries") or []:
        if isinstance(row, (list, tuple)) and len(row) >= 2:
            deliveries.add((str(row[0]), str(row[1])))
    since = raw.get("active_since")
    if isinstance(since, (int, float)) and _finite(float(since)):
        active = float(since)
    else:
        active = None
    checked = raw.get("last_checked_at")
    last_checked = float(checked) if isinstance(checked, (int, float)) and _finite(float(checked)) else None
    error = raw.get("last_error")
    return State(
        enabled=bool(raw.get("enabled")),
        intensity=str(intensity),
        active_since=active,
        items=items,
        deliveries=deliveries,
        autostart=bool(raw.get("autostart")),
        last_checked_at=last_checked,
        last_error=error if isinstance(error, str) else None,
    )


def save_state(data_dir: Path, state: State) -> None:
    payload = {
        "enabled": state.enabled,
        "intensity": state.intensity,
        "active_since": state.active_since,
        "items": [r.as_dict() for r in state.items],
        "deliveries": sorted([list(d) for d in state.deliveries]),
        "autostart": state.autostart,
        "last_checked_at": state.last_checked_at,
        "last_error": state.last_error,
    }
    path = state_path(data_dir)
    try:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(to_compact(payload) + "\n", encoding="utf-8")
    except OSError as exc:
        raise io_error(exc) from exc


def scheduled_entries(hub: Hub) -> list[CalendarEntry]:
    """Default calendar source: scheduled goals. Planner events are a later lane."""
    from src.agents.store import schedule as store
    from src.agents.store.clock import parse_rfc3339
    from src.agents.store.errors import StoreError as Err

    out: list[CalendarEntry] = []
    try:
        tasks = store.list_scheduled_tasks(hub)
    except Exception:  # noqa: BLE001 — a missing table must not break reminders
        return out
    for task in tasks:
        node_id = str(task.get("id") or "")
        title = str(task.get("name") or "")
        status = str(task.get("status") or "")
        tz = "UTC"
        fire = task.get("next_fire_at") or task.get("fire_at")
        if isinstance(fire, str) and fire:
            try:
                starts = parse_rfc3339(fire) / 1_000_000_000
                out.append(
                    CalendarEntry(
                        node_id=node_id,
                        title=title,
                        kind="block",
                        starts_at=starts,
                        tz=tz,
                        occurrence_key=f"fire:{fire}",
                        status=status,
                    )
                )
            except (Err, ValueError, TypeError):
                pass
        deadline = task.get("deadline")
        if isinstance(deadline, str) and deadline:
            try:
                due = parse_rfc3339(deadline) / 1_000_000_000
                out.append(
                    CalendarEntry(
                        node_id=node_id,
                        title=title,
                        kind="deadline",
                        starts_at=due,
                        tz=tz,
                        occurrence_key=f"due:{deadline}",
                        status=status,
                    )
                )
            except (Err, ValueError, TypeError):
                pass
    return out
