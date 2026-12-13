> **Imported from [Second-Mind](https://github.com/ACFHarbinger/Second-Mind) `7cc17f3` (2026-12-12 native port).** Tauri/React/Rust paths below are the historical source. Agent-Assistants destinations, owning lanes, and the canonical priority order live in [second_mind_merge.md](../roadmaps/second_mind_merge.md). CozoDB stays; Python reaches it through pycozo / cozo-embedded. Qt screens and the Python control service replace the Tauri shell.

# Second Mind — Changelog

*Completed items archived from the Master Roadmap. Ordered from most recent to earliest.*

## S080 — 2026-12-05 (Web clipper)

Closes #65 (`V1-21`). Migration 029 (`web_clip`).

- **Web clipper (#65).** A page becomes a `#WebClip` note in `clips/`. The app listens on `127.0.0.1` (port 47321, or the next free port through 47330) and files a clip only for a bearer token stored in the app data directory. Settings shows the port and token. The extension in `extensions/web-clipper` is Manifest V3: it shows the readable note and its quality warnings, and writes the vault file only after Save. URL, title, and capture date are frontmatter. Images are counted and reported, not downloaded. A short article falls back to the whole page's text. The browser and the extractor were open choices; this uses Manifest V3 and a built-in extractor, with no new dependency.

## S079 — 2026-12-05 (Unresolved recall cards in the Review queue)

A recall card whose note left the vault outside the app stays out of the queue and is now listed, rather than disappearing. No migration.

- **Unresolved cards (#53, `V1-09`).** The Review queue reports how many cards lost their block or their note. Set aside lists each one. A missing note can be deleted from the queue; a missing block can be opened in its note, where the editor already offers a move. Nothing is attached to a different block on its own.

## S078 — 2026-12-05 (HQ Inbox preview opens its own window)

Part of #16 (`A1-05`). No migration.

- **Open Inbox** on the Today preview opens or focuses the detached Inbox window (`inbox`, the existing `?surface=inbox` route). The HQ stays on Today. A failed open is reported in the preview.
- The HQ Inbox tab still shows the Inbox inside the headquarters. Day and week jumps from the compact month, and pinned-goal titles, are unchanged: whether those leave the HQ is still an open choice on #16.

## S077 — 2026-12-02 (Swarm integration: PDF reader, plugin data files, embeddings, Deep Work, whiteboard cards, area dashboards)

Six `swarm3/` branches merged into `swarm3/integration` on top of `swarm2/integration`. Migrations 023 (`paper_annotations`), 027 (`data_files`), and 028 (`semantic_index`) come with them. Adds `pdfjs-dist` to the frontend and `fastembed` to the Rust app.

- **PDF intake and reader (#45, `swarm3/v1-01-pdf`).** A PDF dropped on a project row or the paper library is copied into the app-managed file store and becomes a `#Paper` note that a project `CONCERNS`. A reading task can be added; the detached PDF.js reader (`pdf-<id>`) loads lazily, off the HQ path. Highlights and comments are block-id anchors filed to the reading task through `paper_annotation`, which is exported with the graph family. The HQ shows a paper shelf.
- **Plugin data files and reference plugins (#64, `swarm3/v1-20-plugins-ref-fix`).** CSV and JSON files attach to `#Experiment` notes through the file store, listed in `data_files` frontmatter and indexed in the derived `data_file` relation. The plugin API gains `readDataFile`, `createPaperNote`, `fetchMetadata` (host-mediated GET on doi.org, Crossref, and arXiv only), and `onSlotMessage`. The `data-viz` and `paper-importer` plugins ship in `plugins/`; plugin-written paper text stays inert in the note body.
- **Local embeddings (#48, #54, #55, `swarm3/v1-04-embeddings`).** fastembed runs bge-small-en-v1.5 from files fetched before a package build (pinned revision and SHA-256), never at run time. A background service indexes notes and anchored blocks into `semantic_index` with HNSW search. The unblocker gains an embedding matcher, Graph Health proposes near-duplicate notes that can be opened or dismissed, and a paper with an embedding neighbour is no longer an unconnected-paper nudge. Templates and journal pages stay out of duplicates and neighbours.
- **Deep Work (#50, `swarm3/v1-06-deep-work`).** **Start Deep Work** on a pinned goal's next step or in the HQ property panel starts the timer and opens the linked note and PDF. A postponed or childless task is asked for a five-minute first step, and the one-line wrap-up logs progress on sessions of any length, adds a limitation, and shows the credited habits.
- **Whiteboard cards open what they show (#49, `swarm3/v1-05-cards`).** A `#Paper` card opens that paper's detached reader; other cards open or focus the note editor. Anchor cards open at their anchor: a highlight in the reader, a block in the editor.
- **Area dashboards (#56, `swarm3/v1-12-areas`).** `get_area_dashboard` reads `CONCERNS` links both ways across an area's subtree. The Areas window, opened from the HQ and the taskbar, lists the areas, and each area's window (`area-<id>`) shows active projects with one next task, dormant experiments, unread papers, recent notes, and progress.

Left open: no branch was left out. None of the six units adds a user setting, so the settings file is unchanged. Migration numbers 022 and 026 are still unclaimed, and `swarm3/v1-20-plugins-ref` was superseded by its `-fix` branch and not merged on its own.

## S076 — 2026-12-02 (Swarm integration: research notes, export, media, edges, plugins, Lab claims, graph health, review, assistance, cards, nudges, snapshots, recovery, XP log, mounts, dormant work)

Sixteen `swarm2/` branches merged into `swarm2/integration`. Migrations 013 (`research_notes`), 015 (`recovery`), 016 (`xp_award_log`), 017 (`derived_fields`), 018 (`claim_supertag`), 019 (`vault_mounts`), 020 (`graph_hygiene`), 021 (`review`), 024 (`dormant`), and 025 (`card_sources`) come with them. The snapshots unit holds number 014 but needs no schema change.

- **Research notes (#46, `swarm2/v1-02-research-notes`).** Research supertags, frontmatter fields, and limitation anchors. The editor shows an ExperimentView, paper fields, and note templates; the HQ creates a research note from its template and opens it.
- **Export (#62, `swarm2/v1-18-export`).** A note exports to a Markdown bundle or LaTeX. Export actions are in the palette, and the settings file round-trips from Settings.
- **Media (#70, `swarm2/v1-26-media`).** Note media is copied into `assets/` and served through the vault scheme. The editor shows image, audio, video, and Mermaid widgets; embeds inside code are skipped and Obsidian's markdown-link setting is honoured.
- **Edges (#72, `swarm2/v1-28-edges`).** Edge create, delete, and retype in Rust, derived supertag fields, and a node timeline. The editor opens an edge dialog with Ctrl+E, lists relations, and shows the Timeline view.
- **Plugins (#63, `swarm2/v1-19-plugins`).** Plugins are discovered and keep their grants. They run in Blob URL workers behind a permissioned API, with UI slots and settings; Datalog and edge calls are checked in Rust.
- **Lab scaffold and claims (#171, #173, `swarm2/lab-scaffold-claims`).** A Lab surface scaffold and claim records with their promotion rules.
- **Graph health (#54, `swarm2/v1-10-graph-health`).** Rename propagation, dead links, and orphan anchors, with undo. A Graph Health surface opens from the HQ, and a title with link syntax is never written into wikilinks.
- **Review queue (#52, `swarm2/v1-08-review-queue`).** An FSRS-5 review engine, review relations, and IPC commands. A Review queue surface with lanes, keyboard grading, and settings opens from a quiet HQ tab; set-aside and leech cards can be brought back.
- **Assistance (#51, `swarm2/v1-07-assistance`).** Planning proposals, assistance modules, and overload choices on Today. An overload choice counts and moves a task's whole share of today.
- **Recall cards from starred blocks (#53, `swarm2/v1-09-cards`).** Starring a block (`text ★ ^slug`) in the editor makes a recall card that follows its source. The editor prompts when a card's source text changes, unstarring sets the card aside, and deleting the block or the note deletes its cards.
- **Nudges (#55, `swarm2/v1-11-nudges`).** Opt-in nudge badges on the HQ for stale notes, papers without links, and quiet experiments; the slot stays quiet while nudges are off. An inline body tag connects a paper.
- **Snapshots and data export (#60, `swarm2/v1-16-snapshots`).** An app-managed file store under the app data folder keeps each file once by content. Daily snapshots copy the CozoDB database and the store, the newest ones are kept (7 by default; the count is in the settings file), and a snapshot can be restored at the next start. A JSON export writes CozoDB data by relation family; relations rebuilt from the vault or from mounted files stay out.
- **Trash, undo, and revisions (#61, `swarm2/v1-17-recovery`).** Notes, tasks, projects, and habits go to a Trash surface and can be restored. Planner undo steps back through several changes in order. Note revisions are kept outside the vault under a retention policy, which the settings file carries, and the editor restores a revision with a fresh undo history.
- **XP award log (#71, `swarm2/a1-26-gamification`).** XP is written to an append-only log when it is earned, under the daily cap, and levels follow a logarithmic curve. Deleting or un-completing an item keeps its award, and custom quest progress is a log of steps.
- **Vault mounts (#174, `swarm2/lab-04-mounts`).** Another repository's wiki shows as a read-only top-level folder of the vault tree, with its own rebuildable index. A mount that disappears or changes branch is marked unavailable and keeps its pages. The settings file carries each mount's name and path; an import adds or moves mounts and never removes one. In the editor, a mounted page cannot be edited, linked, starred, trashed, or given research fields.
- **Dormant work (#47, `swarm2/v1-03-dormant`).** `MIGHT_UNBLOCK` links run from a note or anchor to a failed or partial experiment or one of its limitations, and each new link feeds the Review queue's unblock lane. The editor's unblock panel searches limitation sentences, suggests matches, and lets the user dismiss them. The alert is a badge or a prompt, set in editor settings and carried in the settings file.

## S075 — 2026-12-02 (Swarm integration: Inbox notes, HQ goals, event workload, event undo, block jumps)

Five swarm branches merged into `swarm/integration`. Migration 012 (`recurrence_exception_history`) comes with the event-undo branch.

- **Task list, Inbox, and property panel (#17, `swarm/inbox-tasklist-fix`).** The task list filters by linked note. Notes with no project show in the Inbox until they are filed under a project or area, or dismissed; `#Goal` notes are left out. The Inbox counts parentless tasks only. The property panel shows a node's own supertag field values (`get_supertag_values`) for work items, habits, events, and goals, and it opens from a habit title, a pinned goal title, and the event dialog's **Properties** button.
- **HQ modes and pinned goals (#16, #20, `swarm/hq-goals`).** Focused mode lists committed work and comprehensive mode lists all due or overdue work. Each pinned goal shows its open tasks for the mode and its linked habits. The Stats preview and **Open Calendar** open their surfaces in detached windows; there is a new `stats` surface route.
- **Workload counts calendar events (#26, `swarm/workload-events`).** `get_workload_summary` adds timed events, each occurrence of a repeating event included, as `event_commitment_min`. Overlapping events count once, and event time inside a task's time block is not counted twice. The workload bar shows task effort, time blocks, and events separately.
- **Undo event moves (#169, `swarm/event-undo`).** The event dialog shows History and undo (`undo_event_change`). Undoing a move restores the earlier start and end, and a moved series moves back whole. Moving, cancelling, or skipping one occurrence is recorded in `recurrence_exception_history`, and undoing that change restores only that occurrence. Migration `012_occurrence_history` copies exceptions written before it as a baseline stamped at time 0, so they are not listed or offered for undo as changes on upgrade day; a later change still undoes back to them.
- **Block links across windows (#42, `swarm/anchor-jump-fix`).** `open_window` takes an optional block slug: a new window loads `index.html?block=<slug>`, and an open window gets a `reveal-block` event. A block the note does not have is listed as unresolved. A link with a slug no block can carry opens the note without a jump. The jumped-to block is highlighted.

## S074 — 2026-12-02 (Lab roadmap; backlog synced with the code)

Docs and GitHub only. No code or migration.

- **Lab roadmap.** New module roadmap `docs/moon/roadmaps/lab.md`: the Second-Mind side of [ADR-001](lab/ADR-001-lab-architecture.md), as a parallel track beside Milestone A and v1 (owner decision). `ROADMAP.md` gains a *Lab — parallel track* release cut and a module row; `WORK_PACKAGES.md` gains epic #170 and `LAB-01`–`LAB-08` (#171–#178), gated on the ADR-001 phase exits in WSmart-Route. The report's broader Lab phases are listed as unscheduled, with no packages, and the report's open questions (React 19, code execution in notes, literature APIs, export targets) are recorded as open.
- **Backlog audit.** Every open Milestone A and slice-2 package was checked against the code. Closed: #5, #18, #22, #32, #33, #35, #39, #40, #43. Ticked and given a dated status section: #16, #17, #20, #25, #26, #30, #42, #49, #71, and the closed #13, #28, #31; #29's HQ-preview item reworded to match #164. New bug #169: a calendar event drag cannot be undone from the UI.
- **Native checks move to the quality gate.** Owner rule: a package closes when its code is done; checks that need a real desktop (login autostart, Wayland/macOS/Windows hotkeys, native drag, the timed first run, a real 1–5k note vault) are listed in #36.
- **Accepted as built** (owner, 2026-12-02): the calendar's `+30 min` button is the resize; the whiteboard opens from the HQ Detach menu; `#tags` in notes created in the app stay highlights; for early starts the earliest of the three start dates wins (planner open question 11 closed).
- **Roadmap ticks corrected.** Ticked: stats dashboard from an HQ preview (#38). Unticked, with the issue that tracks the gap: task-list linked-note filter and notes in the Inbox (#17), workload counting calendar commitments (#26), goal → habit display (#20), logarithmic levels and no XP loss (#71). The HQ note-preview lines in `editor.md` and `app_shell.md` record its removal in #164. Annotation anchors point to V1-01 (#45).

## S073 — 2026-10-08 (Whiteboard: boards, relation arrows, exports)

**Work package `V1-05` (#49).** No migration. Adds `@tldraw/tldraw` 5.5.2 (React 18 stays) and `base64` 0.22 to the Rust app.

- **Boards are `#Whiteboard` notes.** The whiteboard surface lists them and creates new ones under `Boards/` with the `Whiteboard` supertag. A board can `CONCERNS` a project through the header's project selector, written through `update_node` so the frontmatter and the CozoDB edge stay in sync.
- **Cards are notes or anchors.** A custom `note-card` tldraw shape shows the title, the first supertag as a badge, and a two-line preview. The sidebar palette searches the vault (FTS) and drags notes onto the canvas; a note's anchors (`^slug`) can be dragged as anchor cards. The card's title opens the note editor window; a `#Paper` card opens the detached reader window, which is still the #45 placeholder until that package ships.
- **An arrow is a relation.** A header selector picks `related` (default, thin grey dotted — visually quiet), `concerns`, or `might unblock` for the next drawn arrow. Drawing an arrow between two cards writes the relation through `update_node`, so the edge lands in CozoDB and the note frontmatter; deleting the arrow removes it. Deleting a card keeps the notes related. Existing relations of the three kinds render as arrows when the board loads.
- **Layout sidecar.** The tldraw snapshot autosaves (600 ms debounce, atomic write) to `<note>.md.whiteboard.json` next to the board note; deleting the note removes the sidecar. The IPC rejects non-JSON and layouts over 5 MiB, and reuses the vault path checks that reject traversal and symlinks.
- **Export.** Export SVG / PNG buttons write through `whiteboard_export_write` into `Exports/` in the vault, unique filenames included; the surface shows the saved path.
- **Windows.** The HQ Detach menu gains a Whiteboard entry; the router accepts `?surface=whiteboard&board=<id>` and `detached-whiteboard-<id>` labels. Sticky notes and freehand drawing come from tldraw's stock toolbar.
- tldraw's license shows a watermark in unlicensed use; the owner can add a `licenseKey` later without code changes.

## S072 — 2026-10-08 (Decided defaults: reminder lead, start at login, tray click)

Owner decisions of 2026-10-08. No migration.

- **Reminder lead.** An item with no reminder of its own now reminds 15 minutes before a timed block, up from 10. The lead before a deadline stays at 60 minutes. High intensity adds a reminder at the time itself. The setup wizard text says 15 minutes. The prefilled value in the per-item reminder form is unchanged.
- **Start at login** stays on by default. No code change.
- **Tray left-click on Linux (#159).** The menu is the accepted way in; **Show or hide Second Mind** toggles the window. The tray walkthrough and the app-shell roadmap say so.
- **Unbuilt surfaces (#132)** stay in the taskbar. The issue is closed.
- **GitHub Actions** stays unavailable on the free-tier account. `just verify` is the check before a push.
- The tray walkthrough page is in the docs navigation.
- `just test::middleware` and `just ci::middleware` sync the `dev` group before running pytest, so they work in a fresh worktree.

## S071 — 2026-10-08 (`thiserror` 2; `cozo` and `swapvec` from vendored forks)

Owner decisions of 2026-10-08. No application source change and no migration. **Fixes #155.**

- **`thiserror` 1 → 2.** The workspace requirement is `"2"` and the app resolves to 2.0.18. The error derives compile unchanged. `thiserror` 1.0.69 stays in the tree for crates that still ask for it.
- **Why forks.** `swapvec` is an unconditional dependency of `cozo` 0.7.6, so no feature removes it. `cozo` 0.7.6 requires `swapvec` `^0.3.0`, and every `swapvec` release requires `lz4_flex` `^0.10.0`, the line with RUSTSEC-2026-0041.
- **`vendor/swapvec`** (submodule, `ACFHarbinger/swapvec`): 0.4.2 with `lz4_flex` raised to 0.12.
- **`vendor/cozo`** (submodule, `ACFHarbinger/cozo`): upstream `main`, which is later than the 0.7.6 release on crates.io, with `swapvec` taken from the fork. `swapvec` 0.4 needs `T: Clone`, so `TempCollector` asks for it.
- The app depends on `vendor/cozo/cozo-core` by path. A `[patch]` entry builds `vendor/swapvec` in place of the fork's git URL. `vendor` is excluded from the workspace.
- A clone now needs its submodules: `git clone --recurse-submodules`, or `just dev::submodules` (part of `just setup`). The Rust and audit jobs check them out.
- Rust formatting is `cargo fmt -p second-mind`. `cargo fmt --all` also formats path dependencies and would rewrite the vendored crates.
- `cargo audit`: no vulnerabilities. Six warnings remain (unmaintained or unsound crates), as before.
- Checked locally: fmt, Clippy with `-D warnings`, 203 Rust tests; 238 tests in the `cozo` fork with the features the app uses; the `swapvec` fork's own tests.

## S070 — 2026-10-08 (Npm tooling majors, React 18 retained)

**Replaces Dependabot #2's tooling updates.** No migration. TypeScript 7.0.2, Vite 8.3.4, Vitest 5.0.3, React plugin 6.1.2, ESLint 10.12.0, and jsdom 29.1.1. React/React DOM remain 18.3.1 and their type packages remain 18.3.31/18.3.7.

- Removed `baseUrl` and made the path mapping relative for TypeScript 7. Build/typecheck explicitly resolve its CLI through `scripts/tsc.mjs`: the legacy package's transitive `tsc` binary otherwise competes for the npm bin link.
- ESLint's parser still requires the TypeScript 6 compiler API. The dev-only `typescript` alias uses Microsoft's `@typescript/typescript6` 6.0.2 compatibility package; `typescript-native` aliases the real TypeScript 7 compiler. Clean install works without peer overrides. Removed two redundant heatmap assignments reported by ESLint 10; behavior is unchanged.
- Vite uses its default Oxc minifier instead of the deprecated esbuild option; debug assets remain unminified with source maps. The shared Vite/Vitest config uses `vitest/config` for its test options.
- Node 24 LTS replaces 20 in CI, Pixi (including regenerated lockfile), and contributor instructions. Root engines support Node 24 or 26+. Explicit Node 24 types satisfy Vitest's tooling peer requirement.
- `npm audit` went from 10 affected packages (2 critical, 6 high, 2 moderate) to zero. Findings cleared for `@vitest/mocker`, `vitest`, `tinypool`, `brace-expansion`, `js-yaml`, `nanoid`, `postcss`, `source-map-js`, `browserslist`, and `baseline-browser-mapping`. The last two required a targeted compatible transitive refresh. Production-only audit also reports zero. These are the registry results on this date, not a permanent security guarantee.
- Validation: clean `npm ci`, TypeScript 7 CLI identity, typecheck and production build on Node 24.21.0; Vite dev index and transformed React entry served successfully. Full local gate results are recorded in the PR and bus.

---

## S069 — 2026-10-08 (Date language setting, English default, system locale)

Fixes #133. No database migration.

- **Date language setting.** Stored in `planner_preference` as `"date.language"` with valid values `"en"` (English, default) and `"system"` (system locale). Configurable from the preferences section in the setup wizard / settings gate (`SetupGate.tsx`).
- **Reactive state and IPC.** Backed by Rust setup state and preference commands. `src/dates/dateLanguage.ts` provides reactive client state with `useSyncExternalStore` (`useDateLanguage()`), synchronized with local storage and database preferences.
- **Central date formatting module.** `src/dates/` serves as the single source for date string formatting across surfaces (`formatDate`, `formatTimeShort`, `formatMonthTitle`, `formatWeekHeader`, `formatDayTitle`, `formatDateHeader`, `formatTodayDateLine`, `formatWeekday`, `getWeekdayHeaders`).
- **Surface integration.** Calendar views (Month, Week, Day, Agenda, Mini Calendar), Headquarters date line (`TodayLanding.tsx`), Day Board, Kanban cards, Item cards, Habit grid, and planning inputs read from the central formatting layer while keeping existing layout and CSS intact.
- **Changed at merge.** History, item details, capture preview, the reminder status line, the compact agenda times, and the current-time tooltips also read the setting, through new `formatDateTime` and `formatTime`. `calendarUtils.ts` no longer keeps its own month and day titles. These times are on the 24-hour clock in both languages, as the Day Board already was. Every window reads the setting on load. A window is also meant to follow a change saved in another window, through the shared storage event; that path was not exercised on screen.
- **Verification.** 74 test suites (341 tests), Rust workspace test suite (203 tests), Clippy (`-D warnings`), formatting, typecheck, and strict MkDocs build pass.

## S068 — 2026-10-08 (HQ chrome collapsed; Notes only in the Note Editor)

**Fixes #131.** No migration. Number S068 was reserved for this change.

- **Settings** sits in the Commands row, next to Commands and Shortcuts. The separate settings row is gone. There is still one Settings button.
- **The tagline** under the HQ title is gone.
- **Detach** is one menu. It opens Habits, Tasks, Outline, Kanban, Calendar, and Gamification. The six buttons are gone. The compact month still has its own calendar launcher.
- **Notes** are not under the HQ. The Note Editor window still lists notes, adopts a vault, and opens the journal and shutdown screens.
- **Changed at merge.** The HQ column took the width of its widest content, so at 1280×800 the Detach menu and the Focused/Comprehensive switch ran past the right edge. `.hq-surface .surface-main-view` now takes the row's width, and so does the calendar's main column, which pushed its sidebar off screen in day view. Seen in the release build in an isolated 1280×800 session: Settings in the Commands row opens the settings panel, the Detach menu lists six windows, nothing is cut off, and the calendar's week and day views open at the current hour.

## S067 — 2026-10-08 (Just recipes under `tools/`)

A root `justfile` loads one module per folder under `tools/`, the layout the sibling repositories use. No application change or migration.

- `tools/dev`: `setup`, `install`, `sync`, `doctor`, `run` (Tauri development mode), `run-release`, `web`, `cas`, `clean`.
- `tools/build`: `frontend`, `app` (release binary without installers), `bundle`, `backend` (CMake, with Ninja when it is installed).
- `tools/test`: `rust`, `frontend`, `middleware`, `all`. Extra arguments reach cargo, vitest, or pytest.
- `tools/ci`: one recipe per job in `ci.yml`, plus `docs` and `audit`. `just verify` runs every job and the strict docs build. It stands in for GitHub Actions while Actions is not running. The local Clippy can be older than the one CI installs.
- `tools/docs`: strict MkDocs `build` and `serve`, run from the repository root with the `docs` extra.
- `tools/agent`: `bus`, `bus-index`, `inbox`, `send`.
- Root shorthands such as `just run`, `just build-app`, and `just test-all` call the modules. A shorthand cannot share a name with a module, so there is no `just test` or `just build`.

## S066 — 2026-10-08 (Rust patch and minor dependency bumps)

Lockfile only; no source or `Cargo.toml` change. Replaces Dependabot #4 without its `thiserror` 2 major.

- `serde_json` 1.0.150 → 1.0.151, `anyhow` 1.0.103 → 1.0.104, `tokio` 1.52.3 → 1.53.1, `tauri-plugin-log` 2.8.0 → 2.9.0.
- `tauri-plugin-log` 2.9.0 no longer pulls `byte-unit`, which removes `rust_decimal`, `rkyv`, `borsh`, `bitvec`, and about 25 other crates from the tree. That clears the `rkyv` advisory RUSTSEC-2026-0235.
- Still reported by `cargo audit`: RUSTSEC-2026-0041 in `lz4_flex` 0.10.0, which comes from `cozo` 0.7.6 through `swapvec` 0.3.0 and cannot be raised from this lockfile.
- Checked locally: fmt, Clippy with `-D warnings`, 198 Rust tests. GitHub Actions did not run.

## S065 — 2026-10-08 (Isolated tray menu acceptance)

**Refs #36 / A1-25.** No application change or migration. [Walkthrough and screenshot](../acceptance/tray-x11.md).

A real Plasma StatusNotifier host on the private Xvfb/KWin bus displayed the tray icon and menu. Pointer clicks exercised show/hide, Jot, reminders on/off with matching HQ status, close-to-hide, and Quit. Quit ended the process and removed its tray registration. The watcher must be started before Plasma; Plasma also needs its activity manager. The pre-existing release artifact is identified by checksum in the walkthrough; this was not a fresh-build provenance check.

Left-click opened the menu instead of toggling HQ, filed as #159. The existing Linux tray dependency does not support the requested left-click setting. The menu fallback works. Login autostart, other platforms, native Wayland, notification delivery and the full quality gate are not claimed by this pass.

## S064 — 2026-10-08 (CodeMirror body follows dark/light theme)

**Fixes issue #154. Refs #40, #43.** No migration. Number `008` stays unused. Migration `011` stays reserved for A2-05 anchors (#42).

- **Theme support in CodeMirror (`codemirror.ts`).** Defined `editorDarkTheme` and `editorLightTheme` with CodeMirror's `EditorView.theme` and `EditorView.darkTheme` facet. In the dark theme:
  - The line-number gutter (`.cm-gutters`, `.cm-gutterElement`) matches the dark shell background (`#181818`, `#737373` text) with a subtle border.
  - Active line and active line gutter highlights (`.cm-activeLine`, `.cm-activeLineGutter`) use subtle dark translucent bands (`rgba(255, 255, 255, 0.05/0.08)`), keeping text clear and readable.
  - Caret and cursor colors switch to light (`#f3f3f1`), and selection background uses an accessible translucent blue.
- **Syntax highlighting (`editorDarkHighlightStyle`).** Created a syntax highlight style tuned for dark backgrounds. Keywords, variable definitions, functions, types, numbers, strings, and operators render in light, vibrant tones (purples, peaches, cyans, greens, soft blues) rather than the default light-theme dark blues and purples.
- **Dynamic theme switching (`MarkdownField.tsx`).** Embedded CodeMirror theme in a `themeSlot` compartment. `MarkdownField` resolves the active theme from the `theme` prop, ancestor `[data-theme]` attribute (matching the shell's `data-theme` set by editor settings), or `prefers-color-scheme`. A `MutationObserver` on `[data-theme]` and a media-query listener on `(prefers-color-scheme: dark)` reconfigure CodeMirror live on theme changes.
- **CSS fallback (`editor.css`).** Added `data-theme="system"` support and dark/light `.cm-editor` / `.cm-gutters` rules to `editor.css`.
- **Verification.** Frontend lint, format check, typecheck, vitest (73 files, 325 tests passed, including new theme tests in `codemirror.test.ts`), and strict MkDocs. No Rust changes.

---

## S063 — 2026-10-07 (Slice-1 quality gate: second walkthrough)

**Refs #36.** No migration. No application change. The slice-1 quality-gate line stays open. S051–S054 belong to the open pull requests and are not on `main`.

The release binary from `npx tauri build --no-bundle` on `1151a2c` was run under Xvfb (1440×900), KWin, and a private session bus, with a private home, data directory, and config directory. A stub owned `org.freedesktop.Notifications` on that bus and answered `GetServerInformation` and `Notify`. The owner's session and autostart directory were not used. Software rendering.

- **Cold start.** One launch into an empty store. The main window mapped in 0.54 s. Migrations 001–007, 009, and 010 applied. Paint time was not measured again; S047 remains the paint figure (1.8–2.0 s, gate about 5 s).
- **Setup.** A private empty vault, no calendar import, and no starters. Reminders were turned on at Normal, and start at login was unchecked before Finish. The owner's `~/.config/autostart` directory and `remmina-applet.desktop` kept mtime 1788790006. The private config gained no desktop file.
- **Vault adoption.** Adopted a folder with `Plain.md`, `math/Euler.md`, and `projects/notes/Nested.md`. The screen reported 3 notes indexed and 5 unresolved constructs: the callout, the `proof.png` embed, the dataview fence, the frontmatter `aliases` key, and the wikilink `Missing`. The sidebar showed those folders. Grouped by supertag it showed Identity (Euler), project (Nested), and Untagged (Plain). A note with several tags is listed once, under its first tag, so `calculus` is stored and is not its own group. `#notatag` inside math and `#inside` inside the fence were not tags. sha256 of the three files matched before and after adoption. The math and wikilinks stayed in the file bytes, and the note view showed them.
- **Journal and shutdown.** Today's journal wrote `journal/2026-10-07.md` in the adopted vault. Free writing was `Second pass free writing. See [[Euler]] and $e^{i\pi}$.` Shutdown saved three sections in that same file: done "Adopted the vault and saved the journal.", slipped "Did not time a five-minute session by hand.", and tomorrow "Deliver one hidden-window reminder." The screen says nothing there calls a model. The inbox on that screen was clear.
- **Per-item reminders.** A task named Reminder edit probe, due 21/10/2026, gained "10 minutes before deadline". Removing that reminder restored "Using default reminders." That task was not the item used for delivery.
- **Hidden-window reminder.** A timed event "Hidden reminder probe" starts at 20:26 local on 2026-10-07 and is not all-day, so the Normal lead fires at 20:16:00. Both windows were closed at 20:15:22. The process stayed alive and no Second Mind window was visible. The stub logged `Notify` at 20:16:06 with summary "Hidden reminder probe" and body "Starts at 20:26", six seconds after `fire_at`. The service probed the stub about every 30 s for the whole run.
- **Still open.** The tray menu, Wayland, macOS, Windows, a person timing the first run under five minutes, and the rest of the acceptance scenario. No roadmap box was ticked. Dependabot #2 and #4 were not part of this pass.

---

## S062 — 2026-10-07 (One note editor from the CodeMirror, LaTeX, and settings branches)

Merge-time integration of #151, #152, and #153, which were written apart from each other.

- The LaTeX branch carried its own CodeMirror body. The note now has one editor: the math markdown nodes, KaTeX widgets, and formula completion are added to the note extensions beside GFM, fenced-code languages, wikilink chips, and hashtags. `MathBody.tsx` is removed.
- Vim mode is the saved choice in the editor settings panel and it drives the keys. The per-note Vim button is removed.
- The panel's font size and autosave interval apply to the CodeMirror body.
- In the HQ window the week and day hour grid keeps its own scroller (at most 70% of the window height). With the single page scroll from S053 it had nothing to scroll, so opening at the current hour (S051) did nothing there.
- Changelog numbers: the second walkthrough is S063 (it and the Dependabot note both claimed S055). S060 stays reserved for stable anchors (#42), which are not merged.

## S061 — 2026-10-07 (Editor shell: history and settings panel)

**Refs issue #43.** No migration. Number `008` stays unused. Migration `011` stays with the anchors claim.

- **History.** The open editor window shows the vault path as a breadcrumb. Back and Forward walk the notes opened in that window. A plain click stays in the window. Ctrl or Cmd click still opens the note in its own window. Tabs were not added.
- **Settings.** The editor panel sets theme, font size, autosave interval, and vault path. Theme, font, vim, and autosave are stored on this machine. The vault path uses the existing `get_vault_root` and `set_vault_root` commands. Adopting an Obsidian folder stays on the headquarters.
- **Working defaults, not owner decisions.** Theme follows the existing light/dark scheme until the user picks light or dark. Font size stays 0.95rem (0.75–1.50 in steps of 0.05). Autosave stays 500ms (250–5000 in steps of 50). Vim stays off until turned on. This branch is still the plain text note, so the saved vim choice does not change keys. That half of the settings line stays open until the CodeMirror body is on main.
- **Roadmap.** Ticked breadcrumb navigation and back/forward history. Split the settings line and ticked theme, font, autosave interval, and vault path.
- **Verification.** Frontend lint, format check, typecheck, and vitest (65 files, 286 tests). Strict MkDocs. No Rust change.

## S060 — 2026-10-08 (Stable anchors)

**Refs #42.** Migration `011`. Number `008` stays unused. This number was reserved before S061–S063. The issue stays open: a span is not promoted to its own node when it receives a supertag.

- A paragraph, fenced code block, or equation can end with `^slug`, or the id can sit on the next line. The id lives in the Markdown. CozoDB keeps a derived index (`anchor`, `anchor_ref`) and does not store a second copy of the body. The first duplicate slug wins. A blank line does not attach an id, and a lone `^slug` is not an anchor.
- The editor lists those blocks. Copy link writes `[[Note#^slug]]`. Choosing a block moves the caret there. Ctrl or Cmd click on a block wikilink opens that note. A link whose slug is gone stays listed as unresolved. A heading link is not an anchor.
- A task or project can name one block on the existing `CONCERNS` edge. Deleting the block leaves the edge and reports it unresolved. Adding a block id does not create a node.
- Roadmap lines that also mention annotations are split. The paragraph, equation, and code halves are ticked. Annotations, review cards, stars, and graph hygiene stay open.

## S059 — 2026-10-07 (Rendered inline and display LaTeX)

**Fixes #41.** Work package `A2-04`. No migration. S051–S058 are claimed by open pull requests. S060 is the claimed anchors branch.

- **Math.** `$...$` and `$$...$$` are markdown nodes. `parseMixed` overlays `codemirror-lang-latex` on those spans. A dollar used like currency, and a backslash-escaped dollar, stay text.
- **Widgets.** Closed math renders with KaTeX. The formula under the cursor stays source, with highlighting, command completion, and bracket pairing. A KaTeX parse error shows on the widget. `\newcommand` written outside math is shared with every formula. One written inside math applies to later formulas in the same note.
- **Editor.** The note body on this branch is the CodeMirror view that hosts that math. Vim, wikilink chips, fenced-code languages, and the settings panel stay on #151. The two branches both replace the plain text body.
- **Roadmap.** Ticked the `parseMixed`, KaTeX widget, and WYSIWYG LaTeX lines in `docs/moon/roadmaps/editor.md`, and the two math lines in `docs/moon/ROADMAP.md`. The CodeMirror GFM line stays open.
- **Verification.** Frontend lint, format check, typecheck, and vitest (63 files, 282 tests). `cargo fmt --all --check`, `cargo clippy --workspace --all-targets -- -D warnings`, and `cargo test --workspace` (196 tests: 193 library, 3 integration). Strict MkDocs. No Rust change.

---

## S058 — 2026-10-07 (CodeMirror 6 editor core)

**Refs #40.** Work package `A2-03`. No migration. S051–S057 are claimed by open pull requests.

- **Editor.** The note body is a CodeMirror 6 editor using `@codemirror/lang-markdown` with the GFM base language. Fenced code uses `@codemirror/language-data`, so each info string can highlight its own language. A Vim button on the note turns `@replit/codemirror-vim` on for that editing session. It is not a settings panel and it is not saved.
- **Links and tags.** `[[WikiLink]]` is a chip. Ctrl or Cmd click opens the note with that title. `#Hashtag` tokens outside wikilinks are marked. Saving still uses the existing 500ms `updateNode` path, which writes the vault file and reindexes. Adopted notes already take inline tags on that reindex. Native frontmatter is not rewritten from the chips.
- **Left for later.** LaTeX `parseMixed` and KaTeX widgets (A2-04), anchors (A2-05), and the editor settings panel (A2-06).
- **Verification.** Frontend lint, format check, typecheck, and vitest (63 files, 282 tests). Strict MkDocs. No Rust change.

---

## S057 — 2026-10-07 (Day board)

**Refs #39.** Work package `A2-02`. No migration. S051–S055 are on open pull requests, and S056 is claimed by the stats dashboard branch.

- **Detached window.** The `day_board` route renders the day board instead of the slice-2 placeholder. The existing taskbar entry still opens `day-board`.
- **HQ preview.** Today's landing shows a compact card of tasks planned for the local day and an Open Day Board button. That button opens the detached window. HQ chrome rows are unchanged.
- **Planning.** Open tasks that do not start today sit in a pool. Dropping one on an hour writes a one-hour schedule block through `setSchedule`, keeps the deadline, and keeps the item's time zone. Done and dropped tasks stay off the board. A drop does not clear a deadline.
- **Roadmap.** Ticked the day-board lines in `planner.md` and `ROADMAP.md`. Split the compound app-shell slice-2 line and ticked only the day-board half. The stats dashboard line stays open.
- **Verification.** Frontend `lint`, `format:check`, `typecheck`, and `npm test` (66 files, 288 tests). Strict MkDocs. No Rust change.

---

## S056 — 2026-10-07 (Stats dashboard)

**A2-01 (issue #38).** No migration. The day board is unchanged, so the compound slice-2 roadmap line that names both stays open.

- **Hours by week.** Finished human work sessions roll up to each ancestor project once, and to each distinct linked duration habit once. Areas are not projects. A session that sits under no project appears only in the habit list. Open timers and agent sessions are left out. Correcting a session replaces its minutes. The week is the local Monday of the same instant habit credit uses (`started_at`, or `ended_at` when a paused timer was stopped).
- **HQ preview.** Today lists this week's project hours and habit hours separately. Open stats shows the week tables inside the HQ. There is no new taskbar tab and no detached window. The window is the current local week and the seven before it.
- **Verification.** `cargo fmt --all --check`, `cargo clippy --workspace --all-targets -- -D warnings`, and `cargo test --workspace` (197 tests: 194 library, 3 integration). Frontend `lint`, `format:check`, `typecheck`, and `npm test` (62 files, 280 tests). Strict MkDocs build. A real desktop session was not exercised.

---

## S055 — 2026-10-07 (Why Dependabot #2 and #4 fail CI)

**Refs #2 and #4.** No dependency bump, no migration, and no roadmap change. Both pull requests stay open. Current `main` (`1151a2c`) CI is green.

Both branches are one commit ahead of merge-base `43cbc89` and 149 commits behind `main`. GitHub reports both as conflicting, and Dependabot has turned automatic rebase off because each has been open for more than 30 days. The CI logs below are from the July runs on that old base (npm run `29166811676` on 2026-07-11, cargo run `30150447679` on 2026-07-25). Python, C++, npm audit, and cargo audit passed on those runs.

- **Shared Rust failure.** `cargo fmt --all -- --check` exits before clippy or tests. It wants a trailing newline on `frontend/src-tauri/build.rs`, `frontend/src-tauri/src/lib.rs`, and `frontend/src-tauri/src/main.rs`. Those three files on `43cbc89` end at the closing brace. On current `main` each already ends with a newline, so this fmt failure does not reproduce there. The npm pull request does not touch Rust; the fmt job still runs on the whole tree.
- **#2 TypeScript.** The grouped `frontend/package.json` bump includes `typescript` `^5.7.3` → `^7.0.2`, `react` / `react-dom` `^18.3.1` → `^19.2.7`, `@types/react` and `@types/react-dom` to 19, `@vitejs/plugin-react` `^4.3.4` → `^6.0.3`, `eslint` `^9.21.0` → `^10.7.0`, `vite` `^6.2.0` → `^8.1.4`, and `vitest` `^3.0.7` → `^4.1.10`. `tsc --noEmit` stops on `frontend/tsconfig.json`: TS5102 (`baseUrl` has been removed) and TS5090 (the `paths` entry `"@/*": ["src/*"]` is not a relative path). Tests, ESLint, Vite, and React 19 never ran. Current `main` still has that `baseUrl` and `paths` block, and it still depends on TypeScript 5.7, so the same TypeScript 7 bump fails typecheck on today's tree.
- **#4 never compiled.** The group moves `serde_json` 1.0.150 → 1.0.151, `anyhow` 1.0.103 → 1.0.104, `tokio` 1.52.3 → 1.53.1, `tauri-plugin-log` 2.8.0 → 2.9.0, and `thiserror` 1.0.69 → 2.0.18 (`Cargo.toml` requirement `"1"` → `"2"`). Fmt failed first, so thiserror 2 was not compiled or tested. `Cargo.lock` is the conflict with `main`. Direct `thiserror` on `main` is still 1.0.69; 2.0.18 appears only as a transitive crate.

Landing either pull request means a new branch from current `main`, not a rebase of these two. The patch and minor Rust bumps can be split from the thiserror 2 major. The npm group is a set of majors, and TypeScript 7 needs a `tsconfig` change before anything else in that group can be judged. Those majors are left for the owner.

## S054 — 2026-10-07 (Review of merged reminder controls and compact-month navigation)

**Fixes issues #143, #144, and #145.** No new migration. Number `008` stays unused. S051–S053 belong to the open calendar, taskbar, and HQ pull requests, so this review is S054. `origin/main` still ends at S050.

- **Calendar tab (#143).** Day View and Week View still open the selected day. The Calendar tab and Open Calendar open the month at today's date again, including after one of those requests. The agenda title row wraps instead of crowding those buttons.
- **Compact month (#144).** A response or a failure from an older month no longer replaces the month on screen. Space on an agenda row activates it and does not scroll the page.
- **Reminder status (#145).** A live probe that finds the Linux notification service drops a remembered unavailable error. A refused send stays until a later tick. The probe still runs outside the database lock. Default reminder leads are unchanged.
- **Review.** Line-by-line read of `notification_service.rs`, the `tick` change in `background.rs`, `ItemReminders.tsx`, `CompactMonthAgenda.tsx`, and the `HqSurface` navigation, as merged. Acknowledged `Notify`, the two-second timeout, markup escaped in the body only, a zero notification id left as a failed delivery, custom reminders replacing defaults, the lazy EventModal, and the day or week request itself stay as merged. A real desktop session was not exercised.
- **Verification.** `cargo fmt --all --check`, `cargo clippy --workspace --all-targets -- -D warnings`, and `cargo test --workspace` (197 tests: 194 library, 3 integration). Frontend `lint`, `format:check`, `typecheck`, and `npm test` (62 files, 279 tests). Strict MkDocs build. A real desktop session was not exercised.

---

## S053 — 2026-10-07 (One scroll and one Settings button in the HQ window)

**Refs #131.** No migration. S051 is the open calendar-hour change (#140) and S052 is the open taskbar overflow change (#141). What the HQ shows above the fold, and where Notes live, is unchanged.

- **One scroll.** The HQ surface grows with its content instead of locking to the viewport and scrolling inside itself. The wheel over the landing and the wheel over Notes move the same page. Task, outline, kanban, calendar, and gamification panes inside the HQ do the same. Detached windows are unchanged.
- **One Settings button.** The setup control stays `Settings`. The command-row control that opens keyboard shortcuts is `Shortcuts`.
- **Verification.** `HqChrome.test.tsx` expects a single Settings button beside Shortcuts and Commands. Frontend lint, prettier, typecheck, and 278 Vitest tests pass. `cargo fmt --all --check`, Clippy with `-D warnings`, and 196 Rust tests (193 unit, 3 integration) pass. Strict MkDocs passes. A real desktop session was not exercised.

---

## S052 — 2026-10-07 (Taskbar tabs stay whole when the window is narrow)

**Refs #132.** No migration. S051 is the open calendar-hour change (#140). Whether unbuilt surfaces stay in the taskbar is unchanged.

- **Overflow.** Surface tabs keep their full label. The strip between the brand and the Jot, reminder, and position controls scrolls, and earlier/later buttons appear only when something is past the edge. A side taskbar scrolls the same way along the column. Tabs are not shortened to fit.
- **Surfaces.** Day Board, Whiteboard, PDF Reader, Areas, Review Queue, Agents, and Graph Health stay listed. Hiding a surface that is not built yet is still an owner decision.
- **Verification.** Overflow math is in `overflow.test.ts`, and the strip scroll is in `Taskbar.test.tsx`. Frontend lint, prettier, typecheck, and 281 Vitest tests pass. `cargo fmt --all --check`, Clippy with `-D warnings`, and 196 Rust tests (193 unit, 3 integration) pass. Strict MkDocs passes. A real desktop session was not exercised.

---

## S051 — 2026-10-07 (Week and day calendar open away from midnight)

**Refs #133.** No migration. The date-language half of #133 is unchanged.

- **Opening hour.** Week and day views scroll the hour grid to the current hour when the shown days include today, and to the earliest timed entry that starts on a shown day otherwise. All-day items stay in the row above the grid. A continuation that began on an earlier day does not pull the grid back to midnight. The scroll runs once per shown range, so a later refresh does not move a grid the user has already scrolled.
- **Date language.** Month titles, weekdays, and day titles still follow the system locale. Which language the calendar should use is still an owner decision.
- **Verification.** `openingHour` and `applyTimeGridScroll` are covered in `calendarUtils.test.ts`. Frontend lint, prettier, typecheck, and 279 Vitest tests pass. `cargo fmt --all --check`, Clippy with `-D warnings`, and 196 Rust tests (193 unit, 3 integration) pass. Strict MkDocs passes. A real desktop session was not exercised.

---

## S050 — 2026-10-07 (Compact month modal fix and full calendar navigation)

- **EventModal lazy mount.** `CompactMonthAgenda` now conditionally mounts `EventModal` only while open (`{isEventModalOpen && <EventModal ... />}`), matching the stale-state fix in `CalendarView`. Closing the modal unmounts the component and resets editing state.
- **Navigation to full calendar.** Added `onNavigateToDate` prop chain (`CompactMonthAgenda` → `TodayLanding` → `HqSurface`). The compact month day agenda header includes "Day View" and "Week View" buttons to jump to the selected date in either mode within `CalendarView` in the HQ. `HqSurface` switches to the Calendar subview and passes `initialDate` and `initialViewMode` using key-based remounting.
- **Roadmap.** Ticked "Navigation from the compact month to the full week and day calendar" in `docs/moon/roadmaps/app_shell.md`.
- **Verification.** Vitest tests in `CompactMonthAgenda.test.tsx` (lazy mounting, modal close reset, day/week navigation callbacks) and `HqSurface.test.tsx` (subview switch and calendar surface rendering). All 270 frontend tests across 61 test files pass cleanly; cargo test workspace (193 tests), clippy, fmt, typecheck, lint, prettier, and strict mkdocs pass.

---

## S049 — 2026-10-07 (Reminder and tray review fixes)

**Refs issues #136 and #137.** No new migration. Number `008` stays unused. Default reminder leads are unchanged.

- **Login start (#136).** `--minimized` keeps the main window hidden for the process that starts, and for a second start handed to an already running process. Any other launch still shows the window.
- **Next reminder (#137).** The taskbar states when the block starts or the deadline is due, in the item's zone, and states separately when the reminder fires. `Upcoming.detail` is that event sentence.
- **Review.** Line-by-line read of `planner/reminders.rs`, `background.rs`, `jot.rs`, and `frontend/src/jot/` as merged. Jot capture, draft retention, shortcut failure, and the Inbox refresh match the decisions already shipped. No jot code change. Per-item reminder controls and Linux notification-service detection stay with their open PR. A real desktop session was not exercised.
- **Verification.** `cargo fmt --all --check`, `cargo clippy --workspace --all-targets -- -D warnings`, and `cargo test --workspace` (194 tests: 191 library, 3 integration). Frontend `lint`, `format:check`, `typecheck`, and `npm test` (61 files, 265 tests). Strict MkDocs build.

## S048 — 2026-10-07 (Per-item reminders and Linux service detection)

**A1-14 follow-up (issue #25).**

- Added custom start/deadline offsets and removal in PropertyPanel using existing reminder IPC. Validate whole minutes from 0 through 40320 and require the chosen schedule anchor; explain default replacement and restoration. Pending writes are serialized, errors can be retried, and changing selected items cannot display stale reminder responses.
- Probe the Linux session notification service even when nothing is due; absence and unresponsive services appear as Reminders blocked. Linux sends now wait for the service's Notify acknowledgement before recording delivery, preserving retries after refusal or failure. D-Bus method calls have a two-second timeout. Other platforms retain their existing delivery path.
- Use the already-transitive zbus crate directly on Linux, with no new locked packages or migration. CI explicitly installs dbus for tests using private, non-activating session buses.
- Validation: 195 Rust tests (192 unit, 3 integration), 270 frontend tests, fmt, Clippy all targets/warnings denied, lint, typecheck, prettier, frontend/native production-asset builds, strict MkDocs. Private-bus tests cover absence, recovery, refusal, deduplication and timeout. An isolated Xvfb/KWin app showed Reminders blocked and the missing-service reason before any reminder was due. A server acknowledgement does not prove an on-screen popup or override Do Not Disturb; other desktop permission checks remain open.

---

## S047 — 2026-10-07 (Slice-1 quality gate: first walkthrough of the built app)

Codex review: failed start-at-login reads stay visible with Retry; setup cannot finish before loading the choice. Added regression coverage; 267 frontend tests, lint, typecheck and formatting pass.

Work package `A1-25` (#36). The release build (`tauri build --no-bundle`) was run under Xvfb with KWin, a private session bus, and a private home and data directory. No migration.

- **Cold start.** Three launches: the main window was mapped in 0.5–0.7 s and painted in 1.8–2.0 s, the first with an empty store and all ten migrations. Measured from process start to the first non-blank frame, with software rendering. The gate is about 5 s.
- **Offline.** The Rust dependency tree has no HTTP or TLS client, the frontend source loads no remote URL, and the run had no Ollama or Python process. Network isolation was not enforced by the test.
- **Walked through.** First-run setup (vault folder, ICS import of three events with one weekly repeat and one all-day, three starters, preferences), HQ, the month, week, and agenda views, a jot from `Ctrl+Shift+Space` that raised the Inbox count in the open HQ, hide on close with the process alive, a second launch re-showing the window, and a `--minimized` restart that stayed hidden and kept its data.
- **Fixed.** HQ opened scrolled to where the wizard was left; it now opens at the top. The login entry was written on the first launch, before setup; it is now written when setup is finished, and finishing the wizard applies the box as shown. The agenda title said 30 days for a 35-day window.
- **Found, not fixed:** #131 (six rows of chrome and nested scrolling in the HQ window), #132 (v1 surfaces in the taskbar, truncated at 1280 px), #133 (week view opens at midnight; mixed date language).
- **Not covered.** A notification on screen, the tray icon and its menu (the session had no notification service or tray host), Wayland, macOS, Windows, the under-five-minute timing by a person, vault adoption, the journal and shutdown screen. `cargo test`, vitest with typecheck, pytest, and the strict MkDocs build pass in CI.

## S046 — 2026-10-07 (Calendar view review fixes)

**Fixes issues #125, #126, #127, #128, and #129.** No new migration. Number `008` stays unused.

- **Wall clock (#125).** Dropping a task on a day uses 09:00 local, and dropping it on an hour uses that hour on the local clock. The week and day timelines place a block by its wall-clock minutes against the 24 labeled rows. The agenda asks for 35 local midnights. Moving an all-day event to another day preserves the local midnight-to-midnight span across DST changes, and slot drops resize all-day events to a standard 1-hour block. A daylight-saving day is no longer treated as 86400 seconds.
- **Failed loads (#126).** The calendar and the compact month show the error with an interactive Retry button when `getCalendarWindow` fails. An empty window stays empty.
- **Event title and all-day (#127).** Saving an edited event writes a new title on the event. One occurrence still cannot have its own title. An all-day event runs from local midnight through the next local midnight with `all_day: true`.
- **Compact month (#128).** Dots and the selected day come only from the calendar window, including each day a span overlaps. A block that ends at midnight stays on the day it ran. Raw store items are not added beside the window.
- **Agenda spans (#129).** A multi-day entry is listed on each local day it covers.
- **Verification.** `cargo fmt --all --check`, `cargo clippy --workspace --all-targets -- -D warnings`, and `cargo test --workspace` (174 tests: 171 library, 3 integration). Frontend `lint`, `format:check`, `typecheck`, and `npm test` (57 files, 250 tests). Strict MkDocs build. The running Tauri window was not exercised.

## S045 — 2026-10-07 (Global jot box into Inbox)

**Implemented work package `A1-21` (issue #32), stacked on reviewed A1-14 / PR #123.**

- Register Ctrl/⌘+Shift+Space through the Rust Tauri global-shortcut plugin. Open one small, reusable jot window from the shortcut, tray, or taskbar; show registration failures with the launch-button fallback.
- Capture text as parentless todo tasks in the existing Inbox, without requiring a vault. Notify open HQ/planner windows and refresh on focus so captures stay visible until triaged.
- Ctrl/⌘+Enter saves; Escape/native close hides and retains the draft. Persist drafts locally across restarts, keep them on save failure, and suppress overlapping saves. The jot surface uses the central router and omits HQ/taskbar chrome.
- Regression coverage: database reopen and triage, singleton window, pending/error/IME capture behavior, draft restore, shortcut failure fallback and cross-window refresh. The shortcut plugin is Rust-only; no migration or new frontend package.
- Validation: 192 Rust tests, 255 frontend tests, fmt, Clippy all targets/warnings denied, lint, typecheck, prettier, production frontend/native builds and strict MkDocs. An isolated Xvfb/KWin session verified opening from another focused app, save/hide, reopening/focus, draft retention and persisted capture bytes. Native Wayland-wide shortcuts are not guaranteed by the X11 plugin; the UI says so and offers tray/button fallback. macOS/Windows checks remain open.

---

## S044 — 2026-10-07 (Tray/reminder and wizard review)

Review of PR #123 (`A1-14`, #25) and the merged `A1-24` wizard (#35).

- Record only successfully shown reminder batches, retaining failed/unsent notifications for retry and surfacing partial failures.
- Save reminder activation watermarks atomically on enable/disable, including wizard preferences and tray changes. Re-saving enabled settings preserves the watermark; setup changes refresh the tray status immediately.
- Apply start-at-login before marking first-run complete, so an OS failure keeps setup retryable. Debug builds no longer remove a release installation's login entry.
- Confirmed goal starters reuse and pin existing `#Goal` vault notes without changing note bodies; added a regression test alongside partial-delivery, rapid-toggle, wizard activation and autostart-failure coverage.

---

## S043 — 2026-10-07 (Tray lifecycle and background reminders)

**Work package `A1-14` (issue #25).** No migration: `reminder` and `reminder_delivery` exist since `003`.

- **Background mechanism:** the app process stays in the tray and runs one reminder thread. Closing the main window hides it; Quit in the tray menu ends the process and the reminders. A second launch shows the running window.
- **`planner/reminders.rs`:** what is due comes from `calendar::window`, so repeats and exceptions are honored. A delivery is keyed by reminder and occurrence; a single item is keyed by its time, so moving it reminds again. Reminders more than 15 minutes late count as missed: two or more become one summary. Nothing older than a week, or older than the moment reminders were switched on, is delivered. A notification that cannot be shown is not recorded and is tried again.
- **Defaults (not an owner decision yet):** an item without its own reminders reminds 10 minutes before a block and 60 minutes before a deadline; `low` reminds at the time only; `high` does both. An all-day block has no default reminder. Done and dropped items do not remind.
- **Shell (`background.rs`):** tray icon and menu (show or hide, background reminders on/off, quit), hide on close, `--minimized` start from the login entry, start at login from `app.autostart` (never registered by a development build), reminder tick every 30 seconds.
- **UI:** the taskbar shows reminder status, the next reminder, and switches reminders; setup has a start-at-login option and says what delivery does.
- **IPC:** `get_reminder_status`, `set_reminders_enabled`, `list_reminders`, `add_reminder`, `remove_reminder`, `get_autostart`, `set_autostart`. Per-item reminders have no UI yet.
- **New dependencies:** `tauri` feature `tray-icon`, `tauri-plugin-notification`, `tauri-plugin-autostart`, `tauri-plugin-single-instance`, `uuid` feature `v5`.
- **Verification:** 184 Rust tests (14 new), 247 frontend tests (7 new). Headless runs under Xvfb with a private session bus and an isolated data directory: the app started with the tray, stayed up, requested one notification for a seeded event and recorded one delivery; a second launch exited and left the first running. Not verified: a real desktop session, the tray click, start at login, macOS and Windows.
- **Known limit:** on desktop the notification plugin always reports permission as granted and does not report a missing notification service, so the blocked state shows only for errors the plugin returns.

---

## S042 — 2026-10-06 (Calendar Views, Compact Month, and Today's Agenda)

**Implemented work package `A1-11` (issue #22).**

- **Calendar Views (`frontend/src/calendar/`)**:
  - `MonthView`: 7-day Monday-first ISO week month grid (35 or 42 cells) displaying all-day banners, timed blocks, distinct deadline badges with countdown/due hours, overflow popovers (`+N more`), empty cell click to schedule, and drag-and-drop targets.
  - `WeekView`: 7-day multi-column 24-hour time grid with sticky day headers, all-day row, current-time indicator line across today's column, positioned time blocks, distinct deadline pins (`⏰ Due HH:MM`) at exact due timestamps, hour-slot click scheduling, and drop targets.
  - `DayView`: single-day 24-hour detailed timeline with summary header, all-day row, hour slots, current-time indicator line, rich block cards with status/recurrence indicators, and distinct deadline pins.
  - `AgendaView`: chronological list of upcoming entries grouped by day with relative labels ("Today", "Tomorrow"), search filter, category tabs (All, Events, Tasks, Deadlines), and direct action links.
  - `CalendarHeader`: period navigation (`‹ Prev`, `Today`, `Next ›`), view switcher tabs (`Month`, `Week`, `Day`, `Agenda`), dynamic interval titles, `+ New Event` dialog trigger, and sidebar toggle.
  - `CalendarSidebar`: mini month picker for fast date jumping, and unscheduled tasks tray with draggable task cards (`draggable={true}`) for time-blocking onto the calendar.
  - `CalendarView`: main composed container coordinating active date, view modes, sidebar, `getCalendarWindow(from, to)` data loading, scheduling interactions, and modals.
  - `EventModal`: accessible dialog for creating, editing, and deleting events with local timezone defaults, all-day toggle, start/end time selectors, and RFC 5545 recurrence options (`DAILY`, `WEEKLY`, `MONTHLY`).
  - `calendarUtils`: zero-dependency date math, ISO formatting, Monday-first ISO week grid generation, week generation, day entry filtering, partition of all-day vs timed items, timeline placement calculations, and title/header formatters.
  - `calendar.css`: high-contrast, accessible dark/light theme calendar styles with semantic color coding (events, tasks, projects, deadlines, current time indicator).
- **HQ & Surface Integration (`frontend/src/surfaces/`, `frontend/src/planner/`, `frontend/src/App.tsx`)**:
  - `CalendarSurface`: exported standalone surface in `surfaces/index.ts` hosting `CalendarView`, `PropertyPanel`, and `BlockerDialog`.
  - `App.tsx`: replaced `PlaceholderSurface` for `calendar` with full `CalendarSurface`.
  - `HqSurface.tsx`: added `"calendar"` to `HqSubView`, added `📅 Calendar` tab in navigation bar, and integrated full `CalendarView` rendering into HQ subviews.
  - `CompactMonthAgenda.tsx`: updated to query `getCalendarWindow(from, to)` for the active month, displaying expanded recurring occurrences, true calendar events, time blocks, and deadlines with graceful fallback to store items.
  - `TodayLanding.tsx`: wired `onOpenCalendar` into `CompactMonthAgenda` to enable seamless 1-click jump to full calendar view.
- **Verification & Testing**:
  - Added unit test suites: `calendarUtils.test.ts`, `MonthView.test.tsx`, `WeekView.test.tsx`, `DayView.test.tsx`, `AgendaView.test.tsx`, `CalendarSidebar.test.tsx`, `EventModal.test.tsx`, `CalendarView.test.tsx`, `CalendarSurface.test.tsx`.
  - Enhanced `CompactMonthAgenda.test.tsx`, `HqSurface.test.tsx`, and `App.test.tsx` to verify calendar window queries and surface routing.
  - 56 test files, 230 frontend tests passing cleanly.
  - 164 Rust tests passing, `cargo clippy` and `cargo fmt` clean. Strict MkDocs build passing.
- **Integration fixes (claude, at merge)**:
  - Dragging or resizing a work item's block keeps its deadline and its time zone; a deadline pin is not draggable into a block.
  - Moving one occurrence of a repeating entry writes a `moved` exception for that occurrence instead of re-anchoring the series.
  - The event dialog mounts per open, so it shows the clicked event; saving a repeating event keeps its rule unless another repeat option is chosen.
  - A block ending at midnight is listed on its own day only.

---

## S041 — 2026-10-06 (First-run setup and persistent preferences)

**Implemented work package `A1-24` (issue #35).**

- Added an HQ first-run flow for the vault folder, optional ICS import with its report, optional starter habits and pinned goals, and preferences. Settings can reopen setup; deferring preserves completed actions without marking setup complete.
- Persist completion and assistance, reminder, estimation, and Today view preferences. Saving preferences is one database write; finishing requires an available vault folder. Existing Today and early-start settings retain their canonical keys.
- Serialize starter creation and retain template identities across retries and restarts, preserving edited habit definitions. ICS import is explicit and warns about duplicate imports; pending actions disable navigation.
- Validation: 166 Rust tests, 196 frontend tests, fmt, Clippy (all targets, warnings denied), lint, prettier, typecheck, production frontend build, and strict MkDocs pass. Tests cover restart/retry/validation, setup, settings, import, errors and deferral. Background reminder delivery belongs to A1-14; proposal/assistance execution belongs to its later packages. Native desktop usability and the under-five-minute acceptance check remain for A1-25.

---

## S040 — 2026-10-06 (Planner review fixes: XP, workload, habit days, goals)

**Fixes issues #117, #118, #119, and #120.** No new migration. Number `008` stays unused. Stored quest fields and the `achievement_unlock` relation are left in place.

- **XP (#117).** A local day is `(timestamp + offset) / 86400`. The summary uses the machine zone at the requested time; tests pass offset 0. Habit XP stays 10, once per habit per local day, and only for outcome `done`. Slips do not add or remove XP. Task XP stays 25, paid once on the first `done` event of a task node that still exists. Reopening does not take it away, and a second `done` does not pay again. Projects and areas do not pay. A deleted task can no longer be shown to be a task, so its events stop paying. An ended calendar event pays 25 once, on the local day of `ends_at` (or `starts_at` when the event has no end). A repeating event is not expanded: the stored schedule pays once. Work-session minutes do not pay XP. They still feed the deep-work milestones. The daily cap stays 200. Streaks do not multiply XP. The level thresholds are unchanged.
- **Quests (#117).** A quest must name a `#Goal` note. `xp_reward` stays stored and does not change the total, so completing or deleting a quest neither grants nor removes XP. `current_count` is still a manual count. Withdrawal stays penalty-free. The quest dialog requires a goal, and its amount field no longer says it grants XP.
- **Milestones (#117).** Unlock state is derived on each read. Nothing is written to `achievement_unlock`, and `unlocked_at` is empty. Task milestones count distinct live tasks that have a `done` event. The first-goal milestone counts notes whose supertags include `Goal`.
- **Workload (#118).** Early-start lists and workload totals count tasks only. Each task is counted once: the overlapping scheduled block is the commitment, and only the in-window estimate above that overlap is added. When `planning.daily_capacity_min` is a positive number, a task with no due date whose effective start falls in the window contributes its full remainder; a due date before the window contributes the full remainder; otherwise the portion is `max(0, remaining - days after the window × daily capacity)`. An unset or non-positive capacity does not become 240 minutes. Workload pressure is skipped, estimates do not create an overload, and the ratio stays 0. Scheduled blocks are still recorded. The capacity control says "Set daily capacity". Postponing a due date keeps an existing timezone. A new schedule uses `TZ` when it parses as an IANA zone, otherwise the `/etc/localtime` zoneinfo name, and returns an error when that zone cannot be read.
- **Habit days (#119).** `replace_habit_period` removes every log for that habit in the same stored period, then writes one outcome. The check-in grid, today's strip, and the dashboard use it. `log_habit` stays additive for work credit and the command palette. The combined heatmap sums each habit's own date strings. The grid's today column is the last date in that heatmap.
- **Goals (#120).** Creating a goal writes a vault note with supertag `Goal`. Only a note with that supertag can be pinned. The goal list matches notes that include `Goal`, rather than requiring the tag list to be exactly `['Goal']`. Existing pathless habit nodes are unchanged.
- **Verification.** `cargo fmt --all --check`, `cargo clippy --workspace --all-targets -- -D warnings`, and `cargo test --workspace` (171 tests: 168 library, 3 integration). Frontend `lint`, `format:check`, `typecheck`, and `npm test` (47 files, 191 tests). Strict MkDocs build. The running Tauri window was not exercised.

## S039 — 2026-10-06 (Optional Gamification: Levels, Quests, and Milestones)

**Implemented work package `A1-26` (issue #71).**

- **Gamification Backend & IPC (`gamification.rs`, `commands/gamification.rs`, `schemas/010_gamification.cozo`, `lib.rs`)**:
  - Implemented schema migration `010_gamification.cozo` creating `quest` relation (with `quest:by_status` index) and `achievement_unlock` audit relation.
  - Implemented settings toggle for gamification (`gamification.enabled` in `planner_preference`), strictly **off by default**. All habits, streaks, and heatmaps work fully without it.
  - Implemented derived XP model over query logs: habit check-ins (+10 XP), completed tasks (+15 XP), deep work sessions (+0.5 XP/min, max 50 XP/session), and completed quests (+50 XP default or custom reward).
  - Enforced strict non-punitive design:
    - Daily XP cap (`gamification.daily_cap_xp`, default 200 XP).
    - Streaks never multiply XP (prevents history rewrite and unhealthy pressure).
    - No counters stored on disk; XP is fully derived over append-only logs.
    - Zero XP loss mechanics; missing days never deducts XP.
  - Implemented logarithmically spaced levels with convex threshold curve: Level 1 (0 XP), Level 2 (100 XP), Level 3 (250 XP), Level 4 (450 XP), Level 5 (700 XP), etc.
  - Implemented time-boxed quests tied to `#Goal` nodes (e.g. "annotate three papers this fortnight") with 1-click non-punitive withdrawal.
  - Implemented private milestone achievements evaluated as threshold rules over queries (first habit, streaks 7/30, first task, tasks 10/50, first deep work, deep work 10h, first goal, first quest, quests 5, early start planner). Zero leaderboards, zero public comparison.
  - Registered 10 new Tauri IPC commands: `gamification_is_enabled`, `gamification_set_enabled`, `gamification_get_summary`, `gamification_create_quest`, `gamification_list_quests`, `gamification_update_quest_progress`, `gamification_complete_quest`, `gamification_withdraw_quest`, `gamification_delete_quest`, `gamification_list_achievements`.
- **Frontend IPC & Types (`frontend/src/ipc/`)**:
  - Added TypeScript interfaces: `LevelInfo`, `QuestItem`, `MilestoneAchievement`, `GamificationSummary`, `CreateQuestInput`.
  - Added typed invoke wrappers: `isGamificationEnabled`, `setGamificationEnabled`, `getGamificationSummary`, `createQuest`, `listQuests`, `updateQuestProgress`, `completeQuest`, `withdrawQuest`, `deleteQuest`, `listMilestoneAchievements`.
  - Added unit test coverage in `frontend/src/ipc/planner.test.ts`.
- **Frontend Components & Surfaces (`frontend/src/planner/`, `frontend/src/surfaces/`)**:
  - `GamificationWidget`: compact Today landing page widget displaying Level, XP progress, daily cap meter, and active quest count; conditionally rendered **only** when gamification is enabled (returns `null` when off).
  - `GamificationOverviewCard`: full overview displaying level badge, current/next level XP requirements, convex progress bar, daily cap meter with grind prevention warning, and non-punitive principles banner.
  - `QuestsSection`: time-boxed quest management with status tabs (Active, Completed, Withdrawn, All), linked `#Goal` chip, days remaining countdown, progress incrementing, completion, and non-punitive withdrawal.
  - `QuestModal`: dialog for creating time-boxed quests tied to existing `#Goal` nodes with custom duration, target counts, and XP rewards.
  - `MilestonesGrid`: category-filtered grid (Habits, Tasks, Focus, Goals, Quests) displaying locked/unlocked milestone achievement cards with progress bars and privacy guarantee badge.
  - `GamificationDashboard`: main dashboard integrating settings toggle, overview card, quests section, and milestones grid, with an educational opt-in banner when disabled.
  - `GamificationSurface`: dedicated full surface and window routing for detached gamification window (`?surface=gamification` / `detached-gamification`).
  - `HqSurface`: added Gamification tab to HQ navigation and detached window launcher.
  - `planner.css`: comprehensive styles for gamification dashboard, widgets, quests, and milestone achievement cards.
- **Verification & Tests**:
  - 112 Rust unit tests passing (`cargo test --workspace`).
  - 0 Clippy warnings (`cargo clippy --workspace -- -D warnings`) and clean Rust formatting (`cargo fmt --all --check`).
  - 132 frontend unit tests passing across 34 test files (`npm run test`).
  - Strict TypeScript (`npm run typecheck`), ESLint (`npm run lint`), Prettier (`npm run format:check`), and strict MkDocs build all passing cleanly with 0 errors/warnings.

---

## S038 — 2026-10-06 (Early-Start Planning Inputs and Workload Capacity)

**Implemented work package `A1-15` (issue #26).**

- **Early-Start Backend & IPC (`early_starts.rs`, `items.rs`, `commands/planner.rs`, `lib.rs`)**:
  - Implemented `WorkPlan` (`intended_start_at`, `lead_time_min`) and `WorkEffort` (`manual_estimate_min`, `estimated_min`, `estimate_source`) schemas and persistence in CozoDB `work_plan` and `work_effort` relations.
  - Extended `WorkItem` to load `plan` and `effort` metadata.
  - Implemented `get_early_start_items(store, now, horizon_sec)` evaluating all three start-planning inputs:
    1. Explicit intended start date (`intended_start_at <= now + horizon_sec` or overdue).
    2. Lead-time buffer (`due_at - lead_time_min <= now + horizon_sec`).
    3. Estimated work remaining vs daily capacity (`due_at - required_days * 86400 <= now + horizon_sec`, deriving `remaining_estimate_min = (manual_estimate_min ?? estimated_min) - logged_session_min` against user's configured `planning.daily_capacity_min`).
    Surfaces trigger reasons, start countdowns, deadline countdowns, and remaining effort.
  - Implemented `get_workload_summary(store, now)` comparing total remaining effort against daily capacity (`planning.daily_capacity_min`) and scheduled commitments, computing `overload_ratio` and `is_overloaded`.
  - Implemented `postpone_work_item(store, item_id, new_start_at, new_due_at, reason, at)` recording append-only audit events into `postponement_event` relation.
  - Registered 8 new Tauri commands: `planner_set_work_plan`, `planner_get_work_plan`, `planner_set_work_effort`, `planner_get_work_effort`, `planner_get_early_starts`, `planner_get_workload_summary`, `planner_postpone_item`, `planner_list_postponements`.
- **Frontend IPC & Types (`frontend/src/ipc/`)**:
  - Added TypeScript interfaces: `WorkPlan`, `WorkEffort`, `PostponementEvent`, `EarlyStartItem`, `WorkloadSummary`.
  - Added typed invoke wrappers: `setWorkPlan`, `getWorkPlan`, `setWorkEffort`, `getWorkEffort`, `getEarlyStarts`, `getWorkloadSummary`, `postponeWorkItem`, `listPostponements`.
  - Added unit test coverage in `frontend/src/ipc/planner.test.ts`.
- **Frontend Components (`frontend/src/planner/`)**:
  - `WorkloadCapacityBar`: planned workload vs available daily capacity indicator with progress bar, overload warning badge (`⚠️ Overloaded`), inline capacity configuration editor, and direct trigger for deferrals.
  - `EarlyStartsSection`: dedicated card on Today page surfacing distant-deadline tasks that require early start based on any of the three inputs, with countdowns, trigger badges, quick postponement, and planning inputs editing.
  - `DeferralModal`: 1-click postponement dialog for start date, deadline, or both (+1d, +3d, +7d, +14d presets or custom date), with structured postponement reason capture.
  - `PlanningInputsModal`: modal for editing explicit start date, lead-time buffer, and manual estimated effort, plus viewing full append-only postponement audit history.
  - `PropertyPanel`: integrated "Start-Planning & Effort" section with badges, remaining effort calculation, and launch buttons for planning inputs and deferral dialogs.
  - `TodayLanding`: integrated `WorkloadCapacityBar` and `EarlyStartsSection` into the Headquarters Today page.
  - `planner.css`: comprehensive styles for workload capacity bar, early starts section, trigger badges, and modal dialogs.
- **Verification & Tests**:
  - 106 Rust unit tests passing (`cargo test --workspace`).
  - 0 Clippy warnings (`cargo clippy --workspace -- -D warnings`) and clean Rust formatting (`cargo fmt --all --check`).
  - 120 frontend unit tests passing across 29 test files (`npm run test`).
  - Strict TypeScript (`npm run typecheck`), ESLint (`npm run lint`), Prettier (`npm run format:check`), and strict MkDocs build all passing cleanly with 0 errors/warnings.

---

## S037 — 2026-10-06 (Habit Check-in Grid and Dashboard)

**Implemented work package `A1-09` (issue #20).**

- **Habit Backend & IPC (`habits.rs`, `commands/habits.rs`, `lib.rs`)**:
  - Implemented `create_habit(store, title, definition, at)` storing `#Habit` node with title and definition validity history.
  - Implemented `set_habit_paused(store, id, paused)` allowing non-destructive pausing and resuming of habit schedules.
  - Implemented `delete_habit(store, id)` cleanly retracting all incoming/outgoing edges (`planner::unlink`), habit logs, habit definition, and node record.
  - Implemented `link_habit_goal(store, habit_id, goal_id)`, `unlink_habit_goal(store, habit_id)`, and `list_habits_for_goal(store, goal_id)` linking habits to `#Goal` nodes via `PURSUES` edges with single-parent enforcement.
  - Implemented `habit_stats(store, habit_id, now)` computing current streak, best streak, total scheduled, total completed, completion rate (%), total lapses, recovered lapses, and recovery after lapses resilience metric (`recovery_rate = (recovered / total_lapses) * 100`).
  - Implemented `habit_heatmap(store, habit_id, num_days, now)` generating daily heatmap data points with status classification (`done`, `skipped`, `rest`, `slip`, `missed`, `pending`, `unscheduled`), value, and target.
  - Implemented `all_habits_heatmap(store, num_days, now)` computing global multi-habit daily activity levels (0–4) over a configurable horizon (e.g. 365 days / past year).
  - Registered 10 new Tauri commands in `commands::habits` and `tauri::generate_handler![]` in `lib.rs`.
- **Frontend IPC & Types (`frontend/src/ipc/`)**:
  - Added TypeScript interfaces: `HabitStats`, `HabitDayHeatmap`, `GlobalHabitDayHeatmap`.
  - Added typed invoke wrappers: `createHabit`, `deleteHabit`, `pauseHabit`, `resumeHabit`, `linkHabitGoal`, `unlinkHabitGoal`, `listHabitsForGoal`, `getHabitStats`, `getHabitHeatmap`, `getAllHabitsHeatmap`, and exported `nowSeconds()`.
  - Added comprehensive unit tests in `frontend/src/ipc/planner.test.ts`.
- **Habit Components (`frontend/src/planner/`)**:
  - `HabitStatsCard`: displays current streak (`🔥`), best streak (`🏆`), completion rate (%), and resilience/recovery after lapses metric with detailed explanations.
  - `HabitYearHeatmap`: 52-week grid (columns = weeks, rows = 7 days) supporting both individual habit status mode and global multi-habit activity intensity (0–4) mode, with month markers, weekday labels, floating tooltips, and keyboard navigation.
  - `HabitCheckinGrid`: interactive one-tap check-in matrix across habits and the past 7 days, with status indicators (`done`, `skipped`, `rest`, `slip`, `missed`), one-tap toggling, today column highlighting, and habit edit shortcuts.
  - `HabitModal`: accessible dialog for creating and editing habits, supporting polarity (build vs break), measurement (binary, count, duration), frequency periods (daily, weekly quota), interval days, weekday selector, tracking mode (check-in vs slip-only), missed session policies, and `#Goal` linkage.
  - `HabitDashboard`: full management surface composing global 365-day activity heatmap, 7-day check-in grid, habit cards with statistics, collapsible individual year heatmaps, and pause/resume/edit/delete actions.
  - `TodayHabitsStrip`: integrated view toggle allowing users to switch between the daily list and the 7-day one-tap check-in grid directly on the Headquarters "Today" landing page.
- **Surfaces & Routing (`frontend/src/surfaces/`)**:
  - Added `habits` surface route in `router.ts` (`detached-habits`, `?surface=habits`).
  - Added full-window `HabitSurface` (`frontend/src/surfaces/HabitSurface.tsx`) and registered in `App.tsx`.
  - Added `🌱 Habits` tab and `↗ Detach Habits` window launcher in `HqSurface.tsx`.
- **Test Coverage & Verification**:
  - 102 Rust unit tests passing (`cargo test --workspace`).
  - 108 frontend unit tests across 25 test files passing (`npm run test`).
  - Strict typechecking (`npm run typecheck`), ESLint (`npm run lint`), Prettier checks (`npm run format:check`), Clippy (`cargo clippy --workspace -- -D warnings`), and strict MkDocs build all passing cleanly with 0 errors/warnings.

---

## S036 — 2026-10-06 (Headquarters First Screen)

**Implemented work package `A1-05` (issue #16).**

- **Planner & Habits Backend**:
  - Added migration `009_pinned_goals.cozo` creating the `goal_pin` relation (`goal_id: Uuid => pinned_at: Float`) for pinning `#Goal` nodes to the headquarters.
  - In `habits.rs`: added `list_habits` and `today_habits` evaluating local period indices, weekday schedules, interval days, timezone and day boundaries, active streaks, and goal associations over `PURSUES` edges.
  - In `planner/preferences.rs`: added `get_preference` and `set_preference` reading and writing to `planner_preference` relation with assertion-time validity history.
  - In `planner/goals.rs`: added `create_goal`, `pin_goal`, `unpin_goal`, `list_goals`, and `list_pinned_goals` computing transitive rolled-up progress and identifying next ready tasks prioritized by priority (`P{n}`), due date, and creation time.
  - In `planner/items.rs`: added `approaching_overdue_work` helper returning items overdue and approaching within a configurable time window.
  - Registered Tauri commands (`list_habits`, `get_today_habits`, `planner_get_preference`, `planner_set_preference`, `planner_create_goal`, `planner_pin_goal`, `planner_unpin_goal`, `planner_list_goals`, `planner_list_pinned_goals`, `planner_get_approaching_overdue`).
- **Frontend IPC & State**:
  - Added typed wrappers and interfaces in `frontend/src/ipc/index.ts` (`HabitItem`, `TodayHabit`, `GoalSummary`, `PinnedGoal`, `ApproachingOverdueWork`, preferences, and goal APIs).
  - Added comprehensive IPC unit tests in `frontend/src/ipc/planner.test.ts`.
- **Headquarters Components (`frontend/src/planner/`)**:
  - `TodayLanding`: master headquarters landing view supporting toggling between `⚡ Focused` (habits scheduled today, urgent deadlines, next ready step per pinned goal) and `📊 Comprehensive` (all habits, full horizon deadlines) modes, persisting the choice to `today.view` preference.
  - `TodayHabitsStrip`: today's habit cards with target progress, current/best streak badges (`🔥 5d`), linked goal tags (`🎯 Goal`), and 1-click `✓ Check In` and `Skip` actions.
  - `PinnedGoalsCard`: pinned goals grid with completion progress bar (`ProgressBar`), next ready step highlight with priority badge, 1-click `▶ Start Deep Work` timer trigger, `✓ Done` action, quick goal creation form, and unpin button.
  - `ApproachingOverdue`: surfaces overdue tasks with warning badges and relative due dates alongside approaching horizon tasks, with inline status controls.
  - `CompactMonthAgenda`: interactive compact calendar grid marking days with events/due items, selected day agenda list, and `↗ Detach Calendar` window launcher.
  - `TodayInboxQuickCapture`: quick capture input saving tasks/notes directly to Inbox on Enter, and untriaged recent item preview with quick dismiss action.
- **Headquarters Surface (`frontend/src/surfaces/HqSurface.tsx`)**:
  - Integrated `Today` view as the default landing view of the Second Mind application.
  - Stat cards strip linking directly to subviews (`Today`, `Open Tasks`, `Ready ⚡`, `Inbox`, `Project Outline`, `Kanban`).
  - Detached window launchers for all major surfaces (`Tasks`, `Calendar`, `Outline`, `Kanban`).
- **Test Coverage & Verification**:
  - 98 Rust unit tests passing (`cargo test --workspace`).
  - 94 frontend unit tests across 19 test files passing (`npm run test`).
  - Strict typechecking (`npm run typecheck`), linting (`npm run lint`), Prettier checks (`npm run format:check`), Clippy (`cargo clippy --workspace -- -D warnings`), and strict MkDocs build all passing cleanly.

---

## S035 — 2026-10-06 (Kanban Board with Blocked and Ready States)

**Implemented work package `A1-07` (issue #18).**

- **Kanban Board Component (`KanbanBoard`)**:
  - Four status columns: `To Do` (`todo`), `In Progress` (`in_progress`), `Paused` (`paused`), and `Done` (`done`).
  - Column headers with status icons, live card count pills, and inline quick-add controls (`+`).
  - Drag-and-drop: drag cards between columns to change status; dragging onto `Done` validates prerequisites and opens `BlockerDialog` if blocked.
  - ProjectView filter: selector to view all projects or filter to direct `CONTAINS` children of a specific project/area, surfacing the project header banner and rolled-up `progress` bar.
  - Search query filter and kind filter (`all`, `task`, `project`), plus toggle to hide completed items.
  - Keyboard accessible move buttons (`←` / `→`) on cards to advance or retract status without requiring drag-and-drop.
- **Kanban Card (`KanbanCard`)**:
  - Highlights node states per roadmap: done (muted and line-through), ready (`⚡ Ready` accent badge), blocked (`🔒 Blocked` badge), and overdue (`⚠ Overdue` badge and left highlight).
  - Priority badge (`P1`, `P2`), schedule due date, child rolled-up progress indicator (`ProgressBar`), and inspect button opening `PropertyPanel`.
- **Surfaces & Routing**:
  - Added `kanban` surface route in `router.ts` (`detached-kanban`, `detached-kanban-<projectId>`, `?surface=kanban`, and `?project=<id>`).
  - Added full-window `KanbanSurface` (`frontend/src/surfaces/KanbanSurface.tsx`).
  - Integrated `Kanban` tab into `HqSurface` with stat card, nav bar tab, body renderer, and `↗ Detach Kanban` launcher.

---

## S034 — 2026-10-06 (Task List, Inbox, and Project Outline)

**Implemented work package `A1-06` (issue #17).**

- **Planner backend & IPC additions**:
  - Added `linked_note` filter to `planner::items::list` and `Filter` to support filtering work items linked to a specific note or anchor (`CONCERNS` target).
  - Added `supertag_fields` query to read `supertag_field` rows from the schema.
  - Added note linking/unlinking (`link_note`, `unlink_note`, `linked_notes`) over `CONCERNS` edges.
  - Added `dismiss_inbox_item`, marking an untriaged Inbox item as `dropped` status (per owner decision).
  - Exposed IPC commands and typed frontend wrappers for all additions.
- **Surface router**:
  - Centralized surface router in `frontend/src/surfaces/router.ts` (`resolveSurface`), handling window labels (`main`, `detached-tasks`, `detached-outline`, `detached-inbox`, `detached-notes`, etc.) and query parameters (`?surface=`, `?note=`).
- **Planner components**:
  - `TaskList`: groupable (by project, status, due date, flat), sortable (priority, due date, title, creation date), filterable (by kind, project, search query), with quick add bar and view mode tabs (`all`, `inbox`, `ready`, `blocked`, `completed`).
  - `ProjectOutline`: hierarchical tree of areas, projects, and tasks with rolled-up progress bars, expand/collapse toggles, drag-to-re-parent, and keyboard re-parenting menu.
  - `ItemCard`: rich item presentation with status control, badges (`⚡ Ready`, `🔒 Blocked`, `⚠ Overdue`, `P{n}`), inline re-parenting, and Inbox dismiss action.
  - `StatusControl`: quick toggle checkbox and full status selector with blocker alert dialog when `done` is refused.
  - `ProgressBar`: rolled-up progress indicator (`done/total` and percentage) with ARIA progressbar attributes.
  - `PropertyPanel`: inspector drawer for supertag fields, schedule editing, prerequisites, and linked notes (`CONCERNS`).
- **Surfaces**:
  - `TaskListSurface`: full-window surface for Task List and Inbox.
  - `ProjectOutlineSurface`: full-window surface for Project Outline.
  - `HqSurface`: integrated Headquarters composite surface with quick stat cards, taskbar launchers, and tabs for Tasks, Inbox, and Outline.

---

## S033 — 2026-10-04 (Local ICS Import and Export)

**A1-13 (#24), stacked on the A1-11 calendar backend; sequence provisional until merge.**

- Added local UTF-8 ICS import and new-file export through Rust and typed IPC; no network access or new dependencies.
- Imports UTC/floating/IANA dates, all-day events, supported RRULEs, EXDATE, and moved/cancelled occurrence overrides. Reports unsupported constructs and ignored metadata; validates complete UID groups before creating events.
- Exports full series and exceptions through a calendar read API. Files use escaped text, CRLF, and UTF-8-safe 75-octet folding; existing files and symlinks are never overwritten.
- Documents one-shot re-import behavior, unsupported recurrence/metadata, task-to-event conversion, and reliance on the recipient's IANA database for TZID values. File selection/report UI stays with first-run/settings.
- Regression coverage: recurrence and DST round trips, all-day and Unicode text, partial-import prevention, malformed calendars, ignored metadata, floating dates, persisted stores, file collisions/symlinks, and IPC error propagation. No running-window exercise.

---

## S032 — 2026-10-04 (Calendar Backend)

**Implemented the backend half of work package `A1-11` (issue #22). The calendar views are not built yet.**

- **`planner/calendar.rs`**: `window(from, to)` returns everything overlapping a half-open window as entries of kind `block` (events and time-blocked work) or `deadline`, with each occurrence of a repeating item expanded on read. Dropped work is left out; done work keeps its status. A window is at most 400 days.
- **Events**: `create_event`, `set_event_schedule`, `delete_event`. An event is a `node` of type `event` with a schedule that has a start.
- **Repetition**: `set_recurrence` stores one rule per item in `schedule` or `completion` mode and refuses a rule the engine cannot expand. The item's schedule is the first occurrence; moving the schedule moves the series, and clearing it ends the series. `set_exception` cancels, skips, or moves one occurrence; `log_occurrence` records `done`, `skipped`, or `missed`, and a `done` is what a completion-mode series counts from.
- **Schedules** now reject an unknown time zone. `items::set_schedule` writes through the calendar module so a work item's series follows it.
- **IPC**: nine commands in `commands/planner.rs` with typed wrappers in `src/ipc`.
- Not done: "this and following" is not stored (the engine can split a series, but nothing writes the two halves), and the commands were not exercised in a running window.

---

## S031 — 2026-10-06 (Daily Journal and Shutdown Screen)

**Implemented work package `A1-22` (issue #33).** S029 stays reserved for the unmerged Obsidian adoption package.

- One Markdown file per local day at `journal/YYYY-MM-DD.md`. Opening the day regenerates the activity section from that day's timer and manual work sessions, habit check-ins, and tasks still marked done. Free writing stays below it. An edit inside the activity block is replaced on the next open; the journal screen edits only the free-writing area.
- The shutdown screen stores three manual answers in that same file: what got done, what slipped, and tomorrow's focus. Nothing on the screen calls a model. Inbox triage files a parentless task or project under a project or area, files a note created that day with a `CONTAINS` link, drops a dismissed task or project, and deletes a dismissed note. PDFs are not in the app yet, so that half of the shutdown checklist stays open.
- Headquarters links to today's journal and the shutdown screen in the main window. Rust domain tests and mocked component tests cover the activity window, the surviving free writing, and triage. The live Tauri window was not exercised.

## S030 — 2026-10-06 (Obsidian Vault Adoption)

**Implemented work package `A1-19` (issue #30), stacked on `main` after #108, #109, and #110.**

- `adopt_obsidian_vault` points the vault at an existing folder and indexes the Markdown there. The files stay the live store. A path that is not a directory is refused before the vault root can be created.
- Folders remain in the relative path. YAML `title`, `tags` / `tag`, and inline `#tags` outside fences and math become the indexed title and supertags. A wikilink counts as resolved when its target matches a file stem, a vault-relative path, or a YAML title. Embeds, callouts, Dataview fences, unknown frontmatter keys, and missing wikilink targets are returned in the adoption report and left in the file.
- A later scan refreshes an already adopted path when its bytes change, and still does not write the file. Saving an adopted note writes the editor body as the whole file, so Obsidian YAML stays intact. A note that already has Second Mind frontmatter still round-trips through that frontmatter.
- Headquarters has a folder path field and lists the returned report. The scale check is a generated vault of 1,000 notes. The owner's live vault was not opened, and rendered math remains slice 2, so the roadmap checkbox stays open.

## S029 — 2026-10-04 (Planner History and Undo)

**A1-02 (issue #13), backend, typed IPC, and per-item history panel; sequence provisional until merge.**

- Added bounded per-item change queries for node metadata, incident edges, schedules, habit definitions, and status events, with before/after snapshots read through Cozo timestamp queries.
- Status and schedule undo survives reopening the SQLite store, appends a restoring change, refuses stale tokens, and retains prerequisite checks. Concurrent undo requests serialize with status/schedule writes.
- Status events can no longer overwrite a different status at the same timestamp. Schedule edits and undo preserve location metadata; nonfinite schedule/status times are rejected.
- Added a date-filtered History and undo panel to palette task/project/area/habit details, with readable before/after values, error states, refresh, and status/schedule undo. Only current nonempty changes offer undo; stale query responses cannot replace a newly selected date.
- No schema migration. Creation remains separate recorded changes rather than a composite undoable operation. Node/edge/habit history is read-only; habit-log corrections, recurrence history, note-body recovery, and full time-travel reconstruction remain outside this slice.
- Validation includes persistence, schedule assignment/clearing, domain constraints, stale and fabricated tokens, concurrent undo, habit pause snapshots, edge history, and IPC argument contracts. No running-window exercise.

---

## S028 — 2026-10-06 (Command Palette and Quick Capture)

**Implemented work package `A1-20` (issue #31).**

- Added a keyboard command palette and quick-open search over current notes, tasks, projects, habits, and goals. Item inspectors show note content or planner/habit details and reuse the existing timer and habit commands. The catalogue refreshes when opened or explicitly refreshed; no polling loop or new dependency was added.
- Added Inbox task capture with an optional offline date field (`today`, `tomorrow`, `next fri`, ISO dates, and times). The resolved local deadline is previewed; invalid input blocks saving. A retry after a deadline-write failure updates the same task, and an empty When on that retry does not clear a schedule.
- Added note creation, an item sidebar, Ctrl/Cmd+K/P/N/B shortcuts, a keyboard shortcut map in settings, arrow/Enter navigation, modal focus containment, and focus restoration.
- Single-note Markdown export copies the original file through Rust to the system Downloads directory with collision-safe filenames. It preserves frontmatter and external edits. ICS, bulk/LaTeX export, and agent dispatch remain their owning packages.
- Rust domain tests and mocked IPC/component tests cover catalogue visibility, retractions, export fidelity, commands, date parsing, retries, and keyboard behavior. Native WebView shortcuts and the operating system Downloads location were not exercised live. The palette wraps the A1-18 editor router, and choosing a note focuses or opens that note's window.

---

## S027 — 2026-10-02 (Plain Markdown Editor)

Review hardening (2026-10-06): serialize slow autosaves, recover persisted conflicts, preserve queued drafts when server task promotion changes text, refresh clean editors from watcher events, and create promoted tasks through planner work-item APIs.

**Implemented work package `A1-18` (issue #29), stacked on the unmerged vault-sync branch.**

- A plain Markdown editor autosaves after 500ms through `update_node`, passing the hash it loaded. `[[WikiLink]]` and `#Hashtag` are listed beside the note. `- [ ] text #task` becomes a planner task of type `task` under the note's project and a plain checkbox; other checkboxes stay text. That task is not a note, so it does not appear in `list_nodes`.
- The editor opens in a detached window keyed by the `detached-note-` label or a `note` query. The headquarters preview focuses that window or opens it. A folder tree can group by supertag, and the backlinks panel lists wikilinks and incoming notes.
- A diverged save shows the two full texts and keep mine, keep theirs, or keep both. Live window focus under Wayland was not exercised.
- Review fix: an autosave response always advances the editor's base hash, even when newer typing arrived while the write was in flight, so the follow-up save does not report a false conflict.

---

## S026 — 2026-10-02 (Hybrid Vault Sync)

Review hardening (2026-10-06): detect same-content external renames, refresh/refuse stale conflict resolutions after a third disk edit, and validate conflict paths before reading. Regression probes now pass.

**Implemented work package `A1-17` (issue #28).**

- A vault watcher debounces file events into one reconcile, and a 45 second poll repeats that reconcile. A file whose bytes still match `note_digest` is ignored, including Second Mind's own writes.
- A save whose loaded hash no longer matches the file is refused. The file stays as it is, and `vault_conflict` keeps both texts for keep mine, keep theirs, or keep both. A Markdown file without this app's frontmatter is left unchanged. A deleted file drops its index row.
- The merge prompt is data plus commands. The editor window that shows it side by side is `A1-18`. The watcher thread was not exercised in a running window; the reconcile, debounce, and resolution rules are covered by library tests.

## S025 — 2026-10-02 (Task and Project Commands)

**Implemented work package `A1-04` (issue #15).**

- **`planner/items.rs`**: a work item is a `node` row (`task`, `project`, or `area`) with a `work_item` row and a status log. `create` seeds `todo`; `change_status` refuses `done` while a direct prerequisite is open and returns the blockers; `set_schedule` validates and keeps earlier versions; `move_item` re-parents and refuses a cycle before touching the old edge; `add_prerequisite` / `remove_prerequisite`.
- **Queries**: `list` with a filter (kind, status, parent, Inbox, ready, blocked, due through), `tree`, `prerequisites`, `ready_items`. Each item carries its parent, schedule, blocked flag, and rolled-up progress.
- **Nesting rule**: an area is always a root; a project sits under a project or an area; a task sits under anything. A task or project with no parent is an Inbox item.
- **IPC**: twelve commands in `commands/planner.rs` with typed wrappers in `src/ipc`.
- The commands were not exercised in a running window.

---

## S024 — 2026-10-02 (Live Markdown Vault and Note Index)

**Implemented work package `A1-16` (issue #27), rebased onto the merged planner and work-session foundation.**

- Added migration `006_vault.cozo`: note bodies live in Markdown files, while CozoDB stores paths, timestamps, tags, parsed wikilinks, graph relations, and a derived FTS index.
- Added vault-root configuration and Rust/typed IPC operations for create, update/rename, move, delete, read, list, search, and path resolution. Frontmatter preserves stable note IDs, tags, and graph links.
- Review hardening rejects Windows-style traversal and symlinked vault components before file reads/writes, round-trips quoted/comma-containing supertags, filters non-note planner nodes from note APIs, removes both incoming and outgoing graph edges when deleting a note, and updates habit/work-session fixtures for the path-only node schema; migration 006 is tested after migration 005.
- Folder watching, autosave debounce, the editor UI, and live running-window exercise remain in A1-17/A1-18 and were not tested here.

---

## S023 — 2026-10-02 (Persistent Taskbar of Open Surfaces)

**Implemented work package `A1-23` (issue #34), with review fixes.**

- Added typed window-list and focus IPC, plus a taskbar listing known and dynamically discovered detached surfaces with open-state indicators and focus/open actions. Live badges show an active work timer and the count of open work items overdue or due within 24 hours.
- Added movable placement (`top`, `bottom`, `left`, `right`) and controls for reordering surfaces. Review fixes position the taskbar at the chosen viewport edge, reserve content space, reveal reorder controls on hover/focus, and prevent discovered IDs from colliding with built-in surfaces.
- Rust mock-runtime and frontend tests pass. Live window focus behavior was not exercised under Wayland compositor rules.

---

## S022 — 2026-10-02 (Rust Recurrence Engine)

**Implemented work package `A1-12` (issue #23), with review hardening.**

- Added a pure Rust RRULE subset parser and windowed occurrence expansion with cancellation, skip, move, and series-split exceptions; unsupported and malformed rules are rejected.
- Preserved wall-clock times across DST transitions and local dates for all-day series; supports schedule and completion repetition modes.
- Added RFC example and property tests for window partitioning, DST behavior, month-end rules, and series splitting. A review fix rejects non-ASCII weekday tokens safely instead of panicking on invalid UTF-8 boundaries.
- The engine is not yet wired to persistence, IPC, or calendar views; those remain with the calendar integration work package.

---

## S021 — 2026-10-02 (Review of Codex Planner Packages)

**Corrected streak and timer behavior in `A1-08` and `A1-10`.**

- Check-in break habits treat a closed silent day as unknown. The streak keeps earlier check-ins and does not count the silent day; only an explicit slip ends the run. `slip_only` still counts silence as success, and a build habit still misses a closed silent day.
- Follow-skip/rest bridges a missed build day without writing a log. Keep-quota-outstanding leaves a short closed week open instead of failing it, and does not rewrite that week's logs.
- Stopping a paused timer ends it and credits the minutes already accumulated. A paused duration habit still receives that credit; a paused habit still rejects a manual check-in.
- The running window was not exercised.

---

## S020 — 2026-10-02 (Work Timer and Sessions)

**Implemented the backend and IPC portion of work package `A1-10` (issue #21).**

- Added human timer start, pause, resume, stop, manual entry, correction, active-session lookup, and explicit task/project-to-duration-habit links through the typed Tauri/TypeScript IPC boundary. Project session queries include nested work once by stable session ID.
- Session time rolls up through `CONTAINS` ancestors for explicit habit eligibility, de-duplicates a habit linked at both task and project levels, and keeps agent runtime separate. Corrections replace the same stable habit observation; manual entries create no notes.
- Added store-level tests for pause/resume accumulation, ancestor and multiple-habit credit, deduplication, correction idempotence, note-free entries, and agent-time separation. No schema migration was needed.
- The task-list start control and running-app UI exercise remain pending the HQ surface implementation.

---

## S019 — 2026-10-02 (Habit Model and Logging)

**Implemented work package `A1-08` (issue #19).**

- Added a typed Rust habit domain API for build/break habits, binary/quantity/duration targets, daily/weekday/every-N-day schedules, weekly quotas, pause state, timezone and local-day boundaries, retroactive logs, check-in/slip-only tracking, derived current/best streaks, and per-habit missed-session policy.
- Added Tauri commands and typed TypeScript IPC wrappers for saving/reading definitions, logging and reading outcomes, streaks, missed-session policy, and non-mutating missed-session actions.
- Schedule and streak calculations derive from the existing habit and habit-log relations; every-N-day schedules use the habit node's creation date as their stable anchor. No migration was needed.
- Added tests for persistence/validation, timezone boundaries, selected weekdays and intervals, idempotent corrections, weekly quotas, break-habit tracking, pause behavior, and proposal non-mutation.

---

## S018 — 2026-10-02 (Extended Planner Schema)

**Implemented work package `A1-03` (issue #14), migration `005_planner_extensions.cozo`.**

- Added versioned planning inputs and effort provenance, stable human work sessions with correction history, separate agent sessions, explicit habit eligibility and per-habit missed-session policy, persisted planner preferences, and append-only postponement history.
- Added an append-only per-device sync change feed with monotonic entity revisions and delete tombstones for later Android own-device sync. Existing deadlines and planned blocks remain in `schedule`; the migration does not alter shared `node`, `edge`, `schedule`, `habit`, or `app_setting` relations, so it can be applied independently of migration 006's node rebuild.
- Registered migration 005 and added tests for clean application and representative planner/sync records.

---

## S017 — 2026-10-02 (Planner Schema & Rule Library)

**Implemented work package `A1-01` (issue #12) and the schema part of `A1-02` (issue #13).**

- **`Validity` key fix**: `node`, `edge`, `schedule`, and `habit` now carry `vld: Validity` as their last key column, so `@ <time>` queries work. `001`–`003` were edited in place because no store had shipped; a development store created before this change must be deleted.
- **`schemas/004_supertags.cozo`**: `edge_type` registry (`CONTAINS`, `DEPENDS_ON`, `CONCERNS`, `PURSUES`, with acyclic and single-parent flags) and `supertag_field` with built-in fields for `#Project`, `#Task`, `#Event`, `#Habit`, `#Goal`; reference fields name the edge type they materialize.
- **`planner/` module**: `link` rejects unregistered edge types, cycles on acyclic types, and a second `CONTAINS` parent; `unlink` retracts and keeps history; `set_status`, `current_status`, `prerequisites`, `ready`, `blocked`, `progress`.
- **Rule library** in `planner/rules.rs`, tested on a temporary store. Readiness plus roll-up over 510 items takes about 27 ms in a release build.
- **Not in this change**: undo and "what changed" commands (rest of `A1-02`).

---

## S016 — 2026-10-02 (Scaffold Epic: Store, IPC, Windows, Lint)

**Implemented the Scaffold work packages `SC-01`–`SC-05` (issues #6–#10).**

- **`SC-01`**: Fixed `beforeDevCommand` / `beforeBuildCommand`, which passed `--workspace=frontend` from inside the workspace and stopped `npm run dev` before the window opened. The app now launches with no C++, Python, or Ollama process.
- **`SC-02`**: Embedded CozoDB through the `cozo` crate (SQLite storage, no network features; the crate is `cozo`, not `cozo-lib-rs`). `db::Store` opens the store in the app data directory on start; `db::migrations` applies `schemas/NNN_*.cozo` in order and records each in the `schema_migration` relation. Statements in a script are separated by blank lines, and the ledger counts the statements already run, so a migration that fails part-way resumes at the failed statement. `001`–`003` are registered with applies-cleanly tests. `db/` has no Tauri types.
- **`SC-03`**: ESLint flat config and Prettier for the frontend; CI now runs `npm run lint`, `npm run format:check`, and clippy on all targets.
- **`SC-04`**: `commands/` module with `health_check`, read-only `db_query`, `db_schema_version`, and `open_window`. Queries run on the blocking pool. The frontend calls Rust only through `src/ipc`; an ESLint rule rejects `invoke()` elsewhere.
- **`SC-05`**: Main window labelled `main`; `open_window` opens or refocuses `detached-*` windows, which the default capability now covers; `tauri-plugin-window-state` restores window geometry (checked on a relaunch). Opening and reusing a detached window is covered by a mock-runtime test.

---

## S015 — 2026-10-02 (Roadmaps Finalized, Backlog Created)

**Reconciled the ten owner-dialogue consolidations and turned the roadmap into a GitHub backlog.**

- **Reconciliation**: v1 local embeddings replace the stale "no embedding match in v1" lines; Revisit is a lane of the Review queue, not a separate destination; the `Validity` key fix is slice 1 work everywhere; the phone headquarters is v1, so Android timing is no longer listed as open; `graph_viz.md` and `editor.md` no longer reuse phase ids 4 and 5; area dashboards, the web clipper, and unstucking nudges each have one owning roadmap. Master roadmap Phases 5, 11, and 12 state their release split. The header paragraph is short and points here.
- **`docs/moon/WORK_PACKAGES.md`**: New backlog index — 87 work packages under six release epics (Scaffold, Milestone A slice 1, slice 2, v1, v1.1, later), each linked to its GitHub issue on project 33, with size and dependencies.
- **GitHub**: Milestones per release cut; labels `epic`, `feature`, `agent-generated`, and `module:*`; issues carry acceptance checklists from the module roadmaps and are linked to their epic as sub-issues.
- **Templates**: Issue and pull-request templates select a release cut instead of the old phase bands; feature template gains Android, Coding-Assistants, and web-clipper components.
- **`README.md`**: Overview describes the headquarters and the Markdown vault; documentation index lists the Android and agent-integration roadmaps and the work-package index.
- **`.gitignore`**: MkDocs `site/` output ignored.
- **Owner decisions (2026-10-02)**: optional gamification ships in Milestone A slice 1 (`A1-26`); PDFs and data attachments live in an app-managed store outside the vault, covered by the snapshots.
- **CI**: workflows sync the `second-mind` workspace package (the `docs` extra and `dev` group live in `middleware/pyproject.toml`); Rust sources formatted; out-of-tree README/CONTRIBUTING doc links point at GitHub so the strict MkDocs build passes; `pixi.lock` committed.

Placement chosen where the roadmaps were silent, pending owner correction, and written into the master and planner roadmaps: proposals, automated estimates, and assistance modules in v1 (`V1-07`). Schemas and application code are unchanged.

---

## S014 — 2026-10-02 (Connective Tissue, Feature Gaps, and Scope Triage)

**Recorded the Qwen owner dialogue: persistent taskbar, area dashboards, Connections View, Research Log, Document Composer, concept-to-code tracking, web clipper, data file attachments, unstucking nudges, Idea Incubator, Reading Paths, Proof of Work, and daily journal auto-log.**

- **`docs/moon/ROADMAP.md`**: New design principles (persistent taskbar across all surfaces; area dashboards as workspace launchers; cross-surface synthesis; idea incubation; knowledge bridges to code). v1 gains taskbar/strip, area dashboards, web clipper, unstucking nudges, data file attachments, and journal auto-log. v1.1 gains Connections View, Research Log, and Idea Incubator. Later versions gain Document Composer, concept-to-code tracking, Reading Paths, and Proof of Work. New phases: 15 (Web Clipper), 16 (Document Composer), 17 (Concept-to-Code Tracking). Priority matrix rows 42–54 added. Risk register entries for scope expansion, connections noise, web clipper quality, code indexing resources, area dashboard redundancy, incubator tuning, and composer scope.
- **`docs/moon/roadmaps/app_shell.md`**: Persistent taskbar/strip with all surfaces as icon + badge entries; area dashboards as on-demand workspace launchers; HQ as the single hub with areas and connections reached from it.
- **`docs/moon/roadmaps/editor.md`**: Daily journal gains auto-generated activity section (sessions, check-ins, completions) above free-form Markdown; Document Composer with sidebar, citations, bibliography, and LaTeX compile (later versions).
- **`docs/moon/roadmaps/graph_db.md`**: Code entities as graph nodes for concept-to-code tracking; all connection sources (tags, links, embeddings, edges, temporal co-occurrence) automatic and always-updated.
- **`docs/moon/roadmaps/cognitive_features.md`**: Unstucking nudges in v1 (stale notes, unconnected papers, dormant resurfacing); Idea Incubator (#Idea supertag with connection growth tracking and resurfacing) in v1.1; Reading Paths and Proof of Work in later versions.
- **`docs/moon/roadmaps/ai_intelligence.md`**: Connections View as curated cross-cutting insights in readable form; Research Log with both narrative and embedded structured data.
- **Agent bus**: Qwen thread logged and consolidation authorized by the owner.

Code indexing covers specific designated repos with automatic watching and indexing. Schemas and application code are unchanged.

---

## S013 — 2026-10-02 (Memory Over Time: Review Queue, Active Recall, Graph Hygiene)

**Recorded the DeepSeek owner dialogue: a unified quiet Review queue in the HQ with FSRS active recall over starred cards, time-resurfaced notes and might-unblock revisits; card lifecycle tied to source anchors; and configurable graph hygiene.**

- **`docs/moon/ROADMAP.md`**: New principles (memory, not only storage; a graph that maintains itself). v1 gains the memory-over-time and graph-hygiene bullets; "later versions" gains deeper semantic maintenance and long-horizon analytics. Phase 12 release updated; priority matrix rows 39–41 added; three risk rows (punitive review, over-automated hygiene, orphaned cards); remaining choices for review placement/FSRS defaults, hygiene automation levels, and star encoding.
- **`docs/moon/roadmaps/cognitive_features.md`**: New Review & Memory (v1) and Graph Hygiene (v1) sections; release statement updated.
- **`docs/moon/roadmaps/app_shell.md`**: Review and Graph Health as v1 HQ destinations, quiet by default, with the opt-in strict/verbose mode.
- **`docs/moon/roadmaps/editor.md`**: Starring a highlight/equation/annotation creates a review card; card lifecycle on source edit/delete; rename propagation and dead-link/orphan detection via the hygiene setting.
- **`docs/moon/roadmaps/graph_db.md`**: Review relations (`review_card`, `review_log`, FSRS state) and graph-hygiene indexes; the star is persisted in the vault.
- **`docs/moon/roadmaps/ai_intelligence.md`**: The local embedding index is reused to flag near-duplicate concepts.
- **Agent bus**: DeepSeek thread logged and consolidation authorized by the owner.

Placement of the Review queue at v1 (rather than earlier) is provisional and flagged for the owner to correct. Schemas and application code are unchanged.

---

## S012 — 2026-10-01 (Shutdown Triage, Backlinks Navigation, First Templates, Solo v1)

**Recorded the Muse Code owner dialogue: daily Inbox triage folded into the shutdown screen, wikilinks + backlinks as load-bearing day-one navigation, `#Experiment`/`#Paper` first templates, and strictly single-user v1.**

- **`docs/moon/ROADMAP.md`**: Shutdown bullet gains the folded-in Inbox triage; v1 export bullet gains the single-user non-goal (sharing via file export); priority matrix row 26 updated and rows 37–38 added (backlinks panel slice 1, templates v1).
- **`docs/moon/roadmaps/planner.md`**: Shutdown checklist item and a new owner-decision row (shutdown triage).
- **`docs/moon/roadmaps/editor.md`**: Backlinks panel from slice 1 as load-bearing navigation; v1 `#Experiment`/`#Paper` templates; single-user v1 non-goal on the export section.
- **`docs/moon/roadmaps/graph_viz.md`**: Release statement confirms no early mini-graph is required.
- **Agent bus**: Muse Code thread logged.

Schemas and application code are unchanged.

---

## S011 — 2026-10-01 (Slice-1 Build Order, Merge Prompt, Quality Gate)

**Recorded the OpenCode owner dialogue: full stack kept with no swaps, slice-1 code-first order, blocked/ready Kanban, side-by-side vault merge, confirmed time-credit rule, and the slice-1 quality gate.**

- **`docs/moon/ROADMAP.md`**: Slice 1 gains a code-first build order (HQ tasks + Kanban → habits + time credit → calendar step with UI-closed reminders) and a quality gate (sub-5s cold start, full offline, all suites green). Priority matrix rows 35–36, a two-writer risk row rewritten around the explicit merge prompt plus a quality-bar risk row, and remaining choices (recurrence placement, merge details, startup measurement) updated.
- **`docs/moon/roadmaps/planner.md`**: Owner-decision rows (code-first order, Kanban states, vault merge, quality gate, time-credit confirmation); Kanban ships blocked/ready from slice 1 with the prerequisite picture deferred; open questions 17–18 (recurrence placement, merge details).
- **`docs/moon/roadmaps/app_shell.md`**: Slice-1 acceptance criteria gain the cold-start, offline, and all-suites-green gate.
- **`docs/moon/roadmaps/editor.md`**: Two-writer merge prompt from slice 1 — explicit per-note side-by-side resolution, file stays write authority.
- **Agent bus**: OpenCode thread logged.

Schemas and application code are unchanged.

---

## S010 — 2026-10-01 (Operator Ergonomics, Export, Recovery, Plugins in v1)

**Recorded the Kimi owner dialogue: keyboard-first operation, note and settings export, recovery rails, the plugin sandbox in v1, planner history from slice 1, the kept four-language stack, and the first-run wizard.**

- **`docs/moon/ROADMAP.md`**: New principles (keyboard-first operation; recoverable and portable). Slice 1 gains the full command palette, the short setup wizard, and planner state recording (the `001` `Validity` key fix moves up from the time-travel task). v1 gains recovery rails (trash, multi-level undo, app-managed note version history), note export (per-note and bulk LaTeX/Markdown) with JSON/XML settings round-trip, and the plugin sandbox with a minimal API. "Later versions" loses the plugin sandbox; the phase table, priority matrix (rows 31–34), risk register, and remaining choices (export mechanism) updated.
- **`docs/moon/roadmaps/planner.md`**: Design decision 24 (record planner history from slice 1); owner-decision rows (keyboard-first, recovery rails, export, plugin sandbox, first run, later-phase stack); open question 9 updated; acceptance scenario for undo/"what changed".
- **`docs/moon/roadmaps/app_shell.md`**: Setup wizard, full command palette, v1 recovery rails, and settings JSON/XML round-trip.
- **`docs/moon/roadmaps/editor.md`**: Full palette (slice 1), editor undo and app-managed note version history, and an Export (v1) subsection (per-note + bulk; mechanism open).
- **`docs/moon/roadmaps/graph_db.md`**: The `Validity` key-column fix and history recording land in Milestone A slice 1; the time-travel API/UI stays later.
- **`docs/moon/roadmaps/plugins.md`**: Sandbox, permissioned API, and UI slots ship in v1, sized for the three reference plugins; the SymPy plugin stays blocked on the middleware.
- **Agent bus**: Kimi consolidation logged.

Schemas and application code are unchanged.

---

## S009 — 2026-10-01 (Hybrid Vault Sync)

**Owner chose hybrid vault change detection: OS watch as the fast path, slow poll as the safety net.**

- **`docs/moon/ROADMAP.md`** and editor, app shell, graph database, planner: watch (debounced, ignore own writes) plus a 30–60s poll. Open question 16 closed.
- **`.agent/AGENTS.md`**: hybrid rule on the vault-vs-index standard.
- **Agent bus**: Cursor follow-up logged.

---

## S008 — 2026-10-01 (Detach, Vault Metadata, Slice 2 Front)

**Recorded the second Cursor dialogue: detached editor/whiteboard/day-board windows, vault-resident metadata, and stats/day board as the first work in slice 2.**

- **`docs/moon/ROADMAP.md`**: Note editor, PDF reader, whiteboard, and day board are each their own window. Slice 2 starts with stats and the day board, then CodeMirror. Vault files hold stable ids, supertags, anchors, and the v1 relations; planner scheduling stays in CozoDB.
- **Module roadmaps**: editor, app shell, graph database, planner, whiteboard updated to match. Owner-decision duplicates cleaned. Open questions 14–15 closed; 16 still open.
- **Agent bus**: Cursor follow-up logged.

---

## S007 — 2026-10-01 (Vault, Calendar, Windows)

**Recorded the owner dialogue with Cursor: live Markdown vault, Second Mind as the calendar, detached PDF window, and the calendar → Obsidian → Zotero replacement order.**

- **`docs/moon/ROADMAP.md`**: Notes live as files; CozoDB is the index. Slice 1 drops the external calendar (ICS migrate/export only). Slice 2 is the target for leaving Obsidian. Zotero waits for later library features. PDF reading is a separate window; the HQ keeps compact previews. Trust is the vault plus CozoDB/PDF snapshots, not a note-body export. New risks for file/index desync and two writers during the Obsidian overlap.
- **`docs/moon/roadmaps/editor.md`**: Vault root, folder watch, auto-save to disk, adopt-existing-folder instead of copy-into-CozoDB, detached PDF.js window.
- **`docs/moon/roadmaps/app_shell.md`**: Vault watch, HQ miniatures, detached PDF window, revised backup/export.
- **`docs/moon/roadmaps/graph_db.md`**: `node` rows are path + parsed metadata, not write authority for the body.
- **`docs/moon/roadmaps/planner.md`**: Calendar source of truth, replacement sequence, layout, and vault decisions; ICS is migrate/export.
- **`docs/moon/roadmaps/whiteboard.md`**, **`android.md`**, **`agent_integration.md`**: PDF cards open the reader window; folder sync may carry the vault; agent note writeback updates files.
- **`.agent/AGENTS.md`**: Vault-vs-index coding standard.
- **Agent bus**: Cursor thread logged; remaining open: whether editor/whiteboard detach, metadata-in-file vs cache, watch vs poll.

---

## S006 — 2026-10-01 (Milestone A Slicing)

**Sliced Milestone A into two builds and added the capture, review, and migration surface from the owner dialogue with Mistral.**

- **`docs/moon/ROADMAP.md`**: Milestone A is now slice 1 (HQ, plain Markdown editor, tray autostart, background reminders, global hotkey capture, basic work timer, daily journal, end-of-day shutdown screen, full-fidelity Obsidian import) and slice 2 (CodeMirror math notes, stats dashboard, day board). Phase table, priority matrix, risk register, and remaining choices updated. New risk: Obsidian import fidelity.
- **`docs/moon/roadmaps/planner.md`**: Design decisions 15–17, capture and views checklists for the hotkey jot, daily journal, shutdown screen, day board, and stats dashboard; basic timer is slice 1 while the full Deep Work flow completes at v1; owner decisions and acceptance scenarios extended.
- **`docs/moon/roadmaps/editor.md`**: Plain Markdown editor and full-fidelity Obsidian import are slice 1; CodeMirror, rendered LaTeX, and anchors are slice 2.
- **`docs/moon/roadmaps/app_shell.md`**: Autostart tray, tray-toggle window behavior, global hotkey capture, and the daily journal route are slice 1 background-lifecycle work.
- **Agent bus**: Dialogue log records the Mistral thread; slice placement of the stats dashboard and day board is provisional and flagged for the owner.

---

## S005 — 2026-10-01 (Release Cuts)

**Set the build order from the owner dialogue with Grok: Milestone A, then v1, then the research features.**

- **`docs/moon/ROADMAP.md`**: Release cuts are now the execution sequence. Old phase numbers remain checklist ids. Rendered math and the headquarters move ahead of the graph. Backup and Markdown export move into v1. Semantic zoom, the full edge ontology, local research AI, SymPy trees, and plugins are later versions.
- **Module roadmaps**: Editor, graph database, planner, whiteboard, app shell, Android, and agent integration state what lands in Milestone A and in v1. Graph visualization, cognitive features, and plugins are marked later.
- **`.agent/AGENTS.md`**: v1 launch does not require C++, Python, or Ollama. Android and agent-integration roadmaps are indexed.

---

## S004 — 2026-10-01 (Planner Module Design)

**Extended the product scope from note-taking to calendar, project/task, and habit management, designed in a brainstorm round with Grok, Codex, and Gemini.**

- **`docs/moon/roadmaps/planner.md`**: New module roadmap — design decisions, data model, tested Datalog rules, Phases 8–10, owner decisions, open questions, and the record of where the agents disagreed.
- **`schemas/002_planner.cozo`**: Draft migration for `work_item`, `schedule`, `status_event`, and `edge` indexes.
- **`schemas/003_recurrence_habits.cozo`**: Draft migration for recurrence rules/exceptions, habit definitions and log, and reminders.
- **Master roadmap**: Planner inserted as Phases 8–10 (after whiteboard, before AI, inside v1.0); AI, cognitive, plugin, and polish phases renumbered to 11–14 across module roadmaps, issue/PR templates, and agent workflows; Phase 2 gains a planner-schema week; priority matrix and risk register extended.
- **Delegation protocols**: Gemini protocols now use `agy -p`; ChatGPT protocols now use `codex exec` (the `chatgpt` binary only launches the desktop app).
- **Agent bus**: Added `.agent/cache/AGENT_BUS.md` with an open request for the other agents to brainstorm features and stack with the owner.
- **Indexes**: Planner roadmap linked from `README.md`, `ROADMAP.md`, `graph_db.md`, and `.agent/AGENTS.md`.

---

## S003 — 2026-07-11 (Root CMake & Reference Plugin)

- **Root `CMakeLists.txt`**: Multi-module CMake entry point with `add_subdirectory(backend)`.
- **`plugins/example-data-viz/`**: Reference Web Worker plugin with `plugin.json` manifest and stub `index.js`.
- **Build commands**: Updated pixi, CI, docs workflow, and agent skills to use `cmake -S . -B build`.

---

## S002 — 2026-07-11 (Module Restructure & Documentation Portal)

**Consolidated Python modules, established C++ backend + Python middleware architecture, and added documentation tooling.**

- **Single `pyproject.toml`**: Removed per-module `pyproject.toml` files; consolidated dependencies at repo root with `[dependency-groups]` (dev) and `[project.optional-dependencies]` (ai, gpu, docs).
- **C++ backend (`backend/`)**: Replaced `native/` placeholder; `include/native.hpp` at top level; pybind11 bindings in `src/bindings.cpp`.
- **Python middleware (`middleware/`)**: Merged former `backend/python/` sidecar and `ai/` module into `middleware/src/second_mind/` with `cas/` and `ai/` subpackages.
- **Documentation portal**: Added `docs/mkdocs.yml`, `docs/sphinx/conf.py`, `docs/sphinx/index.rst`, `docs/index.md`, and API stubs.
- **GitHub workflows**: Added `agent_sync.yml`, `pixi-update.yml`, and `docs.yml`; updated `ci.yml` for new module layout.
- **Agent governance**: Updated `.agent/` prompts, rules, skills, workflows, and `AGENTS.md` for backend/middleware terminology.

---

## S001 — 2026-07-11 (Project Scaffold & Documentation)

**Established the repository foundation: documentation, roadmaps, environment files, CI, and agent governance.**

- **README.md**: Comprehensive project overview with technology badges, architecture diagram, quick-start guide, and module documentation index. Tech stack reflects the research report: Tauri 2.0, Rust, React 18, CozoDB, CodeMirror 6, Cytoscape.js, Sigma.js, tldraw, Ollama, ONNX Runtime.
- **docs/moon/ROADMAP.md**: Master development roadmap with 12 phases (0–11), feature priority matrix, and risk register. Module-specific roadmaps created under `docs/moon/roadmaps/` for app shell, editor, graph database, graph visualization, whiteboard, AI intelligence, cognitive features, and plugins.
- **docs/CHANGELOG.md**: Initialized changelog for tracking completed work.
- **git/CONTRIBUTING.md**: Contribution guidelines adapted from sibling repositories (Image-Toolkit, WSmart-Route) for the Second Mind multi-language stack.
- **git/codecov.yaml**: Code coverage configuration with 50% project target.
- **Environment files**: Root Cargo workspace (`frontend/src-tauri`), npm workspaces (`frontend`), `pyproject.toml` for Python sidecar (`backend/python`) and AI module (`ai/`), `pixi.toml` for general-purpose dependencies.
- **.github/**: CI workflow, security audit, Dependabot configs, issue templates (bug/feature for agent orchestration), and pull request template.
- **.agent/**: `AGENTS.md` governance document with prompts, rules, skills, and workflows adapted for the Second Mind architecture.

---
