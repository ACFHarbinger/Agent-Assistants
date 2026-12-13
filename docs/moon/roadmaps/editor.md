> **Imported from [Second-Mind](https://github.com/ACFHarbinger/Second-Mind) `7cc17f3` (2026-12-12 native port).** Tauri/React/Rust paths below are the historical source. Agent-Assistants destinations, owning lanes, and the canonical priority order live in [second_mind_merge.md](second_mind_merge.md). CozoDB stays; Python reaches it through pycozo / cozo-embedded. Qt screens and the Python control service replace the Tauri shell.

**Agent-Assistants destination:** `dashboard/src/screens/editor` and `library`. **Lane:** vault/editor. Qt editor, not CodeMirror.

# Editor & Notes — Module Roadmap

**Paths**: `frontend/src/editor/`, `frontend/src/components/`, `frontend/src-tauri/src/fs/`

**Release**: Milestone A is two slices (Mistral and Cursor dialogues). Slice 1 ships a plain Markdown editor — wikilinks, hashtags, good enough for real use — over a **live vault folder** of Markdown files, together with the HQ. The editor opens in a **detached window**; the HQ keeps a compact preview that focuses or reopens it. Adopting an existing Obsidian directory means pointing at that folder, not copying notes into CozoDB. Slice 2 starts with the stats dashboard and day board, then ships CodeMirror, rendered LaTeX, and anchors encoded in the Markdown, and is the target for leaving Obsidian. The local PDF viewer is v1 and also a detached window. Python code execution is later. See the [release cuts](../ROADMAP.md#release-cuts).

---

## Phase 1 — Core Editor (Weeks 1–6)

### Editor Integration (Weeks 1–3)

- [x] CodeMirror 6 with `@codemirror/lang-markdown` and GFM dialect (A2-03, #40)
- [x] `parseMixed` delegating `$...$` / `$$...$$` to `codemirror-lang-latex`
- [x] KaTeX `WidgetDecoration` for closed math regions
- [x] Multi-language fenced code block highlighting (A2-03, #40)
- [x] Optional vim keybinding mode (`@replit/codemirror-vim`) (A2-03, #40). Turned on from the editor settings panel
- [x] Debounced auto-save (500ms) writes the vault file, then reindexes CozoDB. The file is the write authority for the note body
- [x] `[[WikiLink]]` `ViewPlugin` with styled chips and Ctrl+Click navigation (A2-03, #40)
- [x] `#Hashtag` detection for supertag assignment (A2-03, #40). Adopted notes still take those tags on reindex; this does not rewrite native frontmatter

### Note Model & Storage (Weeks 3–5)

- [x] Configure a vault root directory; create, rename, move, and delete notes as files under it
- [x] Hybrid vault sync from slice 1: OS folder watch as the fast path, debounced so one Obsidian save is one reindex; ignore echoes of Second Mind's own writes; slow poll (working default 30–60s) as a safety net for missed events and Syncthing. Never overwrite a newer file from a stale index
- [x] Two-writer merge prompt from slice 1 (owner, OpenCode dialogue): when the vault file and the indexed version diverge, offer an explicit per-note side-by-side resolution (keep mine / keep theirs / keep both via diff) instead of a blind last-write. The file stays the write authority; surface and choice details are still open
- [ ] v1: multi-level editor undo coordinated with auto-save, so undo never fights the vault file
- [ ] v1: note version history — app-managed compressed revisions in a sidecar store, independent of git, with per-note restore (owner, Kimi dialogue)
- [x] Plain Markdown editor for Milestone A slice 1: wikilinks, hashtags, auto-save to disk — replaced by CodeMirror in slice 2
- [x] Base `Node` entity in CozoDB: id, title, vault-relative path, timestamps, node_type, supertags, parsed link/anchor index. **No second copy of the body as write authority**
- [x] Rust commands: `create_node`, `update_node`, `get_node`, `delete_node`, `list_nodes`, `search_nodes_fts`, plus vault path resolution
- [ ] Full command palette (implemented in A1-20; native UI acceptance pending; Cmd/Ctrl+K; quick open Cmd/Ctrl+P), slice 1: fuzzy-open notes, tasks, projects, habits, and goals, and run commands from it. Keyboard-first is the primary operating mode (owner, Kimi dialogue)
- [x] Breadcrumb navigation and back/forward history
- [x] Backlinks panel from slice 1: day-one navigation is wikilinks plus backlinks, and the panel is load-bearing for daily use, not polish (owner, Muse Code dialogue). No early neighborhood mini-graph is required; the clickable graph view stays later
- [x] Stable link targets for whole notes and individual paragraphs/blocks; copy link, backlinks, and navigation to the exact target
- [x] Preserve target identity across text edits/reordering; encode anchor IDs in the Markdown; define deletion and move behavior with [graph_db.md](graph_db.md)
- [x] In-body anchor IDs, reindexed in CozoDB on save
- [ ] Persist in the vault every identifier and relation a note still needs if CozoDB is gone: YAML frontmatter for stable id and supertags; typed links or frontmatter lists for `CONCERNS`, `MIGHT_UNBLOCK`, and quiet `related`; paper PDF path and citation fields on `#Paper` notes; experiment outcome on `#Experiment` notes. Planner `CONTAINS` / `DEPENDS_ON` / schedule / sessions / habits and embeddings stay in CozoDB only
- [ ] Note templates (v1; owner, Muse Code dialogue): `#Experiment` template with outcome and limitation-anchor fields, and `#Paper` template with PDF path and citation fields. Journal/daily and project-kickoff templates are not in the first set

The A1-20 palette wraps A1-18's editor router and opens item inspectors. It does not read the window label. Single-note Markdown export copies the original vault bytes, including frontmatter, into Downloads without overwriting an existing file. Bulk and LaTeX export remain v1. Native shortcuts and export have not yet been exercised in a running desktop window.

### UI Shell (Weeks 5–6)

- [x] Collapsible sidebar tree that mirrors the vault folder tree, with optional grouping by supertag, in the HQ or a library window
- [x] Note editor in a **detached Tauri window** from slice 1; multiple notes may open as multiple windows or as tabs inside the editor window
- [x] ~~HQ compact note previews that focus or reopen the editor window~~ Notes left the HQ by owner decision (#164, fixing #131); the editor window is reached from the palette, the taskbar, and the Note Editor window
- [x] Settings panel: theme, font, autosave interval, vault path
- [x] Settings panel: vim mode drives the note keybindings. The saved choice is applied to the CodeMirror body, off until the user turns it on
- [ ] Keyboard shortcuts (implemented in A1-20; native UI acceptance pending): Ctrl/Cmd+K palette, Ctrl/Cmd+N new note, Ctrl/Cmd+P quick open, Ctrl/Cmd+B sidebar; the shortcut map is visible in settings
- [ ] Adopt an existing Obsidian vault folder as the live notes directory, in slice 1, with full fidelity: folders, wikilinks, tags, and inline math must survive and resolve; unresolved constructs are reported, never silently mangled

---

## Phase 4 — Rich Content (Weeks 1–4)

### Images & Media (Week 1)

- [ ] Drag-and-drop / paste PNG/JPG/SVG/GIF → `./assets/` inside the vault
- [ ] Inline CM6 image widget decorations with resize handle
- [ ] PDF.js reader for a `#Paper` note (v1) in a **separate Tauri window**. Dropping a PDF creates the note, copies the file into the app-managed store outside the vault, and can create a reading task. Highlights are anchors filed to that task, and a highlight can be starred to become a review card (owner, DeepSeek dialogue). The HQ shows a compact preview that focuses or reopens the reader window
- [ ] HTML5 audio/video embed

### Mermaid (Week 2)

- [ ] Detect ` ```mermaid ``` ` blocks; render SVG on block-close
- [ ] Click-to-edit raw mode; export SVG/PNG

### WYSIWYG LaTeX (Weeks 2–3)

- [x] Cursor-sensitive inline/block math (raw LaTeX inside, KaTeX outside)
- [x] LaTeX syntax highlighting, auto-completion, bracket pairing
- [x] Inline KaTeX error display
- [x] `\newcommand` macro support

### Code Execution (Week 4, later)

v1 launches without the Python middleware.

- [ ] Python "Run" button via middleware; stdout/stderr below block
- [ ] Support Python, Julia, R, Bash, SQL (Datalog), Rust
- [ ] Matplotlib PNG and Plotly HTML inline output

### Data File Attachments (v1)

- [ ] CSV/JSON files attached to `#Experiment` notes, kept in the app-managed store alongside PDFs
- [ ] Data files rendered by the data-viz plugin with inline preview tables and charts
- [ ] Attachment metadata persisted in note frontmatter (owner, Qwen brainstorm)

### Export (v1)

- [ ] Per-note export to LaTeX and Markdown on demand (note menu or command palette)
- [ ] Bulk export: a project or the whole vault to a compilable LaTeX project or a Markdown bundle
- [ ] The mechanism is an open choice (pandoc-style pipeline vs built-in); math and structure must survive the export, or it reports what was dropped
- [ ] v1 is strictly single-user (owner, Muse Code dialogue): sharing with collaborators happens through file export, not shared views. Co-authoring, shared project views, and any multi-user sync are non-goals for v1

### Web Clipper (v1, Phase 15)

- [x] `#WebClip` supertag for notes captured from the browser (V1-21, #65)
- [x] Browser extension captures web pages as `#WebClip` vault notes with full readable content (owner, Qwen brainstorm; V1-21, #65). Manifest V3, with a built-in extractor and no new library
- [x] Clip metadata (URL, title, capture date) persisted in note frontmatter (V1-21, #65). Quality problems are reported before the note is filed, and again in the file

### Daily Journal Auto-Log (Milestone A, slice 1)

- [x] Auto-generated activity section at the top of the daily journal: timer sessions, habit check-ins, completed tasks (owner, Qwen brainstorm)
- [x] Free-form writing area below the auto-log section
- [x] Auto-log is read-only generated content; user edits only the free-form area

### Independently Linkable Content

- [x] Equations, code snippets, and paragraphs are individually addressable alongside notes
- [ ] Annotations are individually addressable alongside notes and paragraphs (with the PDF reader, V1-01, #45)
- [x] Link tasks/projects to the precise content they concern without forcing extraction into separate notes
- [ ] Persist annotation source/anchor metadata **in the Markdown** and clearly indicate missing or changed source content
- [x] Verify links and backlinks survive edits and reopen; deleted targets display an explicit unresolved state
- [ ] Star a highlight, equation, or annotation to make it a review card (owner, DeepSeek dialogue); the star (review membership) is persisted in the Markdown so the vault stays complete, while FSRS schedule state stays in CozoDB. A note may hold several independent cards
- [x] Card lifecycle with source edits: deleting a starred anchor deletes its card; editing or renaming the source opens a prompt to update the card (both automatic); unresolved cards report rather than silently mismatch
- [ ] Rename propagation across backlinks, and dead-wikilink / orphan-anchor detection, surfaced through the configurable graph-hygiene setting (owner, DeepSeek dialogue)

---

## Phase 16 — Document Composer (later)

Full long-form writing environment with sidebar, citations, bibliography, and LaTeX compile (owner, Qwen brainstorm).

- [ ] Document Composer mode with sidebar for outline, citations, and bibliography management
- [ ] Citation insertion from vault `#Paper` notes with automatic bibliography generation
- [ ] LaTeX compile pipeline for export to PDF
- [ ] Long-form writing tools: outline view, section reordering, word count, progress tracking
