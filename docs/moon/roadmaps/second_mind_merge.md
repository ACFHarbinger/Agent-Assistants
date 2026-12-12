# Second-Mind merge

Agent-Assistants is the daily driver. Second-Mind
([ACFHarbinger/Second-Mind](https://github.com/ACFHarbinger/Second-Mind)) is
porting natively into Qt screens and Python control services. CozoDB stays the
knowledge store (in-memory in control for now; pycozo in a worker). Parallel
lanes own other areas; this file is the merge log.

## Planner, recurrence, and spaced review

**Status:** landed on this branch, not merged.

### What was ported

| Second-Mind | Agent-Assistants |
| --- | --- |
| `frontend/src-tauri/src/recurrence/` (RFC 5545 subset, DST, exceptions, split, completion) | `control/src/agents/recurrence/` |
| `frontend/src-tauri/src/planner/{mod,items,calendar,rules}.rs` | `control/src/agents/planner/` plus `control/src/agents/knowledge/store.py` |
| `frontend/src-tauri/src/review/{mod,fsrs}.rs` (FSRS-5, three lanes) | `control/src/agents/review/` |
| `schemas/002_planner.cozo`, `003_recurrence_habits.cozo`, `005_planner_extensions.cozo`, `012_occurrence_history.cozo`, `021_review.cozo` | `control/src/agents/knowledge/schemas/` |
| Tauri planner / calendar commands | `control/src/agents/routes/planner.py` (`/ca/planner/…`) |
| Tauri review commands | `control/src/agents/routes/spaced_review.py` (`/ca/review/…`, not RP `/review`) |
| Planner work-item UI | Qt-free `dashboard/src/screens/ca_tasks/planner_items.*` on the existing **ca-tasks** screen |
| Calendar window UI | Qt-free `dashboard/src/screens/ca_schedule/planner_calendar.*` on the existing **ca-schedule** screen |
| Spaced-review queue UI | Qt-free `dashboard/src/screens/review/spaced_review.*` on the existing **review** screen |

Recurrence semantics are kept: DAILY/WEEKLY/MONTHLY/YEARLY, INTERVAL, BYDAY
(ordinal only on MONTHLY/YEARLY), BYMONTHDAY, BYMONTH, COUNT xor UNTIL, WKST,
DST gap walk, ambiguous local times take the earlier instant, SCAN_DAY_CAP,
Schedule vs Completion mode, Cancel/Skip/Move exceptions, `split_series`.

FSRS-5 uses the published 19 weights, AGAIN delay 600s, MAX_INTERVAL_DAYS
36500, and the three-lane queue (recall / resurface / unblock) with daily caps,
leech suspend, bury-until-midnight, and strict-mode reminder.

Control stays stdlib-only. `KnowledgeStore` is an in-memory Cozo-shaped graph
keyed by `CA_HOME`. `control/src/agents/workers/knowledge/` is the pycozo stub
the graph lane can fill in.

### What is left

- Persist `KnowledgeStore` through the Cozo worker (`ping` / `schema_dir` only;
  `run` is 501). pycozo / cozo-embedded are not in control.
- Habits, early starts, gamification, starred-note promotion, assistance,
  deep work, reminders, inbox preferences, planner properties, areas extras:
  other lanes or a follow-up. Recurrence engine is shared; habit rows are not
  written here.
- Qt widgets on ca-tasks / ca-schedule / review that *render* planner items,
  calendar occurrences, and FSRS cards. Cores parse and build requests; the
  existing screens still show workflow tasks, scheduled goals, and media review
  until those widgets are added.
- Time-travel queries (`@ 'NOW'`) beyond version counters on node / schedule /
  edge.
- Shuffle order uses SHA-256 instead of SipHash; tests only assert length.
- Split-series HTTP route (engine function exists; not exposed).
- Vault note bodies and anchor extraction: this lane stubs `create_note` /
  `put_anchor` for review cards. The vault lane owns real notes.

### Tests

- `control/test/test_recurrence.py`
- `control/test/test_planner.py`
- `control/test/test_planner_calendar.py`
- `control/test/test_review.py`
- `control/test/test_planner_routes.py`
- `control/test/test_spaced_review_routes.py`
- `control/test/test_knowledge_worker.py`
- `dashboard/test/screens/ca_tasks/planner_items_test.cpp`
- `dashboard/test/screens/ca_schedule/planner_calendar_test.cpp`
- `dashboard/test/screens/review/spaced_review_test.cpp`
