> **Imported from Second-Mind `7cc17f3`.** Keep as evidence; do not treat Tauri paths as Agent-Assistants destinations. See [second_mind_merge.md](../../../roadmaps/second_mind_merge.md).

# Report 2 (Rogue Play agent): Second-Mind × WSmart-Route Studio: investigation and integration plan

*Read-only investigation, 21 Nov 2026. Clones: a local clone of `Second-Mind` (HEAD 8d6d68b, 243 commits) and a local clone of `WSmart-Route` (app at `app/`). Nothing was modified, pushed or launched.*

## 1. Second-Mind today

**What it is:** a local-first "personal HQ" desktop app: planner, calendar, habits, journal and Markdown vault. CozoDB indexes it as a typed graph. The README's knowledge-graph, AI and visualisation features are mostly **roadmap, not code**.

**Stack (real, per manifests):**
- Shell and core: Tauri 2 plus Rust, in `frontend/src-tauri/` (crate `second-mind`). About 130 `#[tauri::command]`s.
- Database: CozoDB, vendored submodule `vendor/cozo`, features `minimal, graph-algo`, SQLite storage.
- Other Rust crates: `notify` for vault watching; `chrono-tz`; `ort` is commented out.
- Frontend: React **18**, TS 6/7 dual, Vite 8, Vitest 5, zustand, CodeMirror 6 (with vim, lang-markdown, codemirror-lang-latex) and KaTeX. Styling is plain CSS, no Tailwind. Package: `frontend/package.json`.
- **Not installed despite the README:** Cytoscape, Sigma, tldraw, Mermaid, ECharts and ONNX.
- `middleware/`: Python package `second-mind`.
  - FastAPI CAS server, `cas/server.py`: one sympy `/verify-derivation` endpoint.
  - `ai/export.py` stub.
  - Optional extras: torch, PyG and onnx.
- `backend/`: a C++ pybind11 stub (`bindings.cpp`, `native.hpp`).
- Tooling: pixi, uv, cargo, npm and `justfile`. Recipe modules live in `tools/*`.

**Implemented features** (by size of code):
- Planner:
  - Items, projects and goals: `src-tauri/src/planner/items.rs`, `goals.rs`; `frontend/src/planner/*`, about 70 files.
  - Kanban, outline, task list, history, deferral and "early starts" (`early_starts.rs`, 1k LOC).
- Calendar: `planner/calendar.rs`, `frontend/src/calendar/*`. Includes recurrence expansion (`recurrence/`) and ICS import/export (`fs/ics/`).
- Habits, heatmaps and gamification: `habits.rs` (2.3k LOC), `planner/gamification.rs`, quests and XP.
- Reminders and notifications: `planner/reminders.rs`, `notification_service`.
- Work sessions and timer: `work_sessions.rs`.
- Journal and shutdown ritual: `journal.rs`, `frontend/src/journal`.
- Jot (quick capture), command palette (`palette/`) and taskbar (`taskbar/`).
- Multi-window "surfaces" router: `frontend/src/surfaces/router.ts`. It uses query-param `?surface=`, `?note=` and `?screen=`.
- Markdown vault:
  - Code: `src-tauri/src/vault/{mod,sync,obsidian,anchors,tasks}.rs`. Covers Obsidian adoption, folder watch and sync, conflict tracking, paragraph/equation anchors, and tasks in notes.
- Editor: `frontend/src/editor/*`. CM6 with WYSIWYG LaTeX (`latex.ts`), wikilinks, breadcrumb, note history and a vault sidebar.
- Plugins: only a reference manifest, `plugins/example-data-viz/plugin.json`, for an ECharts chart from an `#Experiment` CSV. There is no plugin host yet.

**Data model** (`schemas/001…011_*.cozo`, applied by `src-tauri/src/db/migrations.rs`):
- `node{id, vld => title, body, node_type, supertags}` and `edge{from_id,to_id,edge_type,weight,metadata Json,note}` are bitemporal, through the `Validity` key, which allows time-travel.
- `edge_type` registry: CONTAINS, DEPENDS_ON, CONCERNS and PURSUES, with acyclic/single_parent flags.
- `supertag_field` gives typed Tana-style fields per supertag (Project, Experiment, …).
- `node_file` maps vault files to nodes, links and supertags; `note_search`, `note_digest`, `vault_conflict`, `anchor`, `anchor_ref`.
- Planner tables: `work_item`, `schedule`, `recurrence*`, `habit*`, `reminder*`, `work_session`, `agent_session`, `quest`, `goal_pin`, etc.
- Principle: the **vault (Markdown files) is the source of truth for note bodies**. CozoDB holds the index, edges, planner state and derived data.

**Entry points:**
- `npm run dev` (Tauri) and `frontend/src/main.tsx` → `App.tsx` → `surfaces/router.ts`.
- `frontend/src-tauri/src/lib.rs` registers commands; `commands/*.rs` are the IPC layer.
- `uv run second-mind-cas`.
- `just` recipes.

**Tests and CI:**
- 85 test files: Rust `tests.rs` modules (planner, recurrence, vault, reminders, calendar, history), Vitest `*.test.ts(x)` and pytest (`middleware/tests/test_cas.py`, `test_ai_export.py`).
- CI (`.github/workflows/ci.yml`): cargo fmt, clippy `-D warnings` and test; npm lint, format, typecheck and test; uv pytest; C++ build. Plus `security.yml`, `docs.yml` (mkdocs/sphinx) and `agent_sync.yml`.

**Roadmap state:**
- `docs/moon/ROADMAP.md`: Milestone A, a "morning switch" from the calendar and Obsidian.
- Graph viz (`roadmaps/graph_viz.md`): 32 open items, 0 done. Whiteboard: 12 open. AI intelligence: 45 open.
- A document composer, citations and Zotero replacement are "later".
- `roadmaps/agent_integration.md` already plans a Coding-Assistants bridge.

## 2. WSmart-Route Studio (the app to integrate), `WSmart-Route/app/`

**Stack:**
- Tauri 2 plus Rust (`app/src-tauri`, crate `wsmart-route-studio`, about 76 commands; arrow 54, ndarray-npy, memmap2, reqwest, keyring).
- React **19**, Vite 5, Tailwind 3 and zustand.
- ECharts, deck.gl and MapLibre, Sigma and graphology (with ForceAtlas2), React Three Fiber, DuckDB-Wasm plus apache-arrow, Monaco, KaTeX and MathJax.
- Document export: pptxgenjs, docx, exceljs and jspdf.
- Tests: Vitest (unit, component and integration) and Cypress e2e. About 52 test files including Rust tests.
- Docs: `app/docs/{ARCHITECTURE,PAGES,GEN_PIPELINE,TESTING}.md`.

**Pages** (`app/src/pages/**`, listed in `docs/PAGES.md`):
- **Monitor:**
  - SimulationMonitor: a live deck.gl digital twin fed by the Rust `sim_watcher`.
  - TrainingMonitor: loss, gradient norms, LR and checkpoints.
  - ProcessMonitor.
- **Analysis:**
  - SimulationSummary.
  - BenchmarkAnalysis: Pareto, heatmaps, parallel coordinates and ranking.
  - CityComparison.
  - **OlapExplorer:** DuckDB-Wasm SQL, pivot tables and auto-charting.
  - **DataExplorer:** NPZ/tensor stats, histograms, KDE and slices.
  - ExperimentTracker (MLflow), HPOTracker (Optuna) and ZenMLPipelineView.
  - AlgorithmComparison.
- **Algorithms:**
  - **AlgorithmBuilder:** `pages/algorithms/builder/*` plus `components/algorithms/builder/{BuilderCanvas,ModulePalette,ModuleInspector}.tsx`.
    - It is a custom canvas, not React Flow, with a node/edge/port model (`graphTypes.ts`).
    - **Hard-coded WSmart link rules** in `linkRules.ts`: packing↔routing, acceptance→routing only, cuts→bpc routing only.
    - Exports a composition YAML (`exportCompositionYaml.ts`).
    - The catalog comes from `python main.py list_policy_modules`, through `src-tauri/src/commands/algorithms.rs`.
  - **AlgorithmVisualizer:** execution trace flow from `main.py trace_policy` (`flowModel.ts`, `TraceFlow`).
- **Launch:** SimulationLauncher, TrainingHub, DataGeneration and EvaluationRunner (spawn Python through `spawn_python_process` plus `PROGRESS:{json}` stdout markers), and **ReportStudio**.
- **Report Studio and the `src/gen/` engine** (`docs/GEN_PIPELINE.md`):
  - Ingest → aggregate → ECharts figures, with the same options for preview and PNG export.
  - Outputs a Markdown report with figure/table numbering and TOC, self-contained HTML, interactive HTML charts, a 21-slide PPTX with MathJax equations, a speaker-script DOCX, an XLSX and a PDF.
  - Content is driven by JSON config (`gen/config/*.json`).
- **Files:** OutputBrowser, ConfigEditor (Monaco plus Hydra YAML) and SystemTools.
- **Cloud:** CloudLauncher, CloudMonitor and CloudAnalysis: job submit, cost, logs and keychain credentials (`src-tauri/src/commands/cloud/*`).
- **Global UX:** Ctrl+K palette, global filter brushes encoded in the URL hash, sonner toasts, onboarding tour, and the `.wsroute` bundle import/export.
- **Data plumbing:** Rust loaders for CSV, NPZ, NPY mmap, Arrow IPC, Parquet and TensorDict (`commands/{data,tensor,arrow}`). Bulk data crosses IPC as Arrow bytes into DuckDB-Wasm.

**Coupling to watch:** much of the app is waste-collection specific:
- City comparison, bin maps, the 21-slide deck content, `simulation_metadata.json` filename decoding and the link rules.
- It also assumes a WSmart project root containing `main.py` and Hydra configs.

## 3. Overlap and gaps vs Afonso's goal

| Goal capability | Second-Mind has | WSmart Studio has | Gap |
|---|---|---|---|
| Analyse/visualise datasets and outputs | nothing (only a plugin manifest) | OLAP (DuckDB), DataExplorer, ECharts helpers, Arrow/NPZ/Parquet loaders, MLflow/Optuna readers, training monitor | Port and generalise the loaders and viz. Link datasets/runs as graph nodes. |
| Research reports with diagrams/figures | CM6 Markdown plus WYSIWYG LaTeX, vault and anchors; no Mermaid, figures or export | gen engine: figure numbering, HTML/PDF/PPTX/DOCX export, MathJax | Executable/embedded figure blocks in notes, citations/bib, and export of a note to a report. Generalise the gen engine away from the fixed WSmart templates. |
| Plan experimental methodology | planner (projects, tasks, DEPENDS_ON, goals), `#Experiment` supertag fields | launchers, Hydra config editor, HPO hub | A methodology/protocol template (hypothesis, variables, metrics, design, pre-registration), linked to the runs that execute it. |
| Build ML models and optimisation algorithms as module graphs | none | AlgorithmBuilder (custom canvas, WSmart-specific rules, YAML export) | A generic typed-port graph editor whose module catalog and port types come from the new WSmart general simulator/ML registry, not hard-coded rules. |
| Mindmaps / related-work navigation across fields | CozoDB typed edges, Datalog, time-travel and `graph-algo`; no graph UI | Sigma/graphology plus ForceAtlas2 topology views | Graph/mindmap UI on CozoDB; paper/citation ingest (BibTeX, Semantic Scholar/OpenAlex, arXiv); field clustering and semantic zoom. |
| Run/monitor experiments | work sessions and agent_session only | process spawner, live monitors, cloud jobs | Port the process runner and monitors as a generic "Lab runner". |

**Version and stack mismatches:**
- React 18 vs 19; Vite 8 vs 5; Vitest 5 vs 4.
- Tailwind (WSmart) vs plain CSS (Second-Mind).
- Navigation: `AppMode` single window (WSmart) vs multi-window surfaces (Second-Mind).
- Persistence: zustand `localStorage` (WSmart) vs CozoDB (Second-Mind).

## 4. Proposed architecture

**Integration approach (recommended): port selectively into Second-Mind as a "Lab" area. Do not merge the apps wholesale.**
- New Second-Mind surfaces (`?surface=lab-*`): Data, Runs/Monitor, Builder, Reports, Map.
- Move Rust command modules (`data`, `tensor`, `arrow`, `process`, `mlflow`, `hpo`, `sim_watcher`, later `cloud`) into `frontend/src-tauri/src/lab/`, behind a cargo feature `lab`. This keeps the HQ build light.
- Upgrade Second-Mind to React 19 first; the gap is small since it is still young. Keep plain CSS, or adopt Tailwind only inside lab components.
- Make the WSmart app a thin consumer, or retire it, once the general simulator (step 1) exists.

**Process boundary to Python (WSmart general simulator and ML):**
- Keep the existing pattern: Rust spawns Python with `PROGRESS:{json}` markers and Arrow IPC for bulk data.
- Formalise it as a versioned **Lab protocol** with two parts:
  - JSON-RPC over stdio, or a local FastAPI service extending `middleware/`, with three calls: `catalog()`, `validate(graph)` and `run(graph, config)`.
  - Streamed events: progress, metrics and artifacts.
- This lets the same editor drive optimisation-policy graphs and ML-model graphs. It also allows Lean or other solvers later.

**Module-graph editor:**
- One generic editor (React Flow/xyflow recommended over porting the custom `BuilderCanvas`).
- Typed ports (tensor shape/dtype, solution, instance, population, scalar, …).
- A module catalog fetched from the Python registry, with each module's schema: params as JSON Schema, ports and constraints.
- Validation lives in Python (`validate`), replacing `linkRules.ts`.
- Graphs are saved as vault files (`*.graph.json` or YAML front-matter notes) **and** mirrored as CozoDB nodes (`#Model`, `#Algorithm`, `#Module`) with edges `USES_MODULE` and `DERIVED_FROM`. This allows versioned diffs and lineage.

**Notebook/report system:**
- Extend CM6 notes with fenced executable/embedded blocks:
  - `mermaid`
  - `chart` (an ECharts spec, or a DuckDB SQL query plus a chart type over a registered dataset)
  - `figure` (a run artifact reference by node id)
  - `graph` (an embedded module-graph preview)
  - `cite`
- Reports are notes with `#Report`, plus figure/table/equation numbering and an export pipeline. Port the `gen/` exporters (HTML/PDF/DOCX/PPTX) generically, plus Pandoc/LaTeX export (the roadmap already plans LaTeX export).
- Optional later: Jupyter kernel bridge for Python cells. **Open question** below.

**Dataset viz:**
- Datasets are registered as `#Dataset` nodes (path, hash, schema).
- Port DuckDB-Wasm OLAP, pivots and auto-charts plus DataExplorer stats. Rust loaders feed Arrow.
- Runs are `#Run` nodes (config, metrics, artifacts) linked `#Experiment → #Run → #Dataset/#Model`. MLflow/Optuna readers import into these nodes.

**Mindmap / knowledge graph:**
- Implement the planned `graph_viz.md` Phase 3 using Sigma/graphology (already proven in WSmart) for the macro view, plus Cytoscape or xyflow for the meso view.
- Add a dedicated **mindmap mode**: a radial/tree layout over CONTAINS and RELATED edges.
- Add a **literature layer**:
  - `#Paper` and `#Author` nodes from BibTeX/DOI/arXiv imports (OpenAlex or Semantic Scholar is an opt-in network call, since the project is local-first).
  - `CITES` edges; field clustering (community detection via Cozo `graph-algo`).
  - Cross-field "bridge" queries in Datalog.

**Storage:**
- Keep the current split:
  - Markdown vault: notes, reports, methodology and graph files.
  - CozoDB: index, typed edges, run/dataset metadata and time-travel.
  - Large artifacts stay on disk (`lab/` folder, or the WSmart output dir), referenced by path plus sha256. Parquet/Arrow are queried in DuckDB.
- New schema `012_lab.cozo`:
  - `dataset`, `run`, `metric_point` (or summaries only, with the full series left in files), `artifact`, `module_graph`, `module_catalog_cache`.
  - Edge types: PRODUCES, EVALUATES, USES_DATASET, USES_MODULE, CITES, TESTS_HYPOTHESIS.

## 5. Phased plan

0. **Prep (small):**
   - React 19 bump in Second-Mind.
   - A `lab` cargo feature with an empty Lab surface.
   - Write the Lab protocol spec (`docs/moon/roadmaps/lab.md`).
   - Decide the editor library.
1. **Data and runs:**
   - Port the Rust loaders, the Arrow → DuckDB pipeline, OLAP and DataExplorer.
   - `#Dataset` and `#Run` nodes; MLflow/Optuna import.
   - Process runner plus a generic training/run monitor.
2. **Reports v1:**
   - Mermaid, chart, figure and cite blocks in CM6.
   - Numbering; HTML/PDF export (generalised from `gen/`); BibTeX import.
3. **Module-graph editor:**
   - Generic typed-port editor with a catalog from Python.
   - Validate and run through the protocol; graphs persisted in the vault and CozoDB.
   - **Depends on WSmart step 1** (general registry); before that, run it against the current `list_policy_modules`.
4. **Knowledge map:**
   - Graph view plus mindmap mode; literature import and clustering.
   - Experiment → run → paper lineage view.
5. **Methodology and lab journal:**
   - `#Hypothesis`, `#Protocol` and `#Experiment` templates; planned-vs-executed run tracking.
   - Pre-registration snapshot (a time-travel query).
   - A link from failed experiments to `#Limitation` (already in the roadmap).
6. **Later:** cloud runner port, PPTX/DOCX export, a Jupyter bridge, and GraphRAG/GNN suggestions (the existing AI roadmap). The Coding-Assistants bridge writes runs and results back into the graph.

## 6. Risks

- **Scope collision with the roadmap.** Second-Mind's own release cuts put graph viz, whiteboard and AI "later" and prioritise the HQ/planner "morning switch". The Lab adds a second product axis. Afonso needs to reorder or explicitly parallelise.
- **Dependency on WSmart step 1.** The builder's value depends on a generic Python module registry and protocol; porting the WSmart-specific builder as-is would bake in the rules from `linkRules.ts`.
- **Bundle size and complexity.** deck.gl, three, DuckDB-Wasm and Monaco are heavy. Lazy-load them per surface and keep them behind the cargo/feature flag.
- **Domain coupling.** Much of the gen engine and the analysis pages is waste-routing specific. Generalising costs more than copying.
- **Data volume in CozoDB.** Metric time series should stay in Parquet files, not the DB.
- **Local-first vs literature APIs.** Any network ingest must be opt-in.
- **Toolchain drift.** Second-Mind uses bleeding-edge versions (TS 7 native, Vite 8, Vitest 5); WSmart's dependencies may need updates when ported.

## 7. Open questions for Afonso

1. Should the Lab be a new area in Second-Mind (recommended), or a separate app sharing a library? Should the WSmart Studio stay alive?
2. Priority vs Milestone A, the "morning switch": parallel, or after v1?
3. Code execution in notes: a Jupyter kernel / Python cells, or only declarative chart/SQL blocks plus runs launched through the Lab runner?
4. Graph editor: adopt React Flow (xyflow), or keep and generalise the custom `BuilderCanvas`?
5. Literature sources: may Second-Mind call OpenAlex, Semantic Scholar or arXiv (opt-in), or only file imports (BibTeX, PDF)?
6. Is Lean/proof work (P vs NP repo) in scope for the Lab, for example Lean project nodes and proof-status tracking?
7. Report export targets: HTML/PDF only, or also LaTeX papers, PPTX and DOCX like the WSmart gen engine?
