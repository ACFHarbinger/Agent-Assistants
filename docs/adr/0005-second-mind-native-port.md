# 5. Adopt Second-Mind as a native port into this app

Date: 2026-12-12

## Status

Accepted. Cross directed the merge: Agent-Assistants is the daily-driver
app; Second-Mind features become Qt screens and Python services here.

## Context

[Second-Mind](https://github.com/ACFHarbinger/Second-Mind) is a local-first
hyper-graph knowledge archive (Tauri 2, React, Rust, CozoDB, Python
middleware). Agent-Assistants is a Qt 6 dashboard over a Python control
service ([ADR 0004](0004-cpp-python-port.md)). The two products overlap on
editor, library, research, review, search, memory, journal, schedule, and
tasks. A webview wrap of the Tauri app would fork the stack Cross just left.

Lab architecture for the shared research programme is already decided in
Second-Mind [ADR-001](../moon/research/lab/ADR-001-lab-architecture.md)
(phased WSmart-Route contracts, RNG keys, Rosetta set, claim lifecycle,
per-repo wiki memory). That note stays the detailed lab record.

## Decision

1. **Native port, not an embed.** Second-Mind capabilities land in this
   repository as Qt screens and Python control/workers. Rust logic is
   reimplemented in Python, or in C++ when it is UI-side.
2. **CozoDB stays** as the knowledge store. Python uses the official
   bindings (pycozo / cozo-embedded). `.cozo` schemas migrate into
   `schemas/`. Note bodies stay Markdown files in a vault; Cozo is the
   index, not the write authority for prose.
3. **Reuse Agent-Assistants screens.** Where a Second-Mind surface overlaps
   an existing dashboard screen, extend that screen. Agent-Assistants
   conventions (HTTP `/ca/` routes, Qt-free `*_core`, stdlib-only control)
   win when the designs conflict.
4. **Lab ADR-001 is adopted** for claim lifecycle, wiki homes, and phase
   gates. Wiki memory proposed items (M8–M17) remain proposed until Cross
   commits them.
5. **Docs, research, and capability tracks live in this repo.** The feature
   map and owning lanes are
   [`docs/moon/roadmaps/second_mind_merge.md`](../moon/roadmaps/second_mind_merge.md).

## Consequences

- Parallel PRs by vault, graph, planner, whiteboard, lab, plugins, and
  middleware lanes implement the rows of the merge map. This ADR does not
  add routes or screens.
- Tauri `invoke`, CodeMirror, tldraw, Sigma.js, and Web Worker plugins are
  not the implementation target.
- Embeddings and CAS that need third-party packages run in
  `control/src/agents/workers/` ([AGENTS.md](../../.agent/AGENTS.md)
  worker rule), not in stdlib control.
- A reversal would be a new ADR, not an edit of this one.
