# Second-Mind merge

Agent-Assistants is the daily driver. Second-Mind capabilities land as Qt screens and
Python control services. This file tracks the merge by lane.

## Middleware, export, and reminders

Lane: native port of Second-Mind `middleware/src/second_mind`, `src-tauri/src/export`,
leftover `src-tauri/src/commands` that other lanes do not own, and
`frontend/src/taskbar` (reminder status + overflow). Cozo and planner calendar stay
out of this lane; those teams get a small interface.

### What this lane ported

| Second-Mind source | Agent-Assistants destination |
| --- | --- |
| `middleware/src/second_mind/cas/` (FastAPI + SymPy on :8742) | `control/src/agents/workers/cas/` (SymPy worker) + `control/src/agents/routes/cas.py` (`GET /ca/cas/health`, `POST /ca/cas/verify-derivation`) |
| `middleware/tests/test_cas.py` | `control/test/test_cas.py`, `control/test/test_cas_routes.py` |
| `middleware/src/second_mind/ai/export.py` | `control/src/agents/ai_export.py` + `POST /ca/notes-export/onnx-placeholder` |
| `middleware/tests/test_ai_export.py` | `control/test/test_ai_export.py` |
| `frontend/src-tauri/src/export/{mod,syntax,markdown,latex}.rs` | `control/src/agents/vault_export/` |
| `commands/export.rs` (note/vault Markdown + LaTeX; not settings import/export) | `control/src/agents/routes/notes_export.py` (`/ca/notes-export/*`) |
| `commands/palette.rs` `export_note_markdown` | `POST /ca/notes-export/note` with `format=markdown` |
| `planner/reminders.rs` + `commands/reminders.rs` | `control/src/agents/reminders.py` + `control/src/agents/routes/reminders.py` (`/ca/reminders*`) |
| `frontend/src/taskbar/ReminderStatus.tsx` | `dashboard/src/core/reminder_status.{hpp,cpp}` + status-bar pill in `dashboard/src/app/main_window.cpp` |
| `frontend/src/taskbar/overflow.ts` | `dashboard/src/core/taskbar_overflow.{hpp,cpp}` |
| `middleware/scripts/github/sync_backlog.py` | **not copied** — Agent-Assistants already has `git/scripts/sync_backlog.py` |

CAS is not a second HTTP server. Control already owns loopback HTTP; SymPy runs in a
worker because control `src/` is standard-library only. Install the worker extra with
`pip install -e control[cas]` (or put `sympy` on `CA_WORKER_PYTHON`).

Note export writes a new folder and never touches the vault. Project scope takes
`note_ids` until the planner CONCERNS-edge lane can resolve them.

Reminders persist in `<CA_HOME>/reminders.json` (no hub.db schema change, so this PR
does not fight the golden `tables.json`). The calendar source is
`reminders.scheduled_entries(hub)` over scheduled goals. A planner lane can pass extra
`CalendarEntry` values into `tick` / `deliver`.

Autostart stores the preference only (`applied: false`), matching Second-Mind's
development-build behaviour. Linux notification permission is `notify-send` on PATH
(stand-in for the zbus Notifications service).

### Tests

- Python: `cd control && PYTHONPATH=. python3 -m unittest discover -s test -v` covering
  `test_cas`, `test_cas_routes`, `test_ai_export`, `test_vault_export`,
  `test_vault_export_syntax`, `test_reminders`, `test_notes_export_routes`,
  `test_reminders_routes`.
- C++ Qt-free: `reminder_status_tests`, `taskbar_overflow_tests` on `dashboard_core`.
  Widget tests need Qt 6 Widgets; this VM may only have the core build.

### What is left

- Wire planner calendar events (and Cozo CONCERNS edges) into `CalendarEntry` /
  `project_note_ids` once those lanes land.
- Real login-item autostart and zbus/Desktop Notifications delivery.
- LaTeX compile-through-latexmk tests (skipped unless `pandoc` / `latexmk` are on PATH).
- GNN training (`second_mind.ai.train`) and a real ONNX model; the placeholder is all
  Second-Mind had.
- Second-Mind taskbar *window* surfaces (`open_window`, detached WebViews). Agent-Assistants
  already has sidebar nav; overflow math is ported for strips that need it.
- Settings export/import from `commands/export.rs` — Agent-Assistants already has
  `/ca/settings*`.
- Cozo JSON data-export (`fs/data_export.rs`) — needs the graph/planner store.
- Remaining Tauri commands owned by other lanes (do not duplicate): `vault`, `planner`,
  `journal`, `research`, `review`, `embeddings`, `graph`, `graph_health`, `ics`, `habits`,
  `deep_work`, `areas`, `work_sessions`, `jot`, `data_files`, `dormant`, `nudges`,
  `clipper`, `plugins`, `db`, `setup`, `snapshots`, `recovery`, `window`, `papers`,
  `gamification`, `palette` (except note-markdown export).

### Shared registration (additive)

- New route families `cas.py`, `notes_export.py`, `reminders.py` (auto-discovered; no
  edit to `routes/__init__.py`).
- `control/pyproject.toml` optional extra `cas`.
- `dashboard/CMakeLists.txt` two core sources + two ctest binaries.
- Status-bar pill in `main_window` (click toggles `POST /ca/reminders/enabled`).
