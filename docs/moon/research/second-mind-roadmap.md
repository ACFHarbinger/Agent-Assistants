> **Imported from [Second-Mind](https://github.com/ACFHarbinger/Second-Mind) `7cc17f3` (2026-12-12 native port).** Tauri/React/Rust paths below are the historical source. Agent-Assistants destinations, owning lanes, and the canonical priority order live in [second_mind_merge.md](../roadmaps/second_mind_merge.md). CozoDB stays; Python reaches it through pycozo / cozo-embedded. Qt screens and the Python control service replace the Tauri shell.

# Second Mind — Master Roadmap

*Last updated: 2026-10-02. The execution order is the [release cuts](#release-cuts): Milestone A slice 1, slice 2, v1 (the morning switch), v1.1, then later versions. They come from the owner dialogues of 2026-10-01/02 (Codex, Grok, Gemini, Mistral, Cursor, Kimi, OpenCode, Muse Code, DeepSeek, Qwen), recorded in the [changelog](second-mind-changelog.md) entries S004–S015. Phase numbers are checklist ids, not the build order, and week counts are an old baseline, not a schedule. The scaffold phase is still in progress.*

A local-first personal HQ bringing habits, tasks, projects, calendar, and a linked knowledge archive together. Designed to be the first application opened at the start of the day, with interdisciplinary discovery and guidance on what to do next supporting everyday action.

Completed items are archived in [docs/CHANGELOG.md](second-mind-changelog.md).

---

## How to Use This Document

This document defines the **execution sequence** for all upcoming work. Build [Milestone A, then v1](#release-cuts). The backlog is [WORK_PACKAGES.md](../WORK_PACKAGES.md): one GitHub issue per work package, grouped under one epic per release. The numbered phases further down are the existing checklists. Where a checklist item names an old predecessor, the release cut wins. Each module roadmap has the task breakdown.

### Section-Specific Roadmaps

| Module | Roadmap | Primary Path |
| ------ | ------- | ------------ |
| App Shell & CI | [roadmaps/app_shell.md](../roadmaps/app_shell.md) | `frontend/src-tauri/`, root tooling |
| Editor & Notes | [roadmaps/editor.md](../roadmaps/editor.md) | `frontend/src/` |
| Graph Database | [roadmaps/graph_db.md](../roadmaps/graph_db.md) | `frontend/src-tauri/src/db/`, `schemas/` |
| Graph Visualization | [roadmaps/graph_viz.md](../roadmaps/graph_viz.md) | `frontend/src/graph/` |
| Spatial Whiteboard | [roadmaps/whiteboard.md](../roadmaps/whiteboard.md) | `frontend/src/whiteboard/` |
| AI Intelligence | [roadmaps/ai_intelligence.md](../roadmaps/ai_intelligence.md) | `frontend/src-tauri/src/ai/`, `middleware/src/second_mind/ai/` |
| Cognitive Features | [roadmaps/cognitive_features.md](../roadmaps/cognitive_features.md) | cross-cutting |
| Plugin Architecture | [roadmaps/plugins.md](../roadmaps/plugins.md) | `plugins/`, Web Workers |
| Planner (Calendar, Tasks, Habits) | [roadmaps/planner.md](../roadmaps/planner.md) | `frontend/src/planner/`, `frontend/src-tauri/src/planner/` |
| Android Companion | [roadmaps/android.md](../roadmaps/android.md) | Proposed `android/` Kotlin app |
| Coding-Assistants Integration | [roadmaps/agent_integration.md](../roadmaps/agent_integration.md) | Desktop planner/AI integration boundary |
| Research Lab (parallel track) | [roadmaps/lab.md](../roadmaps/lab.md) | `frontend/src/lab/`, `frontend/src-tauri/src/lab/`, `schemas/` |

### Research Foundation

Read before working on architecture decisions:

- [Digital Second Mind Knowledge Graph Development](Digital%20Second%20Mind%20Knowledge%20Graph%20Development.md) — full architectural justification, technology selection, and feature brainstorming

---

## Vision

Help the user maintain habits, begin tasks before deadlines, and see daily commitments alongside a monthly agenda. Transform the act of writing notes into building a computable, living knowledge substrate. Every concept, paper, equation, experiment, and idea becomes a typed node in a hypergraph. Every relationship becomes a first-class, typed edge that the system can traverse, reason over, and learn from.

The same substrate also carries what the researcher intends to *do*: projects, tasks with prerequisites, calendar events, and habits are typed nodes linked to the knowledge they concern, so planning and knowing share one graph.

---

## Core Design Principles

- **Local-first and offline-capable**: Core storage, planning, and inference require no cloud service. Explicitly authorized Coding-Assistants delegation may use cloud providers with user-approved context.
- **Computable overlay on a file vault**: Notes live as Markdown files on disk. CozoDB indexes them and holds planner items, typed edges that are not wikilinks, embeddings, and derived state. Relationships remain first-class.
- **Active partner, not passive archive**: Continuous graph topology analysis for recommendations and learning pathways.
- **Memory, not only storage**: One Review queue, opened from the HQ, schedules FSRS-style active recall over starred highlights, equations, and annotations, folds in time-resurfaced notes and might-unblock revisits, grades keyboard-first, and stays quiet by default with an opt-in verbose/strict mode.
- **A graph that maintains itself**: Second Mind actively helps keep the hypergraph coherent — propagating renames through backlinks, detecting dead wikilinks and orphaned anchors, and flagging near-duplicate concepts — at a user-selected automation level that proposes before it rewrites.
- **Deep extensibility**: Sandboxed plugins (Web Workers) or direct Rust core modifications.
- **Knowledge and action in one graph**: Tasks, events, and habits are nodes, not a separate app; progress, readiness, and streaks are derived by queries.
- **Markdown and TeX as primary format**: CommonMark + GFM with inline/block LaTeX, rendered WYSIWYG. The vault folder is the live note store; CozoDB is not. Notes, paragraphs, equations, code snippets, and annotations are independently linkable.
- **Second Mind is the calendar**: No live sync with another calendar app. ICS files are a one-shot import from the previous calendar and an export for backup or sending.
- **HQ plus detached surfaces with a persistent taskbar**: The headquarters is the single attention hub; areas, connections, and other destinations are reached from it. The note editor, the PDF reader, the whiteboard, and the day board each open in their own window. A persistent taskbar/strip shows all open surfaces with icon and badge entries (timer running, due soon, etc.) for quick navigation between them.
- **Area dashboards as workspace launchers**: Enduring research areas have their own dashboard showing active projects, dormant experiments, unread papers, recent notes, and progress. Areas are opened on demand when diving into a domain, not as a morning check-in.
- **Cross-surface synthesis**: A Connections View surfaces curated, readable cross-cutting insights from all sources (shared tags, wikilinks, embedding similarity, explicit edges, temporal co-occurrence), updated automatically. Unstucking nudges surface stale notes, unconnected papers, and dormant experiments. The HQ is the hub; connections and areas are reached from it.
- **Ideas incubate**: A `#Idea` supertag captures half-formed ideas; the app tracks their connection growth and resurfaces them when new neighbors form in the graph, like a slow compost heap for research ideas.
- **Knowledge bridges to code**: Code entities (functions, classes, modules) are nodes in the knowledge graph. Designated repos are watched and indexed automatically, so the Connections View can bridge concepts from papers to their implementations.
- **Configurable assistance**: Planning proposals, automated duration estimation, postponement help, reminder intensity, and Today display are user choices.
- **Keyboard-first operation**: A full command palette ships in Milestone A slice 1 — fuzzy-open any note, task, project, habit, or goal, and run any command from it. Shortcuts cover the rest; visible controls remain for discoverability.
- **Recoverable and portable**: Deletes go to a trash, editor and planner operations undo, and note history is versioned by the app itself, independent of git. Knowledge also leaves the app: notes export to LaTeX and Markdown, and settings round-trip as JSON/XML.
- **Honest time accounting**: One human work session can advance several linked habits but counts once in total workload; autonomous agent time stays separate.
- **Desktop and phone**: Kotlin Android planning/tracking companion, simple initial own-device sync, and reminders with the UI closed; agents start on desktop.

---

## Definitive Technology Stack

| Layer | Technology | Rationale |
| ----- | ---------- | --------- |
| Desktop shell | Tauri 2.0 (Rust + native WebView) | Minimal binary, no bundled Chromium |
| Backend | Rust (stable) | CozoDB + ONNX bindings, memory safety |
| Frontend | React 18 + TypeScript | Mature ecosystem, Tauri IPC |
| Graph database | CozoDB v0.7 (`cozo` crate, SQLite storage) | Datalog, hypergraph, HNSW, time-travel; indexes the vault, does not own note bodies |
| Note store | Markdown vault folder on disk | Live documents; git-able; adopted from an existing Obsidian directory |
| Editor | CodeMirror 6 | `parseMixed` MD + LaTeX, widget decorations |
| Math | KaTeX | Fast synchronous LaTeX rendering |
| Diagrams | Mermaid.js | Inline SVG via CM6 widgets |
| Graph viz (detail) | Cytoscape.js | Compound nodes, analytics, layouts |
| Graph viz (overview) | Sigma.js | WebGL, 100K+ nodes |
| Whiteboard | tldraw | Production infinite canvas |
| Local LLM | Ollama (Tauri sidecar) | Offline GraphRAG (Phase 11) |
| Embeddings (v1) | fastembed-rs (ONNX in Rust) | Zero-config 384-dim vectors for dormant unblocking in v1 |
| Embeddings (Phase 11) | nomic-embed-text (Ollama) | 768-dim vectors in CozoDB HNSW for GraphRAG |
| GNN inference | ONNX Runtime (`ort`) | GraphSAGE/GAT without Python |
| C++ backend | pybind11 (`backend/`) | Native performance core |
| Python middleware | SymPy + PyTorch (`middleware/`) | CAS, GNN training, C++ bridge |
| Plugin sandbox | Web Workers + Blob URL | Isolated JS execution |
| Android companion | Kotlin | Mobile planning/tracking; Wi-Fi P2P default sync, Inbox conflict triage |
| Agent execution | Coding-Assistants integration | Two-way hypergraph bridge (context/writeback), user-controlled review authority |
| Web clipper | Browser extension (v1) | Captures web pages as `#WebClip` vault notes with full content |
| Code indexer | Tree-sitter (later) | Multi-language parsing for concept-to-code tracking; watches designated repos |
| Document composer | Built-in (later) | Long-form writing with cross-references, citations, bibliography, LaTeX compile |

---

## Release cuts

Owner decisions from the 2026-10-01 Grok dialogue. These replace the earlier rule that planner views wait until after semantic zoom and the whiteboard.

The desktop app for Milestone A and v1 is Tauri, Rust, React, and CozoDB, with a folder of Markdown files as the live note store. C++, Python, and Ollama stay in the repository and are not required to install or launch until a later version needs them.

### Tool replacement sequence

Owner decisions from the 2026-10-01 Cursor dialogue. Other tools are dropped in this order, not all at once:

1. **Calendar app — Milestone A slice 1.** Second Mind is the calendar. ICS import migrates the previous calendar; ICS export is backup or send-to-someone-else. There is no live sync with Google Calendar, Outlook, or Thunderbird.
2. **Obsidian — Milestone A complete (after slice 2).** Notes already live in a vault folder from slice 1, so Obsidian can keep writing that folder until the math editor is good enough to leave. Folder watch and reindex are required during that overlap.
3. **Zotero — later versions.** v1 can drop a PDF, store it, and open it in a reader window. Collections, CSL citations, watched folders, and Zotero or BibTeX import wait. The paper library is not replaced at the morning switch.

### Milestone A — usable, not yet the switch

Ships in two slices. After slice 1 the external calendar is gone. Obsidian and Zotero may still be open.

**Slice 1 — the first daily build (HQ first)**

- Headquarters first screen: today's habits, unfinished and overdue work, a focused or comprehensive task list, a compact month with deadlines and scheduled blocks, today's agenda, the Inbox, and pinned active goals each with its next ready task. Compact previews on the HQ reopen the full surface in its own window (a note, a calendar view, later a PDF or whiteboard).
- Second Mind is the calendar. ICS file import migrates the previous calendar app. No live network sync with another calendar.
- Notes live as Markdown files in a vault folder. CozoDB indexes paths, titles, wikilinks, hashtags, and planner links; it does not own the note body. Auto-save writes the file, then updates the index. **Hybrid vault sync from slice 1:** OS folder watch as the fast path, debounced, with Second Mind's own writes ignored; a slow poll (working default 30–60s) catches missed events and Syncthing. Never overwrite a newer file from a stale index. Encode in the files every identifier and relation a note still needs if CozoDB is gone: stable id, supertags, anchor IDs, and the small v1 edge set (`CONCERNS`, `MIGHT_UNBLOCK`, quiet `related`). Planner scheduling, sessions, habits, and embeddings stay in CozoDB.
- Plain Markdown editor with `[[WikiLink]]` and `#Hashtag` support, good enough for real use. CodeMirror, rendered LaTeX, and anchors arrive in slice 2.
- Enduring research areas are the roots of the project tree. Finishable projects nest under them. A task has one parent. Notes, PDFs, and tasks with no project sit in the Inbox until triaged.
- Gym and the work-hours target are habits and calendar items. They do not need an area.
- Optional gamification behind a settings toggle, off by default: XP, levels, achievements, and goal-linked quests, with no loss mechanics.
- A work session credits the task, its ancestor projects, and explicitly linked habits, once in the workload total. Ending a session does not create a note.
- A basic work timer with a start button on tasks. The micro-step breakdown and wrap-up prompts complete the Deep Work flow at v1.
- Autostart at login, minimized to the tray. The tray icon toggles the main window; no mini-HQ popup.
- A persistent taskbar/strip showing all open surfaces with icon and badge entries (timer running, due soon, etc.) for quick navigation between the HQ, editor instances, PDF reader, whiteboard, day board, calendar, area dashboards, Review, Agents, and Graph Health. All surfaces get a strip entry; the strip is always visible.
- Reminders fire with the window closed, on the tray process, from slice 1: OS notifications, on/off and intensity settings, and missed-delivery reconciliation.
- A global system-wide hotkey / tray jot box captures into the Inbox while Second Mind is unfocused. It is the only capture surface outside the window.
- A daily journal page linked from the HQ, where the day's fragments land, as a Markdown file in the vault. The journal has an auto-generated activity section at the top (timer sessions, habit check-ins, completed tasks) followed by free-form writing space.
- An end-of-day shutdown screen: log what happened, decide tomorrow's focus. Manual; no LLM. The daily Inbox triage folds into this screen (owner, Muse Code dialogue).
- Adopt an existing Obsidian vault folder as the live notes directory on day one, with full fidelity: folders, wikilinks, tags, and inline math survive and resolve. Unresolved constructs are reported, never silently mangled. This is not a one-shot copy into CozoDB that abandons the files.
- A full command palette from slice 1: fuzzy-open notes, tasks, projects, habits, and goals; run commands (start timer, check in a habit, capture, export). Keyboard-first is the primary operating mode; visible controls remain for discoverability.
- A short first-run setup wizard: vault folder, ICS import, and a few starter habits and goals, under five minutes; re-runnable from settings.
- Planner state recording from slice 1: task and habit status and schedule changes are recorded, and the `001` migration is fixed so `Validity` is a key column of `node` / `edge`. Planner undo and a "what changed" view ride this history; the time-travel reconstruction UI stays later.
- Code-first build order inside slice 1 (owner, OpenCode dialogue): HQ tasks + Kanban first, then habits with time credit, then the calendar step (compact month, today's agenda, ICS import, UI-closed reminders). Vault/import, tray, hotkey capture, palette, wizard, and history follow; the stack itself is unchanged (no swaps). The Kanban ships with blocked/ready states from the start; the prerequisite-graph picture waits for the later graph view.
- Slice-1 quality gate (owner, OpenCode dialogue): cold start under ~5s, every slice-1 feature usable fully offline (no Ollama, Python, or network dependency), and all suites green before slice 1 ships (cargo test, vitest/typecheck, pytest, MkDocs strict). Vault two-writer conflicts resolve through an explicit per-note side-by-side merge prompt; the file stays the write authority and CozoDB never overwrites a newer file.

**Slice 2 — stats and day board first, then the editor**

Owner decision (Cursor dialogue): stats and the day board are the **first** work in slice 2, ahead of CodeMirror.

- **Front:** Stats dashboard (hours per project and habit over weeks, from logged work sessions, not just streaks) and the day board (spatial drag-to-plan canvas of today's tasks). The day board is a detached window; the HQ keeps a compact preview that opens it.
- **Then:** CodeMirror 6 notes with rendered inline and display LaTeX, and stable anchors on paragraphs, equations, code, and annotations, encoded in the Markdown so the files stay complete. A span becomes its own node only when it receives a supertag. The note editor is a detached window; an HQ preview focuses or reopens it.
- Target for leaving Obsidian: the live vault plus this math editor.

### v1 — the morning switch

- Drop a PDF to create a paper note and copy the file into an app-managed store outside the vault (owner decision, 2026-10-02), with the option to add a reading task. The paper note in the vault references the stored file. Highlights are anchors filed to that task. A paper is not a `CONTAINS` child of a project. **The PDF reader, the note editor, and the whiteboard are each a separate window.** The HQ shows a compact preview that focuses or reopens that window. Deep Work still holds the task and timer; it focuses the linked note window and opens a linked PDF in the reader window rather than embedding either in the HQ.
- `#Whiteboard` notes whose cards are notes or anchors. The board itself is a detached window. An arrow writes `related` (quiet, and excluded from dormant search), `CONCERNS` for a task, or `MIGHT_UNBLOCK`. Closing the board keeps the layout and the relations. Layout is stored as a sidecar file next to the whiteboard note so the vault backup includes it. A note card opens the editor window; a PDF card opens the reader window.
- A `#Experiment` has an outcome. Dormant search offers it only after one limitation anchor, a single sentence. Lightweight, zero-config local embeddings in Rust (`fastembed-rs`) index anchors into CozoDB HNSW. Filing a highlight or note detects unblockers with a configurable UI alert (inline badge vs. filing prompt). A manual `MIGHT_UNBLOCK` link is always possible; the embedding match only suggests. Revisits are a lane of the Review queue (below), and the same list appears on the open note.
- **Deep Work & Anti-Procrastination Flow**: Single-click "Start Deep Work" from the HQ focuses the task and timer. For postponed or childless tasks, an interactive prompt asks *"What is the 5-minute first step to get moving?"* to break inertia. A linked note opens in the editor window; a linked PDF opens in the reader window. A 10-second post-session wrap-up prompt logs progress, notes newly discovered limitations, and attributes time credit to linked habits.
- Desktop dispatch of a task to Coding-Assistants with a **two-way hypergraph bridge**: user-configured context export (parent goals, notes, anchors, limitations) going in, and structured knowledge writeback (`#Experiment` results, `#Limitation` anchors, subtasks) coming out. Note writeback updates vault files, not only CozoDB. Review policy is configurable (staging queue, direct write with activity log, or granular per-action). Agents is a destination opened from the headquarters, and the run's status, questions, and result appear on the task. The phone does not dispatch or monitor agents. Cloud providers are used only when authorized.
- Trust before the archive is relied on: the vault folder is the note backup (git-able by the user; git is not a product feature). Automatic on-disk snapshots cover CozoDB (planner, graph, embeddings) and the app-managed store of PDFs and data attachments. Export covers planner data and typed relations that do not already live in the Markdown. Phone sync is not this gate.
- Phone headquarters: habits, tasks, timers, reminders, reading-task titles, and the revisit queue as text. No PDF reading, whiteboard, or agents. **Local Wi-Fi P2P sync** (mDNS/WebSocket) is the default transport for planner events, with folder sync as an alternative that can also carry the vault. Concurrent conflicting edits keep both versions and flag an explicit prompt in the HQ Inbox. Desktop trust does not wait on sync.
- Recovery rails: a trash for all deletes (notes, tasks, habits, projects) with restore; multi-level undo across the editor and planner operations; note version history kept as app-managed compressed revisions in a sidecar store, independent of git.
- Note export: per-note on demand (menu or palette) and bulk (a project or the whole vault to a compilable LaTeX project or Markdown bundle). Settings and configs round-trip as JSON/XML. The export mechanism (pandoc-style vs built-in) is an open implementation choice. v1 is strictly single-user: sharing happens through file export; co-authoring and shared views are non-goals (owner, Muse Code dialogue).
- Plugin sandbox: the `PluginManifest` loader, Web Worker isolation, the permissioned postMessage API, and the named UI slots ship in v1, sized for the three reference plugins. Post-v1 API extensions stay later.
- **Memory over time (owner, DeepSeek dialogue)**: one quiet **Review** queue opened from the HQ covers three lanes in a single list — FSRS-style active-recall cards made from assets the user **stars**, time-resurfaced old notes, and might-unblock revisits (the latter two enter automatically). A card is a highlight, equation, or annotation, and one note may hold several independent cards. Deleting the source deletes its card; editing or renaming the source opens a prompt to update the card (both automatic). Membership (the star) is written into the Markdown so the vault stays complete; FSRS state (stability, difficulty, due date, review log, parameters) stays in CozoDB. Desired retention, daily new/review caps, and queue filtering/ordering are settings; bury, suspend, and leech handling ship from the start. Self-grade is again/hard/good/easy, keyboard-first. The surface is quiet by default and never uses guilt copy; an opt-in verbose/strict mode adds due counts, overdue emphasis, a daily target, and review reminders.
- **Graph hygiene (owner, DeepSeek dialogue)**: the app actively helps maintain the hypergraph at a user-selected automation level — rename propagation across backlinks, dead-wikilink and orphan-anchor detection, and near-duplicate concept flagging (using the v1 local embeddings). Safe reversible edits may run automatically with a log and undo at higher settings; meaning-changing edits (merge, delete) are proposed for confirmation. Captured content enters the graph immediately.
- **Area dashboards (owner, Qwen brainstorm)**: each enduring research area has a dashboard page showing active projects, dormant experiments, unread papers, recent notes, and progress. Areas are on-demand workspace launchers — opened when diving into a domain, not a morning check-in. The HQ is the single attention hub; area dashboards are reached from it.
- **Web clipper (owner, Qwen brainstorm)**: a browser extension captures web pages and articles as `#WebClip` vault notes with full readable content, ready to annotate, link, and file to projects. The clipped content is a regular Markdown note in the vault.
- **Unstucking nudges (owner, Qwen brainstorm)**: lightweight, no-LLM nudges surface stale notes (not opened in weeks), unconnected papers (no edges to other notes), and dormant experiments resurfacing. These are graph-topology and time-based queries, not AI. They complement the Connections View (later) and the Review queue.
- **Data file attachments (owner, Qwen brainstorm)**: CSV and JSON files can be attached to `#Experiment` notes and are kept in the app-managed store alongside PDFs. The data-viz plugin renders charts from attached files. No deeper data indexing in v1; the plugin is the primary interaction surface for attached data.

### v1.1 — synthesis and insight

- **Connections View (owner, Qwen brainstorm)**: a curated, readable surface that surfaces cross-cutting insights — "these 3 papers all touch on X, your experiment from 2 months ago hit the same limitation, and there's a task you've been postponing that relates." Sources include shared tags/supertags, shared wikilinks/backlinks, embedding similarity (v1 fastembed-rs vectors), explicit `MIGHT_UNBLOCK` / `CONCERNS` edges, and temporal co-occurrence (worked on in the same week). All sources feed the view automatically; it is always updated in the background. Not a graph visualization — a curated, readable list of insights per area or note.
- **Research Log (owner, Qwen brainstorm)**: an auto-generated chronological narrative of what the user did and learned, derived from work sessions, completed tasks, filed highlights, and experiment outcomes. Combines a readable "what happened" narrative organized by project/area with embedded structured data (charts, tables, links to notes). Not a journal (that's the user's voice) — a machine-generated timeline that answers "what did I actually accomplish this month/quarter?"
- **Idea Incubator (owner, Qwen brainstorm)**: a `#Idea` supertag with a capture-and-forget flow. The user jots a half-formed idea, tags it, and the app tracks its connection growth in the graph. When the idea gains new neighbors (new links, related papers filed, relevant experiments logged), it is resurfaced with those connections. A dedicated Incubator view shows all incubating ideas with their age and new connections over time.

### Later versions

Semantic zoom, a clickable neighborhood graph, the full research edge ontology, GraphRAG, GNN link prediction, the translation engine, Knowledge Compass, the time-travel UI, SymPy derivation trees, in-editor code execution, Zotero or BibTeX import, a watched PDF folder, and PDF highlighting on the phone. Those library features are what replace Zotero. Deeper graph maintenance beyond flag-and-confirm (automated semantic merge and rewrite) and long-horizon memory analytics follow later as well.

- **Document Composer (owner, Qwen brainstorm)**: a full long-form writing surface with a sidebar of draggable vault content, cross-references to notes and anchors, citation management, bibliography generation, and compile-to-LaTeX. Supports both in-app drafting (drafts, notes-to-self) and formal paper writing. The existing editor handles long-note mode; the composer is a fundamentally new surface for structured documents.
- **Concept-to-code tracking (owner, Qwen brainstorm)**: code entities (functions, classes, modules) are nodes in the knowledge graph. Designated repos are watched and indexed automatically using tree-sitter for multi-language parsing. The Connections View bridges concepts from papers to their implementations. Code links resolve to specific functions and classes, not just file paths.
- **Reading Paths (owner, Qwen brainstorm)**: the app suggests an order to read queued papers based on what the user already knows and what current projects need. Builds on the v1 embedding index and the graph structure to rank papers by relevance and prerequisite ordering.
- **Proof of Work (owner, Qwen brainstorm)**: an auto-generated periodic summary of everything the user did, formatted for advisor meetings, grant reports, or performance reviews. Builds on the Research Log but is structured for external consumption — a polished, exportable document.
### Lab — parallel track

Owner decision, 2026-12-02: the Research Lab (decided in [ADR-001](lab/ADR-001-lab-architecture.md), from the proposals in [`research/lab/`](lab/README.md)) is a parallel track beside Milestone A and v1. The morning-switch order above is unchanged. Lab work packages are gated on the ADR-001 phase exits in WSmart-Route, not on v1:

- **Any time:** the `?surface=lab` scaffold behind a cargo feature, and claim records with the four-field lifecycle (`empirical`, `formal`, `faithfulness`, `review`); a solver run never sets a claim to proved.
- **Phase W, in parallel:** virtual vault mounts for other repositories' wikis.
- **After WSmart-Route phase 1:** pinned copies of the `contracts/` JSON Schemas, validated by `just verify`.
- **After phase 2:** the Lab schema migration and run-bundle import, the `LAB1` CLI one-shots, the xyflow module-graph editor once `validate` exists, and figures bound to run ids.

The module roadmap is [lab.md](../roadmaps/lab.md); its open questions include React 19, code execution in notes, and network literature sources.

## Phase overview

The table preserves checklist ids. It is not the build order. Durations are the original baseline and are not a promise.

| Phase | Name | Release | Module(s) |
| ----- | ---- | ------- | --------- |
| 0 | Project Scaffold & CI | Before A | [app_shell](../roadmaps/app_shell.md) |
| 1 | Core Editor & Note System | Milestone A slice 2 (slice 1 ships a plain Markdown editor over a live vault folder, with the full command palette and the taskbar/strip) | [editor](../roadmaps/editor.md) |
| 2 | Graph Database Schema | A for anchors, planner, and state recording; v1 for `#WebClip`, `#Idea`, data attachments; later for the full ontology and code entities | [graph_db](../roadmaps/graph_db.md) |
| 3 | Basic Graph Visualization | Later | [graph_viz](../roadmaps/graph_viz.md) |
| 4 | Rich Content & WYSIWYG Math | A slice 2 for rendered LaTeX; v1 for PDF and note export; later for code execution | [editor](../roadmaps/editor.md) |
| 5 | Event Tracking & Ontology | A slice 1 for task Kanban; v1 for experiments, dormant search, area dashboards, and unstucking nudges; later for the full ontology | [graph_db](../roadmaps/graph_db.md) |
| 6 | Meta-Graph & Semantic Zoom | Later | [graph_viz](../roadmaps/graph_viz.md) |
| 7 | Spatial Whiteboard | v1 | [whiteboard](../roadmaps/whiteboard.md) |
| 8 | Projects & Tasks | Milestone A slice 1; stats and day board in slice 2; proposals, estimates, and assistance modules in v1; prerequisite graph view is later | [planner](../roadmaps/planner.md) |
| 9 | Calendar & Recurrence | Milestone A slice 1 for the compact month, reminders, tray, and calendar-app replacement; phone in v1 | [planner](../roadmaps/planner.md) |
| 10 | Habits & Gamification | Milestone A slice 1, including optional gamification | [planner](../roadmaps/planner.md) |
| 11 | AI Intelligence Layer | v1 for desktop agent dispatch only; v1.1 for Connections View, Reading Paths, and Idea Incubator intelligence; the rest is later | [ai_intelligence](../roadmaps/ai_intelligence.md) |
| 12 | Advanced Cognitive Features | v1 for the Review queue and graph hygiene; v1.1 for the Research Log; later for Proof of Work, time-travel, and SymPy | [cognitive_features](../roadmaps/cognitive_features.md) |
| 13 | Plugin Architecture | Sandbox in v1; data-viz chart-from-attachment in v1; extensions later | [plugins](../roadmaps/plugins.md) |
| 14 | Performance, Polish & Scale | v1 for CozoDB/PDF snapshots and export of graph/planner data that is not in the vault; the rest is later | all modules |
| 15 | Web Clipper | v1 | [editor](../roadmaps/editor.md), browser extension |
| 16 | Document Composer | Later | [editor](../roadmaps/editor.md) |
| 17 | Concept-to-Code Tracking | Later | [graph_db](../roadmaps/graph_db.md), [ai_intelligence](../roadmaps/ai_intelligence.md) |

The old duration column is retired. It was a baseline from before the headquarters, Android, and agent work, and it is not a schedule.

---

## Phase 0 — Project Scaffold & CI

**Goal**: Reproducible project skeleton, tooling, and CI foundation.

**Module**: [app_shell.md](../roadmaps/app_shell.md)

- [x] Repository documentation scaffold (README, CONTRIBUTING, CHANGELOG, AGENTS)
- [x] Environment files (Cargo workspace, npm workspaces, pyproject.toml, pixi.toml)
- [x] GitHub Actions CI, security audit, Dependabot
- [x] Initialize Tauri 2.0 project with React 18 + TypeScript via Vite
- [x] Integrate CozoDB via the `cozo` crate; verify Datalog query from Rust
- [x] Configure ESLint + Prettier (frontend), clippy + rustfmt (backend)
- [x] Basic Tauri IPC command skeleton (`invoke('db_query')`)
- [ ] Configure Ollama as an optional sidecar for a later version. Milestone A and v1 must launch without it

**Deliverable**: Blank Tauri app that opens, initializes CozoDB, responds to test IPC. CI passing. C++, Python, and Ollama are not on this launch path.

---

## Phase 1 — Core Editor & Note System

**Release**: Milestone A slice 2. Slice 1 ships a plain Markdown editor (wikilinks, hashtags) over a live vault folder, ahead of CodeMirror, per the Mistral and Cursor dialogues. Rendered LaTeX from Phase 4 is part of this release, not a follow-up.

**Goal**: Create, edit, and save Markdown notes as files in a vault folder, indexed in CozoDB, with anchors and rendered math.

**Module**: [editor.md](../roadmaps/editor.md)

- [x] CodeMirror 6 with GFM markdown extension (A2-03, #40)
- [x] `parseMixed` for `$...$` and `$$...$$` LaTeX delegation
- [x] KaTeX render widgets with cursor-sensitive edit/render
- [ ] Auto-save (debounced 500ms) to the vault file, then reindex CozoDB
- [x] `[[WikiLink]]` and `#Hashtag` detection (A2-03, #40)
- [x] Base `Node` schema (identity, path, parsed metadata) and CRUD Rust commands; note body lives on disk
- [x] Stable note and paragraph targets for deep links
- [ ] UI shell: HQ compact previews that reopen a note in its own window; **full command palette (slice 1)**: fuzzy-open anything and run any command; calendar views also detach from the compact month
- [ ] Adopt an existing Obsidian vault folder as the live notes directory (slice 1)

**Deliverable**: Usable note-taking app over a file vault, with WikiLinks, inline math, and full-text search.

---

## Phase 2 — Graph Database Schema & Core Operations

**Release**: Milestone A stores nodes, anchors, planner edges, planner state history, and the v1 relation names. The full research ontology and time-travel queries are later.

**Goal**: Schema the headquarters and the morning-switch archive can share.

**Module**: [graph_db.md](../roadmaps/graph_db.md)

- [ ] v1 relation names: `CONTAINS`, `DEPENDS_ON`, `CONCERNS`, `PURSUES`, `MIGHT_UNBLOCK`, and quiet `related`. The research ontology (`MATHEMATICAL_BASIS` and the rest) is later
- [ ] Hyperedge support via a star-topology node (later)
- [ ] Supertag field system. Milestone A needs `#Project`, `#Task`, `#Event`, `#Habit`, and `#Goal`. v1 adds `#Experiment`, `#Paper`, `#Limitation`, and `#Whiteboard`
- [ ] Datalog rule library for planner readiness and progress in Milestone A. Math-ancestry rules are later
- [ ] Fix `001` so `Validity` is a key column of `node` / `edge` and record task and habit status and schedule changes from Milestone A slice 1; planner undo and "what changed" ride the recorded history (owner, Kimi dialogue). Time-travel query API and reconstruction UI stay later
- [ ] Inline edge creation from the editor (v1, for the small vocabulary)
- [x] Stable identities and anchors for notes, paragraphs, equations, and code snippets (Milestone A), encoded in the Markdown files; CozoDB indexes them
- [ ] Stable identities and anchors for annotations (with the PDF reader, V1-01, #45), encoded in the Markdown files; CozoDB indexes them
- [ ] Note records in CozoDB are identity + vault path + parsed metadata, not a second copy of the body as write authority
- [ ] Persist in the vault (frontmatter, in-body anchors, or a sidecar) every identifier and v1 relation a note still needs without CozoDB: stable id, supertags, `CONCERNS`, `MIGHT_UNBLOCK`, quiet `related`. Planner `CONTAINS` / `DEPENDS_ON` / schedule / sessions / habits stay in CozoDB. Whiteboard layout is a sidecar next to the `#Whiteboard` note
- [ ] Extend planner schema for early-start inputs, preferences, human work sessions, habit eligibility, and sync metadata; existing drafts predate this scope
- [ ] Planner schema: `#Task` / `#Event` / `#Habit` supertags, scheduling relations, readiness and roll-up rules ([planner.md](../roadmaps/planner.md))

**Deliverable**: Milestone A can index vault notes and store tasks and habits. v1 can store papers, experiments, and the three whiteboard relations.

---

## Phase 3 — Basic Graph Visualization

**Release**: Later. A clickable graph is not required for Milestone A or v1. Prerequisite and neighborhood views wait for this phase.

**Goal**: Visual graph of the knowledge base with color-coded edge types.

**Module**: [graph_viz.md](../roadmaps/graph_viz.md)

- [ ] Cytoscape.js `GraphView` component
- [ ] Node/edge rendering by type with layout options
- [ ] Filter panel, neighborhood view, search-and-focus
- [ ] Legend and minimap

**Deliverable**: Working graph view for 500-node graphs.

---

## Phase 4 — Rich Content

**Release**: Rendered LaTeX ships in Milestone A with Phase 1. The local PDF reader ships in v1. Mermaid and images may ship in v1. Python code execution is later, because the middleware is not on the v1 launch path.

**Goal**: Images, Mermaid, WYSIWYG LaTeX, and, later, code execution preview.

**Module**: [editor.md](../roadmaps/editor.md) (Phase 4 section)

- [ ] Image drag-and-drop with inline CM6 widgets
- [ ] Mermaid fenced block rendering
- [ ] Full WYSIWYG LaTeX with auto-completion
- [ ] Python code block execution via the middleware sidecar (later; v1 launches without that sidecar)
- [x] Link directly to individual equations and code snippets
- [ ] Link directly to source annotations (V1-01, #45)
- [ ] PDF.js reader in a **separate Tauri window** (v1); HQ shows a compact preview that focuses or reopens it
- [ ] Note editor in a **separate Tauri window** from slice 1; an HQ preview focuses or reopens it

**Deliverable**: Complete scientific authoring environment.

---

## Phase 5 — Event Tracking & Typed Ontology

**Release**: Task Kanban is Milestone A slice 1. Experiments, limitation anchors, `MIGHT_UNBLOCK` dormant search (manual links plus suggestions from the v1 local embeddings), area dashboards, and unstucking nudges are v1. The full edge ontology is later.

**Goal**: Project and experiment tracking, with dormant failures offered from an explicit link.

**Modules**: [graph_db.md](../roadmaps/graph_db.md), [editor.md](../roadmaps/editor.md)

- [ ] ProjectView (Kanban over a project's `CONTAINS` children), ExperimentView, Timeline, LimitationTracker
- [ ] Configurable unblocker alert (inline badge or filing prompt) and the Revisit lane of the Review queue for `MIGHT_UNBLOCK` links. An experiment enters that search only with at least one limitation sentence. Suggestions come from the v1 local embeddings ([ai_intelligence.md](../roadmaps/ai_intelligence.md))
- [ ] Area dashboards and unstucking nudges (v1)
- [ ] Structured supertag property panels with derived fields

**Deliverable**: Structured research journal with dormant thread notifications.

---

## Phase 6 — Hierarchical Meta-Graph & Semantic Zoom

**Release**: Later. This follows v1.

**Goal**: Three-tier semantic zoom (macro → meso → micro).

**Module**: [graph_viz.md](../roadmaps/graph_viz.md) (Phase 6 section)

- [ ] Domain hierarchy in CozoDB
- [ ] Sigma.js macro view, Cytoscape meso/micro views
- [ ] ZoomController with LOD and Venn-diagram cluster overlays
- [ ] Performance: virtualization, Web Worker layout offload

**Deliverable**: Navigate from disciplinary overview to atomic equation derivations.

---

## Phase 7 — Spatial Whiteboard

**Release**: v1, after Milestone A. Arrows use the small vocabulary in the release cuts. `related` does not wake dormant experiments.

**Goal**: Infinite canvas for active sensemaking integrated with the graph.

**Module**: [whiteboard.md](../roadmaps/whiteboard.md)

- [ ] tldraw integration with `KnowledgeNodeShape` in a **detached window**; HQ compact preview focuses or reopens it
- [ ] Node palette, custom edge tool, CozoDB sync of the three v1 relations; layout stored as a sidecar file in the vault
- [ ] Whiteboard sessions as `#Whiteboard` nodes; note cards open the editor window; PDF cards open the reader window

**Deliverable**: Spatial thinking environment with permanent hypergraph edges.

---

## Phase 8 — Projects & Tasks

**Release**: Milestone A slice 1. This does not wait for the graph view, the whiteboard, or the CodeMirror editor. The prerequisite graph picture waits for Phase 3.

**Goal**: Track projects, nested sub-projects, and tasks with optional prerequisites.

**Module**: [planner.md](../roadmaps/planner.md)

- [ ] Task/project commands with single-parent containment and acyclic prerequisites
- [ ] Task list, project outline with rolled-up progress, Kanban, critical path
- [ ] Prerequisite graph view with done/ready/blocked/overdue states and "what must I do before X" focus (later, with Phase 3)
- [ ] Quick capture with offline natural-language dates; `#task` checkbox promotion
- [ ] HQ landing page with unfinished approaching/overdue tasks, selectable focused/comprehensive Today lists, and compact previews that reopen the full surface
- [x] Daily journal page linked from the HQ, plus the end-of-day shutdown screen: log what happened, decide tomorrow's focus (slice 1, manual; the LLM weekly review is later)
- [x] Global system-wide hotkey / tray jot box that captures into the Inbox while Second Mind is unfocused (A1-21, #32; platform checks tracked in app_shell.md)
- [x] Day board: spatial drag-to-plan canvas of today's tasks, **first work in slice 2**, as a detached window with an HQ preview (A2-02, #39)
- [x] Stats dashboard: hours per project and habit over weeks, derived from work sessions, **first work in slice 2** alongside the day board (A2-01, #38)
- [ ] Explicit start dates, manual effort estimates, lead-time buffers, and workload-versus-availability display (slice 1)
- [ ] Optional planning proposals and optional automated duration estimation (v1)
- [ ] Modular assistance: smaller first steps, short start-now sessions, rescheduling, and priority reconsideration (v1)
- [ ] Timer/manual work sessions with corrections and project roll-up (slice 1: basic timer with a start button on tasks; the Deep Work micro-step and wrap-up prompts complete at v1)

**Deliverable**: Project and task manager whose items link to the notes they concern.

---

## Phase 9 — Calendar & Recurrence

**Release**: The compact month, today's agenda, tray, and desktop reminders are Milestone A slice 1. The phone calendar is v1.

**Goal**: Events, deadlines, and time-blocked tasks on a calendar.

**Module**: [planner.md](../roadmaps/planner.md)

- [x] Rust recurrence engine (RRULE subset, exceptions, DST-safe)
- [ ] Month/week/day/agenda views with drag-to-schedule
- [ ] Monthly agenda overview accessible from the HQ; deadlines distinct from intended starts and scheduled work
- [ ] ICS file import (migrate the previous calendar) and export (backup / send); no live sync with another calendar; desktop/phone OS reminders while the UI is closed, reconciled after start/wake
- [ ] Autostart at login, minimized to the tray; the tray icon toggles the main window, no mini popup (slice 1)
- [ ] Notification on/off and intensity settings; background lifecycle shared with the app shell and Android companion

**Deliverable**: Offline calendar unified with tasks and notes.

---

## Phase 10 — Habits & Gamification

**Release**: Habit tracking and gamification are Milestone A slice 1 (owner decision, 2026-10-02). Gamification stays off unless the user enables it.

**Goal**: Consistency in habits to build or break, reinforced by optional, non-punitive game mechanics.

**Module**: [planner.md](../roadmaps/planner.md)

- [ ] Build/break habits with flexible schedules, skips, rest days, and pauses
- [ ] Per-habit missed-session behavior: replacement proposals, outstanding quotas, or configured skip/rest handling
- [ ] Heatmaps, streaks, and completion rates derived from the habit log
- [ ] Explicit task/project-to-habit time credit with no duplicate minutes in aggregate workload
- [ ] Today's habit progress integrated into the HQ; Kotlin companion scope in [android.md](../roadmaps/android.md)
- [ ] XP, levels, achievements, and goal-linked quests (slice 1)
- [ ] Gamification behind a settings toggle, off by default (slice 1)

**Deliverable**: Habit tracker tied to `#Goal` nodes.

---

## Phase 11 — AI Intelligence Layer

**Release**: Desktop Coding-Assistants dispatch is v1 and is specified in [agent_integration.md](../roadmaps/agent_integration.md). Zero-config local embeddings (`fastembed-rs`) for limitation matching and near-duplicate flagging are v1. The Connections View and Idea Incubator are v1.1. Ollama embeddings, GraphRAG, GNN, the translation engine, and Reading Paths are later.

**Goal**: Active cognitive partner via embeddings, GraphRAG, and GNN link prediction.

**Module**: [ai_intelligence.md](../roadmaps/ai_intelligence.md)

- [ ] Zero-config local embeddings in Rust (`fastembed-rs`) → CozoDB HNSW index (v1)
- [ ] Connections View and Idea Incubator intelligence (v1.1)
- [ ] Vector embeddings via Ollama → CozoDB HNSW index (later)
- [ ] GraphRAG pipeline with Datalog-grounded context
- [ ] GNN link prediction via ONNX Runtime
- [ ] Interdisciplinary Translation Engine and Abstract Edge Generator
- [ ] Planning intelligence: goal → task breakdown, task extraction from notes, weekly review; respect proposal settings
- [ ] Deep desktop [Coding-Assistants integration](../roadmaps/agent_integration.md): dispatch, progress, questions, results, and review
- [ ] User-selected agent authority; cloud delegation only when permitted and limited to authorized context

**Deliverable**: System suggests connections and answers multi-hop questions.

---

## Phase 12 — Advanced Cognitive Features

**Release**: The Review queue, graph hygiene, and unstucking nudges are v1 (Review placement at v1 is provisional). The Research Log is v1.1. Derivation trees, the compass, the time-travel UI, lineage, and Proof of Work are later.

**Goal**: Time-travel, equation derivation trees, goal pathfinding, lineage tracking.

**Module**: [cognitive_features.md](../roadmaps/cognitive_features.md)

- [ ] Unified Review queue: FSRS active recall over starred cards, time-resurfaced notes, and might-unblock revisits (v1)
- [ ] Configurable graph hygiene and the Graph Health destination (v1)
- [ ] Research Log (v1.1); Proof of Work (later)
- [ ] Time-travel state reconstruction with side-by-side diff
- [ ] Math-Graphs (equation derivation trees + SymPy verification)
- [ ] Knowledge Compass (weighted shortest-path learning curricula)
- [ ] Hypothesis & Experiment Lineage Tracker

**Deliverable**: Research instrument with mathematical rigor enforcement.

---

## Phase 13 — Plugin Architecture

**Release**: The sandbox ships in v1 with a minimal API sized for the three reference plugins (owner, Kimi dialogue). Post-v1 extension items stay later.

**Goal**: Extensibility without recompiling the application binary.

**Module**: [plugins.md](../roadmaps/plugins.md)

- [ ] PluginManifest format and Web Worker sandbox (manifest format exists — see [plugins.md](../roadmaps/plugins.md))
- [ ] Permissioned postMessage API (v1)
- [ ] Named UI slots in React component tree (v1)
- [ ] Reference plugins (data-viz and paper-importer: v1; sympy: later, blocked on the Python middleware)

**Deliverable**: Drop-in plugins with documented API; the sandbox is present from v1.

---

## Phase 14 — Performance, Polish & Scale

**Release**: Automatic CozoDB and PDF snapshots are v1, together with note export and export of planner and graph data that does not already live in the vault. Caching, theming, accessibility, and the large-graph test suite are later; the onboarding wizard moved to the Milestone A slice 1 setup wizard.

**Goal**: Keep the morning-switch archive recoverable, then polish the versions after v1.

**Modules**: all

- [ ] CozoDB query caching, embedding batch updates (later)
- [ ] Theming system and accessibility (later)
- [ ] Automatic on-disk snapshots of CozoDB and the app-managed PDF/attachment store (v1)
- [ ] Export of planner data and typed relations that are not already in the Markdown vault (v1). Note bodies do not need a separate export; they are the vault files.
- [ ] Note export (v1): per-note and bulk LaTeX/Markdown export, plus JSON/XML settings round-trip — specified in [editor.md](../roadmaps/editor.md) and [app_shell.md](../roadmaps/app_shell.md)
- [ ] Integration test suite on a 100-node synthetic graph (later)

**Deliverable**: v1 can be trusted because the vault is on disk, CozoDB and PDFs have snapshots, and graph/planner data that is not in the files can be exported. Later polish is not part of that release.

---

## Feature Priority Matrix

| # | Feature | Impact | Effort | Phase |
| - | ------- | ------ | ------ | ----- |
| 1 | Core editor (MD + LaTeX WYSIWYG) | Critical | Medium | 1, 4 |
| 2 | Typed hypergraph edges | Critical | Medium | 2 |
| 3 | Supertag field system | High | Medium | 2, 5 |
| 4 | Basic graph visualization | High | Medium | 3 |
| 5 | Semantic zoom | High | High | 6 |
| 6 | Vector semantic search | High | Low | 11 |
| 7 | GraphRAG local LLM | High | High | 11 |
| 8 | Dormant thread detection | High | Medium | 5 |
| 9 | GNN link prediction | Medium | High | 11 |
| 10 | Time-travel reconstruction | Medium | Low | 12 |
| 11 | Knowledge Compass | Medium | High | 12 |
| 12 | Equation Derivation Trees | Medium | High | 12 |
| 13 | Spatial whiteboard | Medium | Medium | 7 |
| 14 | Plugin architecture | Medium | Medium | 13 (sandbox v1; extensions later) |
| 15 | Tasks, sub-projects & prerequisite graph | High | Medium | 2, 8 |
| 16 | Calendar & recurrence | High | High | 9 |
| 17 | Habit tracking and linked work-time credit | Critical | To re-estimate | 10 |
| 18 | Gamification (XP, levels, quests) | Low | Low | 10 (slice 1) |
| 19 | HQ, early starts, and configurable assistance | Critical | To re-estimate | 8–10 |
| 20 | Notifications with UI closed and intensity controls | High | To re-estimate | 9–10 |
| 21 | Kotlin Android planner and simple sync | High | To re-estimate | Companion to 8–10 (v1) |
| 22 | Deep Coding-Assistants integration | High | To re-estimate | v1 desktop; see agent_integration |
| 23 | Independently linkable content and annotations | High | To re-estimate | 1–4 |
| 24 | Autostart tray, global hotkey capture, UI-closed reminders | High | To re-estimate | 0, 9 (Milestone A slice 1) |
| 25 | Adopt existing Obsidian vault as live folder | High | To re-estimate | 1 (slice 1) |
| 26 | Daily journal and end-of-day shutdown screen (with Inbox triage folded in) | High | Low | 8–9 (slice 1) |
| 27 | Stats dashboard and day board | High | To re-estimate | 8 (slice 2 front, before CodeMirror) |
| 28 | Markdown vault as live note store, CozoDB as index | Critical | To re-estimate | 1–2 |
| 29 | Detached PDF reader window with HQ miniatures | High | To re-estimate | 0, 4 (v1) |
| 30 | Second Mind as the only calendar (ICS migrate/export only) | High | Low | 9 (slice 1) |
| 31 | Full command palette in slice 1 | High | Low | 1 (slice 1) |
| 32 | Recovery rails: trash, undo, note version history | High | Medium | 1, 2, 14 (v1) |
| 33 | Note export (LaTeX/Markdown, per-note + bulk) and settings round-trip | Medium | Medium | 14 (v1) |
| 34 | Plugin sandbox (minimal API, reference plugins) | Medium | Medium | 13 (v1) |
| 35 | Per-note side-by-side vault merge prompt for two-writer conflicts | High | Medium | 1 (slice 1) |
| 36 | Slice-1 quality gate: sub-5s cold start, full offline, all suites green | High | Low | 0, 14 (slice 1) |
| 37 | Backlinks panel as load-bearing slice-1 navigation (no early mini-graph) | High | Low | 1 (slice 1) |
| 38 | Note templates: `#Experiment` and `#Paper` first set (v1) | Medium | Low | 1, 2, 5 (v1) |
| 39 | Unified quiet Review queue (FSRS active recall, time resurfacing, might-unblock) | High | Medium | 12 (v1) |
| 40 | Star-flagged highlight/equation/annotation cards with vault-resident membership | High | Medium | 1, 4, 12 (v1) |
| 41 | Configurable graph hygiene (rename propagation, dead links, orphans, near-duplicate flagging) | High | Medium | 2, 12 (v1) |
| 42 | Persistent taskbar/strip with all surfaces, icon + badge | High | Medium | 0 (slice 1) |
| 43 | Area dashboards (active projects, dormant experiments, unread papers, progress) | High | Medium | 5 (v1) |
| 44 | Web clipper (browser extension → #WebClip vault note) | High | Medium | 15 (v1) |
| 45 | Unstucking nudges (stale notes, unconnected papers, dormant resurfacing) | Medium | Low | 5 (v1) |
| 46 | Data file attachments (CSV/JSON → data-viz plugin charts) | Medium | Low | 5, 13 (v1) |
| 47 | Daily journal auto-log (sessions, check-ins, completions at top) | Medium | Low | 8 (slice 1) |
| 48 | Connections View (curated cross-cutting insights, all sources, automatic) | High | High | 11 (v1.1) |
| 49 | Research Log (narrative + embedded structured data) | High | High | 12 (v1.1) |
| 50 | Idea Incubator (#Idea supertag, connection growth tracking, resurfacing) | Medium | Medium | 11 (v1.1) |
| 51 | Document Composer (sidebar, citations, bibliography, LaTeX compile) | High | High | 16 (later) |
| 52 | Concept-to-code tracking (code entities as graph nodes, automatic repo indexing) | High | High | 17 (later) |
| 53 | Reading Paths (suggested paper reading order) | Medium | Medium | 11 (later) |
| 54 | Proof of Work (auto-generated summary for advisors, grants, reviews) | Medium | Medium | 12 (later) |

---

## Risk Register

| Risk | Likelihood | Severity | Mitigation |
| ---- | ---------- | -------- | ---------- |
| CozoDB API instability | Medium | High | Pin version; abstraction layer; Kùzu fallback |
| Tauri WebView inconsistencies | Medium | Medium | Cross-platform CI from Phase 0 |
| Ollama resource consumption | High | Medium | Opt-in AI; model size guidance; battery pause |
| GNN instability on small graphs | High | Medium | Disable until 500+ nodes; pre-trained HGT base |
| CM6 + KaTeX cursor bugs | Medium | High | Regression document suite; source-preview fallback |
| Datalog performance at 50K+ nodes | Medium | High | Query cache from Phase 2; index hints |
| Recurrence edge cases (DST, series splits, retroactive edits) | High | Medium | RRULE subset only; expansion in Rust with property tests; stable occurrence keys |
| Expanded HQ scope and stale estimates | High | High | Build Milestone A as slice 1 then slice 2, then v1, as in the release cuts. Keep mobile agents and complex sync deferred |
| Obsidian import fidelity gaps (plugin syntax, embeds, exotic constructs) | Medium | Medium | Full fidelity scoped to folders, wikilinks, tags, and inline math; unresolved constructs are reported, never silently mangled |
| Vault file and CozoDB index diverge (external editor, git merge, crash mid-save) | High | High | File is the write authority for note bodies; reindex on vault change; never silently overwrite a newer file from a stale index |
| Two writers during the Obsidian-overlap period | Medium | High | Reindex on vault change from slice 1; concurrent edits resolve through an explicit per-note side-by-side merge prompt (owner, OpenCode dialogue), never a blind last-write; the file stays the write authority |
| Slice-1 bundle slips its quality bar under schedule pressure | Medium | Medium | Gate slice 1 on the OpenCode quality bar: sub-5s cold start, full offline, all suites green (cargo, vitest/typecheck, pytest, MkDocs strict) |
| Gamification backfiring (streak anxiety, XP farming) | Medium | Low | Settings toggle, off by default; no loss mechanics; daily XP cap; skips and rest days preserve streaks |
| Duplicate time credit across devices or eligibility links | Medium | High | Stable session IDs, deduplicated aggregation, visible overlapping-session conflicts |
| Background notification delivery varies by OS state | Medium | High | Test UI-closed behavior, surface permissions, reconcile missed delivery without promising delivery while powered off |
| Agent actions exceed selected authority | Medium | High | Enforce permissions and context scope at dispatch and update boundaries; expose run history |
| Plugin sandbox over-permissioned in v1 | Medium | High | Permissioned postMessage API with explicit grants only; no DOM or filesystem access from workers; audit plugin permissions in settings |
| App-managed note revisions grow without bound | Medium | Low | Compressed sidecar store with a retention policy; cap revisions per note and compact old ones |
| LaTeX/Markdown export loses math or structure | Medium | Medium | Round-trip tests on math-heavy notes; the export is lossless for the vault subset or it reports what was dropped |
| Review queue becomes punitive or guilt-inducing | Medium | Medium | Quiet by default; verbosity/strict is opt-in; never use guilt copy; bury/suspend/leech escape valves; respects the non-punitive gamification rule |
| Automatic graph hygiene rewrites meaning | Medium | High | User-selected automation level; only safe reversible edits auto-run (with log/undo); merges and deletes are proposed for confirmation |
| Review cards orphan when source highlights change | Medium | Medium | Deleting a source deletes its card; editing prompts to update; unresolved cards are reported, not silently mismatched |
| Scope expansion from Qwen brainstorm features overwhelms v1 timeline | High | High | Strict triage: only taskbar, area dashboards, web clipper, unstucking nudges, data attachments, and journal auto-log are in v1; Connections View, Research Log, and Idea Incubator are v1.1; Document Composer, concept-to-code, Reading Paths, and Proof of Work are later |
| Connections View produces noise over signal | Medium | Medium | Start with conservative scoring; weight explicit edges and embedding similarity higher than temporal co-occurrence; user can filter sources and set a minimum relevance threshold |
| Web clipper produces low-quality vault notes (broken formatting, missing images) | Medium | Medium | Readability-style extraction with fallback to raw HTML; clip quality is reported (e.g. "3 images could not be captured"); user reviews before filing |
| Automatic code indexing consumes excessive resources on large repos | Medium | Medium | Index only designated repos; incremental parsing on file change (tree-sitter); cap index depth (e.g. public functions/classes only, not internal helpers); pause when the app is in the foreground |
| Area dashboards become stale or redundant with the HQ | Low | Medium | Dashboards are on-demand, not auto-shown; they surface only actionable items (dormant experiments, approaching deadlines, unread papers) not a duplicate of the HQ task list |
| Idea Incubator resurfaces too aggressively or too rarely | Medium | Low | Resurfacing threshold is configurable (e.g. minimum 2 new connections); ideas can be manually paused or dismissed; the Incubator view shows connection growth so the user can judge |
| Document Composer duplicates effort already possible with notes + export | Medium | Medium | The composer is explicitly scoped: it adds citations, bibliography, and structured cross-references that plain notes cannot; if the export pipeline proves sufficient, the composer can stay simple |

## Remaining Product/Implementation Choices

- Android UI toolkit, local persistence, and supported OS versions. The phone headquarters is v1; sync transport (Wi-Fi P2P default) and Inbox conflict triage are decided.
- Automated duration estimator method, cold-start behavior, and precedence between conflicting start-planning inputs.
- Agent permission presets/defaults, connection contract, and completion-review policy. Configurability is agreed; unrestricted automation is not the default by implication.
- Re-estimated effort for expanded modules; the original timeline does not include these additions.
- Git is allowed by the file store but is not a product feature. Vault change detection is hybrid (watch + slow poll).
- Note export mechanism (pandoc-style pipeline vs built-in) and the settings JSON/XML schema.
- Recurrence-engine placement inside the calendar step (RRULE subset with month/agenda/ICS/reminders vs following), and the merge-prompt detail design (surface, choices, diff presentation).
- How the sub-5s cold start is measured (which machine profile, warm vs cold disk cache) and whether the pytest/MkDocs gate covers middleware and docs that are not on the launch path.
- Review placement (v1 versus earlier) and the default FSRS desired-retention target, daily caps, and whether parameters optimize from local history.
- Which graph-hygiene actions may run automatically at each automation level, and where confirmations surface.
- Where the star is encoded in the file and how a card references its source anchor.
- Connections View scoring weights, minimum relevance threshold, and whether the user can disable individual sources (tags, embeddings, temporal, etc.).
- Area dashboard layout: which sections are shown, collapsible vs fixed, and whether areas can have custom sections.
- Idea Incubator resurfacing threshold (minimum new connections), notification vs silent resurfacing, and whether incubating ideas appear on the HQ.
- Document composer citation format (BibTeX, CSL JSON) and whether the composer uses a built-in LaTeX compiler or delegates to an external tool.
- Concept-to-code tracking: which languages are supported first, the tree-sitter grammar set, and whether code entities auto-sync on repo change or on explicit re-index.
- Research Log generation frequency (on-demand, weekly, monthly) and whether it can be exported as a standalone document.
- Proof of Work output format (Markdown, LaTeX, PDF) and the level of customization (template selection, date range, area filtering).
- Taskbar/strip placement (top, bottom, side), badge taxonomy (what status types are shown), and whether entries are reorderable.
