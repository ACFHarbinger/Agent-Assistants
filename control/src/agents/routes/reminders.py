"""Reminder status and CRUD, ``/ca/reminders``.

Port of Second-Mind ``commands/reminders.rs``. Writes are OVERSEER. Calendar entries
come from scheduled goals until the planner lane supplies events.

| Second-Mind command | Route | Role |
| --- | --- | --- |
| ``get_reminder_status`` | ``GET /ca/reminders/status`` | ANY |
| ``set_reminders_enabled`` | ``POST /ca/reminders/enabled`` ``{enabled}`` | OVERSEER |
| ``list_reminders`` | ``GET /ca/reminders?node_id=`` | ANY |
| ``add_reminder`` | ``POST /ca/reminders`` | OVERSEER |
| ``remove_reminder`` | ``DELETE /ca/reminders/{id}`` | OVERSEER |
| ``get_autostart`` / ``set_autostart`` | ``GET/POST /ca/reminders/autostart`` | ANY / OVERSEER |
| (background tick) | ``POST /ca/reminders/tick`` | OVERSEER |
"""

from __future__ import annotations

import time

from src.agents import events, reminders_io
from src.agents import reminders as engine
from src.agents.routes import ANY, OVERSEER, Route
from src.agents.routes import _body as b
from src.agents.store.audit import record_audit_event
from src.agents.store.jsontext import to_compact
from src.shared.errors import JobError
from src.shared.request import Request

# epoch seconds for tests; wall clock otherwise. Must stay finite.


def _now() -> float:
    return time.time()


def _load(hub):
    return reminders_io.load_state(hub.data_dir)


def _save(hub, state) -> None:
    reminders_io.save_state(hub.data_dir, state)


def _entries(hub, now: float | None = None):
    return reminders_io.scheduled_entries(hub, now=now)


def get_reminder_status(_request: Request) -> dict:
    def work(hub):
        state = _load(hub)
        now = _now()
        permission = reminders_io.notification_permission()
        probe = None
        probed = False
        if state.enabled:
            if permission == "denied":
                probe = "The system does not allow notifications from Agent Assistants"
            else:
                probe = reminders_io.check_notification_service()
            probed = True
        next_one = engine.next_upcoming(state, _entries(hub, now), now)
        return {
            "enabled": state.enabled,
            "intensity": state.intensity,
            "permission": permission,
            "last_checked_at": state.last_checked_at,
            "last_error": reminders_io.status_error(state.enabled, probe, state.last_error, probed=probed),
            "next": None if next_one is None else next_one.as_dict(),
            "autostart": state.autostart,
        }

    return b.with_hub(work)


def set_reminders_enabled(request: Request) -> dict:
    body = b.body(request)
    enabled = b.opt_bool(body, "enabled")
    if enabled is None:
        raise JobError("enabled must be a boolean")

    def work(hub):
        state = _load(hub)
        engine.set_enabled(state, enabled, _now())
        _save(hub, state)
        record_audit_event(
            hub, str(hub.data_dir), "reminders.enabled", "set",
            to_compact({"enabled": enabled}),
        )
        events.publish("reminders-changed", {"enabled": enabled})
        return {"enabled": state.enabled}

    return b.with_hub(work)


def list_reminders(request: Request) -> list[dict]:
    node_id = b.query_text(request, "node_id")
    if not node_id:
        raise JobError("node_id is required")

    def work(hub):
        return [r.as_dict() for r in engine.list_reminders(_load(hub), node_id)]

    return b.with_hub(work)


def add_reminder(request: Request) -> dict:
    body = b.body(request)
    node_id = b.text(body, "node_id")
    anchor = b.text(body, "anchor")
    offset = b.opt_int(body, "offset_min")
    if offset is None:
        raise JobError("offset_min must be a 64-bit integer")

    def work(hub):
        state = _load(hub)
        reminder_id = engine.add(state, node_id, anchor, offset)
        _save(hub, state)
        record_audit_event(
            hub, str(hub.data_dir), f"reminders.{reminder_id}", "add",
            to_compact({"node_id": node_id, "anchor": anchor, "offset_min": offset}),
        )
        events.publish("reminders-changed", {"id": reminder_id})
        return {"id": reminder_id}

    return b.with_hub(work)


def remove_reminder(request: Request) -> dict:
    reminder_id = request.args[0]

    def work(hub):
        state = _load(hub)
        engine.remove(state, reminder_id)
        _save(hub, state)
        record_audit_event(
            hub, str(hub.data_dir), f"reminders.{reminder_id}", "remove", "{}"
        )
        events.publish("reminders-changed", {"id": reminder_id, "removed": True})
        return {"ok": True}

    return b.with_hub(work)


def get_autostart(_request: Request) -> dict:
    def work(hub):
        state = _load(hub)
        registered = reminders_io.is_autostart_registered(hub.data_dir)
        return {"enabled": state.autostart, "applied": registered}

    return b.with_hub(work)


def set_autostart(request: Request) -> dict:
    body = b.body(request)
    enabled = b.opt_bool(body, "enabled")
    if enabled is None:
        raise JobError("enabled must be a boolean")

    def work(hub):
        state = _load(hub)
        state.autostart = enabled
        applied = reminders_io.apply_autostart(enabled, hub.data_dir)
        _save(hub, state)
        record_audit_event(
            hub, str(hub.data_dir), "reminders.autostart", "set",
            to_compact({"enabled": enabled, "applied": applied}),
        )
        events.publish("reminders-changed", {"autostart": enabled, "applied": applied})
        return {"enabled": enabled, "applied": applied}

    return b.with_hub(work)


def set_intensity(request: Request) -> dict:
    body = b.body(request)
    intensity = b.text(body, "intensity")
    if intensity not in engine.INTENSITIES:
        raise JobError("intensity must be low, normal or high")

    def work(hub):
        state = _load(hub)
        state.intensity = intensity
        _save(hub, state)
        record_audit_event(
            hub, str(hub.data_dir), "reminders.intensity", "set",
            to_compact({"intensity": intensity}),
        )
        events.publish("reminders-changed", {"intensity": intensity})
        return {"intensity": intensity}

    return b.with_hub(work)


def tick_reminders(request: Request) -> dict:
    body = b.body(request)
    when = b.number_arg(body, "now", optional=True)
    if when is None:
        when = _now()

    def work(hub):
        state = _load(hub)
        notices: list[dict] = []
        last_error: str | None = None
        shown = 0

        def show(notice):
            reminders_io.show_desktop(notice, require_service=True)
            notices.append(notice.as_dict())

        if state.enabled:
            try:
                probe = reminders_io.check_notification_service()
                if probe is not None:
                    last_error = probe
                else:
                    shown = engine.deliver(state, _entries(hub, when), when, show)
                    try:
                        from src.agents.planner.store import open_store
                        from src.agents.review import queue as review_queue

                        rev_store = open_store()
                        offset = review_queue.local_offset_secs(when)
                        rev_notice = review_queue.reminder_notice(rev_store, when, offset)
                        if rev_notice is not None:
                            notice = engine.Notice(
                                title=str(rev_notice["title"]),
                                body=str(rev_notice["body"]),
                            )
                            reminders_io.show_desktop(notice, require_service=True)
                            review_queue.deliver_reminder(rev_store, when, offset)
                            notices.append(notice.as_dict())
                            shown += 1
                    except Exception:  # noqa: BLE001 — optional review reminder
                        pass
            except Exception as exc:  # noqa: BLE001 — leave failed reminders pending
                last_error = str(exc) or type(exc).__name__
        state.last_checked_at = when
        state.last_error = last_error
        _save(hub, state)
        events.publish("reminders-changed", {"shown": shown, "last_error": last_error})
        return {"shown": shown, "notices": notices}

    return b.with_hub(work)


ROUTES = (
    Route("GET", "/ca/reminders/status", ANY, get_reminder_status),
    Route("POST", "/ca/reminders/enabled", OVERSEER, set_reminders_enabled),
    Route("POST", "/ca/reminders/intensity", OVERSEER, set_intensity),
    Route("GET", "/ca/reminders", ANY, list_reminders),
    Route("POST", "/ca/reminders", OVERSEER, add_reminder),
    Route("DELETE", "/ca/reminders/{id}", OVERSEER, remove_reminder),
    Route("GET", "/ca/reminders/autostart", ANY, get_autostart),
    Route("POST", "/ca/reminders/autostart", OVERSEER, set_autostart),
    Route("POST", "/ca/reminders/tick", OVERSEER, tick_reminders),
)
