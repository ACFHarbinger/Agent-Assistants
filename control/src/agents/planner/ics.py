"""Local ICS import and export for planner calendar events.

Port of Second-Mind ``fs::ics``. Paths stay under the CA data root. Unsupported
recurrence forms are reported and skipped; they are never rewritten into a
different rule.
"""

from __future__ import annotations

import math
import os
from dataclasses import dataclass, field
from datetime import UTC, datetime, timedelta
from pathlib import Path
from uuid import UUID
from zoneinfo import ZoneInfo, ZoneInfoNotFoundError

from src.agents.paths import data_root
from src.agents.planner import calendar as cal
from src.agents.planner.calendar import Schedule
from src.agents.planner.errors import invalid
from src.agents.planner.store import KnowledgeStore

MAX_BYTES = 10 * 1024 * 1024
MAX_GROUPS = 10_000
MAX_NESTING = 16
PRODID = "-//Agent Assistants//Calendar Export//EN"


@dataclass
class Notice:
    uid: str | None
    message: str

    def as_dict(self) -> dict:
        return {"uid": self.uid, "message": self.message}


@dataclass
class ImportReport:
    created: list[UUID] = field(default_factory=list)
    skipped: int = 0
    notices: list[Notice] = field(default_factory=list)

    def as_dict(self) -> dict:
        return {
            "created": [str(item) for item in self.created],
            "skipped": self.skipped,
            "notices": [note.as_dict() for note in self.notices],
        }


@dataclass
class ExportReport:
    events: int = 0
    notices: list[Notice] = field(default_factory=list)

    def as_dict(self) -> dict:
        return {"events": self.events, "notices": [note.as_dict() for note in self.notices]}


@dataclass
class _Property:
    name: str
    parameters: dict[str, str]
    value: str


@dataclass
class _Date:
    seconds: float
    all_day: bool
    timezone: str


@dataclass
class _Exception:
    key: str
    kind: str
    start: float | None
    end: float | None


@dataclass
class _Event:
    uid: str
    title: str
    schedule: Schedule
    rule: str | None
    exceptions: list[_Exception]


def checked_ics_path(raw: str, *, must_exist: bool) -> Path:
    """Resolve ``raw`` under the CA data root and refuse ``..`` or symlink escape."""
    if not isinstance(raw, str) or not raw.strip() or "\0" in raw:
        raise invalid("path is empty")
    root = data_root()
    try:
        root_resolved = root.resolve()
    except OSError as exc:
        raise invalid(f"data root is unavailable: {exc}") from exc
    candidate = Path(raw)
    if not candidate.is_absolute():
        candidate = root / candidate
    try:
        resolved = candidate.resolve(strict=False)
    except OSError as exc:
        raise invalid(f"path `{raw}` cannot be resolved") from exc
    if not _is_under(resolved, root_resolved):
        raise invalid("path escapes the data root")
    if must_exist and not resolved.is_file():
        raise invalid(f"ICS file `{raw}` was not found")
    return resolved


def _is_under(path: Path, root: Path) -> bool:
    try:
        path.relative_to(root)
        return True
    except ValueError:
        return False


def import_file(store: KnowledgeStore, path: str, timezone_name: str, now: float) -> ImportReport:
    target = checked_ics_path(path, must_exist=True)
    try:
        size = target.stat().st_size
    except OSError as exc:
        raise invalid(f"ICS file cannot be read: {exc}") from exc
    if size > MAX_BYTES:
        raise invalid("ICS exceeds the 10 MiB limit")
    try:
        text = target.read_text(encoding="utf-8")
    except (OSError, UnicodeDecodeError) as exc:
        raise invalid(f"ICS file cannot be read: {exc}") from exc
    return import_text(store, text, timezone_name, now)


def import_text(store: KnowledgeStore, text: str, timezone_name: str, now: float) -> ImportReport:
    if len(text.encode("utf-8")) > MAX_BYTES:
        raise invalid("ICS exceeds the 10 MiB limit")
    if not _finite(now):
        raise invalid("import time must be finite")
    _zone(timezone_name, "unknown import timezone")
    events, report = _parse_calendar(text, timezone_name)
    probe = KnowledgeStore()
    for event in events:
        try:
            probe_id = _insert(probe, event, now)
            cal.delete_event(probe, probe_id)
        except Exception as exc:  # noqa: BLE001 — skip the group, keep the rest
            report.skipped += 1
            report.notices.append(Notice(event.uid, str(exc)))
            continue
        try:
            report.created.append(_insert(store, event, now))
        except Exception as exc:  # noqa: BLE001
            report.skipped += 1
            report.notices.append(Notice(event.uid, str(exc)))
    return report


def export_text(store: KnowledgeStore) -> tuple[str, ExportReport]:
    return _render_calendar(cal.export_records(store))


def export_file(store: KnowledgeStore, path: str) -> ExportReport:
    text, report = export_text(store)
    target = checked_ics_path(path, must_exist=False)
    flags = os.O_WRONLY | os.O_CREAT | os.O_EXCL
    nofollow = getattr(os, "O_NOFOLLOW", 0)
    if nofollow:
        flags |= nofollow
    try:
        fd = os.open(target, flags, 0o644)
    except FileExistsError as exc:
        raise invalid("export path already exists") from exc
    except OSError as exc:
        raise invalid(f"export path cannot be written: {exc}") from exc
    try:
        with os.fdopen(fd, "w", encoding="utf-8", newline="") as handle:
            handle.write(text)
            handle.flush()
            os.fsync(handle.fileno())
    except OSError as exc:
        raise invalid(f"export path cannot be written: {exc}") from exc
    return report


def _insert(store: KnowledgeStore, event: _Event, now: float) -> UUID:
    event_id = cal.create_event(store, event.title, event.schedule, now)
    try:
        if event.rule is not None:
            recurrence = cal.set_recurrence(store, event_id, event.rule, "schedule")
            for exception in event.exceptions:
                cal.set_exception(
                    store,
                    recurrence,
                    exception.key,
                    exception.kind,
                    exception.start,
                    exception.end,
                )
        return event_id
    except Exception:
        try:
            cal.delete_event(store, event_id)
        except Exception as cleanup:
            raise invalid(
                f"ICS event {event_id} needs cleanup after import failed: {cleanup}"
            ) from cleanup
        raise


def _parse_calendar(text: str, timezone_name: str) -> tuple[list[_Event], ImportReport]:
    lines: list[str] = []
    for raw in text.lstrip("\ufeff").splitlines():
        line = raw.rstrip("\r")
        if line.startswith((" ", "\t")):
            if not lines:
                raise invalid("folded line without a preceding property")
            lines[-1] += line[1:]
        elif line:
            lines.append(line)
    stack: list[str] = []
    groups: dict[str, list[list[_Property]]] = {}
    current: list[_Property] = []
    report = ImportReport()
    calendars = 0
    version = False
    for line in lines:
        prop = _property(line)
        if prop.name == "BEGIN":
            name = prop.value.upper()
            if not stack:
                if name != "VCALENDAR" or calendars != 0:
                    raise invalid("expected one VCALENDAR")
                calendars += 1
            elif len(stack) == 1 and name == "VEVENT":
                current = []
            else:
                report.notices.append(
                    Notice(
                        None,
                        f"unsupported component {name} ignored; timezone definitions use the installed IANA database",
                    )
                )
                if len(stack) == 1:
                    report.skipped += 1
            if len(stack) >= MAX_NESTING:
                raise invalid("ICS nesting exceeds limit")
            stack.append(name)
        elif prop.name == "END":
            name = prop.value.upper()
            if not stack or stack.pop() != name:
                raise invalid("mismatched ICS component end")
            if name == "VEVENT" and len(stack) == 1:
                uid_prop = _one(current, "UID")
                if uid_prop is None or not uid_prop.value:
                    report.skipped += 1
                    report.notices.append(Notice(None, "event has no unique UID"))
                else:
                    groups.setdefault(uid_prop.value, []).append(current)
                    current = []
                if len(groups) > MAX_GROUPS:
                    raise invalid("ICS exceeds 10000 event groups")
        elif len(stack) == 2 and stack[1] == "VEVENT":
            current.append(prop)
        elif len(stack) == 1:
            if prop.name == "VERSION" and prop.value == "2.0":
                version = True
            elif prop.name == "PRODID" or (
                prop.name == "CALSCALE" and prop.value.upper() == "GREGORIAN"
            ):
                pass
            elif prop.name == "CALSCALE":
                raise invalid("non-Gregorian calendars are unsupported")
            elif prop.name == "METHOD" and prop.value.upper() == "PUBLISH":
                pass
            elif prop.name == "METHOD":
                raise invalid("scheduling messages are unsupported; import a calendar export")
            else:
                report.notices.append(Notice(None, f"calendar property {prop.name} ignored"))
        elif not stack:
            raise invalid("property outside VCALENDAR")
    if stack or calendars != 1 or not version:
        raise invalid("incomplete ICS calendar or VERSION is not 2.0")
    events: list[_Event] = []
    for uid, group in groups.items():
        try:
            events.append(_event(uid, group, timezone_name, report.notices))
        except Exception as exc:  # noqa: BLE001 — skip the group
            report.skipped += 1
            report.notices.append(Notice(uid, str(exc)))
    return events, report


def _property(line: str) -> _Property:
    quoted = False
    colon = None
    for index, char in enumerate(line):
        if char == '"':
            quoted = not quoted
        elif char == ":" and not quoted:
            colon = index
            break
    if colon is None:
        raise invalid("ICS property has no value separator")
    parts = line[:colon].split(";")
    name = parts[0].upper()
    parameters: dict[str, str] = {}
    for part in parts[1:]:
        if "=" not in part:
            raise invalid("malformed ICS parameter")
        key, value = part.split("=", 1)
        key = key.upper()
        if key in parameters:
            raise invalid("duplicate ICS parameter")
        parameters[key] = value.strip('"')
    return _Property(name, parameters, line[colon + 1 :])


def _one(properties: list[_Property], name: str) -> _Property | None:
    matching = [prop for prop in properties if prop.name == name]
    if len(matching) > 1:
        raise invalid(f"multiple {name} properties are unsupported")
    return matching[0] if matching else None


def _required(properties: list[_Property], name: str) -> _Property:
    found = _one(properties, name)
    if found is None:
        raise invalid(f"missing {name}")
    return found


_STORED = {
    "UID",
    "DTSTART",
    "DTEND",
    "SUMMARY",
    "RRULE",
    "EXDATE",
    "RECURRENCE-ID",
    "STATUS",
    "DTSTAMP",
    "CREATED",
    "LAST-MODIFIED",
    "SEQUENCE",
}


def _event(
    uid: str, group: list[list[_Property]], timezone_name: str, notices: list[Notice]
) -> _Event:
    masters: list[list[_Property]] = []
    for component in group:
        if _one(component, "RECURRENCE-ID") is None:
            masters.append(component)
        for prop in component:
            if prop.name in ("RDATE", "EXRULE", "DURATION"):
                raise invalid(f"{prop.name} is not supported; event group skipped")
            if prop.name not in _STORED:
                notices.append(Notice(uid, f"{prop.name} is not stored"))
    if len(masters) != 1:
        raise invalid("expected exactly one master event per UID")
    master = masters[0]
    status = _one(master, "STATUS")
    if status is not None and status.value.upper() == "CANCELLED":
        raise invalid("cancelled master event skipped")
    summary = _one(master, "SUMMARY")
    title = "Untitled event" if summary is None else _unescape(summary.value)
    schedule = _schedule(master, timezone_name)
    rule_prop = _one(master, "RRULE")
    rule = None if rule_prop is None else rule_prop.value.upper()
    exceptions: list[_Exception] = []
    keys: set[str] = set()
    for exdate in (prop for prop in master if prop.name == "EXDATE"):
        for value in exdate.value.split(","):
            piece = _Property(exdate.name, dict(exdate.parameters), value)
            date = _date(piece, schedule.tz)
            if date.all_day != schedule.all_day:
                raise invalid("EXDATE value type differs from DTSTART")
            key = _occurrence_key(date.seconds, schedule)
            if key not in keys:
                keys.add(key)
                exceptions.append(_Exception(key, "cancelled", None, None))
    for component in group:
        rid = _one(component, "RECURRENCE-ID")
        if rid is None:
            continue
        if "RANGE" in rid.parameters:
            raise invalid("RECURRENCE-ID RANGE (this and following) is unsupported")
        if _one(component, "RRULE") is not None or any(prop.name == "EXDATE" for prop in component):
            raise invalid("recurrence rules on overrides are unsupported")
        summary = _one(component, "SUMMARY")
        if summary is not None and _unescape(summary.value) != title:
            raise invalid("per-occurrence title changes are unsupported")
        date = _date(rid, schedule.tz)
        if date.all_day != schedule.all_day:
            raise invalid("RECURRENCE-ID value type differs from DTSTART")
        key = _occurrence_key(date.seconds, schedule)
        if key in keys:
            raise invalid("duplicate or conflicting occurrence exception")
        keys.add(key)
        status = _one(component, "STATUS")
        cancelled = status is not None and status.value.upper() == "CANCELLED"
        moved = None if cancelled else _schedule(component, schedule.tz)
        if moved is not None and moved.all_day != schedule.all_day:
            raise invalid("override changes all-day value type")
        exceptions.append(
            _Exception(
                key,
                "cancelled" if cancelled else "moved",
                None if moved is None else moved.starts_at,
                None if moved is None else moved.ends_at,
            )
        )
    if exceptions and rule is None:
        raise invalid("exceptions require a supported RRULE")
    return _Event(uid, title, schedule, rule, exceptions)


def _date(prop: _Property, fallback: str) -> _Date:
    for name in prop.parameters:
        if name not in ("TZID", "VALUE"):
            raise invalid(f"unsupported {prop.name} parameter {name}")
    value_type = prop.parameters.get("VALUE")
    all_day = value_type is not None and value_type.upper() == "DATE"
    if value_type is not None and value_type.upper() not in ("DATE", "DATE-TIME"):
        raise invalid("unsupported date value type")
    utc = prop.value.endswith("Z")
    if (all_day or utc) and "TZID" in prop.parameters:
        raise invalid("TZID is invalid for DATE or UTC values")
    timezone_name = "UTC" if utc else prop.parameters.get("TZID", fallback)
    zone = _zone(timezone_name, f"unsupported timezone {timezone_name}")
    raw = prop.value[:-1] if utc else prop.value
    try:
        if all_day:
            local = datetime.strptime(raw, "%Y%m%d")
        else:
            local = datetime.strptime(raw, "%Y%m%dT%H%M%S")
    except ValueError as exc:
        raise invalid(f"invalid {prop.name} date") from exc
    instant = _single_local(zone, local)
    return _Date(instant.timestamp(), all_day, timezone_name)


def _schedule(component: list[_Property], fallback: str) -> Schedule:
    start = _date(_required(component, "DTSTART"), fallback)
    end_prop = _one(component, "DTEND")
    end = None if end_prop is None else _date(end_prop, fallback)
    if end is not None and (end.all_day != start.all_day or end.seconds <= start.seconds):
        raise invalid("DTEND must have DTSTART's value type and follow it")
    ends_at = None if end is None else end.seconds
    if ends_at is None and start.all_day:
        zone = _zone(start.timezone, "invalid timezone")
        local = datetime.fromtimestamp(start.seconds, zone).replace(tzinfo=None) + timedelta(days=1)
        ends_at = _single_local(zone, local).timestamp()
    return Schedule(start.seconds, ends_at, None, start.all_day, start.timezone)


def _occurrence_key(seconds: float, schedule: Schedule) -> str:
    zone = _zone(schedule.tz, "invalid timezone")
    local = datetime.fromtimestamp(seconds, zone)
    return local.strftime("%Y-%m-%d" if schedule.all_day else "%Y-%m-%dT%H:%M:%S")


def _unescape(text: str) -> str:
    result: list[str] = []
    chars = iter(text)
    for char in chars:
        if char != "\\":
            result.append(char)
            continue
        nxt = next(chars, None)
        if nxt in ("n", "N"):
            result.append("\n")
        elif nxt in (",", ";", "\\"):
            result.append(nxt)
        else:
            raise invalid("invalid ICS text escape")
    return "".join(result)


def _render_calendar(records: list[dict]) -> tuple[str, ExportReport]:
    lines = [
        "BEGIN:VCALENDAR",
        "VERSION:2.0",
        f"PRODID:{PRODID}",
        "CALSCALE:GREGORIAN",
    ]
    report = ExportReport()
    for record in records:
        uid = f"{record['id']}@agent-assistants"
        repeats = record["repeats"]
        if len(repeats) > 1 or any(item["mode"] == "completion" for item in repeats):
            report.notices.append(
                Notice(
                    uid,
                    "multiple or completion-based recurrence cannot be represented; item skipped",
                )
            )
            continue
        schedule: Schedule = record["schedule"]
        start = schedule.starts_at if schedule.starts_at is not None else schedule.due_at
        if start is None:
            continue
        event: list[str] = []
        _base(event, uid, record["title"])
        event.append(_date_property("DTSTART", start, schedule))
        if schedule.ends_at is not None:
            event.append(_date_property("DTEND", schedule.ends_at, schedule))
        if repeats:
            rrule = repeats[0]["rrule"]
            if "\r" in rrule or "\n" in rrule:
                raise invalid("invalid stored RRULE")
            event.append(f"RRULE:{rrule}")
        event.append("END:VEVENT")
        if repeats:
            for exception in repeats[0]["exceptions"]:
                _base(event, uid, record["title"])
                event.append(_key_property("RECURRENCE-ID", exception["occurrence_key"], schedule))
                if exception["kind"] in ("cancelled", "skipped"):
                    event.append(_key_property("DTSTART", exception["occurrence_key"], schedule))
                    event.append("STATUS:CANCELLED")
                elif exception["kind"] == "moved":
                    moved = exception["starts_at"]
                    if moved is None:
                        raise invalid("stored moved exception has no start")
                    event.append(_date_property("DTSTART", moved, schedule))
                    end = exception["ends_at"]
                    if end is None and schedule.ends_at is not None:
                        end = moved + (schedule.ends_at - start)
                    if end is not None:
                        event.append(_date_property("DTEND", end, schedule))
                event.append("END:VEVENT")
        if record["node_type"] != "event":
            report.notices.append(
                Notice(
                    uid,
                    "work item exported as calendar event; task status, project links and a separate deadline are not included",
                )
            )
        if schedule.tz != "UTC" and not schedule.all_day:
            report.notices.append(
                Notice(
                    uid,
                    f"TZID={schedule.tz} requires the recipient's IANA timezone database; custom VTIMEZONE definitions are not emitted",
                )
            )
        lines.extend(event)
        report.events += 1
    lines.append("END:VCALENDAR")
    return "".join(_fold(line) for line in lines), report


def _base(lines: list[str], uid: str, title: str) -> None:
    stamp = datetime.now(UTC).strftime("%Y%m%dT%H%M%SZ")
    lines.extend(
        [
            "BEGIN:VEVENT",
            f"UID:{uid}",
            f"DTSTAMP:{stamp}",
            f"SUMMARY:{_escape(title)}",
        ]
    )


def _date_property(name: str, seconds: float, schedule: Schedule) -> str:
    if not _finite(seconds) or seconds != int(seconds):
        raise invalid("ICS requires whole-second finite timestamps")
    instant = datetime.fromtimestamp(int(seconds), UTC)
    zone = _zone(schedule.tz, "unsupported stored timezone")
    if schedule.all_day:
        return f"{name};VALUE=DATE:{instant.astimezone(zone).strftime('%Y%m%d')}"
    if schedule.tz == "UTC":
        return f"{name}:{instant.strftime('%Y%m%dT%H%M%SZ')}"
    return f"{name};TZID={schedule.tz}:{instant.astimezone(zone).strftime('%Y%m%dT%H%M%S')}"


def _key_property(name: str, key: str, schedule: Schedule) -> str:
    if schedule.all_day:
        try:
            date = datetime.strptime(key, "%Y-%m-%d")
        except ValueError as exc:
            raise invalid("invalid all-day occurrence key") from exc
        return f"{name};VALUE=DATE:{date.strftime('%Y%m%d')}"
    try:
        date = datetime.strptime(key, "%Y-%m-%dT%H:%M:%S")
    except ValueError as exc:
        raise invalid("invalid occurrence key") from exc
    if schedule.tz == "UTC":
        return f"{name}:{date.strftime('%Y%m%dT%H%M%SZ')}"
    return f"{name};TZID={schedule.tz}:{date.strftime('%Y%m%dT%H%M%S')}"


def _escape(text: str) -> str:
    return (
        text.replace("\\", "\\\\")
        .replace("\r\n", "\n")
        .replace("\r", "\n")
        .replace("\n", "\\n")
        .replace(";", "\\;")
        .replace(",", "\\,")
    )


def _fold(line: str) -> str:
    out: list[str] = []
    width = 0
    for char in line:
        size = len(char.encode("utf-8"))
        if width + size > 75:
            out.append("\r\n ")
            width = 1
        out.append(char)
        width += size
    out.append("\r\n")
    return "".join(out)


def _zone(name: str, message: str) -> ZoneInfo:
    try:
        return ZoneInfo(name)
    except (ZoneInfoNotFoundError, KeyError) as exc:
        raise invalid(message) from exc


def _single_local(zone: ZoneInfo, naive: datetime) -> datetime:
    first = naive.replace(tzinfo=zone, fold=0)
    second = naive.replace(tzinfo=zone, fold=1)
    first_ok = first.astimezone(zone).replace(tzinfo=None) == naive
    second_ok = second.astimezone(zone).replace(tzinfo=None) == naive
    utc_first = first.astimezone(UTC)
    utc_second = second.astimezone(UTC)
    if first_ok and second_ok and utc_first != utc_second:
        raise invalid("ambiguous or nonexistent local time")
    if first_ok:
        return utc_first
    if second_ok:
        return utc_second
    raise invalid("ambiguous or nonexistent local time")


def _finite(value: float) -> bool:
    return math.isfinite(value)
