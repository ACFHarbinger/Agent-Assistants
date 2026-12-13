> **Imported from [Second-Mind](https://github.com/ACFHarbinger/Second-Mind) `7cc17f3` (2026-12-12 native port).** Tauri/React/Rust paths below are the historical source. Agent-Assistants destinations, owning lanes, and the canonical priority order live in [second_mind_merge.md](second_mind_merge.md). CozoDB stays; Python reaches it through pycozo / cozo-embedded. Qt screens and the Python control service replace the Tauri shell.

**Agent-Assistants destination:** `dashboard/src/screens/ca_memory` and `search`. **Lane:** graph/cozo/embeddings. Qt, not Sigma.js/Cytoscape.

# Graph Visualization — Module Roadmap

**Paths**: `frontend/src/graph/`

**Release**: Later. Milestone A and v1 do not require a graph view. Day-one navigation is wikilinks plus the editor backlinks panel; no early neighborhood mini-graph is required (owner, Muse Code dialogue). See the [release cuts](../ROADMAP.md#release-cuts).

---

## Phase 3 — Basic Graph View (4 weeks)

- [ ] Cytoscape.js `GraphView` React component
- [ ] `get_graph_data(filters)` Tauri command → Datalog JSON
- [ ] Node rendering: color by `node_type`, size by degree, label = title
- [ ] Edge rendering: color/style by `edge_type` ontology map
- [ ] Layouts: CoSE, Dagre, Concentric
- [ ] Click → open note; right-click context menu
- [ ] Filter panel: supertag, edge type, domain
- [ ] Neighborhood view (Ctrl+G, 1–3 hops)
- [ ] Search-and-focus, legend, minimap

**Target**: Fluid navigation on 500-node graphs.

---

## Connections View & Area Dashboard surfaces

Neither surface is a graph picture, and neither waits for Phase 3. The Connections View is a curated, readable list of cross-cutting insights; its scoring is Phase 11 work in [ai_intelligence.md](ai_intelligence.md). The area dashboard is specified in [planner.md](planner.md). This section tracks only their UI components.

### Connections View (v1.1)

- [ ] Connections View component: curated list of cross-cutting insights from all sources (tags, links, embeddings, edges, temporal co-occurrence)
- [ ] Automatic insight generation from graph queries (shared tags, shared wikilinks, embedding similarity, explicit edges, temporal co-occurrence)
- [ ] Insight ranking and deduplication
- [ ] Insight detail view with source references

### Area Dashboard (v1)

The area dashboard may use small graph elements (e.g. mini neighborhood views) but is primarily a list/card surface.

- [ ] Area dashboard layout: cards for active projects, dormant experiments, unread papers, recent notes
- [ ] Optional mini-graph neighborhood view per area (later, with Phase 3)
- [ ] Progress indicators per area

---

## Phase 6 — Semantic Zoom (8 weeks)

### Taxonomy (Weeks 1–2)

- [ ] `domain_hierarchy` relation with pre-populated scientific domain tree
- [ ] User-editable domain tree; `domain` tags on nodes
- [ ] Aggregate queries for cross-domain edge counts

### Macro — Sigma.js (Weeks 2–3)

- [ ] `MacroGraphView`: domain nodes, meta-edges, variable-width lines
- [ ] Hover tooltips; click → zoom to meso

### Meso — Cytoscape (Weeks 3–4)

- [ ] `MesoGraphView`: compound sub-domain nodes, CoSE-Bilkent layout
- [ ] Breadcrumb navigation

### Micro (Weeks 4–5)

- [ ] `MicroGraphView`: full edge detail, metadata on hover
- [ ] CSS transition animations between zoom levels

### Zoom Controller (Weeks 5–6)

- [ ] Threshold-based level switching (macro < 0.15, meso 0.15–0.6, micro > 0.6)
- [ ] Camera state persistence; LOD for labels

### Overlays & Performance (Weeks 6–8)

- [ ] Venn-diagram cluster overlays (convex hull / alpha-shape)
- [ ] Frustum virtualization (Sigma.js)
- [ ] Runtime cluster aggregation (> 200 nodes)
- [ ] Web Worker layout offload
- [ ] Benchmark: 60fps at 5K nodes meso; 100K+ macro