# Second-Mind merge

Agent-Assistants is the daily driver. Second-Mind
([ACFHarbinger/Second-Mind](https://github.com/ACFHarbinger/Second-Mind)) is
being ported natively: Qt screens and Python control services, Cozo as the
knowledge store, Rust logic reimplemented in Python (or C++ on the UI side).

This note tracks the merge by lane. Other lanes own editor, library, review,
search, memory, journal, schedule, tasks. Do not duplicate those screens.

## Research Lab

Port of Second-Mind's Research Lab: agents proposing research directions toward
a goal and suggesting what to learn next, plus the claim lifecycle in
[ADR-001](https://github.com/ACFHarbinger/Second-Mind/blob/main/docs/moon/research/lab/ADR-001-lab-architecture.md)
§4. Lab work runs through Agent-Assistants' multi-agent orchestrator
(`POST /ca/run` / `src.agents.agent.commands.run_agent_task`) rather than a
parallel Tauri command.

### What was ported

| Second-Mind source | Agent-Assistants destination |
| --- | --- |
| `frontend/src-tauri/src/lab/claims.rs` | `control/src/agents/lab/claims.py` |
| `frontend/src-tauri/src/lab/status.rs` | `control/src/agents/lab/status.py` (+ hub agents and provider-CLI probes) |
| `frontend/src-tauri/src/lab/commands.rs` (`lab_status`, `lab_lint_claims`) | `control/src/agents/routes/lab.py` (`GET /ca/lab/status`, `GET /ca/lab/claims`) |
| `frontend/src-tauri/src/lab/fixtures/claims/*.md` | `control/src/agents/lab/fixtures/claims/` |
| `frontend/src/lab/LabSurface.tsx` | `dashboard/src/screens/research/research_lab_panel.{hpp,cpp}` (Lab tab on the existing Research screen) |
| `frontend/src/ipc/lab.ts` JSON shapes | `dashboard/src/screens/research/research_lab_core.{hpp,cpp}` |
| `schemas/018_claim_supertag.cozo` | `control/src/agents/lab/schemas/018_claim_supertag.cozo` |
| `docs/moon/research/lab/ADR-001-lab-architecture.md` §4 (claim lifecycle) | encoded in `claims.py` (same field names, codes, promotion rules) |
| Lab architecture: agents propose directions / what to learn next | `control/src/agents/lab/directions.py`, `goals.py`; `POST /ca/lab/goals/{id}/propose` |

Routes are a new CA family file (`routes/lab.py`). `family_modules()` picks it
up; the Rogue Play `rp_table.py` is untouched. The Research screen gained a
**Lab** tab (`LabTab = 4`) so existing Journals/Runs/Graphs/Bench Lab indices
stay put. CMake lists are additive (`research_lab_core` on `research_core`,
`research_lab_panel` on `research_qt`).

Propose always stores a deterministic heuristic from claim gaps (offline, no
network). When the body includes `config` (the `/ca/run` AgentConfig shape) it
also runs the orchestrator and parses a `directions` JSON array from the role
output. `model_config` is a single `llm_seam` turn. Tests inject
`ScriptedClient` the same way `/ca/run` tests do.

Cozo is a rebuildable index (ADR-001). This lane does not open pycozo /
cozo-embedded (control is stdlib-only). `src.agents.lab.cozo` is a seam:
`MemoryIndex` for tests, `set_index()` for the knowledge-store lane to wire
the real engine. The migrated `#Claim` supertag schema is ready to load.

### Tests

- `control/test/test_lab_claims.py` — port of the Rust `claims.rs` tests, including the three fixture claims (phase 1 exit).
- `control/test/test_lab_status.py` — port of `status.rs`, plus PATH-only provider-CLI probe.
- `control/test/test_lab_directions.py` — heuristic gaps, JSON parse, runner seam, Cozo schema.
- `control/test/test_lab_routes.py` — HTTP, roles, orchestrator propose.
- `dashboard/test/screens/research/research_lab_core_test.cpp` — Qt-free JSON parse and request bodies.

### What is left

- **Cozo engine.** Knowledge-store lane: load `018_claim_supertag.cozo` through
  pycozo in a worker, implement `lab.cozo.Index`, replace the vault walk with
  an indexed `#Claim` query. Virtual vault mounts (ADR-001 §5) are that lane.
- **WSmart-Route LAB-05/LAB-06.** Import an archived run into Cozo, `LAB1` CLI,
  `lab-serve`. Status already probes `WSMART_ROUTE_DIR`; this lane does not
  launch WSR.
- **Lean axiom harvest.** `formal: formalized` still records axioms from
  frontmatter; nobody here runs `#print axioms` on a named declaration.
- **Wiki citation lint** (`ca wiki lint`, `verify:` blocks). Memory lane
  (Track W / M8–M17); Lab only refuses proved-prose that fails the three
  promotion fields.
- **Graph editor / `wsr.graph/1`.** Research already has a Graphs tab (Comfy
  workflows). Typed module-graphs and the two-tier compiler are WSmart-Route
  phase 2, not this screen.
- **TUI / Android Lab views.** Dashboard Lab tab only.
- **Default orchestrator config from Settings.** The Lab tab's Propose button
  posts `{}` (heuristic only). A settings-backed AgentConfig would let the
  button run the live roster without a handmade body.

### Interface for other lanes

```python
from src.agents.lab.cozo import Index, set_index, SCHEMA_PATH
```

`Index.upsert_claim` / `upsert_goal` / `upsert_proposal` are called after
successful writes. Vault files remain the write authority.

Claim evidence write: `POST /ca/lab/claims/evidence` `{path, kind, run}` with
`kind` `SUPPORTS` or `REFUTES`. A run must not write `formal`, `faithfulness`
or `review`.
