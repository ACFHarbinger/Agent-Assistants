> **Imported from [Second-Mind](https://github.com/ACFHarbinger/Second-Mind) `7cc17f3` (2026-12-12 native port).** Tauri/React/Rust paths below are the historical source. Agent-Assistants destinations, owning lanes, and the canonical priority order live in [second_mind_merge.md](second_mind_merge.md). CozoDB stays; Python reaches it through pycozo / cozo-embedded. Qt screens and the Python control service replace the Tauri shell.

**Agent-Assistants destination:** Qt dashboard shell, tray, taskbar, reminders. **Lane:** middleware cas/ai/export+taskbar/reminders.

# App Shell & CI — Module Roadmap

**Paths**: `frontend/src-tauri/`, `backend/`, `middleware/`, root `Cargo.toml`, `package.json`, `pyproject.toml`, `pixi.toml`, `.github/`

**Release**: The scaffold is first. Milestone A and v1 must launch without building or starting the C++ backend, the Python middleware, or Ollama. Backup is v1: CozoDB and PDF snapshots, plus export of graph/planner data that is not already in the vault. First run is a short setup wizard in slice 1 (vault folder, ICS import, starter habits and goals; owner, Kimi dialogue). See the [release cuts](../ROADMAP.md#release-cuts).

---

## Phase 0 — Scaffold & Tooling

### Tasks

- [x] Root Cargo workspace declaring `frontend/src-tauri` member
- [x] Root npm workspace declaring `frontend` member
- [x] `pixi.toml` for general-purpose toolchain (Rust, Node, Python)
- [x] GitHub Actions CI (Rust check, TypeScript typecheck, Python tests)
- [x] Dependabot for Cargo, npm, pip ecosystems
- [x] Issue templates and PR template for agent orchestration
- [x] Tauri 2.0 project with React 18 + TypeScript + Vite (`npm run dev` launches it)
- [x] CozoDB store initialization on app start with migration runner (`frontend/src-tauri/src/db/`)
- [x] ESLint + Prettier (frontend), clippy + rustfmt (backend), enforced in CI
- [ ] Ollama sidecar configuration in `tauri.conf.json` (later; Milestone A and v1 launch without it)
- [x] Window configuration: title bar, min-size, window-state restore; detached windows via the `open_window` command (HQ, note editor, later PDF, whiteboard, day board)

### Acceptance Criteria

- `npm run dev` opens a Tauri window
- `cargo test --workspace` passes
- CI green on `main` for all three language stacks
- Slice-1 quality gate (owner, OpenCode dialogue): cold start under ~5s, every slice-1 feature usable fully offline with no Ollama/Python/network dependency, and all suites green before slice 1 ships (`cargo test`, vitest + typecheck, pytest, strict MkDocs build)

## HQ and Background Lifecycle (Milestone A)

The owner decisions from the Mistral, Cursor, and Kimi dialogues: autostart at login minimized to the tray, background reminders from slice 1, a global hotkey jot as the only capture surface outside the window, a live Markdown vault, Second Mind as the calendar, HQ compact previews that reopen full surfaces, a full command palette as the primary interface, and a short first-run setup wizard. Milestone A ships in two slices; the tray work is slice 1 and does not wait for CodeMirror. The DeepSeek dialogue adds a quiet Review destination and a Graph Health destination, both opened from the HQ in v1.

- [ ] Autostart at login, minimized to the tray (slice 1); the tray icon toggles the main window, with no mini-HQ popup — built in A1-14 (#25); [isolated X11 tray menu verified](../acceptance/tray-x11.md), on Linux a left-click opens the menu and **Show or hide** toggles the window, accepted by the owner on 2026-10-08 (#159); start at login is on by default; login autostart and other platforms remain unverified
- [x] Global system-wide hotkey / tray jot box capturing into the Inbox while the app is unfocused (A1-21, #32): Ctrl/⌘+Shift+Space, tray and taskbar launchers; failed shortcut registration is visible
- [ ] Native Wayland shortcut integration/verification (current plugin uses X11; tray/button fallback is visible); verify macOS and Windows shortcuts (A1-25)
- [ ] Slice-1 command palette (implemented in A1-20; native UI acceptance pending): fuzzy-open notes, tasks, projects, habits, and goals in an item inspector; run timer, habit check-in, capture, and single-note Markdown export commands. Keyboard navigation, focus restoration, and a shortcut map are covered by component tests; native window behavior is not yet exercised
- [ ] v1: register agent dispatch in the command palette when the Coding-Assistants integration ships
- [x] Short first-run setup wizard (A1-24, #35): vault folder, optional ICS import, starter habits/goals; re-runnable from Settings
- [ ] Validate the under-five-minute first-run flow in a running desktop build (A1-25) — the four steps were completed in the release build under Xvfb (S047); not yet timed by a person
- [x] HQ landing route for Milestone A: habits, unfinished and overdue work, compact month, today's agenda, Inbox, and pinned goals. Compact previews on this screen reopen the full surface in its own window (notes left the HQ in #164; calendar views; later a PDF or whiteboard). v1 adds Review (with its might-unblock Revisit lane) and Agents as destinations, not lists on the first screen
- [x] A persistent taskbar/strip from slice 1 shows all open surfaces with icon and badge entries (timer running, due soon, etc.) for quick navigation. All surfaces get a strip entry: the HQ, editor instances, PDF reader, whiteboard, day board, calendar, area dashboards, Review, Agents, and Graph Health. Placement (top, bottom, side), badge taxonomy, and reorderability are open choices
- [ ] v1: route and taskbar entry for area dashboards, opened from the HQ (owner, Qwen brainstorm). The dashboard itself is specified in [planner.md](planner.md)
- [ ] v1 HQ destinations (owner, DeepSeek dialogue): **Review** is one quiet unified queue (FSRS active-recall cards, time-resurfaced notes, might-unblock revisits), reached from the HQ rather than shown as a first-screen list; the HQ shows only a quiet entry point by default, with an opt-in verbose/strict mode (due counts, overdue emphasis, daily target, review reminders). **Graph Health** lists hygiene issues and merge/rename proposals, with the automation level set in settings
- [x] Daily journal route linked from the HQ and the end-of-day shutdown screen (slice 1); the journal is a Markdown file in the vault
- [x] Navigation from the compact month to the full week and day calendar
- [x] Persist assistance, reminder, estimation, and view settings across restarts (A1-24, #35)
- [ ] Desktop background notification lifecycle that continues when the main window closes (slice 1) — built in A1-14 (#25): the process stays in the tray and runs one reminder thread; delivery with the window closed is not yet verified in a desktop session
- [ ] Distinguish closing the window from explicitly stopping background reminders; expose current reminder status — built in A1-14 (#25): close hides, Quit in the tray stops, the taskbar shows the status; Linux detects missing/unresponsive notification services and delivery refusal; other desktop permission checks remain open
- [x] Recover schedules after restart/wake and honor notification disablement/intensity settings (A1-14, #25)
- [ ] Resolve the vault root from slice 1; file IO for notes goes through Rust `fs/` commands, not the WebView. Hybrid vault sync: watch + debounced reindex + ignore own writes + slow poll
- [x] Slice 1: detached Tauri window for the note editor, reached from the palette, the taskbar, and the Note Editor window (the HQ note preview was removed by owner decision in #164, fixing #131)
- [x] Slice 2 front: detached window for the day board, with an HQ compact preview that opens it (A2-02, #39)
- [x] Slice 2 front: stats dashboard opened from an HQ preview (A2-01, #38: `StatsPreview` on the HQ opens it inside the HQ)
- [ ] v1: detached windows for the PDF reader and the whiteboard
- [ ] v1: app-managed store for PDFs and data attachments, outside the vault (owner decision, 2026-10-02), and automatic on-disk snapshots of CozoDB and that store
- [ ] v1: export of planner data and typed relations that do not already live in the Markdown vault. Note bodies do not need a separate export
- [ ] v1: recovery rails — trash for all deletes (notes, tasks, habits, projects) with restore; multi-level undo across editor and planner operations; app-managed note version history as compressed sidecar revisions, independent of git (owner, Kimi dialogue)
- [ ] v1: settings and config export and import as JSON/XML, for round-trip between machines and reinstalls (owner, Kimi dialogue)
- [x] v1: local endpoint that receives clips from the web clipper browser extension and writes them into the vault (V1-21, #65). It listens on 127.0.0.1 only and requires a token kept on this machine. The extension and the `#WebClip` note are specified in [editor.md](editor.md)
- [ ] v1: HQ badge slot for unstucking nudges; the nudges are specified in [cognitive_features.md](cognitive_features.md)
- [ ] Verify UI-closed delivery on supported desktop platforms; device power-off and OS restrictions must not be presented as guaranteed delivery

See [planner.md](planner.md) for reminder behavior and [android.md](android.md) for the Kotlin companion. The original scaffold estimate does not cover this later work.
