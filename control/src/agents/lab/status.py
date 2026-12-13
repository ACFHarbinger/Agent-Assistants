"""What the Lab can reach on this machine (LAB-01).

Port of ``Second-Mind/frontend/src-tauri/src/lab/status.rs``, plus two Agent-
Assistants checks: hub agents and provider health. Each probe reports what is
missing instead of failing, and none of them starts a process or opens a
socket.
"""

from __future__ import annotations

import os
from dataclasses import dataclass
from pathlib import Path

from src.agents.lab.vault import vault_detail

WSMART_ROUTE_ENV = "WSMART_ROUTE_DIR"


@dataclass(frozen=True)
class LabCheck:
    id: str
    label: str
    available: bool
    detail: str
    needed_for: str

    def to_dict(self) -> dict:
        return {
            "id": self.id,
            "label": self.label,
            "available": self.available,
            "detail": self.detail,
            "needed_for": self.needed_for,
        }


def find_python(path: str | None) -> Path | None:
    """The first ``python3`` or ``python`` executable on ``path``, without running it."""
    if not path:
        return None
    names = ("python3.exe", "python.exe") if os.name == "nt" else ("python3", "python")
    for directory in path.split(os.pathsep):
        if not directory:
            continue
        for name in names:
            candidate = Path(directory) / name
            if candidate.is_file():
                return candidate
    return None


def find_wsmart_route(value: str | None) -> Path:
    """The WSmart-Route checkout named by ``value``, if it is a directory."""
    if not value:
        raise ValueError(f"{WSMART_ROUTE_ENV} is not set")
    directory = Path(value)
    if directory.is_dir():
        return directory
    raise ValueError(f"{WSMART_ROUTE_ENV} names `{directory}`, which is not a folder")


def _python_check(path: str | None) -> LabCheck:
    found = find_python(path)
    if found is None:
        available, detail = False, "no python3 or python on PATH"
    else:
        available, detail = True, str(found)
    return LabCheck(
        id="python",
        label="Python",
        available=available,
        detail=detail,
        needed_for="running WSmart-Route experiments (LAB-06)",
    )


def _wsmart_route_check(value: str | None) -> LabCheck:
    try:
        directory = find_wsmart_route(value)
        available, detail = True, str(directory)
    except ValueError as exc:
        available, detail = False, str(exc)
    return LabCheck(
        id="wsmart_route",
        label="WSmart-Route checkout",
        available=available,
        detail=detail,
        needed_for="importing and launching runs (LAB-05, LAB-06)",
    )


def _vault_check() -> LabCheck:
    available, detail = vault_detail()
    return LabCheck(
        id="vault",
        label="Vault",
        available=available,
        detail=detail,
        needed_for="claim records",
    )


def _agents_check() -> LabCheck:
    """Hub roster: Lab proposals run through CA agents."""
    try:
        from src.agents.store import open_hub
        from src.agents.store.agents import list_agents

        with open_hub() as hub:
            agents = list_agents(hub)
    except Exception as exc:  # noqa: BLE001 — a missing hub is a probe result, not a crash
        return LabCheck(
            id="agents",
            label="Agents",
            available=False,
            detail=f"hub agents are unavailable ({type(exc).__name__}: {exc})",
            needed_for="proposing research directions",
        )
    if not agents:
        return LabCheck(
            id="agents",
            label="Agents",
            available=False,
            detail="no agents are registered in the hub",
            needed_for="proposing research directions",
        )
    names = ", ".join(agent["id"] for agent in agents[:8])
    extra = "" if len(agents) <= 8 else f" (+{len(agents) - 8} more)"
    return LabCheck(
        id="agents",
        label="Agents",
        available=True,
        detail=f"{len(agents)} registered: {names}{extra}",
        needed_for="proposing research directions",
    )


# Binaries the Lab looks for on PATH. Matches ``providers.health.ALL_AGENT_IDS``
# without importing that module (health readers look at HOME credential files).
_PROVIDER_BINS = (
    ("claude", "claude"),
    ("chat", "codex"),
    ("grok", "grok"),
    ("gemini", "agy"),
    ("cursor", "cursor-agent"),
    ("opencode", "opencode"),
    ("kimi", "kimi"),
    ("qwen", "qwen"),
    ("muse", "muse"),
    ("hermes", "hermes"),
    ("ollama", "ollama"),
    ("llamacpp", "llama-cli"),
)


def find_provider_bins(path: str | None) -> list[str]:
    """Agent ids whose CLI is on ``path``, without running anything."""
    if not path:
        return []
    found: list[str] = []
    dirs = [Path(part) for part in path.split(os.pathsep) if part]
    suffix = ".exe" if os.name == "nt" else ""
    for agent_id, binary in _PROVIDER_BINS:
        name = binary + suffix
        if any((directory / name).is_file() for directory in dirs):
            found.append(agent_id)
    return found


def _providers_check(path: str | None) -> LabCheck:
    """Which provider CLIs are on PATH. Never talks to the network or reads HOME."""
    ready = find_provider_bins(path)
    if not ready:
        return LabCheck(
            id="providers",
            label="Providers",
            available=False,
            detail="no provider CLI on PATH",
            needed_for="orchestrated Lab proposals",
        )
    extra = "" if len(ready) <= 8 else f" (+{len(ready) - 8} more)"
    return LabCheck(
        id="providers",
        label="Providers",
        available=True,
        detail=f"{len(ready)} on PATH: {', '.join(ready[:8])}{extra}",
        needed_for="orchestrated Lab proposals",
    )


def lab_status(
    *,
    path: str | None = None,
    wsmart_route: str | None = None,
) -> dict:
    """The Lab's view of this machine. Nothing in it needs the network."""
    path_value = os.environ.get("PATH") if path is None else path
    route_value = os.environ.get(WSMART_ROUTE_ENV) if wsmart_route is None else wsmart_route
    checks = [
        _vault_check(),
        _python_check(path_value),
        _wsmart_route_check(route_value if route_value else None),
        _agents_check(),
        _providers_check(path_value),
    ]
    return {"checks": [check.to_dict() for check in checks]}
