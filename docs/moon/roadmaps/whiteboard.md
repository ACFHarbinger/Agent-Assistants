> **Imported from [Second-Mind](https://github.com/ACFHarbinger/Second-Mind) `7cc17f3` (2026-12-12 native port).** Tauri/React/Rust paths below are the historical source. Agent-Assistants destinations, owning lanes, and the canonical priority order live in [second_mind_merge.md](second_mind_merge.md). CozoDB stays; Python reaches it through pycozo / cozo-embedded. Qt screens and the Python control service replace the Tauri shell.

**Agent-Assistants destination:** `dashboard/src/screens/whiteboard` + `/ca/whiteboard`. **Lane:** whiteboard. tldraw does not come over. See the Whiteboard section in [second_mind_merge.md](second_mind_merge.md).

# Spatial Whiteboard — Module Roadmap

**Paths**: `frontend/src/whiteboard/`

**Release**: v1, after Milestone A. See the [release cuts](../ROADMAP.md#release-cuts). The board is a **detached window**. Note cards open the editor window; PDF cards open the reader window. Layout is a sidecar file next to the `#Whiteboard` note.

---

## Phase 7 — Active Sensemaking (4 weeks)

- [x] Integrate `@tldraw/tldraw` as a detached whiteboard window; the HQ Detach menu entry focuses or reopens it
- [x] Custom `KnowledgeNodeShape`: title, supertag badge, 2-line preview
- [x] Sidebar Node Palette: draggable CozoDB query results
- [x] Click a note card → open or focus the editor window
- [x] Click a PDF / `#Paper` card → focus or open the detached reader window
- [x] Custom edge tool: an arrow writes `related`, `CONCERNS`, or `MIGHT_UNBLOCK`. `related` is visually quiet and is excluded from dormant search. Those relations are also written into the vault (frontmatter or typed links) so the files stay complete
- [x] Cards are notes or anchors, not a third kind of object
- [x] Auto-render existing relations of those three kinds as arrows on canvas load
- [x] Sticky notes and freehand drawing for unstructured annotations
- [x] Each board is a `#Whiteboard` note that can `CONCERNS` a project. A project may have several boards. Closing a board keeps the layout and the relations
- [x] Persist tldraw layout as a sidecar file next to the whiteboard note (vault backup includes it); CozoDB indexes the three relations
- [x] Export whiteboard as PNG or SVG

**Deliverable**: A line drawn on the board is one of the three v1 relations, stored in CozoDB and reflected in the vault.