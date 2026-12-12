# Second-Mind merge

Agent-Assistants is the daily driver. Second-Mind features land as Qt screens
and Python control services. CozoDB stays the knowledge store (lane m2);
until that service merges, other lanes talk to
`control/src/agents/knowledge/` (a `KnowledgeStore` protocol plus an
in-memory stub).

This file is the merge log. Each lane adds its own section.

---

## Vault and note editing

Port of Second-Mind's Markdown vault on disk, file watching / hybrid sync,
card sources, and the note editor (wiki links, KaTeX math spans, backlinks).
Agent-Assistants already had an **Editor** (image crop) and a **Library**
(workflow catalog). Those screens grew a Notes tab and a vault list instead
of a parallel screen.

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
