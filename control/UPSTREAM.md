# Files copied from Rogue Play

Some of CA control is copied from Rogue Play's `control/` (plan Q1). The copies are pinned
to one RP commit. Since the union import (this tree holds RP's `control/` too) the server
files below are merges of both products, not copies: the Changes column says what each one
holds beyond RP's file. Change a `none` copy only by updating the pin; an edit made only
here is drift. The rest of RP's `control/` (`src/dashboard/`, `src/artlab/`, `src/supervise/`,
`controllers/`, the other tests) came over unchanged at the pin and is not listed, except
for the `src/supervise/` files with a row below.

Agent-Assistants adds `src/server/synthetic_catalog.py` for loopback catalog sessions with an injected catalog factory. This file has no counterpart at the RP pin.

Rogue Play has since deleted its `control/` and runs this app's. The pin stays: the RP paths
below are read from Rogue Play's history.

Pinned RP commit: `3f5c24db3c3fdcdf866b19837a9f73037ed10fc3`

`test/test_upstream.py` checks every row: the CA file exists, the RP file
exists at the pin, and a row marked `none` is byte-identical to it. Set
`RP_REPO` to the RP checkout if it is not at the default path; without it the
test is skipped.

| CA path | RP path | Changes |
| --- | --- | --- |
| `src/shared/errors.py` | `control/src/shared/errors.py` | none |
| `src/shared/request.py` | `control/src/shared/request.py` | Adds the authorization field for authenticated requests. |
| `src/__init__.py` | `control/src/__init__.py` | Restored from RP (CA's was empty): puts the repo root on `sys.path` so `common` imports, and the host repository too (`common.paths.repo_root()`), where `pipeline/` lives when this repository is a submodule. |
| `src/server/__init__.py` | `control/src/server/__init__.py` | Re-exports both products' names: `ArtLabHandler` and `ControlHandler` (one class), `DashboardHTTPServer` and `ControlHTTPServer` (one class), `check_start`, `_host_allowed`, `_static`. |
| `src/server/__main__.py` | `control/src/server/__main__.py` | Docstring names the one server; `python3 -m src.server` serves both route sets. |
| `src/server/handler.py` | `control/src/server/handler.py` | One `ControlHandler` (`ArtLabHandler` is an alias). After the shared gate (Host check, same-origin writes, body limits), a path under `/ca/` goes to CA's route table (OPEN, ANY and OVERSEER rows, access log, `serde_json` bodies, 405 with `Allow`); every other path, `/health` included, runs RP's chain unchanged (static, previews, media, playtests, adapters, pipeline, job routes, `routes.claims` and `routes.handle`) and writes `audit.jsonl`. `/health` is CA's (open on loopback, service `ca-control`, plus `families`, `pid`, `uptime_seconds`, `boot`). Rogue Play's media, playtests and pipeline methods are in `rp_handler.py`. The authenticated account is passed to `routes.handle` for attributed writes. On a host without `pipeline/`, a 500 of an RP route, and the catalog bridge's "communication failed" 503, become a 503 that says the host is not Rogue Play's. HEAD replies send no body; a 2xx OVERSEER GET on `/ca/` is logged at most once a minute per account and route. |
| `src/server/rp_handler.py` | `control/src/server/handler.py` | New. `_media_file`, `_playtests_stream`, `_send_ranged`, `_pipeline` and `_pipeline_heartbeat`, moved out of `handler.py` (a mixin), unchanged but for `_gate_crawl`: a crawl that downloads or names its output folder is overseer-only. |
| `src/supervise/broker.py` | `control/src/supervise/broker.py` | `pipeline_command(kind)`: a `crawl` worker starts with the first of the pipeline's and the host's venv that has `cryptography`. |
| `src/supervise/supervisor.py` | `control/src/supervise/supervisor.py` | Passes the job kind to `pipeline_command`. A queued row held back by the CPU job limit or by workers from before a restart carries the reason in `error`, cleared when it starts or is cancelled. |
| `src/server/serving.py` | `control/src/server/serving.py` | One `ControlHTTPServer` (`DashboardHTTPServer` is an alias): CA's daemon threads, route table built at construction, configured host (default `127.0.0.1`, port 8878), IPv6 binds, `--allow-host`, lifecycle start and stop hooks, and RP's `allowed_hosts` and `allowed_origins`, `--session-kind`, `bind_warnings`, `session_kind_for`, `worker_control_url`, supervisor and catalog bridge. The supervisor and catalog bridge are made on first use, and started with the server only when the host repository has `pipeline/`. A non-loopback host with no account is refused (CA), not warned about (RP). `run()` reports a busy port or an unusable address as `error: cannot serve on host:port: ...` (exit 1). |
| `src/server/security.py` | `control/src/server/security.py` | `_host_allowed(server, host, policy)` holds both rules: policy `ca` (for `/ca/`) accepts the configured host, `--allow-host` names and, on a wildcard bind, any IP literal; policy `rp` (every other path) is RP's R1 rule, which does not accept IP literals on a wildcard bind; policy `health` (`GET /health`, which clients of both products probe by address) is served when either rule serves it. Both honour `ssh-forwarded`. `is_loopback` added. `_static`, the job and pipeline path patterns and the body limits are RP's. |
| `src/server/accounts.py` | `control/src/server/accounts.py` | One store at `<data root>/control/accounts.json` (`src.agents.paths`); RP's `$ROGUE_PLAY_DATA/accounts/accounts.json` is copied once into it when no CA store exists and `CA_HOME` is unset (never read in place; wrong mode or bad JSON is a 503). Two logs: `access_log` (`<data root>/control/access.jsonl`, `/ca/`) and RP's `audit` (`ROGUE_PLAY_HOT/audit.jsonl`). Grants, `require_grant` and `main` (bootstrap by name) are RP's; `set_enabled` and `role_of` are CA's. |
| `src/server/routes.py` | `control/src/server/routes.py` | CA's `RouteTable` for `/ca/` rows (refuses duplicates, unknown roles and unknown `{kind}`s) plus RP's `find`, `claims`, `handle`, `overseer_route`, `overseer_read` and prefix defaults. `handle` builds a `CallerRequest` (RP's `Request` plus the authenticated account). `ROLES` is both products' roles. `format_table()` prints RP's rows, then CA's, then the prefix defaults. `host_is_rogue_play()` is true when the host repository has `pipeline/`. |
| `src/server/rp_table.py` | `control/src/server/routes.py` | New. RP's route rows and extra roles (`JOB_TOKEN`, `OVERSEER_READ`, `OVERSEER_IN_ADAPTER`, `EXPORT_GRANT`, `BY_JOB_KIND`), unchanged except that `Route`, `ANY`, `OPEN`, `OVERSEER` and `JSON` come from `src.agents.routes`, and each handler module is imported through `_from`: one that cannot be imported (the host repository has no `pipeline/`) becomes a stand-in whose handlers answer 503 with the reason, so the server starts anyway. `POST /bus/answer` and `/bus/task` stamp the caller's account (`src/server/bus_sender.py`, CA only) instead of the constant `overseer`. Has the two overseer `/credit/*` rows that RP added after the pin (`82db1b502`). |
| `src/main.py` | `control/src/main.py` | RP's shim to `controllers/`; the docstring says which commands are CA's. |
| `controllers/studio_dispatch.py` | `control/controllers/studio_dispatch.py` | `serve` takes CA's arguments (`add_serve_arguments`, default port 8878, `--allow-host`) and passes them to `src.server.main`; `accounts bootstrap\|list\|add\|enable\|disable` is CA's, and RP's `accounts <name>` still means bootstrap. A `JobError` prints `error: ...` and exits 1. |
| `controllers/cli/arg_parser.py` | `control/controllers/cli/arg_parser.py` | The `serve` and `accounts` parsers as above. |
| `controllers/tools_dispatch.py` | `control/controllers/tools_dispatch.py` | The `accounts` tool is gone (it is a studio command now), so tool and studio names do not overlap. |
| `src/dashboard/cast/validate_cards.py` | `control/src/dashboard/cast/validate_cards.py` | Brought up to RP main `eddc5d84a`'s `host/src/cast/validate_cards.py` (RP moved the file after the pin; `5625ab028`): underscore files in a folder are side files, `_relations_extra.yaml` is checked, `relations` targets and labels are checked, mirrored pairs need the same `note`. The docstring names this path. |
| `src/dashboard/cast/parser.py` | `control/src/dashboard/cast/parser.py` | RP main `host/src/cast/parser.py` (`5625ab028`): `load_cast` takes an optional `extra` side file. |
| `src/dashboard/cast/compute.py` | `control/src/dashboard/cast/compute.py` | RP main `host/src/cast/compute.py` (`ae3cd9966`, `dd4a8cef0`): 5-year bands for age gaps and crowding, per-tag counting of list fields, `true_age` histogram with overflow bands. |
| `src/dashboard/cast/build.py` | `control/src/dashboard/cast/build.py` | RP main `host/src/cast/build.py` (`ae3cd9966`, `dd4a8cef0`): age-band coverage and the `true_age` view. |
| `src/dashboard/cast/summary.py` | `control/src/dashboard/cast/summary.py` | RP main `host/src/cast/summary.py` (`dd4a8cef0`): the True age section. |
| `src/dashboard/cast/config.yaml` | `control/src/dashboard/cast/config.yaml` | RP main `host/src/cast/config.yaml` (`84ed7efc6`, `ae3cd9966`, `dd4a8cef0`): overflow bands and coverage exclusions. |
| `src/dashboard/cast/assets/app.js` | `control/src/dashboard/cast/assets/app.js` | RP main `host/src/cast/assets/app.js` (`dd4a8cef0`): apparent and true age charts. |
| `src/dashboard/cast/README.md` | `control/src/dashboard/cast/README.md` | The age and tag-scoring notes of RP main `host/src/cast/README.md`. RP's relationship-map section is left out: `relation_map.py` is not copied here. |
| `src/dashboard/lore/index/tables.py` | `control/src/dashboard/lore/index/tables.py` | RP main `host/src/lore/index/tables.py`: one alias added after the pin (`615d29790`). |

Tests that patch `ROGUE_PLAY_DATA` also patch `CA_HOME`, so a developer's own `CA_HOME` is never touched. Tests of RP's that CA's same-named files replaced are kept under `_rp`: `test/test_route_table_rp.py` and `test/test_accounts_rp.py` (RP's `test_route_table.py` and `test_accounts.py` at the pin; the second differs only in its two `/health` assertions, which follow CA's open loopback `/health`). `test/test_server.py` holds both products' tests.

## Ported after the pin

Work from Rogue Play commits newer than the pin, ported by hand. New files do not exist at
the pin, so they cannot be rows of the table above.

- RP `7b52ccf9c` (rgraph hybrid search, gaps, consolidation queue): `src/graph/` (`__init__.py`,
  `cli.py`, `graph.py`, `retrieval.py`, `storage.py`, and the new `embeddings.py`, `gaps.py`,
  `consolidation.py`) and `test/graph/test_search_gaps_consolidation.py`. The SQL that RP
  holds inline in `storage.py` and `consolidation.py` is in `src/graph/sql/` here. Unlike
  RP, `fts_search` quotes each query word, so FTS5 syntax in a query is matched as text.
- RP `222153240` (pipeline interpreter resolution): the new `src/shared/pipeline_python.py` and
  `test/test_pipeline_python.py`, and their callers `src/supervise/broker.py`,
  `src/dashboard/bench/job.py`, `src/dashboard/research/runs/paths.py` and
  `src/dashboard/sandbox/` (RP's `detect_pipeline_python` wrapper is not kept). `job.py` also
  puts `control/` on `sys.path`: it is run by path and imports `src`.
- RP `82db1b502`, `eae822e03`, `548cb4ecb`, `0491dfdc8` (shared credit call): the new
  `src/dashboard/credit_calls.py` and `test/test_credit_calls.py`, its two rows and prefix
  defaults in `src/server/rp_table.py`, and the `/credit` rows of
  `test/fixtures/route_golden.json`. Taken from RP's `host/src/credit.py` (moved there in
  `f72cbb4b6`). Unlike RP, the client is imported from the host repository
  (`common.paths.repo_root()`), and a host without `generation/` answers 503.
- RP `1f63e3b66` (downloading crawls are overseer-only): the gate is in `rp_handler.py`, its
  cases in `test/test_review_fixes.py`.
- RP `1ac11c6a7`: the narrowed `except` in `src/dashboard/review/blind/bt.py`.
- RP `06fd606fd` (tests stay off the real agent bus): `test/conftest.py`,
  `test/_research_util.py`, `test/test_research_review.py`.
- RP `0491dfdc8`: `test/test_bus_claims.py` skips the real-bus test when the bus has no posts.

## Provenance evidence join (M-UX-28 / #399 / #405)

The app adds `src/dashboard/provenance_join.py` after the pin. Bindings in
`src/server/rp_handlers.py` and `src/server/rp_table.py` expose two overseer-read
GET routes: `/provenance-join` and `/provenance-join/rerun`. The host supplies
the join through `host.src.provenance.evidence_join`. Preview never queues a
job. `test/test_provenance_join.py` and `test/fixtures/route_golden.json` cover
the routes.

## Native caption review

The app adds `src/dashboard/review/caption_bundles.py` and
`src/dashboard/review/caption_review.py` after the pin. The bindings in
`src/server/rp_handlers.py` and `src/server/rp_table.py` expose three private
reads and one audited write under `/caption-review/`. The save in
`src/server/rp_handler.py` uses the 1 MiB annotation limit. The host supplies
the tag checks, caption scan and image decoder through
`host.src.review.caption_review`. The control routes remain discoverable
on a standalone installation. `test/test_caption_review.py` and
`test/fixtures/route_golden.json` cover the routes and their access levels.

## Native Ballot & Review Hub (UI-OVERHAUL-02 / #637)

The app adds `src/dashboard/review/ballots.py` with bindings in
`src/server/rp_handlers.py` and `src/server/rp_table.py` exposing three
overseer-read routes (`GET /ballots`, `GET /ballots/{slug}`,
`GET /ballots/{slug}/image`) and two audited overseer writes
(`POST /ballots/{slug}/vote`, `POST /ballots/{slug}/export`). Source manifests
are read-only and votes append to local JSONL under
`$ROGUE_PLAY_DATA/ballots/votes/`. `test/test_ballots.py` and
`test/fixtures/route_golden.json` cover the routes and access levels.

## Practice drills (HITL-DASH / #650)
The app adds `src/dashboard/practice_drills.py` with bindings in
`src/server/rp_handlers.py` and `src/server/rp_table.py` exposing two
overseer-read routes (`GET /practice-drills`, `GET /practice-drills/{slug}`)
and one audited overseer write (`POST /practice-drills/{slug}/submit`).
Cross writes the attempt; Lean, HiGHS and a shortest-path check score it.
A wrong answer is stored unchanged. `test/test_practice_drills.py` and
`test/fixtures/route_golden.json` cover scoring and route access.

## Today

`src/server/rp_table.py` binds the daily summary and four audited writes
for habit check-ins, inbox capture, task status and card grading.
`test/test_today.py` and `test/fixtures/route_golden.json` cover the routes.

## Card designer (#643)

`src/dashboard/overseer/economy.py` adds card templates, evaluation and draft
storage. The routes under `/economy/cards` restrict draft saves to the overseer.
`test/test_operations.py` checks the card operations.

## Hands-on time log (#653)
The app adds `src/dashboard/time_log.py` after the pin. The bindings in
`src/server/rp_handlers.py` and `src/server/rp_table.py` expose `GET /time-log`
and the overseer writes `PUT /time-log` and `DELETE /time-log`. Cross enters
each day's hand and delegated minutes; an unrecorded day stays empty. The store
is `$ROGUE_PLAY_DATA/dashboard/time_log.json`. `test/test_time_log.py` and
`test/fixtures/route_golden.json` cover the routes and access levels.

## Agent Traces

The app adds `src/dashboard/telemetry/agent_traces.py` and
`src/dashboard/telemetry/agent_traces_artifacts.py` after the pin. The bindings in
`src/server/rp_handlers.py` and `src/server/rp_table.py` expose five overseer-read
GET routes under `/api/telemetry/agent-traces/`. `test/test_agent_traces_routes.py`
and `test/fixtures/route_golden.json` cover the routes and their access levels.

## Rogue Play harness integration

Rogue Play owns the tests of its `harness/` that drive this app:
`harness/test/test_control_research_exp.py`, `test_control_style_lab_score_extra.py` and
`test_control_style_lab_significance.py`. Their fake-process fixtures stay there.
This app's `control/test/_research_util.py` supplies the fixtures used by its own tests.

## The Rust sources

Docstrings that cite Rust files (`port of crates/hub/src/...`, `src-tauri/src/...`)
are history: lanes R2 and X2 deleted `crates/{hub,cli,claude,mcp}` and `src-tauri/`. They are at
commit `fd1d01ee`.
