> **Imported from [Second-Mind](https://github.com/ACFHarbinger/Second-Mind) `7cc17f3` (2026-12-12 native port).** Tauri/React/Rust paths below are the historical source. Agent-Assistants destinations, owning lanes, and the canonical priority order live in [second_mind_merge.md](second_mind_merge.md). CozoDB stays; Python reaches it through pycozo / cozo-embedded. Qt screens and the Python control service replace the Tauri shell.

**Agent-Assistants destination:** `control/src/agents/workers` (embeddings, GraphRAG) and `ca_memory` / `search`. **Lane:** graph/cozo/embeddings (dispatch is planner / `ca_orchestrate`).

# AI Intelligence — Module Roadmap

**Paths**: `frontend/src-tauri/src/ai/`, `frontend/src/ai/`, `middleware/src/second_mind/ai/`

---

## Phase 11 — Cognitive Partner (original baseline: 8 weeks)

**Release**: Later, except desktop agent dispatch (v1, in [agent_integration.md](agent_integration.md)) and lightweight local embeddings for dormant limitation matching (v1). The Connections View and Idea Incubator intelligence are v1.1. The full GraphRAG pipeline, GNN link prediction, Reading Paths, and the external Python/Ollama stacks are later. Cross-disciplinary discovery supports the headquarters after v1.

### Zero-Config Local Embeddings (v1)

- [ ] Lightweight, zero-configuration local embedding engine in Rust (`fastembed-rs` / ONNX runtime running quantized model like `bge-small-en-v1.5`)
- [ ] Direct population of CozoDB HNSW vector index: `node:semantic_index { embedding: <F32; 384> }`
- [ ] Real-time semantic similarity matching between newly filed anchors/notes and open `#Limitation` anchors on `#Experiment` notes
- [ ] Configurable unblocker alert UI in settings: subtle inline badge/indicator (Option A) vs. contextual filing prompt (Option B)
- [ ] Reuse the local embedding index to flag near-duplicate concepts for merge review (graph hygiene; owner, DeepSeek dialogue)

### Connections View (v1.1)

Curated cross-cutting insights from all sources — not a graph visualization, but a readable, per-area or per-note list of meaningful connections.

- [ ] Connection scoring engine that combines multiple signal sources: shared tags/supertags, shared wikilinks/backlinks, embedding similarity (via v1 fastembed-rs vectors), explicit `MIGHT_UNBLOCK`/`CONCERNS` edges, and temporal co-occurrence
- [ ] Per-area and per-note curated connection lists rendered from the combined score
- [ ] Automatic background updates as new content is filed — all sources feed the view without user intervention
- [ ] Signal-source weighting and deduplication so the same underlying relationship is not surfaced twice under different headings
- [ ] Inline provenance badges showing which signals contributed to each connection (e.g. "shared tag · embedding · co-occurrence")

### Idea Incubator Intelligence (v1.1)

Connection-growth tracking and resurfacing logic for `#Idea` nodes (capture-and-forget flow).

- [ ] Track connection count and neighbor changes for every `#Idea`-tagged note over time
- [ ] Resurface an idea when new neighbors form (new shared tags, embedding matches, or explicit links appear)
- [ ] Dedicated Incubator view listing all incubating ideas with age and new-connection count
- [ ] Notification or inline badge when an idea crosses a connection-growth threshold (e.g. first neighbor, cluster formation)

### Deep Vector Embeddings & Graph Search (Phase 11, Weeks 1–2)

- [ ] Optional Ollama sidecar integration (`nomic-embed-text`, 768-dim) for advanced query expansion
- [ ] `semantic_search(query_text, k)` command across full knowledge archive
- [ ] Semantic search mode in command palette

### GraphRAG Pipeline (Weeks 2–4)

- [ ] `GraphRAGEngine`: embed query → hybrid retrieval (vector + Datalog neighborhood)
- [ ] Serialize subgraph as structured JSON context → Ollama LLM
- [ ] AI panel chat UI with clickable node references
- [ ] Query templates for cross-domain reasoning
- [ ] Datalog-grounded prompts (not just text chunks)

### GNN Link Prediction (Weeks 4–6)

- [ ] Offline GraphSAGE training (`middleware/src/second_mind/ai/`) → ONNX export
- [ ] `ort` crate inference in Rust backend
- [ ] 2-hop subgraph extraction, feature computation, probability scoring
- [ ] "Probable Missing Connections" recommendation panel
- [ ] Nightly retraining when graph grows > 50 nodes

### Translation & Serendipity (Weeks 6–7)

- [ ] Interdisciplinary Translation Engine: embedding centroid similarity alerts
- [ ] Abstract Edge Generator: weekly random distant-node wildcard hypotheses

### Planning Intelligence (Weeks 7–8, builds on [planner.md](planner.md))

- [ ] Propose a task breakdown and prerequisites for a `#Goal`; application of changes follows the user-selected agent authority policy
- [ ] Extract candidate tasks from a meeting or reading note, linked via `CONCERNS`
- [ ] Weekly review summary: done, slipped, dormant projects, habit trends
- [ ] Respect the planning-proposal toggle; integrate with modular first-step, rescheduling, and priority assistance
- [ ] If an AI-backed duration estimator is selected, honor the independent estimation toggle and show editable estimates with provenance

### Coding-Assistants Integration

Moved to v1. Implement it from [agent_integration.md](agent_integration.md), not after the local models.

- [ ] Implement the desktop dispatch, progress, questions, results, and permission workflow in [agent_integration.md](agent_integration.md)
- [ ] Preserve task-to-run links so a run appears on its task and in the Agents destination
- [ ] Keep human work time separate from autonomous execution

### AI Safety (Week 8)

- [ ] Core inference remains local and core planning works offline; delegated Coding-Assistants tasks may use cloud providers only when the user allows it
- [ ] Enforce user-selected authority and context-sharing scope before dispatch; cloud permission does not grant unrestricted knowledge-graph access
- [ ] Toggle to disable all AI features
- [ ] Model management UI (download/delete/switch Ollama models)

### Reading Paths (Later)

Suggested paper reading order based on the user's current knowledge state and project needs. Builds on the v1 embedding index and graph structure.

- [ ] Knowledge-gap detection: compare the user's tagged/linked concepts against a paper's prerequisite graph
- [ ] Reading-order ranking that accounts for prerequisite dependencies and embedding proximity to the user's active `#Goal` nodes
- [ ] Per-project reading path view with progress tracking (read / in-progress / queued)
- [ ] Integration with the Knowledge Compass so suggested papers align with ranked missing-link concepts