> **Imported from [Second-Mind](https://github.com/ACFHarbinger/Second-Mind) `7cc17f3` (2026-12-12 native port).** Tauri/React/Rust paths below are the historical source. Agent-Assistants destinations, owning lanes, and the canonical priority order live in [second_mind_merge.md](second_mind_merge.md). CozoDB stays; Python reaches it through pycozo / cozo-embedded. Qt screens and the Python control service replace the Tauri shell.

**Agent-Assistants destination:** `plugins/` and `extensions/web-clipper/`. **Lane:** plugins+web-clipper. Reuse MCP plugins; no Web Worker sandbox unless that lane says so.

# Plugin Architecture — Module Roadmap

**Paths**: `plugins/`, `frontend/src/plugins/`, `~/.second-mind/plugins/`

**Release**: The sandbox ships in v1 (owner, Kimi dialogue) — manifest loading, Web Worker isolation, the permissioned postMessage API, and the named UI slots — with a minimal API sized for the three reference plugins below. The post-v1.0 extension list stays later. See the [release cuts](../ROADMAP.md#release-cuts).

---

## Phase 13 — Extensibility (sandbox: v1; extensions: later)

### Plugin Sandbox (Weeks 1–2)

- [x] `PluginManifest` format (`plugin.json`) — reference at `plugins/example-data-viz/plugin.json`
- [ ] Load from `~/.second-mind/plugins/<name>/` on startup (v1)
- [ ] Blob URL Web Worker instantiation (v1)
- [ ] Permissioned postMessage API (v1):
  - `getNode`, `searchNodes`, `createEdge`, `queryDatalog`
  - `registerUISlot`, `onNodeOpen`, `onGraphChange`

### Named UI Slots (Week 2)

- [ ] `editor:toolbar-right`, `editor:below-content` (v1)
- [ ] `sidebar:bottom`, `graph:overlay` (v1)
- [ ] `experiment-panel:data-viz` (v1)
- [ ] `area:dashboard` — per-area dashboard slot showing active projects, dormant experiments, unread papers, and progress (v1, brainstorm 2026-10-02)
- [ ] `PluginSlot` React component with scoped iframe + CSP (v1)

### Reference Plugins (Weeks 3–4)

- [ ] `data-viz-plugin`: Apache ECharts from `#Experiment` CSV (v1); chart CSV/JSON data files attached to experiment notes, kept in the app-managed store alongside PDFs and rendered by the plugin (v1, brainstorm 2026-10-02)
- [ ] `paper-importer-plugin`: DOI/arXiv → `#Paper` node (v1)
- [ ] `sympy-plugin`: "Verify Derivation" toolbar button (later — blocked on the Python middleware, which is not on the v1 launch path)
- [ ] In-app plugin developer documentation (v1)

### Post v1.0 API Extensions

- v1.1 — `registerCustomEdgeType`
- v1.2 — `registerCustomLayout`
- v1.3 — `registerDatalogRule`
- v1.4 — Rust dynamic library plugins via `libloading`