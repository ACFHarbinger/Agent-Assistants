> **Imported from [Second-Mind](https://github.com/ACFHarbinger/Second-Mind) `7cc17f3` (2026-12-12 native port).** Tauri/React/Rust paths below are the historical source. Agent-Assistants destinations, owning lanes, and the canonical priority order live in [second_mind_merge.md](second_mind_merge.md). CozoDB stays; Python reaches it through pycozo / cozo-embedded. Qt screens and the Python control service replace the Tauri shell.

**Agent-Assistants destination:** `dashboard/src/screens/review` (FSRS lanes on the existing review screen) and `ca_memory` (graph hygiene). **Lane:** planner/recurrence/review.

# Cognitive Features — Module Roadmap

**Paths**: cross-cutting (`frontend/src/`, `frontend/src-tauri/`, `middleware/src/`, `backend/`)

**Release**: v1 ships the unified Review queue (FSRS-style active recall, time resurfacing, and might-unblock revisits) and configurable graph hygiene, both opened from the HQ (owner, DeepSeek dialogue). The rest — the time-travel UI, SymPy derivation trees, Knowledge Compass, and lineage — is later. See the [release cuts](../ROADMAP.md#release-cuts).

---

## Review & Memory (v1)

Owner decisions from the DeepSeek dialogue. One quiet Review queue lives in the HQ; the rest of this module stays later.

- [ ] One unified Review queue opened from the HQ: FSRS active-recall cards, time-resurfaced notes, and might-unblock revisits in a single list, with lane filters and selectable ordering. Time and might-unblock items enter automatically; review cards require the user to star the source
- [ ] FSRS-style scheduling engine in Rust, local and offline: per-card stability, difficulty, due date, review log, and parameters. Desired retention and daily new/review caps are settings; bury, suspend, and leech handling ship from the start
- [ ] A card is a highlight, equation, or annotation; one note may hold several independent cards. The star is a general favorite of which review is one effect
- [ ] Card lifecycle: deleting the source anchor deletes its card; editing or renaming the source opens a prompt to update the card (both automatic)
- [ ] Membership (the star) persisted in the Markdown so the vault stays complete; FSRS schedule state stays in CozoDB
- [ ] Simple self-grade (again / hard / good / easy) with keyboard-first grading
- [ ] Quiet by default and never guilt copy; an opt-in verbose/strict mode adds visible due counts, overdue emphasis, a daily target, and review reminders

## Graph Hygiene (v1)

- [ ] Rename propagation across backlinks; dead-wikilink and orphan-anchor detection
- [ ] Near-duplicate concept flagging using the v1 local embedding index, with merge proposals
- [ ] User-selected automation level: safe reversible edits may run automatically with a log and undo at higher settings; meaning-changing edits (merge, delete) are proposed for confirmation
- [ ] A Graph Health surface opened from the HQ, listing issues and proposals. Captured content enters the graph immediately

## Unstucking Nudges (v1)

Lightweight graph-topology and time queries that surface stuck or dormant work. No LLM needed.

- [ ] Stale-note detection: notes untouched beyond a configurable threshold, surfaced in the Review queue or HQ
- [ ] Unconnected-paper detection: filed papers with no wikilinks, tags, or embedding neighbors above a minimum similarity
- [ ] Dormant-experiment surfacing: `#Experiment` notes with no updates or linked task completions within a configurable window
- [ ] Query-driven implementation over CozoDB graph-topology and timestamp indexes — pure Datalog, no model inference
- [ ] Opt-in nudge badges in the sidebar or HQ; never guilt copy, consistent with the Review queue tone

## Research Log (v1.1)

Auto-generated chronological narrative derived from work sessions, completed tasks, filed highlights, and experiment outcomes. Combines narrative text with embedded structured data (charts, tables, links to notes). Organized by project/area.

- [ ] Narrative generation engine that aggregates work sessions, completed tasks, filed highlights, and experiment outcomes into a chronological narrative per project or area
- [ ] Embedded structured data within the narrative: charts (progress over time, task completion), tables (summary of outcomes), and wikilinks to source notes
- [ ] Automatic entry creation on a configurable cadence (daily, weekly) or triggered by significant events (experiment completed, milestone reached)
- [ ] Per-project/area organization with a dedicated Research Log view accessible from the HQ
- [ ] Editable entries: the user can annotate, reorder, or suppress sections before sharing or exporting

## Proof of Work (Later)

Auto-generated periodic summary formatted for external consumption — advisor meetings, grant reports, performance reviews. Builds on the Research Log.

- [ ] Summary generator that selects and reformats Research Log entries for a chosen audience (advisor, grant committee, reviewer)
- [ ] Configurable time-range selector and audience template (meeting brief, grant progress report, annual review)
- [ ] Export to PDF and Markdown with consistent formatting
- [ ] Emphasis on outcomes and impact; process notes and private annotations excluded by default
- [ ] User review step before export: draft mode with manual edits, then finalize

---

## Phase 12 — Research Instrument (8 weeks)

### Time-Travel (Weeks 1–2)

- [ ] Date-picker in graph view header
- [ ] All queries wrapped with CozoDB time-travel syntax
- [ ] "What I knew then" mode: grey out post-date nodes
- [ ] Side-by-side diff between two historical dates

### Math-Graphs (Weeks 2–4)

- [ ] `:::math-graph` fenced derivation block type
- [ ] Per-line LaTeX with `%% [id]` and `%% [eq2] DERIVED_FROM [eq1]`
- [ ] Miniature DAG visualization below block (D3.js)
- [ ] SymPy verification via Python middleware CAS server
- [ ] `POTENTIALLY_INVALID` downstream propagation on equation edits

### Knowledge Compass (Weeks 4–6)

- [ ] Weighted shortest-path (Dijkstra/A*) from known nodes to `#Goal`
- [ ] Ranked "missing link" concepts with suggested papers
- [ ] Animated learning path on whiteboard

### Lineage Tracker (Weeks 6–7)

- [ ] `LineageView`: git-like branching tree for `#Hypothesis` nodes
- [ ] Dead branches (grey) with `BLOCKED_BY` reasons
- [ ] Reactivation alerts on `SOLVES_LIMITATION`
- [ ] Export lineage as PNG or JSON

### Structural Analogies (Week 8)

- [ ] Datalog isomorphism detection across domain subgraphs
- [ ] "Structural Analogy" suggestions in AI panel