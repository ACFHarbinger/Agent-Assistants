"""Desktop notification, autostart, state persistence, and calendar entries for reminders."""

from __future__ import annotations

import json
import math
import os
import re
import shutil
import subprocess
import time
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

DBUS_NAME = "org.freedesktop.Notifications"
DBUS_PATH = "/org/freedesktop/Notifications"
DESKTOP_ENTRY = "agent-assistants"
AUTOSTART_FILENAME = "agent-assistants.desktop"
MINIMIZED_ARG = "--minimized"
_PERMISSION_DENIED_MSG = "The system does not allow notifications from Agent Assistants"
_UINT32_RE = re.compile(r"uint32\s+(\d+)")
_INT_RE = re.compile(r"\(\s*(\d+)\s*,?\s*\)")


def _gdbus_path() -> str | None:
    """Return ``gdbus`` only when the resolved binary actually looks like gdbus.

    This keeps tests that patch ``shutil.which`` with a fake ``notify-send``
    path from accidentally taking the gdbus branch.
    """
    path = shutil.which("gdbus")
    if not path:
        return None
    return path if Path(path).name.startswith("gdbus") else None


def _default_session_bus_exists() -> bool:
    try:
        return Path(f"/run/user/{os.getuid()}/bus").exists()
    except (AttributeError, OSError):
        return False


def _escape_markup(text: str) -> str:
    return text.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")


def _dbus_target_args(bus_address: str | None) -> list[str]:
    if bus_address:
        return ["--address", bus_address]
    return ["--session"]


def check_notification_service(
    *,
    bus_address: str | None = None,
    timeout: float = 2.0,
) -> str | None:
    """Probe ``org.freedesktop.Notifications.GetServerInformation``.

    Returns ``None`` when the service is reachable, otherwise a descriptive
    reason string matching the Second-Mind ``notification_service.rs`` wording.
    """
    addr = bus_address if bus_address is not None else os.environ.get("DBUS_SESSION_BUS_ADDRESS")
    gdbus = _gdbus_path()
    if gdbus is not None:
        if not addr and not _default_session_bus_exists():
            return "Cannot reach the Linux notification session bus: DBUS_SESSION_BUS_ADDRESS is not set"
        cmd = [
            gdbus,
            "call",
            *_dbus_target_args(bus_address),
            "--dest",
            DBUS_NAME,
            "--object-path",
            DBUS_PATH,
            "--method",
            f"{DBUS_NAME}.GetServerInformation",
            "--timeout",
            str(max(1, int(math.ceil(timeout)))),
        ]
        try:
            proc = subprocess.run(
                cmd,
                check=False,
                timeout=timeout,
                capture_output=True,
                text=True,
                stdin=subprocess.DEVNULL,
            )
        except subprocess.TimeoutExpired as exc:
            return f"Linux notification service is unavailable: {exc}"
        except OSError as exc:
            return f"Cannot reach the Linux notification session bus: {exc}"
        if proc.returncode == 0:
            return None
        detail = (proc.stderr or proc.stdout or f"exit {proc.returncode}").strip()
        lower = detail.lower()
        if any(tok in lower for tok in ("error connecting", "could not connect", "failed to connect", "dbus_session_bus_address")):
            return f"Cannot reach the Linux notification session bus: {detail}"
        return f"Linux notification service is unavailable: {detail}"
    if shutil.which("notify-send"):
        return None
    return "Linux notification service is unavailable: notify-send and gdbus are not on PATH"


def notification_permission() -> str:
    """``granted``, ``denied``, or ``unknown``."""
    override = os.environ.get("CA_NOTIFICATION_PERMISSION", "").strip().lower()
    if override in {"granted", "denied", "unknown"}:
        return override
    if _gdbus_path() is not None and check_notification_service() is None:
        return "granted"
    if shutil.which("notify-send"):
        return "granted"
    return "unknown"


def show_desktop(
    notice: Notice,
    *,
    bus_address: str | None = None,
    timeout: float = 2.0,
    require_service: bool = False,
) -> int:
    """Show one notice via Freedesktop D-Bus ``Notify`` or ``notify-send``.

    When ``gdbus`` is available with a session bus (or explicit ``bus_address``),
    this calls ``org.freedesktop.Notifications.Notify`` and verifies a non-zero
    notification id. Rejection or timeout raises ``RuntimeError`` so the
    reminder engine leaves the notice pending.
    """
    addr = bus_address if bus_address is not None else os.environ.get("DBUS_SESSION_BUS_ADDRESS")
    gdbus = _gdbus_path()
    if gdbus is not None and (bus_address is not None or addr or _default_session_bus_exists()):
        cmd = [
            gdbus,
            "call",
            *_dbus_target_args(bus_address),
            "--dest",
            DBUS_NAME,
            "--object-path",
            DBUS_PATH,
            "--method",
            f"{DBUS_NAME}.Notify",
            "--timeout",
            str(max(1, int(math.ceil(timeout)))),
            "Agent Assistants",
            "0",
            "",
            notice.title,
            _escape_markup(notice.body),
            "[]",
            f"{{'desktop-entry': <'{DESKTOP_ENTRY}'>}}",
            "-1",
        ]
        try:
            proc = subprocess.run(
                cmd,
                check=False,
                timeout=timeout,
                capture_output=True,
                text=True,
                stdin=subprocess.DEVNULL,
            )
        except (OSError, subprocess.TimeoutExpired) as exc:
            raise RuntimeError(f"Linux notification service rejected delivery: {exc}") from exc
        if proc.returncode != 0:
            detail = (proc.stderr or proc.stdout or f"exit {proc.returncode}").strip()
            raise RuntimeError(f"Linux notification service rejected delivery: {detail}")
        raw = (proc.stdout or "").strip()
        match = _UINT32_RE.search(raw) or _INT_RE.search(raw)
        if not match:
            raise RuntimeError(f"Linux notification service returned an invalid notification ID: {raw!r}")
        nid = int(match.group(1))
        if nid == 0:
            raise RuntimeError("Linux notification service returned an invalid notification ID")
        return nid

    path = shutil.which("notify-send")
    if not path:
        if require_service:
            raise RuntimeError("Linux notification service is unavailable: no notification client on PATH")
        return 0
    try:
        proc = subprocess.run(
            [path, "--", notice.title, notice.body],
            check=False,
            timeout=5,
            capture_output=True,
            text=True,
            stdin=subprocess.DEVNULL,
        )
    except (OSError, subprocess.TimeoutExpired) as exc:
        if require_service:
            raise RuntimeError(f"Linux notification service rejected delivery: {exc}") from exc
        return 0
    if proc.returncode != 0 and require_service:
        detail = (proc.stderr or proc.stdout or f"exit {proc.returncode}").strip()
        raise RuntimeError(f"Linux notification service rejected delivery: {detail}")
    return 1


def service_unavailable(reason: str | None) -> bool:
    """True when ``reason`` indicates a missing/denied service rather than a refused send."""
    if not reason:
        return False
    return (
        reason == _PERMISSION_DENIED_MSG
        or reason.startswith("The system does not allow notifications")
        or reason.startswith("Cannot reach the Linux notification")
        or reason.startswith("Linux notification service is unavailable")
        or reason.startswith("Desktop notifications are unavailable")
    )


def status_error(
    enabled: bool,
    probe: str | None,
    last_error: str | None,
    *,
    probed: bool = False,
) -> str | None:
    """Combine live probe outcome with the remembered tick error (``background.rs``)."""
    if not enabled:
        return None
    if probe:
        return probe
    if probed and service_unavailable(last_error):
        return None
    return last_error


def autostart_dir(data_dir: Path | None = None) -> Path:
    """Directory for the XDG autostart ``.desktop`` entry.

    Precedence:
    1. ``CA_AUTOSTART_DIR`` (explicit override)
    2. ``XDG_CONFIG_HOME/autostart`` (standard XDG session config)
    3. ``CA_HOME/autostart`` (keeps isolated tests/sandboxes off real ``~/.config``)
    4. ``~/.config/autostart``
    """
    override = os.environ.get("CA_AUTOSTART_DIR", "").strip()
    if override:
        return Path(override)
    xdg = os.environ.get("XDG_CONFIG_HOME", "").strip()
    if xdg:
        return Path(xdg) / "autostart"
    ca_home = os.environ.get("CA_HOME", "").strip()
    if ca_home:
        return Path(ca_home) / "autostart"
    if data_dir is not None:
        return Path(data_dir) / "autostart"
    return Path.home() / ".config" / "autostart"


def autostart_desktop_path(data_dir: Path | None = None) -> Path:
    return autostart_dir(data_dir) / AUTOSTART_FILENAME


def is_autostart_registered(data_dir: Path | None = None) -> bool:
    return autostart_desktop_path(data_dir).is_file()


def _resolve_autostart_exec() -> str:
    override = os.environ.get("CA_AUTOSTART_EXEC", "").strip()
    if override:
        return override
    local_bin = Path.home() / ".local" / "bin" / "ca_dashboard"
    if local_bin.is_file():
        return str(local_bin)
    repo_root = Path(__file__).resolve().parents[3]
    for candidate in (
        repo_root / "dashboard" / "build" / "release" / "ca_dashboard",
        repo_root / "dashboard" / "build" / "debug" / "ca_dashboard",
    ):
        if candidate.is_file():
            return str(candidate)
    return "ca_dashboard"


def apply_autostart(
    enabled: bool,
    data_dir: Path | None = None,
    *,
    exec_cmd: str | None = None,
) -> bool:
    """Create or remove the XDG login autostart ``.desktop`` entry atomically."""
    target = autostart_desktop_path(data_dir)
    if enabled:
        command = exec_cmd or _resolve_autostart_exec()
        quoted = f'"{command}"' if any(ch.isspace() for ch in command) else command
        content = (
            "[Desktop Entry]\n"
            "Type=Application\n"
            "Version=1.0\n"
            "Name=Agent Assistants\n"
            "Comment=Agent Assistants background reminders and dashboard\n"
            f"Exec={quoted} {MINIMIZED_ARG}\n"
            "Terminal=false\n"
            "X-GNOME-Autostart-enabled=true\n"
            "StartupNotify=false\n"
        )
        try:
            target.parent.mkdir(parents=True, exist_ok=True)
            tmp = target.with_suffix(".desktop.tmp")
            tmp.write_text(content, encoding="utf-8")
            os.replace(tmp, target)
            return True
        except OSError as exc:
            raise io_error(exc) from exc
    try:
        if target.exists() or target.is_symlink():
            target.unlink()
        return True
    except OSError as exc:
        raise io_error(exc) from exc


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


def scheduled_entries(hub: Hub, now: float | None = None) -> list[CalendarEntry]:
    """Calendar source: hub scheduled goals plus planner calendar window entries."""
    from src.agents.store import schedule as store
    from src.agents.store.clock import parse_rfc3339
    from src.agents.store.errors import StoreError as Err

    out: list[CalendarEntry] = []
    try:
        tasks = store.list_scheduled_tasks(hub)
    except Exception:  # noqa: BLE001 — a missing table must not break reminders
        tasks = []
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
    try:
        from src.agents.planner import calendar as planner_calendar
        from src.agents.planner.store import open_store

        anchor = time.time() if now is None else float(now)
        pstore = open_store()
        rows = planner_calendar.window(pstore, anchor - 8.0 * 86_400.0, anchor + 30.0 * 86_400.0)
        for row in rows:
            out.append(
                CalendarEntry(
                    node_id=str(row.get("node_id") or ""),
                    title=str(row.get("title") or ""),
                    kind=str(row.get("kind") or "block"),
                    starts_at=float(row.get("starts_at") or 0.0),
                    tz=str(row.get("tz") or "UTC"),
                    all_day=bool(row.get("all_day") or False),
                    occurrence_key=row.get("occurrence_key"),
                    status=row.get("status"),
                )
            )
    except Exception:  # noqa: BLE001 — planner store optional for reminders
        pass
    return out
