---
description: How to extend knowledge-graph visualization on existing screens.
---

## Steps

1. **Prefer** `dashboard/src/screens/ca_memory` (already draws
   `/ca/memory/graph`) and `dashboard/src/screens/search`. Do not add a
   parallel graph app and do not bring Sigma.js or Cytoscape.
2. **Data** comes from control routes backed by Cozo (pycozo workers) or the
   Hub SQLite memory graph. Match the family's existing JSON shape.
3. **Style** typed Second-Mind edges (`CONCERNS`, `MIGHT_UNBLOCK`, quiet
   `related`, later research ontology) in the Qt view model, not in a
   TypeScript `styles.ts`.
4. **Test** `ca_memory_core` / `search_core` without Widgets; GUI smokes
   stay offscreen.
5. Update [`graph_viz.md`](../../docs/moon/roadmaps/graph_viz.md).

Macro/micro zoom (LT-01, LT-02) is later; day-one navigation is wikilinks
plus backlinks on the editor.
