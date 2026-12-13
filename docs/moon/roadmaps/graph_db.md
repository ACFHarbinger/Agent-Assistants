> **Imported from [Second-Mind](https://github.com/ACFHarbinger/Second-Mind) `7cc17f3` (2026-12-12 native port).** Tauri/React/Rust paths below are the historical source. Agent-Assistants destinations, owning lanes, and the canonical priority order live in [second_mind_merge.md](second_mind_merge.md). CozoDB stays; Python reaches it through pycozo / cozo-embedded. Qt screens and the Python control service replace the Tauri shell.

**Agent-Assistants destination:** `schemas/` (pycozo in `control/src` workers) and `dashboard/src/screens/ca_memory`. **Lane:** graph/cozo/embeddings.

# Graph Database — Module Roadmap

**Paths**: `frontend/src-tauri/src/db/`, `schemas/`

**Release**: Milestone A needs vault-indexed note records, anchors, and the planner schema. v1 adds paper, experiment, limitation, and whiteboard supertags plus `MIGHT_UNBLOCK` and quiet `related`, the review-card/review-log relations with FSRS state, and graph-hygiene indexes. The research edge ontology, hyperedges, and the time-travel query API are later; planner state recording (the `Validity` key-column fix) moves into Milestone A slice 1 (owner, Kimi dialogue). See the [release cuts](../ROADMAP.md#release-cuts).

Note bodies live on disk. CozoDB holds identity, vault path, parsed links and anchors, planner relations, typed edges that are not wikilinks, embeddings, and derived queries.

---

## Phase 2 — Schema & Core Operations (5 weeks)

### Schema Design (Week 1)

Milestone A and v1 use the relation names in the release cuts. The ontology list below is the later research vocabulary. Do not block the headquarters on it.

- [ ] `edge` relation: from_id, to_id, edge_type, weight, metadata, created_at, note
- [ ] v1 relations: `CONTAINS`, `DEPENDS_ON`, `CONCERNS`, `PURSUES`, `MIGHT_UNBLOCK`, quiet `related`
- [ ] Core edge ontology (later):
  - `DIRECT_APPLICATION`, `MATHEMATICAL_BASIS`, `ABSTRACT_INSPIRATION`
  - `SOLVES_LIMITATION`, `IS_GENERALIZATION_OF`, `DERIVED_FROM`
  - `CONTRADICTS`, `EMPIRICALLY_VALIDATES`, `BLOCKED_BY`, `CITES`, `TEMPORAL_PRECEDES`
- [ ] Hyperedge support via star-topology intermediary node (later)
- [ ] `user_edge_types` relation for runtime-declared edge types (later)
- [x] Stable identities and parent/source anchors for paragraphs, equations, and code snippets as independent relationship targets, encoded in the Markdown; coordinate with [editor.md](editor.md)
- [ ] Stable identities and parent/source anchors for annotations (V1-01, #45) as independent relationship targets, encoded in the Markdown; coordinate with [editor.md](editor.md)
- [x] `node` rows store vault-relative path and parsed metadata; they are not the write authority for the note body
- [ ] Reindex a file when the vault changes; never treat a stale index as newer than the file. Hybrid: OS watch (debounced, ignore own writes) plus a slow poll safety net
- [ ] Persist in the vault (frontmatter, in-body anchors, or sidecar) stable id, supertags, and the v1 relations `CONCERNS`, `MIGHT_UNBLOCK`, and quiet `related`. Planner `CONTAINS` / `DEPENDS_ON` / schedule / sessions / habits stay in CozoDB. Embeddings stay in CozoDB. Whiteboard layout is a sidecar next to the `#Whiteboard` note. The review membership (star) is persisted in the vault; FSRS schedule state stays in CozoDB
- [ ] Review relations (v1, owner DeepSeek dialogue): `review_card` (source anchor id, note id, lane, starred flag), `review_log` (card id, rating, at), and FSRS card state (stability, difficulty, due, parameters)
- [ ] Graph-hygiene support (v1): backlink index for rename propagation, dead-wikilink and orphan-anchor detection, and near-duplicate candidate pairs from the local embedding index
- [x] Define anchor update/deletion behavior without relying on mutable titles or raw character offsets alone
- [ ] Data file attachment storage (v1): CSV/JSON files attached to `#Experiment` notes, kept in the app-managed store alongside PDFs; `node` rows reference the stored file
- [ ] Code entity nodes (later): functions, classes, modules as graph nodes with repo path, file, line range, and language; automatic repo indexing via tree-sitter
- [ ] Area dashboard query support (v1): queries for active projects, dormant experiments, unread papers, and recent notes per area
- [ ] Unstucking nudges query support (v1): queries for stale notes (not opened recently), unconnected papers (no edges), and dormant experiment resurfacing via graph-topology + time queries

### Supertag Field System (Week 2)

- [x] `supertag_field` schema (text, number, date, node_ref, node_ref_list, enum)
- [ ] Built-in schemas. Milestone A: `#Project`, `#Goal`, plus the planner tags. v1: `#Experiment`, `#Paper`, `#Limitation`, `#Whiteboard`, `#WebClip`, `#Idea`. `#Concept` and `#Hypothesis` are later
  - `#WebClip` — web-clipped pages with source URL; created by the browser extension (V1-21, #65)
  - `#Idea` — incubating ideas with connection-growth tracking and resurfacing
- [ ] Property panel beneath editor for assigned supertags
- [x] `node_ref` fields declare the edge type they materialize. Defaulting every reference to `CITES` / `BLOCKED_BY` is later

### Operations (Weeks 3–4)

- [ ] Edge CRUD Rust commands
- [ ] Datalog rule library: transitive reachability, path, solves_for, math_ancestor
- [x] Milestone A slice 1: `001` fixed in place so `Validity` is the last **key** column of `node` / `edge`; `schedule` and `habit` adopt the same layout
- [x] Status and schedule changes are recorded; A1-02 provides persisted status/schedule undo and bounded per-item "what changed" queries (see planner roadmap for time semantics and scope)
- [ ] Time-travel API and reconstruction UI (later): `query_at(script, timestamp)` rides the same key layout
- [ ] Inline edge creation dialog (Ctrl+E)
- [ ] Connections View query support (v1.1): queries that combine shared tags, shared wikilinks, embedding similarity, explicit edges, and temporal co-occurrence to surface cross-cutting insights
- [ ] Idea Incubator query support (v1.1): queries that track connection growth for `#Idea` nodes and detect when new neighbors form

### Planner Schema (Week 5, see [planner.md](planner.md))

- [x] Draft migrations `002_planner.cozo` (work items, schedule, status log, edge indexes) and `003_recurrence_habits.cozo`
- [x] Planner edge types: `CONTAINS`, `DEPENDS_ON`, `CONCERNS`, `PURSUES` (`edge_type` registry)
- [x] Built-in schemas: `#Task`, `#Event`, `#Habit`; `#Project` to-dos become `CONTAINS` children
- [x] `node_ref` fields declare the edge type they materialize
- [x] Rules: `prereq`, `ready`, `blocked`, `progress`; cycle check on `DEPENDS_ON` / `CONTAINS` insert
- [x] Extend drafts for start-planning inputs, estimate provenance, postponement history, and user preferences in `schemas/005_planner_extensions.cozo`; `002` / `003` remain unchanged
- [x] Human work-session identity, task/project association, explicit habit eligibility, and deduplicated roll-up; autonomous agent time stored separately in `work_session` / `agent_session`
- [x] Revision/deletion metadata for [Android sync](android.md) in the append-only `sync_change` relation, with per-device entity revisions and delete tombstones

---

## Phase 5 — Event Tracking (4 weeks)

Task Kanban is Milestone A slice 1. The experiment and dormant items are v1; unblocker suggestions come from the v1 local embeddings in [ai_intelligence.md](ai_intelligence.md).

- [ ] `ProjectView` Kanban over a `#Project`'s `CONTAINS` children (`#Task` nodes)
- [ ] `ExperimentView` structured form with outcome `failed`, `partial`, or `succeeded`
- [ ] A failed or partial experiment enters dormant search only after at least one `#Limitation` anchor, written as one sentence
- [ ] `MIGHT_UNBLOCK` from a highlight, anchor, or note to a limitation anchor or to the experiment. Filing can ask, with search and dismiss
- [ ] Revisit lane of the Review queue for undismissed links, also listed when the new idea is opened
- [ ] `Timeline` chronological journal view
- [ ] Supertag property panels with derived Datalog fields
