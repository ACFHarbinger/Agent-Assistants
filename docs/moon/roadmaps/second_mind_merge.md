# Second-Mind merge

Native port of [Second-Mind](https://github.com/ACFHarbinger/Second-Mind) into
Agent-Assistants. Second-Mind features become Qt screens and Python control
services. CozoDB stays the knowledge store; this lane talks to it through a
small Python interface until the knowledge-store lane lands pycozo.

Each lane appends its own section. Keep Agent-Assistants conventions when the
two designs conflict; bring over Second-Mind's capability.

## Whiteboard

Spatial canvas of note cards and typed relations (`related`, `concerns`,
`might_unblock`). Second-Mind used tldraw in the web UI and a `.whiteboard.json`
sidecar next to the `#Whiteboard` note. Here the canvas is `QGraphicsView` and
the sidecar is JSON on the knowledge-store API.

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
| tldraw document JSON | `{version, cards, arrows}` snapshot (5 MiB cap, must be JSON) |

### Where it lives

- **Control:** `control/src/agents/whiteboard/` (logic + file-backed knowledge stub) and `control/src/agents/routes/whiteboard.py` (`/ca/whiteboard`). Tests: `control/test/test_whiteboard_*.py`.
- **Dashboard:** `dashboard/src/screens/whiteboard/` (`whiteboard_core` is Qt-free; `whiteboard_canvas` / `whiteboard_screen` are Widgets). Screen id `whiteboard`, nav group Agents. Tests: `dashboard/test/screens/whiteboard/`.
- **Persistence:** `KnowledgeStore` protocol in `control/src/agents/whiteboard/knowledge.py`. Default is JSON under `$CA_HOME/knowledge/` (`notes/`, `layouts/<id>.json`, `exports/`). `open_knowledge()` prefers `src.agents.knowledge.open_store` when that module exists so the Cozo lane can swap the backend without rewriting routes.
- **Not reused:** `ca-board` remains the Kanban board. Whiteboard is a separate screen.

### What is left

- Swap the file stub for Cozo / pycozo once the knowledge-store lane lands (same route contract).
- Real SVG/PNG export from the Qt scene (the route writes bytes; the screen still reports "The export failed." until a renderer is wired).
- Palette drag-and-drop from search hits (MIME `application/x-agent-assistants-card` is accepted; the list is double-click to add).
- Detached board windows (`board_window_name` / `board_id_from_label` are ported, not shown as extra Qt windows).
- Anchor picker on drop (block slugs are stored on the card and used when opening).
- Editor and library screens own the destinations of card-open; this lane only navigates with `note` / `paper` / `block` params.
- Live `/ca/events` topic `whiteboard-changed` is published; the Qt screen reloads on activate rather than subscribing.
