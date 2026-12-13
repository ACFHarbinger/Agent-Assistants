> **Imported from [Second-Mind](https://github.com/ACFHarbinger/Second-Mind) `7cc17f3` (2026-12-12 native port).** Tauri/React/Rust paths below are the historical source. Agent-Assistants destinations, owning lanes, and the canonical priority order live in [second_mind_merge.md](second_mind_merge.md). CozoDB stays; Python reaches it through pycozo / cozo-embedded. Qt screens and the Python control service replace the Tauri shell.

**Agent-Assistants destination:** `ca_tasks`, `ca_board`, `ca_schedule`, `ca_journal`, `ca_overview`, `stats`. **Lane:** planner/recurrence/review. Personal calendar extends the existing schedule screen.

# Planner — Module Roadmap

**Paths**: `frontend/src/planner/`, `frontend/src-tauri/src/planner/`, `frontend/src-tauri/src/commands/`, `schemas/`

Calendar, project/task management and habit tracking, stored in the same hypergraph as the notes. A task, event or habit is an ordinary `node`, so it can link to the paper, concept or experiment it is about.

Second Mind is a personal HQ: the first application opened at the start of the day, bringing habits, tasks, projects, and the monthly agenda together. Consistency and starting work before deadlines are primary product outcomes. Knowledge discovery supports this daily workflow.

**Release (2026-10-01):** Milestone A is the headquarters: tasks, projects, habits, the compact month, the Inbox, and pinned goals, together with math notes. Slice 1 is also the calendar-app replacement: Second Mind is the calendar. Slice 1 ships the HQ with a plain Markdown editor over a live vault folder (detached editor window), the tray lifecycle, background reminders, the work timer, the daily journal, the shutdown screen, global hotkey capture, and adopting an existing Obsidian directory. Slice 2 starts with the stats dashboard and the day board, then CodeMirror math notes. v1 adds papers, whiteboards, dormant experiments, the phone headquarters, and desktop agent dispatch. Zotero is not replaced at v1. This module does not wait for semantic zoom or the whiteboard. Week counts below are not a schedule. See the [release cuts](../ROADMAP.md#release-cuts).

*Design basis: multi-agent brainstorm of 2026-10-01 (Claude, Grok, Codex, Gemini). See [Brainstorm Record](#brainstorm-record) for where the agents disagreed and which option was chosen.*

---

## Design Decisions

| # | Decision | Rationale |
| - | -------- | --------- |
| 1 | `#Task`, `#Event`, `#Habit` are new supertags; `#Project` and `#Goal` are extended, not replaced | One graph citizen per item; no parallel storage |
| 2 | Containment (`CONTAINS`) and prerequisite (`DEPENDS_ON`) are different edge types | Conflating them breaks both progress roll-up and the dependency graph |
| 3 | `DEPENDS_ON` is new; `BLOCKED_BY` keeps its epistemic meaning (claim blocked by a `#Limitation`) | Reusing `BLOCKED_BY` would trigger dormant-thread and lineage logic on ordinary to-dos |
| 4 | Planner edges are rows in the existing `edge` relation | Graph view, plugins, GraphRAG and time-travel see them with no extra work |
| 5 | Scheduling data lives in typed relations (`work_item`, `schedule`, `status_event`), not supertag fields | Recursive rules and calendar range queries need typed, indexed columns |
| 6 | Domain time (deadlines, starts, completions) is `Float` epoch seconds and never a `Validity` column | `Validity` is assertion time. It is used only as the history key of decision 24; using it for scheduling corrupts both streaks and "what I knew then" |
| 7 | Recurrence = one rule + exceptions + log; occurrences are expanded in Rust per requested window | A Datalog calendar is a sequence, not a join; one node per occurrence floods the graph |
| 8 | Progress, readiness, streaks, XP and levels are derived by queries; no stored counters | Counters drift under retroactive edits; cache only if a benchmark demands it |
| 9 | Gamification is an optional toggle (off by default), private and non-punitive | Streak anxiety and XP farming displace the research the tool exists for |
| 10 | Second Mind is the calendar. ICS files are a one-shot import from the previous calendar app and an export for backup or sending. Own-device sync is a separate Android concern | No live sync with Google Calendar, Outlook, or Thunderbird; no cloud calendar required |
| 11 | Planning proposals, automated duration estimates, and assistance modules have separate settings | Users choose the support they want |
| 12 | One work session can credit multiple linked habits but contributes once to total workload | Avoid duplicate minutes from overlapping task/project links |
| 13 | Reminder delivery continues with the app window closed; enablement and intensity are configurable. Default leads: 15 minutes before a timed block, 60 minutes before a deadline (owner decision, 2026-10-08) | Support commitments outside an active app session |
| 14 | Today supports focused commitments and a comprehensive due/overdue list | User selects the preferred view |
| 15 | Milestone A ships in two slices: the HQ and tray lifecycle come before CodeMirror | First daily use must not wait on the editor work (owner decision, Mistral dialogue) |
| 16 | The review surface is a manual end-of-day shutdown screen plus a daily journal; the weekly review stays an LLM feature in the later AI layer | The shutdown ritual is needed from day one; rule-based first, AI later |
| 17 | A basic work timer with a start button is slice 1; the micro-step breakdown and wrap-up prompts complete the Deep Work flow at v1 | Anti-procrastination support is a primary outcome; the full flow need not block the first daily build |
| 18 | Notes live in a vault folder of Markdown files; CozoDB indexes them | Owner decision, Cursor dialogue; file is write authority for note bodies |
| 19 | Note editor, PDF reader, whiteboard, and day board are detached windows; the HQ keeps compact previews that reopen them | Owner decision, Cursor dialogue |
| 20 | Tool replacement order: calendar app (slice 1), then Obsidian (after slice 2), then Zotero (later) | Owner decision, Cursor dialogue |
| 21 | Vault files hold every identifier and v1 relation a note still needs without CozoDB; planner scheduling stays in CozoDB | Owner decision, Cursor dialogue: as much metadata as useful |
| 22 | Stats dashboard and day board are the first work in slice 2, ahead of CodeMirror | Owner decision, Cursor dialogue |
| 23 | Vault change detection is hybrid: OS watch (debounced, ignore own writes) plus a slow poll safety net | Owner decision, Cursor dialogue |
| 24 | Planner state history is recorded from Milestone A slice 1: the `001` fix makes `Validity` a key column of `node` / `edge`, and status and schedule changes are logged. Planner undo and "what changed" ride the recorded history; the time-travel reconstruction UI stays later | Owner decision, Kimi dialogue |

---

## Data Model

Migrations: `schemas/002_planner.cozo`, `schemas/003_recurrence_habits.cozo`, `schemas/004_supertags.cozo` (edge-type registry and supertag fields), and `schemas/005_planner_extensions.cozo` (planning inputs, effort, sessions, habit eligibility, preferences, postponements, and sync change feed). The rules below are tested against embedded CozoDB 0.7 in `frontend/src-tauri/src/planner/tests.rs`.

### Planner history and undo (A1-02)

`getPlannerHistory(itemId, from, to)` returns persisted changes in the half-open epoch-second range `[from, to)`, newest first, with before/after field maps. It includes node metadata, incident edges, schedules, habit definitions, and status events. Historical snapshots use Cozo's `@ timestamp` reads. A response exceeding 1,000 changes is refused with a request to narrow the range, never silently truncated.

`undoPlannerChange(change.key)` restores the state before the latest status or schedule change by appending a new change. Tokens survive a restart. The backend reloads the recorded payload, rejects stale or fabricated tokens, and serializes the check and write with normal status/schedule writes. Restoring `done` still checks open prerequisites. Clearing a schedule can be undone; undoing its first assignment clears it. Schedule location metadata is preserved.

Status history uses the existing log's **domain time**; the other four relations use **assertion time**. A backdated status appears on its supplied date, not the day it was entered. Conflicting statuses at the same timestamp are refused so an earlier event cannot be overwritten. Undo requires a new status timestamp later than the latest event. Habit check-in corrections, recurrence edits, and note bodies are outside this history API.

Creation is recorded as separate relation changes, not an undoable composite deletion. The initial status cannot be undone. Node, edge, and habit-definition history is read-only in this slice; restoring graph rows or deleting a created item requires the broader recovery operations in V1-17. The `undoable` flag is set only for the latest nonempty status/schedule change. Current domain rules or a write made after the history query can still refuse it. Open a task, project, area, or habit in the command palette, then expand **History and undo** to inspect today or choose another local calendar date. Undo refreshes both the change list and the item details; failures preserve the current item and refresh stale history. Node, relationship, and habit-definition entries are visible without an undo action. This date-filtered change list is not the later time-travel reconstruction UI.

### Supertags

| Supertag | Property-panel fields | Typed relations |
| -------- | --------------------- | --------------- |
| `#Project` (extended) | objectives, disciplines, outcome | `work_item`, `schedule`, `status_event`; progress derived |
| `#Task` | context, `concerns` (`node_ref_list` → `CONCERNS`) | `work_item`, `schedule`, `status_event`, optional `recurrence` |
| `#Event` | attendees, notes | `schedule`, optional `recurrence` |
| `#Habit` | why, `pursues` (`node_ref` → `PURSUES`) | `habit`, `habit_log`; streak and XP derived |
| `#Goal` (existing) | unchanged | incoming `PURSUES` |

`#Project.Current_TODO_List` is retired: a project's to-dos are its `CONTAINS` children.

### Edge Types

| Edge | Direction | Meaning | Constraint |
| ---- | --------- | ------- | ---------- |
| `CONTAINS` | parent → child | Work breakdown: project → sub-project / task, task → subtask | One parent per child; acyclic. A task counts toward every ancestor project through nesting |
| `DEPENDS_ON` | successor → prerequisite | Prerequisite must be `done` or `dropped` before successor is ready | Acyclic; checked on insert |
| `CONCERNS` | work item → knowledge node | Task/project/event is about this paper, concept, experiment | — |
| `PURSUES` | project / task / habit → `#Goal` | Contributes to the goal | — |

`node_ref` supertag fields declare which edge type they materialize, instead of always creating `CITES` / `BLOCKED_BY`.

### Additional Schema Work From Owner Dialogue

Migration `005_planner_extensions.cozo` provides the schema groundwork for these requirements; commands, queries, and views are tracked in their own work packages. A1-10 adds the human work-session service and typed IPC for timer/manual sessions, corrections, explicit duration-habit links, and deduplicated ancestor eligibility:

- [x] Distinguish explicit intended start date, deadline, lead-time buffer, planned time blocks, manual effort, and optional estimated effort; record estimate source and allow correction (`work_plan`, `work_effort`; deadlines and actual blocks remain in `schedule`)
- [x] Human work sessions with stable IDs, task/project association, start/end or entered duration, and correction history (`work_session` with Validity history)
- [x] Explicit task/project-to-habit eligibility links; roll up nested project time without attributing it to unrelated projects (`habit_work_link`)
- [x] Deduplicate session IDs within a habit when both its task and project match; allow the same session to advance different linked habits (stable work-session IDs plus explicit eligibility keys support this query behavior)
- [x] Separate human session records from autonomous agent execution time (`work_session` and `agent_session`)
- [x] Persist proposal/estimation toggles, Today view preference, reminder settings, modular assistance preferences, and per-habit missed-session policy (`planner_preference`, `habit_policy`)
- [x] Record postponements so assistance can react to repeated deferral as well as approaching deadlines (`postponement_event`)
- [x] Stable IDs and revision/deletion metadata for the simple own-device sync in [android.md](android.md) (`sync_change` append-only device/entity revisions and delete tombstones)

### Rule Library

Implemented in `frontend/src-tauri/src/planner/rules.rs`. `edge` keeps history, so every read of it is pinned to `@ 'NOW'`.

```
last[n, max(at)] := *status_event{node_id: n, at}
current[n, status] := last[n, at], *status_event{node_id: n, at, status}
open[n] := current[n, status], status != 'done', status != 'dropped'

dep[s, p] := *edge{from_id: s, to_id: p, edge_type @ 'NOW'}, edge_type == 'DEPENDS_ON'
prereq[s, p] := dep[s, p]
prereq[s, p] := prereq[s, m], dep[m, p]

waiting[s] := dep[s, p], open[p]
blocked[s] := open[s], waiting[s]
ready[n] := open[n], not blocked[n]

inside[a, b] := *edge{from_id: a, to_id: b, edge_type: 'CONTAINS' @ 'NOW'}
inside[a, b] := inside[a, m], *edge{from_id: m, to_id: b, edge_type: 'CONTAINS' @ 'NOW'}
is_parent[p] := *edge{from_id: p, edge_type: 'CONTAINS' @ 'NOW'}
leaf[p, c, v] := inside[p, c], not is_parent[c], current[c, 'done'], v = 1.0
leaf[p, c, v] := inside[p, c], not is_parent[c], open[c], v = 0.0
leaf[p, c, v] := *work_item{node_id: p}, not is_parent[p], c = p, current[p, 'done'], v = 1.0
leaf[p, c, v] := *work_item{node_id: p}, not is_parent[p], c = p, open[p], v = 0.0
progress[p, sum(v), count(c)] := leaf[p, c, v]
```

- **`dep` helper**: the readiness rules read `edge` through `dep`. CozoDB 0.7 fails to compile a negated rule whose body joins a time-travel atom directly ("symbol in rule head is unbound").
- **`blocked`** holds only for open items; a done item with an open prerequisite is not blocked.
- **Measured** (release build, 510 work items, 549 edges): `ready` + `blocked` + `progress` together take about 27 ms.

- **Status seed**: `current`, `open` and `ready` need at least one `status_event`; `create_task` always writes an initial `todo` row.

- **Cycle check** before inserting `s DEPENDS_ON p`: reject if `s = p` or `prereq[p, s]` holds. Same check on `inside` for `CONTAINS`.
- **Progress** is done leaves / active leaves over the whole subtree. Dropped leaves leave the denominator; sub-projects are not averaged, so a small branch is not over-weighted. A childless item scores itself; an item with no row has no active work (all leaves dropped) and is shown as empty, not 0 %.
- **Streak** (daily build habit; `$today` is the current period index, computed in Rust from the habit's timezone and day boundary):

```
credit[h, i] := *habit_log{habit_id: h, period_index: i, outcome}, outcome != 'slip'
run[h, i] := credit[h, i], i = $today
run[h, i] := credit[h, i], i = $today - 1
run[h, j] := run[h, i], credit[h, j], j = i - 1
?[h, count_unique(i)] := run[h, i], *habit_log{habit_id: h, period_index: i, outcome: 'done'}
```

A `skipped` or `rest` period bridges the run without adding to the count; an unlogged current day does not break it.

### Time-Travel

History of task status comes from the append-only `status_event` log (domain time), so "what was open on date D" needs no `Validity`. Assertion-time history is separate: CozoDB only allows `@ <time>` queries on relations whose **last key column** is `Validity`, so `node`, `edge`, `schedule`, and `habit` carry a `vld: Validity` key column (decision 24). `001`–`003` were edited in place because no store had shipped. Current rows are read with `@ 'NOW'`; a delete is a row with `vld = 'RETRACT'`, which leaves earlier versions readable. Planner undo and "what changed" build on this; the time-travel query API and reconstruction UI stay later.

---

## Phase 2 Extension — Planner Schema (1 week, in [graph_db.md](graph_db.md))

- [x] Draft migrations `002_planner.cozo` and `003_recurrence_habits.cozo`
- [x] Register `002` / `003` in the migration runner (`frontend/src-tauri/src/db/migrations.rs`) with an applies-cleanly test
- [x] Register planner edge types and `#Task` / `#Event` / `#Habit` supertag schemas (`schemas/004_supertags.cozo`)
- [x] Planner rules in the Datalog rule library, with unit tests on a temporary store
- [ ] Write commands enforce single-parent `CONTAINS` and acyclic `DEPENDS_ON`

---

## Phase 8 — Projects & Tasks (5 weeks)

**Release**: Milestone A. The Kanban is a list of `CONTAINS` children grouped by status. The prerequisite picture waits for the later graph view.

### Commands (Week 1)

- [x] `create_task`, `set_status`, `set_schedule`, `move_item` (re-parent), `add_prerequisite`, `remove_prerequisite` (`planner/items.rs`; `create_work_item` also creates projects and areas)
- [x] `list_work_items(filter)`, `get_project_tree(id)`, `get_prerequisites(id)`, `get_ready_items()`
- [x] Setting `done` is refused while a prerequisite is open, with the blocking items returned

### Views (Weeks 2–4)

- [ ] **Task list / Inbox**: notes, PDFs, and tasks with no project appear on the HQ until given a project or dismissed. The same list is grouped, sortable, and filterable by project, status, due date, and linked anchor (A1-06, #17: no linked-note filter in the UI, and notes never reach the Inbox)
- [x] **Project outline**: nested tree with rolled-up progress bars and drag-to-re-parent
- [x] **Kanban** (slice 1, with the first HQ): the Phase 5 `ProjectView` reads `CONTAINS` children grouped by status, with done/ready/blocked/overdue states from the start (owner, OpenCode dialogue). The prerequisite-graph picture waits for the later graph view
- [ ] **Prerequisite graph** (later, with the graph view): Dagre left-to-right over `DEPENDS_ON`, sub-projects as compound nodes
- [ ] Node states: done (muted), ready (accent), blocked (lock badge), overdue (warning)
- [ ] "What must I do before X" focus: upstream closure of X only, ready items highlighted
- [ ] Add a prerequisite by dragging between nodes or from a typeahead in the property panel
- [ ] **Area dashboards** (v1): each enduring research area has a dashboard showing active projects, dormant experiments, unread papers, recent notes, and progress. Areas serve as on-demand workspace launchers (brainstorm 2026-10-02)

### Capture (Week 5)

- [ ] Quick-capture (implemented in A1-20; native UI acceptance pending) in the command palette with offline natural-language dates (`tomorrow 2pm`, `next fri`): an optional When field previews the local deadline; unsupported input is rejected and failed scheduling retries reuse the saved Inbox task
- [x] Editor: `- [ ] text #task` promotes a checkbox to a `#Task` node contained by the note's project; plain checkboxes stay plain
- [ ] HQ / "Today" landing page: today's habits, approaching and overdue work, compact month, today's agenda, Inbox, and pinned active goals with the next ready task. Compact previews reopen the full surface. Review (v1, with its might-unblock Revisit lane) and Agents (v1) are destinations opened from this screen
- [ ] Global system-wide hotkey / tray jot box capturing into the Inbox while Second Mind is unfocused (slice 1); tray autostart behavior is specified in [app_shell.md](app_shell.md)
- [x] Daily journal page linked from the HQ, where the day's fragments land (slice 1). An auto-generated activity section sits at the top of each journal entry — timer sessions, habit check-ins, and completed tasks — followed by free writing (brainstorm 2026-10-02)
- [ ] End-of-day shutdown screen: what got done, what slipped, tomorrow's focus (slice 1; manual, no LLM). The daily Inbox triage folds into this screen: untriaged notes, PDFs, and tasks are reviewed here and given a project or dismissed (owner, Muse Code dialogue)
- [ ] **Research Log** (v1.1): auto-generated narrative derived from planner data — work sessions, completed tasks, highlights, and experiments — with embedded structured data (brainstorm 2026-10-02)
- [x] Day board: spatial drag-to-plan canvas of today's tasks — **first work in slice 2**, detached window, HQ compact preview opens it (A2-02, #39)
- [x] Stats dashboard: hours per project and habit over weeks, derived from work sessions, not just streaks — **first work in slice 2**, alongside the day board (A2-01, #38)
- [ ] Setting to select a focused commitments list or comprehensive due/overdue list; backlog remains accessible in either view
- [ ] Critical path and Gantt mode on the Phase 5 Timeline (uses `estimate_min`)

### Early Starts and Modular Assistance

The three start-planning inputs and the workload display are slice 1. Planning proposals, automated estimation, and the assistance modules are v1, with the Deep Work flow.

- [x] Support all three start-planning inputs: explicit start date, estimated work remaining, and a configurable lead-time buffer before the deadline
- [ ] Compare remaining effort with user-entered availability and scheduled commitments (A1-15, #26: the workload ignores calendar events); surface tasks that need an early start even when their deadline is distant
- [ ] Optional automated duration estimation, independently switchable from planning proposals; estimates remain editable and visibly distinct from measured work (estimation method is open)
- [ ] Planning proposals on/off setting; accepting a proposal schedules work, while manual planning remains fully usable when disabled
- [x] Show planned workload versus available time and offer deferral choices when overloaded
- [ ] **Single-Click "Start Deep Work" Session**: 1-click action on the HQ focusing the task and timer. A linked note opens in the editor window; a linked PDF opens in the reader window. A basic timer with a start button on tasks is slice 1; the pairing completes at v1
- [ ] **Interactive "Micro-Step Breakdown"**: For repeatedly postponed or childless tasks, the Deep Work view prompts *"What is the 5-minute first step to get moving?"* and sets that micro-step as the initial timer objective to break inertia
- [ ] **10-Second Post-Session Wrap-Up Prompt**: Upon stopping/finishing a work session, a concise prompt logs completed progress, captures any newly discovered `#Limitation` anchors, and credits linked habits
- [ ] Independently configurable assistance modules: smaller first step, short start-now session, rescheduling proposal, and priority reconsideration
- [ ] Apply assistance to repeatedly postponed and approaching-deadline tasks; configurable highlighting, module selection, and reminder intensity
- [x] Timer and manual work-session entry, including pause/resume and corrections (slice 1: basic timer with a start button); backend service and typed IPC are implemented; task-list UI is pending the HQ surface package

**Target**: prerequisite graph stays fluid at 500 work items; readiness and roll-up queries under 50 ms.

---

## Phase 9 — Calendar & Recurrence (5 weeks)

### Recurrence Engine (Weeks 1–2)

- [x] Rust expansion of the RRULE subset (`FREQ`, `INTERVAL`, `BYDAY`, `BYMONTHDAY`, `BYMONTH`, `COUNT`, `UNTIL`, `WKST`); unsupported rules rejected visibly
- [x] Exceptions: cancel, move, skip one occurrence; "this and following" splits the series
- [x] Wall-clock time preserved across DST; date-only items never shift
- [x] `schedule` vs `completion` repetition modes for recurring tasks
- [x] Property tests for DST gaps/overlaps, month-end dates and series splits

### Calendar Views (Weeks 2–4)

- [x] `get_calendar_window(from, to)` command: events, time-blocked tasks, deadlines, expanded occurrences
- [x] Month, week, day and agenda views; all-day and multi-day spans; monthly overview directly accessible from the HQ as a compact preview that opens the full calendar
- [x] Deadlines (`due_at`) shown distinctly from scheduled blocks (`starts_at`–`ends_at`)
- [x] Drag a task onto the calendar to time-block it; drag to move or resize
- [x] Click an item → open its note or inspect in property panel / event modal

### Interop & Reminders (Week 5)

**ICS interchange (A1-13, stacked on A1-11):** `importIcs(path, timezone)` imports local UTF-8 files, up to 10 MiB and 10,000 UID groups. It returns created node IDs, a skipped count, and notices associated with source UIDs. This is a one-shot migration: re-importing creates new events rather than updating existing ones. The selected IANA timezone interprets floating times and all-day dates. UTC, IANA `TZID`, DATE values, escaped text, folded lines, supported RRULEs, EXDATE cancellation, and individual moved/cancelled RECURRENCE-ID overrides are supported. Every group is validated against the calendar domain write path before touching the user's store; unsupported series do not leave partial events.

`exportIcs(path)` writes a new file with unexpanded rules and exceptions. It refuses existing paths, including symlinks. Work-item calendar placements become events, with notices that task status, project links, and any separate deadline are not represented. Completion-mode recurrence is skipped with a notice. This is calendar interchange, not a complete application/database backup. Timed IANA events retain TZID and require the recipient's IANA database: custom VTIMEZONE definitions are not emitted. All-day dates use the importer's selected timezone when restored.

Unsupported recurrence constructs (including RDATE, EXRULE, DURATION, and this-and-following overrides), conflicting UID masters/exceptions, changed titles on individual occurrences, unknown zones, and ambiguous/nonexistent local times are reported and skipped. Other metadata, such as DESCRIPTION, LOCATION, attachments and alarms, is reported as not stored. Embedded VTIMEZONE components are reported and ignored in favor of the installed IANA rules. Unsupported components count as skipped; scheduling messages and non-Gregorian calendars are refused. Nothing follows URLs or accesses the network. The file picker and presentation of reports belong to the first-run/settings surface; no new UI dependency is added here.

The format subset follows [RFC 5545](https://www.rfc-editor.org/rfc/rfc5545), with CRLF output and folding at 75 octets without splitting UTF-8 characters.


- [x] A1-13: local ICS file import/export backend and typed IPC, including recurrence rules and exceptions; supported subset and reports below (no network or live sync)
- [ ] Desktop and Android OS reminders delivered while the application window is closed; desktop background lifecycle in [app_shell.md](app_shell.md), mobile behavior in [android.md](android.md)
- [ ] Notification enable/disable and adjustable intensity (frequency and prominence), coordinated with assistance-module settings
- [ ] Persist reminder schedules; reconcile on start/wake and deduplicate through `reminder_delivery` (done in A1-14, #25); visibly handle unavailable OS notification permission (Linux missing/unresponsive services and refused sends are detected; other desktop permission checks remain open)
- [x] Per-item start/deadline reminder offsets and removal in PropertyPanel, with explicit default-reminder restoration (A1-14, #25)
- [x] Overdue summary instead of a notification burst after downtime (A1-14, #25)

---

## Phase 10 — Habits & Gamification (4 weeks)

### Habit Model (Weeks 1–2)

- [x] Build and break habits; binary, quantity and duration measures
- [x] Schedules: daily, selected weekdays, every N days (anchored to the habit node's creation date), N successful days per week
- [x] Outcomes: done, skipped (excused), rest (planned), slip; pause without penalty
- [x] Per-habit timezone and day boundary (e.g. 04:00); retroactive logging
- [x] Break habits: `checkin` tracking (silence = unknown) or `slip_only` (silence = success), chosen per habit
- [x] Streak rules per schedule kind; weekly quotas streak in weeks
- [x] Per-habit settings for missed sessions: propose a replacement, keep the weekly quota outstanding, or follow the configured skip/rest policy
- [x] A rescheduling proposal does not silently rewrite completion history or mark a missed session done

### Habit Dashboard (Weeks 2–3)

- [x] One-tap check-in grid on the "Today" page
- [x] Year heatmap, current and best streak, completion rate, recovery after lapses
- [ ] Habit ↔ `#Goal` links shown on both nodes (A1-09, #20: nothing shows a goal's habits)

### Linked Work and Habit Credit

- [x] Link selected tasks and/or projects to a duration-based habit; include applicable nested work through the project hierarchy
- [x] Timer or manually entered work advances only eligible habits and the actual task/project ancestry
- [x] A one-hour session linked to both "Work four hours" and "Study signal processing" advances both by one hour, but total workload remains one hour
- [x] Matching both a task link and its project link never credits the same habit twice
- [ ] Corrections and repeated sync deliveries recompute totals without duplicate minutes; agent runtime never inflates human work-hours habits

### Gamification (slice 1; Weeks 3–4)

- [x] XP from habit outcomes, completed tasks and attended events; daily cap; never multiplied by streak
- [ ] Logarithmically spaced levels (A1-26, #71: the current curve is quadratic); private milestone achievements defined as threshold rules over queries
- [x] Optional time-boxed quests tied to a `#Goal` ("annotate three papers this fortnight"), easy to withdraw
- [x] Settings toggle for all gamification, off by default; habits, streaks and heatmaps work without it
- [ ] No XP loss, no leaderboards, no loss-framed notifications (A1-26, #71: deleting a habit, event, or task removes earned XP)

### Planning Intelligence

LLM-assisted goal breakdown, task extraction from notes, and the weekly review stay in the later AI layer ([ai_intelligence.md](ai_intelligence.md)). The headquarters, manual planning, reminders, and rule-based assistance work without an LLM. Automated duration estimation is optional; its initial method remains open. Desktop agent dispatch is v1 and is tracked in [agent_integration.md](agent_integration.md), including user-selected authority and optional authorized cloud providers.

### Android Companion

Implement Today, agenda, task/project management, habits, timers, and notifications in Kotlin; see [android.md](android.md). Keep initial synchronization simple and exclude agents from the first Android version.

### Acceptance Scenarios

- Opening the HQ immediately shows upcoming/overdue unfinished work, today's habits, and access to the month overview.
- [x] A distant-deadline task can be surfaced by its explicit start date, effort estimate, or lead-time buffer; switching off estimates/proposals preserves manual operation.
- Each assistance module can be enabled or disabled independently; focused and comprehensive Today modes show the same underlying task data.
- One hour of eligible work advances two linked habits by one hour each, the corresponding project ancestry by one hour, and total workload by one hour; unrelated habits/projects receive no credit.
- Missed-habit behavior follows that habit's configuration; a proposed replacement requires acceptance unless separately authorized.
- Reminders are tested with the UI closed on desktop and phone, with notifications disabled, after wake, and after an offline period; no burst of duplicate overdue notifications.
- Android can record a session offline, then sync it once without duplicating tasks, completion records, or habit credit.
- Milestone A slice 1 runs on login in the tray with background reminders, captures from the global hotkey into the Inbox, adopts an existing Obsidian vault folder as the live notes directory (folders, wikilinks, tags, and math intact), is the only calendar (ICS import migrates the previous app), and ends the day with the shutdown screen and the journal — all without CodeMirror, LaTeX, or any v1 feature.
- A status change or calendar drag from a previous session can be undone, and "what changed today" on a task or habit is answerable from the recorded history.

---

## Owner Decisions (2026-10-01)

| Decision | Detail |
| -------- | ------ |
| Planner is part of the product | Milestone A is the headquarters. The earlier placement after semantic zoom and the whiteboard is superseded by the [release cuts](../ROADMAP.md#release-cuts) |
| Single-parent containment | A task belongs to exactly one project; projects nest as sub-projects, so a task rolls up into every ancestor |
| Gamification is an optional toggle | Off by default for now; may become on by default if it proves itself. Ships in Milestone A slice 1 (2026-10-02) |
| Stored PDFs | PDFs and data attachments live in an app-managed store outside the vault, covered by the snapshots; the paper note references the stored file (2026-10-02) |
| Personal HQ | Today's habits/tasks, approaching/overdue actions, and monthly agenda are central |
| Start planning | Explicit start date, manual effort estimate, and lead-time buffer are all supported |
| Configurable help | Proposal and automated-estimation toggles; modular assistance and selectable Today view |
| Habit flexibility | Missed-session behavior depends on each habit's settings |
| Time credit | Explicit eligibility links, multiple habit credit, one count in workload totals; agent time separate |
| Android | Kotlin planning/tracking companion; simple initial sync; no agents in its first version |
| Notifications | Desktop/phone delivery with UI closed; on/off and intensity controls |
| Agent integration | Deep desktop integration in v1, user-selected authority, cloud providers only when allowed. The phone has no agents |
| Execution order | Milestone A, then v1 as the morning switch. Research AI, semantic zoom, and the full edge ontology are later versions |
| Knowledge unit | Anchors inside notes. A span becomes a node only when it needs a supertag |
| HQ layout | Compact previews on the first screen reopen the full surface in its own window: note editor, calendar, day board, PDF reader, whiteboard |
| Live note store | A folder of Markdown files. CozoDB indexes paths, links, and anchors; it does not own the note body. Files also hold stable ids, supertags, and the v1 relations a note still needs without CozoDB. Hybrid watch + slow poll from slice 1 |
| Calendar source of truth | Second Mind is the calendar. ICS import migrates the previous app; ICS export is backup/send; no live sync |
| Detached windows | Note editor (slice 1), day board (slice 2 front), PDF reader and whiteboard (v1) |
| Tool replacement | Calendar app at slice 1, Obsidian after slice 2, Zotero in later versions |
| Milestone A slicing | Slice 1: HQ, live vault, calendar replacement, tray, reminders, timer, hotkey, journal, shutdown, adopt Obsidian folder. Slice 2 front: stats dashboard and day board. Slice 2 then: CodeMirror math notes. Slice 2 complete is the target for leaving Obsidian |
| Obsidian vault | Day one: point at the existing folder. Folders, wikilinks, tags, and inline math survive and resolve. The files stay the live store |
| Areas | Enduring research areas are project roots. Gym and work-hours are habits, not projects |
| Papers and failures | v1. A dropped PDF can become a reading task and opens in a detached reader window. Dormant search requires one limitation sentence and a manual `MIGHT_UNBLOCK` link. Zotero is not replaced at v1 |
| Dormant matching | v1 includes zero-config local embeddings (`fastembed-rs`) that suggest unblockers; the alert is a setting (inline badge or filing prompt). Manual `MIGHT_UNBLOCK` links remain (owner, Gemini dialogue) |
| Phone sync | Wi-Fi P2P by default, folder sync as an alternative; conflicting edits keep both versions and prompt in the Inbox (owner, Gemini dialogue) |
| Deep Work flow | One-click start, a five-minute first-step prompt for postponed or childless tasks, and a ten-second wrap-up; complete at v1 (owner, Gemini dialogue) |
| Review and hygiene | One quiet Review queue (FSRS cards from starred highlights, time-resurfaced notes, might-unblock revisits) and configurable graph hygiene, v1 (owner, DeepSeek dialogue) |
| Surfaces and gaps | Persistent taskbar and journal auto-log in slice 1; area dashboards, web clipper, unstucking nudges, and data attachments in v1; Connections View, Research Log, and Idea Incubator in v1.1; Document Composer, concept-to-code, Reading Paths, and Proof of Work later (owner, Qwen dialogue) |
| Trust | The vault folder is the note backup. CozoDB and PDF snapshots, plus export of graph/planner data not in the files, are required before the archive is trusted. Phone sync is not that gate |
| Boot behavior | Autostart at login minimized to the tray, on by default; the tray icon toggles the main window (on Linux through its menu); the global hotkey jot is the only capture surface outside the window |
| Review surface | Manual end-of-day shutdown screen plus a daily journal, from slice 1; the weekly review remains a later LLM feature |
| Shutdown triage | The daily Inbox triage is part of the shutdown screen, not a separate view: triage the day's untriaged notes, PDFs, and tasks there (owner, Muse Code dialogue) |
| Keyboard-first | Full command palette in slice 1: fuzzy-open any item and run any command (owner, Kimi dialogue) |
| Recovery rails | v1: trash for all deletes, multi-level undo across editor and planner operations, app-managed note version history independent of git (owner, Kimi dialogue) |
| Export | v1: per-note and bulk LaTeX/Markdown export; settings JSON/XML round-trip (owner, Kimi dialogue) |
| Plugin sandbox | Ships in v1 with a minimal API sized for the three reference plugins (owner, Kimi dialogue) |
| First run | Short setup wizard in slice 1: vault folder, ICS import, starter habits and goals (owner, Kimi dialogue) |
| Later-phase stack | The C++ backend and Python middleware stay for SymPy derivation trees, GNN training, and code execution (owner, Kimi dialogue) |
| Code-first order | Slice 1 builds HQ tasks + Kanban first, then habits with time credit, then the calendar step (compact month, agenda, ICS import, UI-closed reminders). The full stack stays with no swaps (owner, OpenCode dialogue) |
| Kanban states | The first Kanban ships todo/doing/done plus blocked/ready states; the what-blocks-X prerequisite-graph picture waits for the later graph view (owner, OpenCode dialogue) |
| Vault merge | Two-writer vault conflicts resolve through an explicit per-note side-by-side merge prompt; the file stays the write authority and CozoDB never overwrites a newer file (owner, OpenCode dialogue) |
| Quality gate | Slice 1 ships only under ~5s cold start, fully offline, with cargo + vitest/typecheck + pytest + MkDocs strict green (owner, OpenCode dialogue) |
| Time credit confirmed | One session counts once in total workload, advances each explicitly linked habit, and agent runtime stays separate from human time (owner, OpenCode dialogue) |

## Open Questions

Numbers are stable ids. Missing numbers were closed by the owner decisions above.

| # | Question | Default taken |
| - | -------- | ------------- |
| 1 | Does a `dropped` prerequisite unblock its successors? | Yes (dropped = waived) |
| 3 | Should an open epistemic `BLOCKED_BY` also make a task not ready? | No |
| 4 | Break habits: is silence success or unknown? | Per-habit setting, `checkin` by default |
| 7 | Soft prerequisites and lag times between tasks? | Deferred; `DEPENDS_ON` is hard-only in v1 |
| 9 | Assertion-time travel for schedules ("what did my calendar look like last month")? | History recording and the `Validity` key fix moved to Milestone A slice 1 (owner, Kimi dialogue); the assertion-time travel UI stays later |
| 10 | Initial automatic duration estimation method and cold-start behavior? | Open; optional, editable estimates and manual fallback required |
| 11 | Precedence when explicit start date, effort, and lead-time buffer disagree? | The earliest of the three start dates wins and every reason is shown (owner, 2026-12-02) |
| 12 | Automatically apply schedule changes? | Proposal toggle approved; automatic application requires an explicit user-selected authority policy |
| 13 | Exact own-device sync transport and conflict handling? | Transport: Wi-Fi P2P default, folder sync as alternative (Gemini). Conflicts: Inbox triage. Folder sync may also carry the vault |
| 14 | Slice placement of the stats dashboard and day board inside Milestone A? | Slice 2 **front**, before CodeMirror (owner, Cursor dialogue) |
| 15 | Do the note editor and whiteboard also open as detached windows? | Yes, with the PDF reader and the day board. HQ miniatures reopen them |
| 16 | Folder-watch versus poll for vault changes? | Hybrid: watch as the fast path, slow poll as safety net (owner, Cursor dialogue) |
| 17 | Recurrence-engine placement inside the calendar step? | Open; month + agenda + ICS + UI-closed reminders are in the step (owner, OpenCode dialogue); whether the RRULE subset ships there too is undecided |
| 18 | Vault merge-prompt detail design? | Per-note side-by-side resolution decided (owner, OpenCode dialogue); surface, choices, and diff presentation still open |

---

## Brainstorm Record

| Topic | Positions | Chosen |
| ----- | --------- | ------ |
| Prerequisite edge | Gemini: reuse `BLOCKED_BY`. Grok: new `DEPENDS_ON`, keep `BLOCKED_BY` epistemic | New `DEPENDS_ON` |
| Where planner edges are stored | Grok: dedicated `contains` / `depends_on` relations with typed `gate` and `lag`. Gemini: generic edges | Generic `edge` plus two indexes; gate/lag deferred |
| Streak / XP storage | Gemini: materialized weekly roll-ups. Grok, Codex: fully derived | Derived; ~7k log rows per habit per 20 years is trivial for CozoDB |
| Break-habit streak | Grok: periods since last slip. Codex: explicit check-in, silence is unknown | Per-habit `tracking` setting |
| Phasing | Gemini: split across Phases 2, 3, 5 and a "5b". Codex: extend Phases 2 and 5 | Schema in Phase 2; views in Phases 8–10 (owner decision), later phases renumbered |
| Inline checkboxes | Gemini: two-way sync of every `- [ ]` | Explicit `#task` promotion only; avoids editor/DB desync |
| XP and streaks | Grok: XP must not be multiplied by streak (rewrites history). Codex: capped, opt-in, no loss mechanics | Both adopted |
| Live note store | Research report: CozoDB replaces files. Cursor: a vault folder is the live store | Folder of Markdown files; CozoDB indexes |
| Calendar source of truth | ICS as interop vs Second Mind as the only calendar | Second Mind is the calendar; ICS is migrate/export only |
| Vault change detection | Watch vs poll vs hybrid | Hybrid: OS watch (debounced, ignore own writes) plus slow poll |

Agreed by all: tasks, events and habits are nodes in the one graph; containment differs from prerequisite; recurrence is rule + exceptions + log; date expansion happens in Rust.
