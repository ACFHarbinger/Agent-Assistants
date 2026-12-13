> **Imported from [Second-Mind](https://github.com/ACFHarbinger/Second-Mind) `7cc17f3` (2026-12-12 native port).** Tauri/React/Rust paths below are the historical source. Agent-Assistants destinations, owning lanes, and the canonical priority order live in [second_mind_merge.md](roadmaps/second_mind_merge.md). CozoDB stays; Python reaches it through pycozo / cozo-embedded. Qt screens and the Python control service replace the Tauri shell.

# Second Mind — Work Packages

*The backlog derived from the [release cuts](ROADMAP.md#release-cuts). Each work package is one GitHub issue on [project 33](https://github.com/users/ACFHarbinger/projects/33), grouped under one epic per release. Created 2026-10-02.*

A work package is a buildable feature. Its issue carries the acceptance checklist, taken from the module roadmap named in the last column. The module roadmaps stay the specification; this file is the index. Sizes are rough estimates (S, M, L, XL), not a schedule.

When a roadmap changes, update the affected issue and this table in the same change. IDs are stable: a dropped package keeps its ID and is closed, not renumbered.

| Release | Epic | Packages |
| ------- | ---- | -------- |
| Scaffold | [#5](https://github.com/ACFHarbinger/Second-Mind/issues/5) | 5 |
| Milestone A — Slice 1 | [#11](https://github.com/ACFHarbinger/Second-Mind/issues/11) | 26 |
| Milestone A — Slice 2 | [#37](https://github.com/ACFHarbinger/Second-Mind/issues/37) | 6 |
| v1 — Morning Switch | [#44](https://github.com/ACFHarbinger/Second-Mind/issues/44) | 27 |
| v1.1 — Synthesis | [#73](https://github.com/ACFHarbinger/Second-Mind/issues/73) | 3 |
| Later | [#77](https://github.com/ACFHarbinger/Second-Mind/issues/77) | 20 |
| Lab — parallel track | [#170](https://github.com/ACFHarbinger/Second-Mind/issues/170) | 8 |

---

## Scaffold

Phase 0. Reproducible skeleton and tooling. C++, Python, and Ollama are not on this launch path.

Epic: [#5](https://github.com/ACFHarbinger/Second-Mind/issues/5)

| ID | Work package | Size | Depends on | Issue | Roadmap |
| -- | ------------ | ---- | ---------- | ----- | ------- |
| `SC-01` | Initialize the Tauri 2.0 + React 18 + TypeScript + Vite app | S | — | [#6](https://github.com/ACFHarbinger/Second-Mind/issues/6) | [app_shell](roadmaps/app_shell.md) |
| `SC-02` | CozoDB store initialization and migration runner | M | SC-01 | [#7](https://github.com/ACFHarbinger/Second-Mind/issues/7) | [app_shell](roadmaps/app_shell.md), [planner](roadmaps/planner.md) |
| `SC-03` | Lint and format tooling for frontend and Rust | S | SC-01 | [#8](https://github.com/ACFHarbinger/Second-Mind/issues/8) | [app_shell](roadmaps/app_shell.md) |
| `SC-04` | Tauri IPC command skeleton | S | SC-02 | [#9](https://github.com/ACFHarbinger/Second-Mind/issues/9) | [app_shell](roadmaps/app_shell.md) |
| `SC-05` | Window configuration with multi-window support | S | SC-01 | [#10](https://github.com/ACFHarbinger/Second-Mind/issues/10) | [app_shell](roadmaps/app_shell.md) |

---

## Milestone A — Slice 1

The HQ ships first with a plain Markdown editor over a live vault, and replaces the calendar app. Build order: tasks + Kanban, then habits + time credit, then the calendar step, then vault/import, tray, capture, palette, wizard, and history.

Epic: [#11](https://github.com/ACFHarbinger/Second-Mind/issues/11)

| ID | Work package | Size | Depends on | Issue | Roadmap |
| -- | ------------ | ---- | ---------- | ----- | ------- |
| `A1-01` | Planner schema, supertags, and readiness/progress rules | M | SC-02 | [#12](https://github.com/ACFHarbinger/Second-Mind/issues/12) | [graph_db](roadmaps/graph_db.md), [planner](roadmaps/planner.md) |
| `A1-02` | Planner state history: `Validity` key fix, undo, and "what changed" | M | A1-01 | [#13](https://github.com/ACFHarbinger/Second-Mind/issues/13) | [graph_db](roadmaps/graph_db.md), [planner](roadmaps/planner.md) |
| `A1-03` | Extended planner schema: start-planning inputs, work sessions, habit links, preferences | M | A1-01 | [#14](https://github.com/ACFHarbinger/Second-Mind/issues/14) | [planner](roadmaps/planner.md), [graph_db](roadmaps/graph_db.md) |
| `A1-04` | Task and project commands | M | A1-01, SC-04 | [#15](https://github.com/ACFHarbinger/Second-Mind/issues/15) | [planner](roadmaps/planner.md) |
| `A1-05` | Headquarters first screen | L | A1-04 | [#16](https://github.com/ACFHarbinger/Second-Mind/issues/16) | [app_shell](roadmaps/app_shell.md), [planner](roadmaps/planner.md) |
| `A1-06` | Task list, Inbox, and project outline with rolled-up progress | M | A1-04 | [#17](https://github.com/ACFHarbinger/Second-Mind/issues/17) | [planner](roadmaps/planner.md) |
| `A1-07` | Kanban with blocked/ready states | M | A1-04 | [#18](https://github.com/ACFHarbinger/Second-Mind/issues/18) | [planner](roadmaps/planner.md), [graph_db](roadmaps/graph_db.md) |
| `A1-08` | Habit model and logging | L | A1-03 | [#19](https://github.com/ACFHarbinger/Second-Mind/issues/19) | [planner](roadmaps/planner.md) |
| `A1-09` | Habit check-in grid and dashboard | M | A1-08, A1-05 | [#20](https://github.com/ACFHarbinger/Second-Mind/issues/20) | [planner](roadmaps/planner.md) |
| `A1-10` | Work timer and sessions with deduplicated time credit | M | A1-03, A1-08 | [#21](https://github.com/ACFHarbinger/Second-Mind/issues/21) | [planner](roadmaps/planner.md) |
| `A1-11` | Calendar views, compact month, and today's agenda | L | A1-04, A1-05 | [#22](https://github.com/ACFHarbinger/Second-Mind/issues/22) | [planner](roadmaps/planner.md) |
| `A1-12` | Recurrence engine | L | A1-01 | [#23](https://github.com/ACFHarbinger/Second-Mind/issues/23) | [planner](roadmaps/planner.md) |
| `A1-13` | ICS import and export | M | A1-11, A1-12 | [#24](https://github.com/ACFHarbinger/Second-Mind/issues/24) | [planner](roadmaps/planner.md) |
| `A1-14` | Tray lifecycle and reminders with the window closed | L | A1-11 | [#25](https://github.com/ACFHarbinger/Second-Mind/issues/25) | [app_shell](roadmaps/app_shell.md), [planner](roadmaps/planner.md) |
| `A1-15` | Early-start planning inputs | M | A1-03, A1-05 | [#26](https://github.com/ACFHarbinger/Second-Mind/issues/26) | [planner](roadmaps/planner.md) |
| `A1-16` | Live Markdown vault and note index | L | SC-04 | [#27](https://github.com/ACFHarbinger/Second-Mind/issues/27) | [editor](roadmaps/editor.md), [graph_db](roadmaps/graph_db.md) |
| `A1-17` | Hybrid vault sync and two-writer merge prompt | L | A1-16 | [#28](https://github.com/ACFHarbinger/Second-Mind/issues/28) | [editor](roadmaps/editor.md) |
| `A1-18` | Plain Markdown editor in a detached window, with backlinks | M | A1-16, SC-05 | [#29](https://github.com/ACFHarbinger/Second-Mind/issues/29) | [editor](roadmaps/editor.md) |
| `A1-19` | Adopt an existing Obsidian vault with full fidelity | M | A1-16, A1-17 | [#30](https://github.com/ACFHarbinger/Second-Mind/issues/30) | [editor](roadmaps/editor.md) |
| `A1-20` | Command palette, quick capture, and shortcut map | M | A1-04, A1-16 | [#31](https://github.com/ACFHarbinger/Second-Mind/issues/31) | [app_shell](roadmaps/app_shell.md), [editor](roadmaps/editor.md), [planner](roadmaps/planner.md) |
| `A1-21` | Global hotkey jot box into the Inbox | S | A1-14, A1-06 | [#32](https://github.com/ACFHarbinger/Second-Mind/issues/32) | [app_shell](roadmaps/app_shell.md) |
| `A1-22` | Daily journal with auto-log and end-of-day shutdown screen | M | A1-10, A1-18 | [#33](https://github.com/ACFHarbinger/Second-Mind/issues/33) | [planner](roadmaps/planner.md), [editor](roadmaps/editor.md) |
| `A1-23` | Persistent taskbar of open surfaces | M | SC-05 | [#34](https://github.com/ACFHarbinger/Second-Mind/issues/34) | [app_shell](roadmaps/app_shell.md) |
| `A1-24` | First-run setup wizard and settings persistence | S | A1-13, A1-16, A1-08 | [#35](https://github.com/ACFHarbinger/Second-Mind/issues/35) | [app_shell](roadmaps/app_shell.md) |
| `A1-25` | Slice-1 quality gate and acceptance scenarios | S | A1-14, A1-19, A1-22 | [#36](https://github.com/ACFHarbinger/Second-Mind/issues/36) | [app_shell](roadmaps/app_shell.md), [planner](roadmaps/planner.md) |
| `A1-26` | Optional gamification | M | A1-09 | [#71](https://github.com/ACFHarbinger/Second-Mind/issues/71) | [planner](roadmaps/planner.md) |

---

## Milestone A — Slice 2

Stats dashboard and day board first, then CodeMirror with rendered LaTeX and anchors. Completing this slice is the target for leaving Obsidian.

Epic: [#37](https://github.com/ACFHarbinger/Second-Mind/issues/37)

| ID | Work package | Size | Depends on | Issue | Roadmap |
| -- | ------------ | ---- | ---------- | ----- | ------- |
| `A2-01` | Stats dashboard | M | A1-10 | [#38](https://github.com/ACFHarbinger/Second-Mind/issues/38) | [planner](roadmaps/planner.md) |
| `A2-02` | Day board | M | A1-11, A1-23 | [#39](https://github.com/ACFHarbinger/Second-Mind/issues/39) | [planner](roadmaps/planner.md), [app_shell](roadmaps/app_shell.md) |
| `A2-03` | CodeMirror 6 editor core | L | A1-18 | [#40](https://github.com/ACFHarbinger/Second-Mind/issues/40) | [editor](roadmaps/editor.md) |
| `A2-04` | Rendered inline and display LaTeX | L | A2-03 | [#41](https://github.com/ACFHarbinger/Second-Mind/issues/41) | [editor](roadmaps/editor.md) |
| `A2-05` | Stable anchors and independently linkable content | L | A2-03 | [#42](https://github.com/ACFHarbinger/Second-Mind/issues/42) | [editor](roadmaps/editor.md), [graph_db](roadmaps/graph_db.md) |
| `A2-06` | Editor shell: navigation history and settings panel | S | A2-03 | [#43](https://github.com/ACFHarbinger/Second-Mind/issues/43) | [editor](roadmaps/editor.md) |

---

## v1 — Morning Switch

Papers, whiteboards, dormant experiments, Review and graph hygiene, agent dispatch, the phone headquarters, backup, recovery, export, and the plugin sandbox.

Epic: [#44](https://github.com/ACFHarbinger/Second-Mind/issues/44)

| ID | Work package | Size | Depends on | Issue | Roadmap |
| -- | ------------ | ---- | ---------- | ----- | ------- |
| `V1-01` | PDF intake and detached reader window | L | A2-05 | [#45](https://github.com/ACFHarbinger/Second-Mind/issues/45) | [editor](roadmaps/editor.md) |
| `V1-02` | Experiments, papers, limitations: supertags, templates, and experiment view | M | A2-05 | [#46](https://github.com/ACFHarbinger/Second-Mind/issues/46) | [graph_db](roadmaps/graph_db.md), [editor](roadmaps/editor.md) |
| `V1-03` | Dormant experiments: `MIGHT_UNBLOCK` links and unblocker alerts | M | V1-02 | [#47](https://github.com/ACFHarbinger/Second-Mind/issues/47) | [graph_db](roadmaps/graph_db.md) |
| `V1-04` | Zero-config local embeddings | M | V1-03 | [#48](https://github.com/ACFHarbinger/Second-Mind/issues/48) | [ai_intelligence](roadmaps/ai_intelligence.md) |
| `V1-05` | Whiteboard | L | V1-02, V1-01 | [#49](https://github.com/ACFHarbinger/Second-Mind/issues/49) | [whiteboard](roadmaps/whiteboard.md) |
| `V1-06` | Deep Work flow | M | A1-10, V1-01 | [#50](https://github.com/ACFHarbinger/Second-Mind/issues/50) | [planner](roadmaps/planner.md) |
| `V1-07` | Planning proposals, automated estimates, and modular assistance | L | A1-15 | [#51](https://github.com/ACFHarbinger/Second-Mind/issues/51) | [planner](roadmaps/planner.md) |
| `V1-08` | Review queue with FSRS active recall | L | A2-05, V1-03 | [#52](https://github.com/ACFHarbinger/Second-Mind/issues/52) | [cognitive_features](roadmaps/cognitive_features.md), [graph_db](roadmaps/graph_db.md) |
| `V1-09` | Starred cards and card lifecycle in the editor | M | V1-08 | [#53](https://github.com/ACFHarbinger/Second-Mind/issues/53) | [editor](roadmaps/editor.md) |
| `V1-10` | Graph hygiene and Graph Health | L | V1-04, A2-05 | [#54](https://github.com/ACFHarbinger/Second-Mind/issues/54) | [cognitive_features](roadmaps/cognitive_features.md), [graph_db](roadmaps/graph_db.md) |
| `V1-11` | Unstucking nudges | S | V1-03 | [#55](https://github.com/ACFHarbinger/Second-Mind/issues/55) | [cognitive_features](roadmaps/cognitive_features.md) |
| `V1-12` | Area dashboards | M | V1-02, A1-23 | [#56](https://github.com/ACFHarbinger/Second-Mind/issues/56) | [planner](roadmaps/planner.md), [graph_viz](roadmaps/graph_viz.md) |
| `V1-13` | Coding-Assistants dispatch and run lifecycle | L | A1-04 | [#57](https://github.com/ACFHarbinger/Second-Mind/issues/57) | [agent_integration](roadmaps/agent_integration.md) |
| `V1-14` | Agent context export, knowledge writeback, and review policy | L | V1-13, V1-02 | [#58](https://github.com/ACFHarbinger/Second-Mind/issues/58) | [agent_integration](roadmaps/agent_integration.md) |
| `V1-15` | Provider permissions for delegated work | M | V1-13 | [#59](https://github.com/ACFHarbinger/Second-Mind/issues/59) | [agent_integration](roadmaps/agent_integration.md) |
| `V1-16` | Snapshots and export of planner and graph data | M | A1-16 | [#60](https://github.com/ACFHarbinger/Second-Mind/issues/60) | [app_shell](roadmaps/app_shell.md) |
| `V1-17` | Recovery rails: trash, undo, and note version history | L | A1-02, A2-03 | [#61](https://github.com/ACFHarbinger/Second-Mind/issues/61) | [app_shell](roadmaps/app_shell.md), [editor](roadmaps/editor.md) |
| `V1-18` | Note export and settings round-trip | M | A2-04 | [#62](https://github.com/ACFHarbinger/Second-Mind/issues/62) | [editor](roadmaps/editor.md), [app_shell](roadmaps/app_shell.md) |
| `V1-19` | Plugin sandbox | L | A2-03 | [#63](https://github.com/ACFHarbinger/Second-Mind/issues/63) | [plugins](roadmaps/plugins.md) |
| `V1-20` | Reference plugins and data file attachments | M | V1-19, V1-02 | [#64](https://github.com/ACFHarbinger/Second-Mind/issues/64) | [plugins](roadmaps/plugins.md), [editor](roadmaps/editor.md) |
| `V1-21` | Web clipper | M | A1-16 | [#65](https://github.com/ACFHarbinger/Second-Mind/issues/65) | [editor](roadmaps/editor.md) |
| `V1-22` | Android: app foundation, Today, agenda, tasks and projects | L | A1-03 | [#66](https://github.com/ACFHarbinger/Second-Mind/issues/66) | [android](roadmaps/android.md) |
| `V1-23` | Android: habits, timers, and time credit | M | V1-22 | [#67](https://github.com/ACFHarbinger/Second-Mind/issues/67) | [android](roadmaps/android.md) |
| `V1-24` | Android: notifications with the UI closed | M | V1-22 | [#68](https://github.com/ACFHarbinger/Second-Mind/issues/68) | [android](roadmaps/android.md) |
| `V1-25` | Own-device sync between desktop and phone | XL | V1-22, A1-02 | [#69](https://github.com/ACFHarbinger/Second-Mind/issues/69) | [android](roadmaps/android.md) |
| `V1-26` | Images, media, and Mermaid in notes | M | A2-03 | [#70](https://github.com/ACFHarbinger/Second-Mind/issues/70) | [editor](roadmaps/editor.md) |
| `V1-28` | Inline edge creation and derived property panels | M | A2-05 | [#72](https://github.com/ACFHarbinger/Second-Mind/issues/72) | [graph_db](roadmaps/graph_db.md) |

---

## v1.1 — Synthesis

Connections View, Research Log, and Idea Incubator.

Epic: [#73](https://github.com/ACFHarbinger/Second-Mind/issues/73)

| ID | Work package | Size | Depends on | Issue | Roadmap |
| -- | ------------ | ---- | ---------- | ----- | ------- |
| `V11-01` | Connections View | L | V1-04 | [#74](https://github.com/ACFHarbinger/Second-Mind/issues/74) | [ai_intelligence](roadmaps/ai_intelligence.md), [graph_viz](roadmaps/graph_viz.md), [graph_db](roadmaps/graph_db.md) |
| `V11-02` | Research Log | L | A2-01, V1-02 | [#75](https://github.com/ACFHarbinger/Second-Mind/issues/75) | [cognitive_features](roadmaps/cognitive_features.md) |
| `V11-03` | Idea Incubator | M | V1-04 | [#76](https://github.com/ACFHarbinger/Second-Mind/issues/76) | [ai_intelligence](roadmaps/ai_intelligence.md), [graph_db](roadmaps/graph_db.md) |

---

## Later

Graph views, the full research ontology, local-LLM features, derivation trees, the Zotero replacement, Document Composer, and concept-to-code tracking. Kept coarse until closer.

Epic: [#77](https://github.com/ACFHarbinger/Second-Mind/issues/77)

| ID | Work package | Size | Depends on | Issue | Roadmap |
| -- | ------------ | ---- | ---------- | ----- | ------- |
| `LT-01` | Graph view and prerequisite graph | L | — | [#78](https://github.com/ACFHarbinger/Second-Mind/issues/78) | [graph_viz](roadmaps/graph_viz.md), [planner](roadmaps/planner.md) |
| `LT-02` | Semantic zoom | XL | LT-01 | [#79](https://github.com/ACFHarbinger/Second-Mind/issues/79) | [graph_viz](roadmaps/graph_viz.md) |
| `LT-03` | Full research edge ontology and hyperedges | L | — | [#80](https://github.com/ACFHarbinger/Second-Mind/issues/80) | [graph_db](roadmaps/graph_db.md) |
| `LT-04` | Time-travel query API and reconstruction UI | M | LT-01 | [#81](https://github.com/ACFHarbinger/Second-Mind/issues/81) | [cognitive_features](roadmaps/cognitive_features.md), [graph_db](roadmaps/graph_db.md) |
| `LT-05` | Ollama embeddings and semantic search | M | — | [#82](https://github.com/ACFHarbinger/Second-Mind/issues/82) | [ai_intelligence](roadmaps/ai_intelligence.md) |
| `LT-06` | GraphRAG pipeline and AI panel | XL | LT-05 | [#83](https://github.com/ACFHarbinger/Second-Mind/issues/83) | [ai_intelligence](roadmaps/ai_intelligence.md) |
| `LT-07` | GNN link prediction | XL | LT-03 | [#84](https://github.com/ACFHarbinger/Second-Mind/issues/84) | [ai_intelligence](roadmaps/ai_intelligence.md) |
| `LT-08` | Translation engine, abstract edges, and structural analogies | L | LT-05 | [#85](https://github.com/ACFHarbinger/Second-Mind/issues/85) | [ai_intelligence](roadmaps/ai_intelligence.md), [cognitive_features](roadmaps/cognitive_features.md) |
| `LT-09` | LLM planning intelligence | M | LT-06 | [#86](https://github.com/ACFHarbinger/Second-Mind/issues/86) | [ai_intelligence](roadmaps/ai_intelligence.md) |
| `LT-10` | Math-Graphs and SymPy verification | L | — | [#87](https://github.com/ACFHarbinger/Second-Mind/issues/87) | [cognitive_features](roadmaps/cognitive_features.md), [plugins](roadmaps/plugins.md) |
| `LT-11` | Knowledge Compass and Reading Paths | L | LT-03 | [#88](https://github.com/ACFHarbinger/Second-Mind/issues/88) | [cognitive_features](roadmaps/cognitive_features.md), [ai_intelligence](roadmaps/ai_intelligence.md) |
| `LT-12` | Hypothesis and experiment lineage tracker | M | LT-03 | [#89](https://github.com/ACFHarbinger/Second-Mind/issues/89) | [cognitive_features](roadmaps/cognitive_features.md) |
| `LT-13` | In-editor code execution | M | — | [#90](https://github.com/ACFHarbinger/Second-Mind/issues/90) | [editor](roadmaps/editor.md) |
| `LT-14` | Paper library: Zotero/BibTeX import and watched folder | L | — | [#91](https://github.com/ACFHarbinger/Second-Mind/issues/91) | [planner](roadmaps/planner.md) |
| `LT-15` | Document Composer | XL | — | [#92](https://github.com/ACFHarbinger/Second-Mind/issues/92) | [editor](roadmaps/editor.md) |
| `LT-16` | Concept-to-code tracking | XL | V11-01 | [#93](https://github.com/ACFHarbinger/Second-Mind/issues/93) | [graph_db](roadmaps/graph_db.md) |
| `LT-17` | Proof of Work summaries | M | V11-02 | [#94](https://github.com/ACFHarbinger/Second-Mind/issues/94) | [cognitive_features](roadmaps/cognitive_features.md) |
| `LT-18` | Plugin API extensions | L | V1-19 | [#95](https://github.com/ACFHarbinger/Second-Mind/issues/95) | [plugins](roadmaps/plugins.md) |
| `LT-19` | Performance and polish | L | — | [#96](https://github.com/ACFHarbinger/Second-Mind/issues/96) | [app_shell](roadmaps/app_shell.md) |
| `LT-20` | Android: agents and deeper graph maintenance follow-ups | M | V1-22, V1-10 | [#97](https://github.com/ACFHarbinger/Second-Mind/issues/97) | [android](roadmaps/android.md) |

---

## Lab — parallel track

The Second-Mind side of the Research Lab in [ADR-001](research/lab/ADR-001-lab-architecture.md). A parallel track beside Milestone A and v1 (owner decision, 2026-12-02): packages are gated on ADR-001 phase exits in WSmart-Route, not on v1. Added 2026-12-02.

Epic: [#170](https://github.com/ACFHarbinger/Second-Mind/issues/170)

| ID | Work package | Size | Depends on | Issue | Roadmap |
| -- | ------------ | ---- | ---------- | ----- | ------- |
| `LAB-01` | Lab surface scaffold | S | — | [#171](https://github.com/ACFHarbinger/Second-Mind/issues/171) | [lab](roadmaps/lab.md) |
| `LAB-02` | Pinned contract schemas | S | WSmart-Route phase 1 | [#172](https://github.com/ACFHarbinger/Second-Mind/issues/172) | [lab](roadmaps/lab.md) |
| `LAB-03` | Claim records and the promotion rules | M | — | [#173](https://github.com/ACFHarbinger/Second-Mind/issues/173) | [lab](roadmaps/lab.md) |
| `LAB-04` | Virtual vault mounts | L | — (phase W) | [#174](https://github.com/ACFHarbinger/Second-Mind/issues/174) | [lab](roadmaps/lab.md) |
| `LAB-05` | Lab schema migration and run-bundle import | L | LAB-01, LAB-02, WSmart-Route phase 2 | [#175](https://github.com/ACFHarbinger/Second-Mind/issues/175) | [lab](roadmaps/lab.md) |
| `LAB-06` | `LAB1` CLI one-shots | M | LAB-05 | [#176](https://github.com/ACFHarbinger/Second-Mind/issues/176) | [lab](roadmaps/lab.md) |
| `LAB-07` | Module-graph editor | XL | LAB-06 | [#177](https://github.com/ACFHarbinger/Second-Mind/issues/177) | [lab](roadmaps/lab.md) |
| `LAB-08` | Figures bound to run ids | M | LAB-05 | [#178](https://github.com/ACFHarbinger/Second-Mind/issues/178) | [lab](roadmaps/lab.md) |
