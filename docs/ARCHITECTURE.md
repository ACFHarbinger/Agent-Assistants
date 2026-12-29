# Architecture

Agent-Assistants is a Qt 6 dashboard over a Python control service. Control
owns state and side effects. The dashboard, the Ratatui TUI, the `ca` CLI and
the Android companion are clients of that service. The decision and its
consequences are in [ADR 0004](adr/0004-cpp-python-port.md). Setup, layout and
day-to-day commands are in [DEVELOPMENT.md](DEVELOPMENT.md).

The Tauri 2 / React 19 / Rust desktop app was deleted in lane R2 (last at
commit `fd1d01ee`). That history is in
[dashboard-migration.md](planning/dashboard-migration.md). This page describes
the live stack only.

## Layers

| Layer | Technology | Location |
| --- | --- | --- |
| Control (HTTP) | Python 3.12+, standard library only | `control/` |
| Desktop dashboard | C++ and Qt 6, a client of control | `dashboard/` |
| Terminal UI | Rust (ratatui), a client of control | `crates/tui/` |
| `ca` CLI | Python console script | `control/src/agents/cli/` |
| MCP servers | Python (`mcp` SDK), one folder per tool | `mcp/` |
| Mobile | Kotlin + Jetpack Compose | `android/` |

```
  Qt 6 dashboard (dashboard/)     ca-tui (crates/tui)     ca CLI     Android app
            │  HTTP + JSON, /ca/events long-poll  │           │      TCP 5555
            └──────────────────┬──────────────────┘           │          │
                       CA control (control/, Python stdlib) ◄─┘──────────┘
                 routes · store (hub.db) · harnesses · LLM clients · listeners
                               │
                 workers (.venv): memory vectors, keyring, sync
```

## Boundaries

- **Control owns state and side effects:** the hub database, harness
  processes, LLM calls, listeners (TCP 5555, A2A) and the event stream. It
  listens on `127.0.0.1:8878` by default. Anything that needs a third-party
  package runs in a worker under `control/src/agents/workers/`.
- **Clients call control's routes.** The dashboard, the TUI, the CLI and
  Android do not read the hub database directly.
- **Routes** are `Route(method, path, role, call)` in one file per family
  under `control/src/agents/routes/`. A role is `OPEN`, `ANY` or `OVERSEER`.
  Events use `GET /ca/events?after=<seq>`.
- **The dashboard** is one Qt 6 Widgets shell. Agents screens call `/ca/`
  routes. The Server screen starts, attaches to and watches control.
- **Android** stays in Kotlin and keeps the port 5555 wire protocol.

Request rules, accounts and host binding are in
[control/README.md](../control/README.md). Dashboard build, screens and flags
are in [dashboard/README.md](../dashboard/README.md). Security notes for the
live stack are in [SECURITY.md](SECURITY.md).
