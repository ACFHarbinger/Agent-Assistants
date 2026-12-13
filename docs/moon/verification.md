> **Imported from [Second-Mind](https://github.com/ACFHarbinger/Second-Mind) `7cc17f3` (2026-12-12 native port).** Tauri/React/Rust paths below are the historical source. Agent-Assistants destinations, owning lanes, and the canonical priority order live in [second_mind_merge.md](roadmaps/second_mind_merge.md). CozoDB stays; Python reaches it through pycozo / cozo-embedded. Qt screens and the Python control service replace the Tauri shell.

# Verification suite

**Agent-Assistants gate:** `just verify` (`tools/verify/run.py`) checks relative
Markdown links. Control, MCP, and dashboard suites are `just test-all`. Do not
restore Second-Mind's MkDocs-strict job or Tauri `invoke()` name checks
(VS-06); those stacks are gone.

The inventory below is a snapshot of Second-Mind `b34bac2` / `7cc17f3`. Keep it
as evidence for what still needs a Qt/Python equivalent (schema registry
VS-03, shared vocabulary VS-04).

Local checks for contracts the unit suites do not lock. On Second-Mind, GitHub
Actions was manual-only (`workflow_dispatch`, owner decision 2026-11-28).

Counted on `main` at `b34bac2`.

## What already runs

| Check | Command | Where |
| ----- | ------- | ----- |
| Rust fmt, Clippy, tests, and the `lab` feature | `just ci::rust` | CI job "Rust check & test" |
| ESLint, Prettier, `tsc`, Vitest | `just ci::frontend` | CI job "TypeScript typecheck & test" |
| Middleware pytest | `just ci::middleware` | CI job "Python middleware tests" |
| C++ configure and build | `just ci::backend` | CI job "C++ backend build check" |
| Strict MkDocs | `just docs-build` | Docs workflow; Sphinx there is `continue-on-error` |
| All of the above | `just verify` | Local only |

## Inventory

| Area | State on `b34bac2` |
| ---- | ------------------ |
| Rust | 128 sources under `frontend/src-tauri/src`. 87 contain `#[cfg(test)]` or are a `tests.rs` file. Planner rules, recurrence, the vault, migrations, embeddings, and review have direct tests. Whiteboard layout, ICS parse/render, and recurrence expansion are tested from a sibling module. The `commands/` wrappers mostly have no test module of their own; the library under them does. |
| Frontend | 142 Vitest files and 178 non-test sources. Editor, calendar, planner UI, dates, palette search, paper geometry, and the plugin host are tested. `frontend/src/planner/statsHours.ts` has no test. `requiredPermission` is only reached through `plugins/host.test.tsx`, not as a full table. |
| Python | `middleware/tests/test_cas.py` and `middleware/tests/test_ai_export.py`. |
| C++ | `backend/` exports `version()` (`"0.1.0"`) through pybind11. CI compiles it and does not run a test. |
| Schemas | 24 scripts in `schemas/`. `MIGRATIONS` in `frontend/src-tauri/src/db/migrations.rs` names each one. Versions skip 8, 14, 22, and 26; the runner comment records that gaps are allowed. Rust tests apply the scripts and check that each version matches its file name. They cannot see a `.cozo` file that was never added to `MIGRATIONS`, because the scripts are `include_str!`. |
| Docs | 37 Markdown files under `docs/`, 418 relative links. None point at a missing file once fenced and inline code are ignored. MkDocs strict mode does not check those links. |
| IPC | `tauri::generate_handler!` in `frontend/src-tauri/src/lib.rs` is the command list. Frontend `invoke("…")` calls are not checked against it. |
| Vocabulary | Plugin permissions, UI slots, metadata hosts, plugin edge types, and `V1_EDGE_TYPES` are duplicated in Rust and TypeScript, with comments that the two copies match. Nothing compares them. |

## Pre-existing CI failures

Not fixed in this lane. The latest `ci.yml` run on `main` ([run 47345715737](https://github.com/ACFHarbinger/Second-Mind/actions/runs/47345715737), push of `b34bac2`, 2026-12-04) finished as **failure** with no jobs. The same pattern shows on 2026-11-28 for `ci.yml`, `docs.yml`, `security.yml`, `agent_sync.yml`, and `pixi-update.yml`. The workflow files on `main` are `workflow_dispatch` only, so those push runs died before any job started.

## Rules

1. A check is accepted when the real tree passes and a seeded fault fails. `just suite` runs that proof before the real tree.
2. A failing check is a failure. The runner does not skip a registered check.
3. Do not weaken a check, a test, or a formatter setting to make the suite green.
4. This lane does not repair the Actions startup failure above.

## Packages

Sizes are S or M, not a schedule. IDs are stable.

| ID | Package | Size | Depends on | Done when |
| -- | ------- | ---- | ---------- | --------- |
| VS-01 | This plan | S | — | This page is in the MkDocs nav |
| VS-02 | Suite runner | S | VS-01 | `just suite` runs every check under `tools/verify/`, prints `PASS` or `FAIL`, and exits non-zero on failure. A CI job runs the same command and does not replace the existing jobs |
| VS-03 | Schema registry | S | VS-02 | Every `schemas/*.cozo` file is one `migration!(version, "name")` entry, the numeric prefix equals the version, and a file or entry with no partner fails the check. Gaps with no file stay legal |
| VS-04 | Shared vocabulary | S | VS-02 | `UI_SLOTS`, `PERMISSIONS`, `PERM_UI_SLOT_PREFIX`, `METADATA_HOSTS`, `PLUGIN_EDGE_TYPES`, and `V1_EDGE_TYPES` match, in order, between the Rust constants and `frontend/src/plugins/permissions.ts` / `frontend/src/graph/edgeLabels.ts` |
| VS-05 | Doc links | S | VS-02 | Every relative Markdown link and reference definition under `docs/` resolves to a file or directory. Fenced and inline code are ignored |
| VS-06 | IPC command names | S | VS-02 | Every `#[tauri::command]` function is in `generate_handler!`, and every string passed to `invoke` outside tests is in that list |
| VS-07 | Stats hour formatting | S | — | Vitest covers `formatHours` and `currentWeekMinutes` |
| VS-08 | Plugin permission table | S | — | Vitest maps every `PLUGIN_METHODS` entry through `requiredPermission`, including an unknown slot, and `describePermission` names every built-in permission |
| VS-09 | C++ version test | S | — | A CTest (or the existing CMake build) asserts `second_mind::native::version()` is `0.1.0`, and the pybind module exposes that same string. Not part of `just suite` until the binary is built; a missing build is recorded, not treated as a pass, when the suite learns to call it |
| VS-10 | IPC argument names | M | VS-06 | Compare frontend `invoke` object keys with each command's Rust parameters, after Tauri's camelCase rename. A checker that compares the raw spellings will false-fail. Not started |

VS-02 through VS-08 are the checks to add next. VS-09 and VS-10 stay specified until a later change: VS-10 in particular needs the Tauri rename rule, so a spelling compare is not enough.
