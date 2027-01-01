# Second-Mind native port — feature map

Agent-Assistants is the daily-driver app. Second-Mind capabilities land as Qt
screens and Python control services in this repo (native port, not a Tauri
embed). CozoDB stays the knowledge store, reached from Python through pycozo /
cozo-embedded. This page is the skeleton the docs lane owns: every Second-Mind
feature, its Agent-Assistants destination, and the lane that implements it.

Source snapshot: Second-Mind `7cc17f3`. The machine-readable catalog is
[`control/src/agents/docs/sm_merge.py`](../../../control/src/agents/docs/sm_merge.py);
the table below must match `markdown_table()` (enforced by
`control/test/test_sm_merge.py`).

Historical Second-Mind master roadmap (release cuts, vision, phase checklists):
[`research/second-mind-roadmap.md`](../research/second-mind-roadmap.md). Work
packages: [`WORK_PACKAGES.md`](../WORK_PACKAGES.md). Lab decision record:
[`research/lab/ADR-001-lab-architecture.md`](../research/lab/ADR-001-lab-architecture.md).
Repo ADR: [`docs/adr/0005-second-mind-native-port.md`](../../adr/0005-second-mind-native-port.md).

## Native-port rules

- **Reuse screens.** editor, library, research, review, search, ca_memory,
  ca_journal, ca_schedule, and ca_tasks already overlap. Extend them. Do not
  add a parallel knowledge-archive shell.
- **Agent-Assistants conventions win** on layout, routing, Qt/Python
  boundaries, and HTTP `/ca/` routes. Second-Mind keeps the capability.
- **Rust from Second-Mind is reimplemented** in Python (control / workers) or
  C++ (UI-side). The Tauri/React tree does not come over.
- **Stay in lane.** Shared registration points (CMake, screen registry, route
  table, pyproject) are additive and belong to the owning lane.
- **Whiteboard** is the one product surface with no existing screen; that lane
  adds `dashboard/src/screens/whiteboard` and the CMake row (see the Whiteboard
  section below).

## Lanes

| Lane | Capability tracks | Extend these screens / packages |
| ---- | ----------------- | ------------------------------- |
| vault/editor | [`editor.md`](editor.md) | `editor`, `library` |
| graph/cozo/embeddings | [`graph_db.md`](graph_db.md), [`graph_viz.md`](graph_viz.md), [`ai_intelligence.md`](ai_intelligence.md) | `ca_memory`, `search`; `schemas/`; `control/src/agents/workers` |
| planner/recurrence/review | [`planner.md`](planner.md), [`cognitive_features.md`](cognitive_features.md), [`android.md`](android.md), [`agent_integration.md`](agent_integration.md) | `ca_tasks`, `ca_board`, `ca_schedule`, `ca_journal`, `ca_overview`, `review`, `stats`, `ca_orchestrate`; `android/` |
| whiteboard | [`whiteboard.md`](whiteboard.md) | new `dashboard/src/screens/whiteboard` |
| lab | [`lab.md`](lab.md) | `research`, `workbench` |
| plugins+web-clipper | [`plugins.md`](plugins.md) | `plugins/`, `extensions/web-clipper/` |
| middleware cas/ai/export+taskbar/reminders | [`app_shell.md`](app_shell.md), [`docs/api/sphinx.md`](../../api/sphinx.md) | dashboard tray/taskbar; `control/src/agents/workers` (CAS, export) |

Agent dispatch (V1-13) is in-process: this repository *is* the orchestrator.
Drop the cross-app Coding-Assistants socket from
[`agent_integration.md`](agent_integration.md).

## Feature map

| ID | Feature | Second-Mind source | Agent-Assistants destination | Lane |
| -- | ------- | ------------------ | ---------------------------- | ---- |
| `SC-01` | Desktop app shell | `frontend/` | `dashboard/` | middleware cas/ai/export+taskbar/reminders |
| `SC-02` | CozoDB store and migrations | `frontend/src-tauri/src/db/` | `schemas/; control/src pycozo` | graph/cozo/embeddings |
| `SC-03` | Lint and format tooling | `frontend/; frontend/src-tauri/` | `justfile` | middleware cas/ai/export+taskbar/reminders |
| `SC-04` | IPC command skeleton | `frontend/src-tauri/src/commands/` | `control/src/agents/routes/` | middleware cas/ai/export+taskbar/reminders |
| `SC-05` | Multi-window / surface strip | `frontend/src-tauri/` | `dashboard shell + taskbar` | middleware cas/ai/export+taskbar/reminders |
| `A1-01` | Planner schema and readiness rules | `schemas/; frontend/src-tauri/src/planner/` | `schemas/; dashboard/src/screens/ca_tasks` | graph/cozo/embeddings |
| `A1-02` | Planner state history and undo | `schemas/; frontend/src-tauri/src/planner/` | `schemas/; dashboard/src/screens/ca_tasks` | planner/recurrence/review |
| `A1-03` | Extended planner schema (sessions, habits) | `schemas/` | `schemas/` | graph/cozo/embeddings |
| `A1-04` | Task and project commands | `frontend/src-tauri/src/planner/` | `dashboard/src/screens/ca_tasks` | planner/recurrence/review |
| `A1-05` | Headquarters first screen | `frontend/src/` | `dashboard/src/screens/ca_overview` | planner/recurrence/review |
| `A1-06` | Task list, Inbox, project outline | `frontend/src/planner/` | `dashboard/src/screens/ca_tasks` | planner/recurrence/review |
| `A1-07` | Kanban with blocked/ready | `frontend/src/planner/` | `dashboard/src/screens/ca_board` | planner/recurrence/review |
| `A1-08` | Habit model and logging | `frontend/src-tauri/src/planner/` | `dashboard/src/screens/ca_schedule; schemas/` | planner/recurrence/review |
| `A1-09` | Habit check-in grid | `frontend/src/planner/` | `dashboard/src/screens/ca_schedule` | planner/recurrence/review |
| `A1-10` | Work timer and time credit | `frontend/src-tauri/src/planner/` | `dashboard/src/screens/ca_tasks` | planner/recurrence/review |
| `A1-11` | Calendar views, compact month, agenda | `frontend/src/planner/` | `dashboard/src/screens/ca_schedule` | planner/recurrence/review |
| `A1-12` | Recurrence engine | `frontend/src-tauri/src/planner/` | `control/src recurrence; dashboard/src/screens/ca_schedule` | planner/recurrence/review |
| `A1-13` | ICS import and export | `frontend/src-tauri/src/fs/` | `control/src; dashboard/src/screens/ca_schedule` | planner/recurrence/review |
| `A1-14` | Tray lifecycle and UI-closed reminders | `frontend/src-tauri/` | `dashboard tray / OS notifications` | middleware cas/ai/export+taskbar/reminders |
| `A1-15` | Early-start planning inputs | `frontend/src/planner/` | `dashboard/src/screens/ca_tasks` | planner/recurrence/review |
| `A1-16` | Live Markdown vault and note index | `frontend/src-tauri/src/fs/; schemas/` | `dashboard/src/screens/editor; schemas/` | vault/editor |
| `A1-17` | Hybrid vault sync and two-writer merge | `frontend/src-tauri/src/fs/` | `dashboard/src/screens/editor` | vault/editor |
| `A1-18` | Plain Markdown editor + backlinks | `frontend/src/editor/` | `dashboard/src/screens/editor` | vault/editor |
| `A1-19` | Adopt existing Obsidian vault | `frontend/src-tauri/src/fs/` | `dashboard/src/screens/editor` | vault/editor |
| `A1-20` | Command palette, capture, shortcuts | `frontend/src/` | `dashboard/src/screens/editor` | vault/editor |
| `A1-21` | Global hotkey jot into Inbox | `frontend/src-tauri/` | `dashboard tray jot` | middleware cas/ai/export+taskbar/reminders |
| `A1-22` | Daily journal and shutdown screen | `frontend/src/planner/; frontend/src/editor/` | `dashboard/src/screens/ca_journal` | planner/recurrence/review |
| `A1-23` | Persistent taskbar of open surfaces | `frontend/src/` | `dashboard shell taskbar` | middleware cas/ai/export+taskbar/reminders |
| `A1-24` | First-run wizard and settings | `frontend/src/` | `dashboard/src/screens/ca_settings` | middleware cas/ai/export+taskbar/reminders |
| `A1-25` | Slice-1 quality gate | `docs/moon/acceptance/` | `docs/moon/acceptance/` | middleware cas/ai/export+taskbar/reminders |
| `A1-26` | Optional gamification | `frontend/src/planner/` | `dashboard/src/screens/stats` | planner/recurrence/review |
| `A2-01` | Stats dashboard (hours per project/habit) | `frontend/src/planner/` | `dashboard/src/screens/stats` | planner/recurrence/review |
| `A2-02` | Day board | `frontend/src/planner/` | `dashboard/src/screens/ca_board` | planner/recurrence/review |
| `A2-03` | Rich Markdown editor core | `frontend/src/editor/` | `dashboard/src/screens/editor` | vault/editor |
| `A2-04` | Rendered inline and display LaTeX | `frontend/src/editor/` | `dashboard/src/screens/editor` | vault/editor |
| `A2-05` | Stable anchors / linkable spans | `frontend/src/editor/; schemas/` | `dashboard/src/screens/editor; schemas/` | vault/editor |
| `A2-06` | Editor navigation history and settings | `frontend/src/editor/` | `dashboard/src/screens/editor` | vault/editor |
| `V1-01` | PDF intake and detached reader | `frontend/src/editor/` | `dashboard/src/screens/library` | vault/editor |
| `V1-02` | Experiments, papers, limitations | `schemas/; frontend/src/` | `dashboard/src/screens/library; dashboard/src/screens/research; schemas/` | graph/cozo/embeddings |
| `V1-03` | Dormant experiments / MIGHT_UNBLOCK | `schemas/` | `schemas/; dashboard/src/screens/ca_memory` | graph/cozo/embeddings |
| `V1-04` | Zero-config local embeddings | `frontend/src-tauri/src/ai/` | `control/src/agents/workers; schemas/ HNSW` | graph/cozo/embeddings |
| `V1-05` | Spatial whiteboard | `frontend/src/whiteboard/` | `dashboard/src/screens/whiteboard` | whiteboard |
| `V1-06` | Deep Work flow | `frontend/src/planner/` | `dashboard/src/screens/ca_tasks` | planner/recurrence/review |
| `V1-07` | Planning proposals and assistance | `frontend/src/planner/` | `dashboard/src/screens/ca_tasks` | planner/recurrence/review |
| `V1-08` | Review queue with FSRS | `frontend/src-tauri/; frontend/src/` | `dashboard/src/screens/review` | planner/recurrence/review |
| `V1-09` | Starred cards in the editor | `frontend/src/editor/` | `dashboard/src/screens/editor` | vault/editor |
| `V1-10` | Graph hygiene / Graph Health | `frontend/src-tauri/src/db/` | `dashboard/src/screens/ca_memory; dashboard/src/screens/search` | graph/cozo/embeddings |
| `V1-11` | Unstucking nudges | `frontend/src/` | `dashboard/src/screens/ca_overview` | planner/recurrence/review |
| `V1-12` | Area dashboards | `frontend/src/` | `dashboard/src/screens/research` | lab |
| `V1-13` | Agent dispatch and run lifecycle | `frontend/src/; roadmaps/agent_integration.md` | `dashboard/src/screens/ca_orchestrate` | planner/recurrence/review |
| `V1-14` | Context export and knowledge writeback | `frontend/src-tauri/` | `dashboard/src/screens/editor; schemas/; dashboard/src/screens/ca_orchestrate` | vault/editor |
| `V1-15` | Provider permissions for delegated work | `frontend/src/` | `dashboard/src/screens/ca_settings` | planner/recurrence/review |
| `V1-16` | Cozo/PDF snapshots and graph export | `frontend/src-tauri/src/fs/` | `control/src; control/src/agents/workers` | middleware cas/ai/export+taskbar/reminders |
| `V1-17` | Trash, undo, note version history | `frontend/src-tauri/; frontend/src/editor/` | `dashboard/src/screens/editor` | vault/editor |
| `V1-18` | Note export and settings round-trip | `frontend/src-tauri/src/fs/` | `dashboard/src/screens/editor; control/src/agents/workers` | middleware cas/ai/export+taskbar/reminders |
| `V1-19` | Plugin sandbox | `plugins/; frontend/src/plugins/` | `plugins` | plugins+web-clipper |
| `V1-20` | Reference plugins and data attachments | `plugins/` | `plugins` | plugins+web-clipper |
| `V1-21` | Web clipper | `extensions/web-clipper/` | `extensions/web-clipper` | plugins+web-clipper |
| `V1-22` | Android Today, agenda, tasks | `android/ (proposed)` | `android` | planner/recurrence/review |
| `V1-23` | Android habits, timers, time credit | `android/ (proposed)` | `android` | planner/recurrence/review |
| `V1-24` | Android UI-closed notifications | `android/ (proposed)` | `android` | middleware cas/ai/export+taskbar/reminders |
| `V1-25` | Own-device desktop/phone sync | `android/; frontend/src-tauri/` | `docs/moon/roadmaps/cloud_sync.md; android/` | planner/recurrence/review |
| `V1-26` | Images, media, Mermaid in notes | `frontend/src/editor/` | `dashboard/src/screens/editor` | vault/editor |
| `V1-28` | Inline edge creation and property panels | `frontend/src/editor/; schemas/` | `dashboard/src/screens/editor; dashboard/src/screens/ca_memory` | graph/cozo/embeddings |
| `V11-01` | Connections View | `frontend/src/graph/; frontend/src-tauri/src/ai/` | `dashboard/src/screens/ca_memory; dashboard/src/screens/search` | graph/cozo/embeddings |
| `V11-02` | Research Log | `frontend/src/` | `dashboard/src/screens/research` | lab |
| `V11-03` | Idea Incubator | `frontend/src/; schemas/` | `dashboard/src/screens/ca_memory; schemas/` | graph/cozo/embeddings |
| `LT-01` | Clickable graph view | `frontend/src/graph/` | `dashboard/src/screens/ca_memory` | graph/cozo/embeddings |
| `LT-02` | Semantic zoom | `frontend/src/graph/` | `dashboard/src/screens/ca_memory` | graph/cozo/embeddings |
| `LT-03` | Full research edge ontology | `schemas/` | `schemas/` | graph/cozo/embeddings |
| `LT-04` | Time-travel query UI | `frontend/src-tauri/src/db/` | `dashboard/src/screens/ca_memory` | graph/cozo/embeddings |
| `LT-05` | Ollama embeddings and semantic search | `frontend/src-tauri/src/ai/` | `control/src/agents/workers; dashboard/src/screens/search` | graph/cozo/embeddings |
| `LT-06` | GraphRAG pipeline | `frontend/src-tauri/src/ai/` | `control/src/agents/workers` | graph/cozo/embeddings |
| `LT-07` | GNN link prediction | `middleware/src/second_mind/ai/` | `control/src/agents/workers` | middleware cas/ai/export+taskbar/reminders |
| `LT-08` | Translation engine / abstract edges | `frontend/src-tauri/src/ai/` | `control/src/agents/workers` | graph/cozo/embeddings |
| `LT-09` | LLM planning intelligence | `frontend/src-tauri/src/ai/` | `dashboard/src/screens/ca_orchestrate` | planner/recurrence/review |
| `LT-10` | Math-Graphs and SymPy CAS | `middleware/src/second_mind/cas/` | `control/src/agents/workers` | middleware cas/ai/export+taskbar/reminders |
| `LT-11` | Knowledge Compass and Reading Paths | `frontend/src/` | `dashboard/src/screens/library; dashboard/src/screens/ca_memory` | graph/cozo/embeddings |
| `LT-12` | Hypothesis / experiment lineage | `frontend/src/` | `dashboard/src/screens/research` | lab |
| `LT-13` | In-editor code execution | `frontend/src/editor/; middleware/` | `dashboard/src/screens/editor` | vault/editor |
| `LT-14` | Zotero/BibTeX import and watched folder | `frontend/src/` | `dashboard/src/screens/library` | vault/editor |
| `LT-15` | Document Composer | `frontend/src/editor/` | `dashboard/src/screens/editor` | vault/editor |
| `LT-16` | Concept-to-code tracking | `frontend/src-tauri/` | `schemas/; dashboard/src/screens/ca_memory` | graph/cozo/embeddings |
| `LT-17` | Proof of Work summaries | `frontend/src/` | `dashboard/src/screens/research` | lab |
| `LT-18` | Plugin API extensions | `plugins/` | `plugins` | plugins+web-clipper |
| `LT-19` | Performance and polish | `frontend/; frontend/src-tauri/` | `dashboard/; control/` | middleware cas/ai/export+taskbar/reminders |
| `LT-20` | Android agents follow-up | `android/` | `android` | planner/recurrence/review |
| `LAB-01` | Lab surface scaffold | `frontend/src/lab/` | `dashboard/src/screens/research` | lab |
| `LAB-02` | Pinned WSmart-Route contract schemas | `schemas/contracts/` | `schemas/contracts/` | lab |
| `LAB-03` | Claim records and promotion rules | `schemas/; docs/moon/research/lab/ADR-001-lab-architecture.md` | `docs/moon/research/lab/ADR-001-lab-architecture.md; vault #Claim notes` | lab |
| `LAB-04` | Virtual vault mounts | `frontend/src-tauri/src/fs/` | `dashboard/src/screens/editor; schemas/` | lab |
| `LAB-05` | Lab schema migration and run-bundle import | `schemas/; frontend/src-tauri/src/lab/` | `schemas/; dashboard/src/screens/research` | lab |
| `LAB-06` | LAB1 CLI one-shots | `frontend/src-tauri/` | `control/src/agents/cli/` | lab |
| `LAB-07` | Module-graph editor | `frontend/src/lab/` | `dashboard/src/screens/workbench` | lab |
| `LAB-08` | Figures bound to run ids | `frontend/src/lab/` | `dashboard/src/screens/research` | lab |
| `MW-CAS` | SymPy CAS HTTP server | `middleware/src/second_mind/cas/` | `control/src/agents/workers` | middleware cas/ai/export+taskbar/reminders |
| `MW-AI` | GNN training / ONNX export utilities | `middleware/src/second_mind/ai/` | `control/src/agents/workers` | middleware cas/ai/export+taskbar/reminders |
| `MW-API` | Sphinx / mkdocstrings Python API pages | `docs/sphinx/; docs/api/` | `docs/sphinx/; docs/api/` | middleware cas/ai/export+taskbar/reminders |
| `DOC-LAB` | Lab research, proposals, ADR-001 | `docs/moon/research/lab/` | `docs/moon/research/lab/` | lab |
| `DOC-KG` | Knowledge-graph research report | `docs/moon/research/Digital Second Mind Knowledge Graph Development.md` | `docs/moon/research/` | graph/cozo/embeddings |

## Canonical priority

One list, in [`ROADMAP.md`](../ROADMAP.md). Knowledge-archive work is item 5,
after the Hub memory / comms / platform / desktop-UI foundation and before A2A.
Inside item 5 the Second-Mind [release cuts](../ROADMAP.md#release-cuts) still
apply: Milestone A slice 1 (calendar + HQ + vault), slice 2 (stats, day board,
math editor), v1 (papers, whiteboard, Review, clipper, phone HQ), v1.1
(Connections, Research Log, Idea Incubator), Lab in parallel on ADR-001 gates.

Existing P0 tracks (wiki memory M8–M17, typed messaging C17–C22) stay proposed
and still cite the now-in-repo lab report
[`research/lab/reports/coding-assistants.md`](../research/lab/reports/coding-assistants.md).

## What this lane ported

| Second-Mind source | Agent-Assistants destination |
| ------------------ | ---------------------------- |
| `docs/moon/research/lab/` (README, ADR-001, 10 proposals, 4 reports) | `docs/moon/research/lab/` |
| `docs/moon/research/Digital Second Mind Knowledge Graph Development.md` | same path under `docs/moon/research/` |
| `docs/moon/ROADMAP.md` | merged into `docs/moon/ROADMAP.md`; full text at `docs/moon/research/second-mind-roadmap.md` |
| `docs/CHANGELOG.md` (SM) | `docs/moon/research/second-mind-changelog.md` (historical) |
| `docs/moon/WORK_PACKAGES.md` | `docs/moon/WORK_PACKAGES.md` |
| `docs/moon/roadmaps/*.md` (12 module tracks) | `docs/moon/roadmaps/` with provenance banners |
| `docs/moon/verification.md`, `docs/moon/acceptance/` | same paths (historical SM checks; AA gate remains `just verify`) |
| `docs/sphinx/`, `docs/api/` | `docs/sphinx/`, `docs/api/` retargeted at control workers |
| ADR-001 | kept as the lab record; adopted by `docs/adr/0005-second-mind-native-port.md` |
| `.agent` skills `add-db-migration`, `add-editor-extension`, `add-graph-view` | rewritten for Qt/Python/Cozo (Tauri skills dropped) |
| Feature catalog | `control/src/agents/docs/sm_merge.py` + `control/test/test_sm_merge.py` |

## Plugins and web clipper

**Lane:** plugin loader, reference plugins, Manifest V3 web clipper.

### Ported

| Second-Mind | Agent-Assistants |
| --- | --- |
| `frontend/src-tauri/src/plugins.rs` (discover, grants, read-only Datalog, paper notes) | `control/src/agents/plugins/` (`manifest.py`, `grants.py`, `datalog.py`, `paper.py`, `host.py`, `loader.py`) |
| `frontend/src-tauri/src/plugins/metadata.rs` | `control/src/agents/plugins/metadata.py` (https allow-list, recorded transport in tests) |
| `frontend/src-tauri/src/commands/plugins.rs` | `control/src/agents/routes/plugins.py` (`/ca/plugins`) |
| `frontend/src/plugins/permissions.ts` | `control/src/agents/plugins/permissions.py` |
| `plugins/paper-importer/` (JS worker) | `plugins/paper-importer/` (Python `importer.py` + the same recorded fixtures) |
| `plugins/data-viz/` | `plugins/data-viz/viz.py` |
| `plugins/example-data-viz/` | none: the placeholder was deleted on 2026-12-16; `plugins/data-viz/` replaces it |
| `frontend/src-tauri/src/clip_server.rs`, `vault/clip.rs`, `commands/clipper.rs` | `control/src/agents/clipper/` + `control/src/agents/routes/clipper.py` (`POST /ca/clipper/clip`) |
| `extensions/web-clipper/` | `extensions/web-clipper/` (posts to the control service, default port **8878**, path `/ca/clipper/clip`) |
| `schemas/029_web_clip.cozo` | `schemas/029_web_clip.cozo` (for the knowledge lane's Cozo migrator) |

User-installable plugins live in `<CA_HOME>/plugins/<name>/`. Bundled reference plugins
are discovered from the repo `plugins/` tree when they have a `plugin.json` (Blender /
Krita / … bridges do not, so they stay out of this loader). Grants default to none
and are stored in `<CA_HOME>/plugins/grants.json`.

The clipper is an **OPEN** control route: the extension is not a dashboard account.
It sends the bearer token in `<CA_HOME>/clipper.token`. Preview (`commit: false`)
does not write; `commit: true` files a `#WebClip` markdown note under
`<CA_HOME>/vault/clips/`.

Shared registration points touched additively:

- `control/src/agents/routes/plugins.py` and `clipper.py` (new families; auto-discovered)
- `control/src/server/handler.py` (clipper extension Origin/CORS exception; `Request.authorization`)
- `control/src/shared/request.py` (`authorization` field, default empty)
- `control/test/test_route_table.py` (OPEN set is `/health` and `/ca/clipper/clip`)

### Left

- **Cozo / vault lane:** `queryDatalog` and the live `web_clip` relation. This lane
  stubs notes as markdown under `<CA_HOME>/vault` and writes `web_clips.json` as a
  stand-in for schema 029. Swap `knowledge.FileVault` for pycozo in a worker.
- **Dashboard settings UI:** plugin grants and clipper token/port are on the
  existing Settings screen's **Plugins & clipper** tab. Grant changes use
  `PUT /ca/plugins/{name}/grants`; the token is concealed until explicit reveal.
- **UI slots in Qt:** `registerUISlot` stores HTML on the host. The research /
  editor screens should render `sidebar:bottom` (paper importer) and
  `experiment-panel:data-viz` when those lanes take it.
- **JS Web Worker sandbox:** plugins are Python modules loaded by the control
  service (native port). There is no Blob-URL worker.
- **Paper PDF intake / PaperShelf:** owned by the papers/library lane; this lane
  only creates `#Paper` notes from DOI/arXiv metadata.

### Tests

- `control/test/test_plugins_loader.py`
- `control/test/test_plugins_datalog.py`
- `control/test/test_plugins_metadata.py`
- `control/test/test_plugins_paper_importer.py`
- `control/test/test_plugins_data_viz.py`
- `control/test/test_plugins_routes.py`
- `control/test/test_clipper_extract.py`
- `control/test/test_clipper_routes.py`
- `control/test/test_request_gate.py` (extension Origin on `/ca/clipper/clip`)

## Where it lives

- Merge map (this file) and capability tracks: `docs/moon/roadmaps/`
- Lab research: `docs/moon/research/lab/`
- Lab control + Research Lab tab: `control/src/agents/lab/`, `control/src/agents/routes/lab.py`, `dashboard/src/screens/research/research_lab_*`
- Catalog / tests: `control/src/agents/docs/`, `control/test/test_sm_merge.py`
- Plugin loader and clipper: `control/src/agents/plugins/`, `control/src/agents/clipper/`
- Extension: `extensions/web-clipper/` (Manifest V3; posts to `POST /ca/clipper/clip`)
- Schema drop point: `control/src/knowledge/schemas/` (runtime migrations) and repo-root `schemas/` (clipper 029 drop)
- Cozo store, graph, embeddings: `control/src/knowledge/`, `control/src/agents/workers/knowledge/`, `/ca/knowledge`, `dashboard/src/screens/ca_graph/`
- CAS worker, vault export, reminders: `control/src/agents/workers/cas/`,
  `control/src/agents/vault_export/`, `control/src/agents/reminders.py`
- Whiteboard: `control/src/agents/whiteboard/`, `control/src/agents/routes/whiteboard.py`,
  `dashboard/src/screens/whiteboard/`

## What is left

- **Other lanes** implement the remaining rows in the feature map (FSRS,
  Qt editor math, …). Knowledge store / graph / embeddings, vault notes,
  plugins/clipper, middleware CAS/export/reminders, and whiteboard have their
  own sections in this file. `V1-19`–`V1-21` (plugin sandbox, reference plugins,
  web clipper) landed as Python control-service modules and the Manifest V3
  extension; Qt grant UI and slot rendering remain.
- **`.cozo` scripts** for the knowledge store live in
  `control/src/knowledge/schemas/` (see the knowledge-store section). Repo-root
  `schemas/` still holds the clipper 029 drop and READMEs.
- **CMake / pyproject** stay untouched here so parallel PRs merge. The route
  table gained additive `plugins.py` and `clipper.py` families.
- **Whiteboard (`V1-05`)** landed as `dashboard/src/screens/whiteboard` and
  `/ca/whiteboard`; leftovers are in the Whiteboard section below.
- **Sphinx autoapi** points at `control/src/agents/workers/` (CAS is there;
  GNN/ONNX export is still the placeholder in `control/src/agents/ai_export.py`).
- **SM verification packages VS-03–VS-06** (schema registry, Tauri IPC names,
  shared TS/Rust vocabulary) need Qt/Python replacements; do not resurrect
  `invoke()` checks.
- **Live tray / Android HQ** still need owner devices; imported X11 evidence is
  historical. The reminder engine and status-bar pill are in the middleware
  section below.
- Module roadmaps still mention CodeMirror, tldraw, Sigma.js, and Tauri paths
  as the *source* capability. Implementation must follow the destination
  column, not those stacks.

## Stubs from the docs import

| Stub | Lane |
| ---- | ---- |
| `schemas/README.md`, `schemas/contracts/README.md` | graph/cozo/embeddings, lab |
| `control/src/agents/docs/sm_merge.py` | docs (catalog only; no `/ca` route) |

---

## Knowledge store, graph, embeddings

Foundation lane. Other lanes call `src.knowledge.store` or the
`/ca/knowledge` routes; they do not open Cozo themselves.

The vault lane still talks to `src.agents.knowledge` (`KnowledgeStore` +
in-memory stub). Lab talks to `src.agents.lab.cozo.Index`. Wiring those
protocols onto this Cozo engine is follow-up, not a second store.

### What this lane ported

- All 25 Second-Mind `schemas/*.cozo` scripts (numbering gaps 8, 14, 22, 26
  kept as in Second-Mind).
- The Rust migration runner (blank-line statement split, ledger,
  resume-after-failure).
- Notes / cards CRUD, typed v1 edges, star-topology hyperedges, FTS, and the
  384-d semantic index (HNSW `semantic_index:vec` and `:notes`).
- Schema 018 Claim fields and schema 029 `web_clip` through the migration
  runner, covered by an in-process Cozo regression test.
- Schema 030 native protocol fields plus `CozoVaultStore` and `CozoLabIndex`
  adapters through the knowledge worker; vault defaults to Cozo and lab
  defaults to the Cozo index, with in-memory test doubles retained.
- A Qt **Graph** screen (`ca-graph`) that reuses `MemoryGraphView` from
  ca-memory instead of standing up a second graph widget or Atlas graph3d.

Production embeddings in Second-Mind were `bge-small-en-v1.5` (ONNX). This
port ships the hashed-word FakeEmbedder (same 384-d layout) so tests and the
worker run without a model file. MiniLM / bge is an optional later swap.

### Where it lives

| Second-Mind | Agent-Assistants |
| --- | --- |
| `schemas/*.cozo` | `control/src/knowledge/schemas/` |
| `frontend/src-tauri/src/db/migrations.rs` | `control/src/knowledge/migrations.py` (catalog + splitter) and `control/src/agents/workers/knowledge/engine.py` (apply) |
| `frontend/src-tauri/src/db/mod.rs` | `control/src/agents/workers/knowledge/engine.py` |
| `frontend/src-tauri/src/graph/edges.rs` | `control/src/agents/workers/knowledge/graph.py` |
| `frontend/src-tauri/src/embeddings/mod.rs` (FakeEmbedder, cosine) | `control/src/knowledge/embeddings.py` |
| `frontend/src-tauri/src/embeddings/index.rs` + `engine.rs` (HNSW index, similar/search) | `control/src/agents/workers/knowledge/semantic.py` |
| Vault note put + `note_search` FTS | `control/src/agents/workers/knowledge/notes.py` (body stored in FTS; vault files are the vault lane) |
| Review-card rows | `control/src/agents/workers/knowledge/cards.py` (FSRS scheduling is another lane) |
| JSON-RPC / Tauri commands | `control/src/knowledge/store.py` (stdlib client) and `control/src/agents/routes/knowledge.py` (`/ca/knowledge/*`) |
| Graph neighbourhood UI | `dashboard/src/screens/ca_graph/` (Qt-free core + screen; draws through `ca_memory` `MemoryGraphView`) |

Control stays standard-library only. pycozo / cozo-embedded run in the
`knowledge` worker (`python -m src.agents.workers.knowledge`). Default
database: `<CA_HOME>/knowledge/store.db`.

Python API other lanes should call:

```python
from src.knowledge import store
note = store.create_note("Lemma", "body")
store.create_link(note["id"], other["id"], "related")
store.create_hyperedge([note["id"], other["id"]], title="joint")
hits = store.search("lemma")
near = store.search_semantic("sparse gradients")
graph = store.neighborhood(note["id"], depth=2)
```

HTTP (auto-discovered from `control/src/agents/routes/knowledge.py`):

| Method | Path | Role |
| --- | --- | --- |
| GET | `/ca/knowledge/status` | ANY |
| GET | `/ca/knowledge/vocabulary` | ANY |
| GET/POST | `/ca/knowledge/notes` | ANY |
| GET/PATCH/DELETE | `/ca/knowledge/notes/{id}` | ANY |
| GET | `/ca/knowledge/notes/{id}/similar` | ANY |
| GET/POST | `/ca/knowledge/cards` | ANY |
| GET/PATCH/DELETE | `/ca/knowledge/cards/{id}` | ANY |
| GET/POST | `/ca/knowledge/links` | ANY |
| DELETE | `/ca/knowledge/links/{id}` | ANY |
| POST/GET/DELETE | `/ca/knowledge/hyperedges[/{id}]` | ANY |
| GET | `/ca/knowledge/graph?node_id=&depth=` | ANY |
| GET | `/ca/knowledge/search?query=` | ANY |
| GET | `/ca/knowledge/search/semantic?query=` | ANY |
| POST | `/ca/knowledge/reindex` | OVERSEER |

Writes publish `hub:knowledge-changed`. The existing SQLite hub graph
(`control/src/graph/`) is unchanged.

### What is left

- Wire the plugin/web-clipper, whiteboard, and planner/review protocols onto
  the native store API. Vault and lab adapters are wired; their JSON/file
  authorities remain unchanged.
- Vault file IO: note bodies still live in `note_search`, not Markdown on
  disk. Mounts, sync, and the editor lane own that.
- Production embedder (`bge-small-en-v1.5` / MiniLM ONNX) in place of the
  hashed-word FakeEmbedder; block-level (`anchor`) rows in `semantic_index`.
- Graph hygiene UI, duplicate dismissal, dormant search (schema is migrated;
  no Python API yet).
- FSRS card scheduling and the review screen (cards CRUD only).
- Planner XP backfill (`xp_award_backfill_pending` is created; the Rust
  backfill that needs the local UTC offset is not ported).
- Import of an existing Second-Mind `.db` / vault tree.
- TUI / CLI commands for the knowledge store.
- 3D knowledge graph (Atlas graph3d is lore, not this store). The 2D Graph
  screen is the current surface.

### Tests

- `control/test/test_knowledge_migrations.py` — catalog, splitter (no Cozo).
- `control/test/test_knowledge_embeddings.py` — FakeEmbedder (no Cozo).
- `control/test/test_knowledge_store.py` — in-process Cozo CRUD, links,
  hyperedges, semantic search, native vault/lab worker round-trips (skips
  without pycozo).
- `control/test/test_knowledge_routes.py` — HTTP round-trip through the
  worker (skips without pycozo).
- `dashboard/test/screens/ca_graph/ca_graph_core_test.cpp` — parse, paths,
  layout mapping.
- `dashboard/test/screens/ca_graph/ca_graph_gui_smoke_test.cpp` — offscreen
  widget (needs Qt 6 Widgets; this VM used the Qt-free `core-only` preset).

---

## Vault and note editing

Port of Second-Mind's Markdown vault on disk, file watching / hybrid sync,
card sources, and the note editor (wiki links, KaTeX math spans, backlinks).
Agent-Assistants already had an **Editor** (image crop) and a **Library**
(workflow catalog). Those screens grew a Notes tab and a vault list instead
of a parallel screen. Until lane m2's Cozo service lands, notes talk to
`control/src/agents/knowledge/` (`KnowledgeStore` + in-memory stub).

### What landed

| Second-Mind | Agent-Assistants |
| --- | --- |
| `frontend/src-tauri/src/vault/mod.rs` (create/update/get/delete/move/list/search/backlinks) | `control/src/agents/vault/notes.py` |
| `frontend/src-tauri/src/vault/frontmatter.rs` | `control/src/agents/vault/frontmatter.py` |
| `frontend/src-tauri/src/vault/anchors.rs` (`^slug`, star card sources) | `control/src/agents/vault/anchors.py` |
| `frontend/src-tauri/src/vault/sync.rs` (EventBurst 400 ms, 45 s poll, keep_mine / keep_theirs / keep_both) | `control/src/agents/vault/sync.py` |
| Vault-facing path checks, SHA-256, atomic write (the non-ICS half of `fs`) | `control/src/agents/vault/paths.py`, `fs.py` |
| Card-source accept | `control/src/agents/vault/cards.py` |
| Wiki links, `$…$` / `$$…$$` math, hashtags | `control/src/agents/vault/markdown.py` and Qt-free `dashboard/src/screens/editor/editor_model.{hpp,cpp}` |
| Tauri IPC `commands/vault.rs` | `control/src/agents/routes/vault.py` (`/ca/vault*`, topic `vault-changed`) |
| Cozo identity / path / links / anchors / conflicts / card sources | `control/src/agents/knowledge/` (`KnowledgeStore` + `InMemoryKnowledgeStore`) |
| Note editor (CodeMirror, wiki click, math, backlinks) | Editor **Notes** tab: `dashboard/src/screens/editor/editor_screen.{hpp,cpp}` |
| Vault note list / folder browse | Library **Vault notes** panel: `dashboard/src/screens/library/library_screen.{hpp,cpp}` (`editor?note=<id>`) |

Writes go to `.md` files (YAML frontmatter + body). The knowledge store
indexes identity, relative path, parsed links, anchors, SHA-256, open
conflicts, and card-source snapshots. Deletes move the file into `.trash/`.
The vault root is stored in `<CA_HOME>/vault.json` so a store reset does not
lose the folder.

The watcher is a stdlib poll (`POLL_INTERVAL_SECS` ≈ 45 s) plus
`EventBurst` debounce. There is no inotify. Own writes are ignored on the
next reconcile so a save does not bounce.

### Tests

- `control/test/test_vault.py` — markdown, frontmatter, create/update/move/trash,
  backlinks, card sources, reconcile, three-way conflict, EventBurst, stdlib-only
  imports
- `control/test/test_vault_routes.py` — HTTP roles and `/ca/vault*` round-trips
- `dashboard/test/screens/editor/editor_core_test.cpp` — wiki / math / hashtag /
  backlink parse and payloads
- `dashboard/test/screens/library/library_core_test.cpp` — vault note list parse
  and filter
- `dashboard/test/screens/editor/editor_gui_smoke_test.cpp` — Notes tab, preview,
  backlinks (needs Qt)
- `dashboard/test/screens/library/library_gui_smoke_test.cpp` — vault list (needs Qt)

Qt-free cores still build under `cmake --preset core-only`.

### What is left (this lane)

- Live KaTeX JS (the preview marks `class="katex-math"` spans; it does not load
  a KaTeX runtime)
- CodeMirror / vim bindings from the Second-Mind editor
- Obsidian vault adopt command (`vault/obsidian.rs`)
- Wiring the in-memory store to lane m2's Cozo service once it merges
  (`knowledge.set_store(...)`)

### Out of lane (other agents)

ICS (`fs/ics`), Cozo JSON export (`fs/data_export`), papers, research fields
beyond frontmatter scalars, whiteboard, web clip, data_files, dormant
`MIGHT_UNBLOCK` graph, mounts, nudges, hygiene, task promotion, planner
edges, FSRS.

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

---

## Research Lab

Port of Second-Mind's Research Lab: agents proposing research directions toward
a goal and suggesting what to learn next, plus the claim lifecycle in
[ADR-001](../research/lab/ADR-001-lab-architecture.md) §4. Lab work runs through
Agent-Assistants' multi-agent orchestrator (`POST /ca/run` /
`src.agents.agent.commands.run_agent_task`) rather than a parallel Tauri
command. Catalog rows: `LAB-01`, `LAB-03`, `V11-02`, `LT-12`, `DOC-LAB`.

### What was ported

| Second-Mind source | Agent-Assistants destination |
| --- | --- |
| `frontend/src-tauri/src/lab/claims.rs` | `control/src/agents/lab/claims.py` |
| `frontend/src-tauri/src/lab/status.rs` | `control/src/agents/lab/status.py` (+ hub agents and provider-CLI probes) |
| `frontend/src-tauri/src/lab/commands.rs` (`lab_status`, `lab_lint_claims`) | `control/src/agents/routes/lab.py` (`GET /ca/lab/status`, `GET /ca/lab/claims`) |
| `frontend/src-tauri/src/lab/fixtures/claims/*.md` | `control/src/agents/lab/fixtures/claims/` |
| `frontend/src/lab/LabSurface.tsx` | `dashboard/src/screens/research/research_lab_panel.{hpp,cpp}` (Lab tab on the existing Research screen) |
| `frontend/src/ipc/lab.ts` JSON shapes | `dashboard/src/screens/research/research_lab_core.{hpp,cpp}` |
| `schemas/018_claim_supertag.cozo` | `control/src/agents/lab/schemas/018_claim_supertag.cozo` |
| `docs/moon/research/lab/ADR-001-lab-architecture.md` §4 (claim lifecycle) | encoded in `claims.py` (same field names, codes, promotion rules) |
| Lab architecture: agents propose directions / what to learn next | `control/src/agents/lab/directions.py`, `goals.py`; `POST /ca/lab/goals/{id}/propose` |

Routes are a new CA family file (`routes/lab.py`). `family_modules()` picks it
up; the Rogue Play `rp_table.py` is untouched. The Research screen gained a
**Lab** tab (`LabTab = 4`) so existing Journals/Runs/Graphs/Bench Lab indices
stay put. CMake lists are additive (`research_lab_core` on `research_core`,
`research_lab_panel` on `research_qt`).

Propose always stores a deterministic heuristic from claim gaps (offline, no
network). When the body includes `config` (the `/ca/run` AgentConfig shape) it
also runs the orchestrator and parses a `directions` JSON array from the role
output. `model_config` is a single `llm_seam` turn. Tests inject
`ScriptedClient` the same way `/ca/run` tests do.

Cozo is a rebuildable index (ADR-001). This lane does not open pycozo /
cozo-embedded (control is stdlib-only). `src.agents.lab.cozo` is a seam:
`MemoryIndex` for tests, `set_index()` for the knowledge-store lane to wire
the real engine. The migrated `#Claim` supertag schema is ready to load.

### Tests

- `control/test/test_lab_claims.py` — port of the Rust `claims.rs` tests, including the three fixture claims (phase 1 exit).
- `control/test/test_lab_status.py` — port of `status.rs`, plus PATH-only provider-CLI probe.
- `control/test/test_lab_directions.py` — heuristic gaps, JSON parse, runner seam, Cozo schema.
- `control/test/test_lab_routes.py` — HTTP, roles, orchestrator propose.
- `dashboard/test/screens/research/research_lab_core_test.cpp` — Qt-free JSON parse and request bodies.
- `dashboard/test/screens/research/research_gui_smoke_test.cpp` — five tabs (Lab last); FakeControl serves `/ca/lab`.

### What is left

- **Cozo engine.** Knowledge-store lane: load `018_claim_supertag.cozo` through
  pycozo in a worker, implement `lab.cozo.Index`, replace the vault walk with
  an indexed `#Claim` query. Virtual vault mounts (ADR-001 §5 / `LAB-04`) are
  that lane.
- **WSmart-Route LAB-05/LAB-06.** Import an archived run into Cozo, `LAB1` CLI,
  `lab-serve`. Status already probes `WSMART_ROUTE_DIR`; this lane does not
  launch WSR.
- **Lean axiom harvest.** `formal: formalized` still records axioms from
  frontmatter; nobody here runs `#print axioms` on a named declaration.
- **Wiki citation lint** (`ca wiki lint`, `verify:` blocks). Memory lane
  (Track W / M8–M17); Lab only refuses proved-prose that fails the three
  promotion fields.
- **Graph editor / `wsr.graph/1` / LAB-07.** Research already has a Graphs tab
  (Comfy workflows). Typed module-graphs and the two-tier compiler are
  WSmart-Route phase 2, not this screen.
- **TUI / Android Lab views.** Dashboard Lab tab only.
- **Default orchestrator config from Settings.** The Lab tab's Propose button
  posts `{}` (heuristic only). A settings-backed AgentConfig would let the
  button run the live roster without a handmade body.

### Interface for other lanes

```python
from src.agents.lab.cozo import Index, set_index, SCHEMA_PATH
```

`Index.upsert_claim` / `upsert_goal` / `upsert_proposal` are called after
successful writes. Vault files remain the write authority.

Claim evidence write: `POST /ca/lab/claims/evidence` `{path, kind, run}` with
`kind` `SUPPORTS` or `REFUTES`. A run must not write `formal`, `faithfulness`
or `review`.

---

## Whiteboard

Lane: spatial canvas of note cards and typed relations (`related`, `concerns`,
`might_unblock`). Second-Mind used tldraw in the web UI and a `.whiteboard.json`
sidecar next to the `#Whiteboard` note. Here the canvas is `QGraphicsView` and
the sidecar is JSON on the knowledge-store API. Distinct from `ca-board`
(Kanban).

### What was ported

| Second-Mind | Agent-Assistants |
| --- | --- |
| `frontend/src/whiteboard/board.ts` (+ `.test.ts`) | `control/src/agents/whiteboard/board.py`, `dashboard/src/screens/whiteboard/whiteboard_core.{hpp,cpp}` |
| `frontend/src/whiteboard/layout.ts` (+ `.test.ts`) | `control/src/agents/whiteboard/layout.py` (`LayoutSaver`), same debounce/coalesce/flush/dispose in C++ `LayoutSaver` |
| `frontend/src/whiteboard/relations.ts` (+ `.test.ts`) | `control/src/agents/whiteboard/relations.py` + C++ relation helpers |
| `frontend/src/whiteboard/noteCard.tsx` (+ `.test.tsx`) | `control/src/agents/whiteboard/note_card.py` + C++ `make_note_card` / `NoteCardItem` |
| `frontend/src/whiteboard/cardOpen.ts` (+ `.test.ts`) | `control/src/agents/whiteboard/card_open.py`; Qt navigates to existing **editor** / **library** screens |
| `frontend/src/whiteboard/WhiteboardSurface.tsx` (+ `.test.tsx`) | Python `BoardCanvas` + Qt `WhiteboardCanvas` (`QGraphicsView`) |
| Rust `whiteboard_layout_read` / `write` / `export` | `GET`/`PUT /ca/whiteboard/{id}/layout`, `POST …/export` (OVERSEER) |
| Qt scene export | Native PNG scene rendering and SVG generation in `whiteboard_canvas`; the screen posts base64 bytes to the existing export route |
| tldraw document JSON | `{version, cards, arrows}` snapshot (5 MiB cap, must be JSON) |

### Where it lives

- **Control:** `control/src/agents/whiteboard/` (logic + file-backed knowledge stub) and `control/src/agents/routes/whiteboard.py` (`/ca/whiteboard`). Tests: `control/test/test_whiteboard_*.py`.
- **Dashboard:** `dashboard/src/screens/whiteboard/` (`whiteboard_core` is Qt-free; `whiteboard_canvas` / `whiteboard_screen` are Widgets). Screen id `whiteboard`, nav group Agents. Tests: `dashboard/test/screens/whiteboard/`.
- **Persistence:** `KnowledgeStore` protocol in `control/src/agents/whiteboard/knowledge.py`. Default is JSON under `$CA_HOME/knowledge/` (`notes/`, `layouts/<id>.json`, `exports/`). `open_knowledge()` prefers `src.agents.knowledge.open_store` when that module exists so the Cozo lane can swap the backend without rewriting routes. The knowledge-store lane landed `src.knowledge.store`; wiring this protocol onto that Cozo client is follow-up, not a second store.
- **Not reused:** `ca-board` remains the Kanban board. Whiteboard is a separate screen.

### What is left

- Swap the file stub for Cozo / pycozo once this protocol is wired to `src.knowledge.store` (same route contract).
- Palette drag-and-drop from search hits (MIME `application/x-agent-assistants-card` is accepted; the list is double-click to add).
- Detached board windows (`board_window_name` / `board_id_from_label` are ported, not shown as extra Qt windows).
- Anchor picker on drop (block slugs are stored on the card and used when opening).
- Editor and library screens own the destinations of card-open; this lane only navigates with `note` / `paper` / `block` params.
- Live `/ca/events` topic `whiteboard-changed` is published; the Qt screen reloads on activate rather than subscribing.

---

## Planner, recurrence, and spaced review

**Status:** this branch. Work items, RFC 5545 recurrence, and FSRS-5 land on
the existing **ca-tasks**, **ca-schedule**, and **review** screens.

### What was ported

| Second-Mind | Agent-Assistants |
| --- | --- |
| `frontend/src-tauri/src/recurrence/` (RFC 5545 subset, DST, exceptions, split, completion) | `control/src/agents/recurrence/` |
| `frontend/src-tauri/src/planner/{mod,items,calendar,rules}.rs` | `control/src/agents/planner/` (in-memory graph: `planner/store.py`) |
| `frontend/src-tauri/src/review/{mod,fsrs}.rs` (FSRS-5, three lanes) | `control/src/agents/review/` |
| `schemas/002, 003, 005, 012, 021` | already in `control/src/knowledge/schemas/` (graph lane) |
| Tauri planner / calendar commands | `control/src/agents/routes/planner.py` (`/ca/planner/…`) |
| Tauri review commands | `control/src/agents/routes/spaced_review.py` (`/ca/review/…`, not RP `/review`) |
| Planner work-item UI | Qt-free `dashboard/src/screens/ca_tasks/planner_items.*` on **ca-tasks**, rendered in the native work-item table |
| Calendar window UI | Qt-free `dashboard/src/screens/ca_schedule/planner_calendar.*` on **ca-schedule**, rendered in the native 30-day table |
| Spaced-review queue UI | Qt-free `dashboard/src/screens/review/spaced_review.*` on **review**, rendered beside media review |

Recurrence semantics are kept: DAILY/WEEKLY/MONTHLY/YEARLY, INTERVAL, BYDAY
(ordinal only on MONTHLY/YEARLY), BYMONTHDAY, BYMONTH, COUNT xor UNTIL, WKST,
DST gap walk, ambiguous local times take the earlier instant, SCAN_DAY_CAP,
Schedule vs Completion mode, Cancel/Skip/Move exceptions, `split_series`.

FSRS-5 uses the published 19 weights, AGAIN delay 600s, MAX_INTERVAL_DAYS
36500, and the three-lane queue (recall / resurface / unblock) with daily caps,
leech suspend, bury-until-midnight, and strict-mode reminder.

`src.agents.knowledge` is the vault protocol (other lane). Planner/review use
`src.agents.planner.store` until work items and FSRS rows are wired onto
`src.knowledge.store` / the Cozo worker.

### Tests

- `control/test/test_recurrence.py`
- `control/test/test_planner.py`
- `control/test/test_planner_calendar.py`
- `control/test/test_review.py`
- `control/test/test_planner_routes.py`
- `control/test/test_spaced_review_routes.py`
- `dashboard/test/screens/ca_tasks/planner_items_test.cpp`
- `dashboard/test/screens/ca_schedule/planner_calendar_test.cpp`
- `dashboard/test/screens/review/spaced_review_test.cpp`

### What is left

- Persist planner/review rows through the Cozo worker (`src.knowledge.store`).
- Habits, early starts, gamification, starred-note promotion, assistance,
  deep work, inbox preferences, planner properties, areas extras.
- Time-travel queries (`@ 'NOW'`) beyond version counters.
- Shuffle order uses SHA-256 instead of SipHash; tests only assert length.
- Split-series HTTP route (engine function exists; not exposed).
- Vault note bodies and anchor extraction: this lane stubs `create_note` /
  `put_anchor` for review cards.
