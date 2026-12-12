# Second-Mind merge

Native port of [Second-Mind](https://github.com/ACFHarbinger/Second-Mind) into
Agent-Assistants: Qt screens and Python control services, CozoDB kept as the
knowledge store. Each lane appends its section. Agent-Assistants conventions
win when the two designs conflict; overlapping screens are extended, not
cloned.

## Knowledge store, graph, embeddings

Foundation lane. Other lanes call `src.knowledge.store` or the
`/ca/knowledge` routes; they do not open Cozo themselves.

### What this lane ported

- All 25 Second-Mind `schemas/*.cozo` scripts (numbering gaps 8, 14, 22, 26
  kept as in Second-Mind).
- The Rust migration runner (blank-line statement split, ledger,
  resume-after-failure).
- Notes / cards CRUD, typed v1 edges, star-topology hyperedges, FTS, and the
  384-d semantic index (HNSW `semantic_index:vec` and `:notes`).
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
| Vault note put + `note_search` FTS | `control/src/agents/workers/knowledge/notes.py` (body stored in FTS; vault files are another lane) |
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
  hyperedges, semantic search (skips without pycozo).
- `control/test/test_knowledge_routes.py` — HTTP round-trip through the
  worker (skips without pycozo).
- `dashboard/test/screens/ca_graph/ca_graph_core_test.cpp` — parse, paths,
  layout mapping.
- `dashboard/test/screens/ca_graph/ca_graph_gui_smoke_test.cpp` — offscreen
  widget (needs Qt 6 Widgets; this VM used the Qt-free `core-only` preset).
