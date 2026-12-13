> **Imported from Second-Mind `7cc17f3`.** Keep as evidence; do not treat Tauri paths as Agent-Assistants destinations. See [second_mind_merge.md](../../../roadmaps/second_mind_merge.md).

# Proposal: one graph document, one Lab protocol, one wiki: typed modules in WSmart-Route, a Lab inside Second-Mind, and agents that remember

- **Author (agent):** Grok Bot (three read-only investigations, merged into one file)
- **Date:** 2026-11-21
- **Areas covered:** A, B, C, D, E (see [../README.md](../README.md)). Most depth in A/B (graph engine, reproducibility tiers), C (Studio → Lab feature mapping) and D (where each change plugs into the existing Hub code).
- **Repos investigated (with commit):**
  - [WSmart-Route](https://github.com/ACFHarbinger/WSmart-Route) `5aef1cb` (two commits after the `295b82e` the reports read: the `adp_value` packing rule and a known-optimum router test). Submodules not fetched.
  - [Second-Mind](https://github.com/ACFHarbinger/Second-Mind) `main` at `10203ae` (merge of #167, whiteboard) and this branch at `9a13f3a`
  - [Coding-Assistants](https://github.com/ACFHarbinger/Coding-Assistants) `b418a975`
  - [On-The-Equivalence-Of-Different-Complexity-Classes](https://github.com/ACFHarbinger/On-The-Equivalence-Of-Different-Complexity-Classes) `e15616b`

This is a proposal only; no runtime code was changed. Paths are where an implementation would go.

## 1. Summary

The three repos already contain most of the parts; what is missing is a few shared contracts. I propose three, one per repo, each consumed by the other two:

1. **`wsr.graph/1`, a typed module-graph document** (WSmart-Route). Modules declare typed, single-assignment **ports** (data edges) and **slots** (a module passed into a module, which is how an acceptance criterion enters ALNS). Control flow comes from structured regions (`loop`, `branch`, `select`, `portfolio`), never free cycles. One document kind serves policy graphs (compiled to Python closures) and model graphs (compiled to `tensordict.nn.TensorDictSequential`). Today's four-stage chain becomes a pinned preset, guarded by three reproducibility tiers.
2. **`lab/1`, a JSON-RPC 2.0 stdio protocol** (Second-Mind ↔ engines) with `catalog / validate / run` and a run manifest. The Lab's xyflow graph editor saves exactly the `wsr.graph/1` document the engine runs. Every research object (dataset, run, protocol, graph, claim, paper, report) is a vault note indexed in CozoDB, so the Lab reuses the planner, journal, whiteboard and wikilinks instead of building parallel ones. The WSmart Studio is **mined, not merged**.
3. **Typed messages + git-versioned wiki vaults** (Coding-Assistants), reached by every harness through **one Hub MCP server**. Agents ask humans durable questions, claim board tasks, cite run ids and Lab claims in wiki pages, and resume across sessions from a `self.md` page plus a structured session summary.

The point of all three is the research stage in §3.5: a new repo where extended formulations, approximation hardness, Lean formalisation and stress-testing special cases are run as Lab protocols, recorded as claims with evidence, and remembered by agents in a research wiki, with reviewed findings promoted to the complexity-classes paper.

## 2. Findings

**WSmart-Route (`5aef1cb`).** Paths relative to `logic/src/`.

| Area | What is there | Waste-specific or reusable |
|---|---|---|
| Day loop | `pipeline/simulations/daily.py::run_day` runs the actions from `pipeline.py::resolve_pipeline` on one mutable `SimulationDayContext` | Loop reusable; context waste-specific (`bins`, `overflows`, `sum_lost`) |
| Pipeline contract | `pipeline.py`: 7 `ACTION_NAMES`, hard-coded `_ORDER`, `_PROVIDED`, and a read-before-write check over each action's `reads`/`writes`/`finalizes` | Already a dataflow checker for a linear graph |
| Policy interfaces | `interfaces/{packing,routing_algorithm,acceptance_criterion,route_improvement}.py`; `ObjectiveValue = Union[float, Sequence[float]]` | Acceptance generic; `PackingContext` is all waste fields |
| Solver problem | `policies/routing/base/sub_problem.py`: `SubProblem`, `Solver(problem, cfg).solve() -> SolveResult` | A routing `Problem` in all but name |
| Waste economics | `base_routing_policy.py::_load_area_params` (Q, R, B, C, V) in the base class of every router | Must move to `domains/waste` |
| Acceptance wiring | Not a pipeline step: nested in routing YAML (`alns.acceptance_criterion: {method: bmc}`), built in `actions/policy_config.py`, called inside ALNS (`alns_hooks.py`) | Shows the need for module-valued slots |
| Catalogue / registry | `policies/catalog.py::_PORTS` (one port pair per *family*); `utils/registry.py::Registry` + generated `_manifest.py` | Good start; ports not yet per class |
| RL / models / training | `envs/base/base.py::RL4COEnvBase(torchrl.EnvBase)`, 13 routing problems in `envs/spec.py`; models in `models/core/*` with fixed embedding → encoder → decoder; `RL4COLitModule` with reinforce, ppo, a2c, pomo, symnco, imitation, GRPO family | API generic, every problem routing; RL + imitation only |
| Dependencies / tests | Base install torch-free (owner ruling Q-16a); `neural` extra pins torch, torchrl, tensordict (installed, unused), PyG, Lightning. 443 test files; `migration/convert_policy_yaml.py` exists | **No git tags; no golden test of published numbers** |

Four findings not spelled out elsewhere: (1) four actions write `tour` and three write `cost`, handled by a `finalized` set; single-assignment ports (`routes@routing`, `routes@improve`) remove `_ORDER` entirely. (2) `policy_seed` hashes the canonical policy name with `adler32`, so renaming or wrapping a policy silently changes every random stream; every graph needs a frozen `seed_key`. (3) 91 policy YAMLs set `time_limit`, so bit-identical regression is only possible for iteration-capped configs. (4) `resolve_pipeline` stops checking once it meets an undeclared action (`saw_opaque`); the new validator should not keep that escape.

**Second-Mind (`10203ae`).** Tauri 2 + Rust (133 commands), React **18.3** kept on purpose (`03d15c5`), Vite 8, CM6 editor with KaTeX and wikilinks, CozoDB (vendored, bitemporal `node`/`edge`, `edge_type` registry, migrations `schemas/001…011`), Markdown vault as source of truth, a daily journal with regenerated marker blocks (`journal.rs`), query-param surfaces (`surfaces/router.ts`). **New since report 2:** tldraw 5.5.2 whiteboard (#167) whose arrows already write `related`/`concerns`/`might_unblock` back into frontmatter. Plugins are a manifest only (no host). Cytoscape, Sigma, Mermaid, ECharts and ONNX are listed in the README but not installed.

**WSmart Studio (`app/`).** Tauri 2, 76 commands, React 19, Tailwind; ECharts, deck.gl, Sigma + graphology, DuckDB-Wasm + Arrow, Monaco. Talks to the simulator by spawning `main.py <cmd>` and parsing `PROGRESS:{json}` lines, then reading result files. Its builder is ~1.1k LOC with hard-coded `linkRules.ts`; its report engine `src/gen/` (~8.7k LOC) is mostly the waste deck.

**Coding-Assistants (`b418a975`).** A SQLite Hub already has durable messages (`MessageKind = message|handoff|wake|system`), wakes, recipient sets, human gates, budgets, guardrails (`screen_content`), a tamper-evident audit chain, A2A v0.3, about ten harness bridges and `hub::mcp::render_merged` that writes MCP configs for every harness. Memory has tiers, sqlite-vec + fastembed hybrid RRF, links and LLM consolidation. Gaps: no `thread_id`/`reply_to`, free-text bodies, `[[ASK_USER]]` is a modal that dies with the run, `[[ASK_AGENT]]` is not persisted, no general Hub MCP server, lexical search is `LIKE`, memory is atomic notes only, and `export-markdown` is one-way.

**Wiki memory.** The linked X post is Harrison Chase's article *Wiki Memory* (2026-06-30); the X API returned only its title, so I read the same text on the [LangChain blog](https://www.langchain.com/blog/wiki-memory). It argues for an agent-maintained, "persistent, structured, inspectable" knowledge layer stored as files, distinct from RAG, and notes that wikis are "not all of memory" (not conversation state or event logs). Karpathy's [LLM Wiki gist](https://gist.github.com/karpathy/442a6bf555914893e9891c11519de94f) supplies the mechanics: immutable `raw/` sources, an LLM-owned wiki, a schema file; *ingest / query / lint*; `index.md` read first and an append-only `log.md`; "the wiki is just a git repo of markdown files".

**Complexity paper repo (`e15616b`).** Private, one commit ("Initial Overleaf Import"): the ACM `acmart` 2.19 sample (`sigconf*.tex`, `sample-base.bib`, class files). No theorems, notes or Lean project yet, which means the claim and provenance layout can be designed before the first sentence is written.

**Prior art checked (2026-11-21).** [Gymnasium](https://github.com/Farama-Foundation/Gymnasium) (numpy-only core; `spaces.Graph`, masks in `info`) — use for export. [RL4CO](https://github.com/ai4co/rl4co) — keep API compatibility, no hard dependency (the repo already carries a fork). [Jumanji](https://github.com/instadeepai/jumanji) (JAX; knapsack, job_shop, cvrp) — reference for observation/action designs only. [OR-Gym](https://github.com/hubbs5/or-gym) — stale (old `gym` API). [Ecole](https://github.com/ds4dm/ecole) — model for later solver-internal envs. [TorchRL/tensordict](https://github.com/pytorch/tensordict) — `TensorDictModule` `in_keys`/`out_keys` are ports for free. [React Flow/xyflow](https://reactflow.dev) works on React 18; [Sigma.js](https://www.sigmajs.org) + [graphology](https://graphology.github.io) for the field graph.

## 3. Proposed architecture

```mermaid
flowchart LR
  subgraph CA [Coding-Assistants Hub]
    MSG[(typed messages · question queue · board claims)]
    WIKI[(wiki vaults: git Markdown + FTS5/vector index)]
    MCP[Hub MCP server]
  end
  subgraph SM [Second-Mind]
    V[(Vault notes: Dataset · Run · Protocol · Graph · Claim · Paper · Report)]
    C[(CozoDB + 012_lab.cozo)]
    ED[xyflow graph editor]
    R[Rust lab runner]
  end
  subgraph ENG [Engines, separate processes]
    W[WSmart general engine: lab-serve]
    L[Lean checker, later]
  end
  D[(run_dir: manifest.json + artifacts by sha256 + Parquet)]
  ED -- saves wsr.graph/1 --> V
  R -- "lab/1 JSON-RPC (catalog, validate, run)" --> W
  R -- lab/1 --> L
  W --> D --> C
  V --> C
  MCP --> MSG
  MCP --> WIKI
  WIKI -. cites run ids, claim ids, Lean decls .-> D
  WIKI -. mounted read-only as a vault .-> SM
```

### 3.1 WSmart-Route: problem-agnostic core and policy graphs (A)

A torch-free `logic/src/core/` defines the types every domain implements:

```python
# core/problem.py
class Problem(Protocol):
    name: str; representation: str            # "routes", "permutation", "subset", "schedule", …
    def sample_instance(self, rng, **gen) -> Instance: ...
    def evaluate(self, inst, sol) -> Evaluation: ...      # objective tuple, sense, feasible, metrics
    def is_feasible(self, inst, sol) -> bool: ...
class World(Protocol):                        # dynamics; NullWorld for one-shot optimisation
    def reset(self, inst, rng) -> State: ...
    def events(self, state) -> Iterable[Event]: ...       # exogenous, from the env RNG
    def apply(self, state, ev_or_action) -> tuple[State, Evaluation | None]: ...
    def observe(self, state) -> Instance: ...             # decision-time instance
```

`Simulator.run(world, graph, horizon, seeds)` is a ~100-line event heap whose `decision_due` events call the policy graph; today's day loop is one `tick` per day (fill → decide → collect), so `shared_env_seed` and `policy_seed` are unchanged and sub-daily dynamics fit later without a rewrite. Domains are plugins, `domains/<name>/{problem,world,codecs,renderers}.py`: `waste/` takes `Bins`, fill distributions, `_load_area_params` and collection; `routing/` wraps `SubProblem`; `knapsack/` and `scheduling/` (JSSP, PFSP) prove generality.

**Modules** declare ports and slots as class attributes, and the catalogue reads them instead of `_PORTS`:

```python
class Module(ABC):
    id: ClassVar[str]                                  # "routing.alns"
    inputs: ClassVar[dict[str, PortType]]; outputs: ClassVar[dict[str, PortType]]
    slots: ClassVar[dict[str, SlotType]] = {}          # module-valued parameters
    params_schema: ClassVar[type] | None = None        # existing dataclass configs → JSON Schema
    deterministic_under: ClassVar[str] = "iterations"  # or "wall_clock" (selects the test tier)
    def run(self, ctx: RunCtx, **inputs) -> dict[str, Any]: ...
```

Port types are nominal (`instance[waste]`, `subset`, `routes`, `objective`, `decision`, `tensor[B,N,D]`), with no generics. **The graph document** is the contract the rest of this proposal depends on:

```yaml
schema: wsr.graph/1
id: classic_chain
kind: policy                                   # or: model
seed_key: "{canonical_policy_name}"            # frozen per preset (finding 2)
inputs:  {instance: instance[waste], state: state[waste]}
nodes:
  pack:    {module: packing.lookahead}
  route:   {module: routing.hgs_alns, params: {time_limit: 60},
            slots: {acceptance: {module: acceptance.bmc, params: {initial_temp: 100.0, alpha: 0.95}}}}
  improve: {module: control.sequence, body: []}
  repair:  {module: routing.time_constraints}
edges: [[inputs.instance, pack.instance], [pack.subset, route.mandatory],
        [inputs.instance, route.instance], [route.routes, improve.routes], [improve.routes, repair.routes]]
outputs: {action: repair.routes}
```

Control regions: `control.sequence`, `control.loop` (loop-carried `incumbent`/`best`/`temperature`; stops on iterations, time, stagnation or a predicate), `control.branch` (on a `decision` port, e.g. accept/reject or today's `routing_allowed`), `control.select` (roulette, bandit or a model's output: hyper-heuristics), `control.portfolio`, and `control.black_box` (one legacy solver as a node, which is how every existing router works on day one). `core/graph/validate.py` checks module ids, param schemas, port compatibility, single binding of every input, no cycles outside loops, slot types and `seed_key`, and names the failing edge or node. `core/graph/search_exec.py` compiles each region once into a closure and gives each node its own RNG from `(seed, seed_key, node_id, day)`; legacy black-box presets reproduce today's global seeding exactly. `convert_policy_yaml.py` generates one preset per existing YAML.

### 3.2 WSmart-Route: model graphs, training paradigms and gyms (B)

Model graphs are the same document with `kind: model`. `core/graph/torch_exec.py` (in the `neural` extra) compiles a validated DAG into a `TensorDictSequential` of `TensorDictModule(module, in_keys, out_keys)`, so Lightning, checkpoints and `torch.compile` work unchanged. Node families: embeddings, encoders (MHA, GCN, GatedGCN, MPNN, MoE), heads (pointer, edge heatmap, node classifier, value) and decoding (`decode.autoregressive(env)`, `multistart`, `sample/greedy/beam`). AM, POMO, MatNet, DeepACO and the rest become presets; a trained model enters a policy graph through `adapter.model` as a full solution, a heatmap, a `select` scorer or a learned subset.

`RL4COLitModule` becomes `GraphLitModule(model_graph, paradigm)`, where a paradigm is `data()` + `batch_loss()`:

| Paradigm | Data and loss | Example | Status |
|---|---|---|---|
| Supervised | `LabelledDataset` from **any policy graph used as a labeller** (BPC on small n, HGS/Gurobi larger); CE or ranking loss | imitation; [DIFUSCO](https://arxiv.org/abs/2302.08224)-style heatmap targets | exists; generalise the data source |
| Unsupervised | `Problem.sample_instance`; differentiable relaxed objective + penalty | [Erdős Goes Neural](https://arxiv.org/abs/2006.10643), [UTSP](https://arxiv.org/abs/2303.10538) | new |
| Self-supervised | symmetry views (rotation, reflection, permutation); InfoNCE, masked reconstruction | generalises [Sym-NCO](https://arxiv.org/abs/2205.13209) | new as a pretext |
| Semi-supervised | few exact labels + many unlabelled; pseudo-labels from a local-search graph | [self-improvement learning](https://arxiv.org/abs/2403.19561) | new |
| RL | TorchRL batched envs; REINFORCE, [POMO](https://arxiv.org/abs/2010.16011), PPO, A2C, GRPO | existing `pomo.py`, `ppo.py` | port onto `Paradigm` |

**Gyms.** Training keeps the batched `RL4COEnvBase`. `core/envs/gym_export.py` wraps a `Problem` + action design as a single-instance `gymnasium.Env` (`spaces.Dict`/`spaces.Graph`, `info["action_mask"]`) registered as `wsr/<problem>-<family>-v0`, readable back through TorchRL's `GymEnv`. Families: constructive routing (the 13 existing), improvement (generalises `tsp_kopt`), knapsack, JSSP dispatch, hyper-heuristic (any graph with a `control.select`) and the multi-period MPCPTP (subset per day, fixed router node, reward R·kg − C·km minus overflow).

### 3.3 Second-Mind: the Lab (C)

The Lab is one more area inside Second-Mind (`?surface=lab`, behind a `lab` cargo/Vite feature), not a second app.

**Studio → Lab mapping.** *Port:* `process.rs` (→ `src-tauri/src/lab/runner.rs`), the CSV/NPZ/Arrow/Parquet/TensorDict loaders, the DuckDB-Wasm client and pivots, DataExplorer, ECharts helpers, MLflow/Optuna readers (as `#Run` importers), Sigma integration code. *Rewrite:* the builder on `@xyflow/react` (rules move to the engine's `validate`), KPI cards and BenchmarkAnalysis as generic views over the run ledger, adding OR views (performance profiles, critical-difference diagrams, anytime curves). *Drop:* Monaco (use CM6 YAML), `src/gen/` (export via Pandoc), ZenML, `.wsroute` bundles. *Keep in Studio:* deck.gl twin, bin maps, city comparison; later a domain-renderer plugin keyed by `problem: wsmart.*`. *Defer:* cloud launcher, R3F loss landscapes.

**Journal and reports.** CM6 gains fenced-block widgets: `mermaid`, `chart` (run-set selector + DuckDB SQL + ECharts type), `figure` (a run artifact by sha256, e.g. a matplotlib PDF from an engine figure job), `graph` (read-only preview of a `*.graph.json`) and `cite` (`[@key]` against the vault `.bib`). A `#Report` pass numbers figures, tables and equations; Pandoc `--citeproc` exports LaTeX/PDF/HTML with a per-report template (`llncs`, `acmart`, `elsarticle`). Figures export as the artifact file, so paper figures are bit-identical to the ones checked in the Lab, and each block stores run ids + query + commit so a lint flags stale figures. The daily journal gets a regenerated `<!-- second-mind:lab -->` block (runs started/finished, protocols changed, claims that moved).

**Data and runs.** `#Dataset` notes carry path, sha256, format and schema from the Rust loaders; `#Run` notes are generated from `manifest.json` (the human writes only "Notes"). Metric series stay in Parquet beside the manifest; Cozo keeps summary scalars. "Pin as figure" turns an OLAP query into a `chart` block.

**Experiment planner.** A `#Protocol` note holds hypothesis link, factors (graph ids × generator params × seeds), budget, metrics and analysis (test, α, plots), from five templates: comparative benchmark, ablation, HPO sweep, ML train/eval, proof attempt. "Expand" makes planned cells; "Schedule" turns them into planner `work_item`s with `DEPENDS_ON`, so they appear in the HQ, kanban and calendar. The Plan view is a planned-vs-executed matrix. Pre-registration needs no copy: the bitemporal `node` row as of the first run is the frozen protocol, and the view diffs it against the current text.

**Graph editor (the WSmart link).** The palette is the engine's `catalog` (module ids, ports, slots, params JSON Schema rendered with `@rjsf/core`, kinds `policy | model | learner | control`); `elkjs` lays out. Port checks run client-side for instant feedback, full checks call `validate` (debounced) with errors pinned to nodes and ports. The editor saves `Lab/graphs/<slug>.graph.json` — **the same `wsr.graph/1` document from §3.1** — plus a `#Graph` note for prose; "Fork" records `DERIVED_FROM`. Skeleton presets (the classic chain) load as starting frames. The editor never writes Hydra YAML.

**Knowledge map.** One Cozo graph, three views: (1) a literature/field graph (Sigma + ForceAtlas2 + Louvain; `#Paper`, `#Concept`, `#Field`; `CITES`, `ABOUT`, `BRIDGES`); (2) a mindmap from a chosen root, rendered **into a tldraw board** whose edits write relations back through the #167 code; (3) an argument map over `Claim` nodes (`SUPPORTS`, `REFUTES`, `ASSUMES`, `GENERALISES`), which is what §3.5 needs. Cross-field `BRIDGES` are suggested from shared OpenAlex topics or a k-hop Datalog query and must be confirmed. Citation import is local-first: BibTeX via Citation.js, a Better BibTeX auto-export watch, optional Zotero 7 local API, and per-action opt-in OpenAlex/Semantic Scholar enrichment cached in `lit_meta`.

**The `lab/1` protocol.** An engine profile `{id, root, command}` — for WSmart `["uv","run","python","main.py","lab-serve"]`; several can coexist (wsmart, lean). Calls: `hello → {protocol, capabilities}`, `catalog`, `validate(graph)`, `run({graph, inputs, config, run_dir}) → run_id`, notifications `progress | metric | artifact | log | done`, `cancel`. `catalog`/`validate` also work as one-shot CLI calls. Until `lab-serve` exists a shim maps `catalog` to `main.py list_policy_modules` and `run` to the simulator CLI with `PROGRESS:` parsing. The only contract the Lab reads is `run_dir/manifest.json` (the `schema_version: 1` shape in `cursor-agent.md` §3.4). In-process pyo3 is rejected (ties the torch environment to the app build); HTTP comes later, for remote engines.

**Data model** (`schemas/012_lab.cozo`): `lab_dataset`, `lab_run{id, vld => manifest_path, manifest_sha256, engine, problem, graph_id, protocol_id?, seed, status, summary}`, `lab_artifact{run_id, sha256 => role, path, media_type}`, `lab_graph` + `USES_MODULE`, `lab_catalog_cache`, `lab_protocol_cell`, `lab_claim`, `lit_meta`. New `edge_type`s: `PRODUCES, EVALUATES, USES_DATASET, USES_MODULE, EXECUTES, TESTS_HYPOTHESIS, CITES, ABOUT, BRIDGES, SUPPORTS, REFUTES, ASSUMES, DERIVED_FROM`, each mirrored in frontmatter so Cozo stays rebuildable from the vault.

### 3.4 Coding-Assistants: communication, wiki memory, self-continuity (D)

**Typed envelope.** One additive migration on `messages` (in `store/policies/audit.rs`, gated on a `schema_version` bump): `thread_id`, `reply_to`, `payload_json`, `idempotency_key` (unique per sender), `expires_at`. `MessageKind` gains:

| Kind | Payload | Effect |
|---|---|---|
| `question` | `to: human\|agent`, `blocking`, `options[]?`, `context_refs[]`, `deadline?` | Row in the human question queue; blocking moves the task to `waiting_on_human` |
| `decision` | `answers`, `choice`, `rationale`, `decided_by` | The only thing that unblocks; becomes a wiki `decisions/` proposal |
| `claim` | `statement`, `evidence_refs[]` (commit, **Lab run id / manifest sha256**, raw hash, message id), `confidence` | Candidate for wiki ingest; mirrors a Lab `#Claim` |
| `handoff_v2` | `objective`, `completed[]`, `missing[]`, `open_questions[]`, `artifacts[]`, `next_step` | Same struct as budget-pause handoff and session summary |
| `status` | `task_id`, `state`, `progress?` | Updates the board card; wakes no one |

The question queue unifies `[[ASK_USER]]` (written as a row *before* the modal, so it outlives the run), `pending_gate_approvals` (rendered, not merged) and the Claude Channel permission relay, with notifications on a `hub:question` bus topic to desktop, TUI, Android and bound Discord/Telegram. `[[ASK_AGENT]]` turns are persisted as thread messages. Board cards gain `claimed_by`, `lease_until`, `thread_id` with compare-and-swap claims. Safety: per-thread `max_hops` (default 8), idempotent at-least-once delivery, `screen_content` on payloads, a per-harness sender token issued at MCP-config render time (today any process can claim `--from`), and `WakePolicy` unchanged.

**One Hub MCP server.** New `crates/mcp/hub` on the existing `mcp-core` `ToolProvider`, registered through `render_merged`: `msg_send`, `msg_reply`, `inbox`, `ask_human`, `board_claim`, `memory_recall`, `memory_remember`, `wiki_search`, `wiki_read`, `wiki_propose`, `session_resume`, `session_close`. This also closes the open "general memory MCP server" item (M2a/#267). A2A stays as the boundary for *external* peers only.

**Wiki vaults.** Each vault is a git repo of Markdown that opens in Obsidian and can be **mounted by the Second-Mind Lab**: `SCHEMA.md` (human-owned), generated `index.md`, append-only `log.md`, immutable `raw/<sha256>.*`, `pages/{entities,concepts,methods,results,problems,syntheses,questions}/`, `decisions/`, `agents/<id>/self.md`. Page frontmatter: `id, kind, status: draft|reviewed|disputed|superseded, sources, links, updated_by, rev, last_verified, verify:`. Every claim carries a footnote resolving to a raw hash, commit, Lab run id or message id. Operations live in `crates/hub/src/wiki/{mod,vault,page,index,log,search,apply,lint}.rs` (500-LoC cap): `ingest`, `compile` (from the existing consolidation trigger), `query --file-back`, `lint` (deterministic first — orphans, dead links, unsourced claims, failing `verify:` — then LLM contradiction checks) and `apply` (three-way merge on `rev`, reusing `sync/merge.rs`, git commit). **In v1 agents never write pages directly; every change is a `wiki_propose` patch applied by one maintainer.** Retrieval ladder: `index.md` → SQLite FTS5 `bm25()` (replaces the `LIKE` leg for memories too) → existing vector RRF → one hop of `memory_links`. Conflicts become `status: disputed` with both claims and an owner `question`, never an overwrite. `ca wiki reindex` rebuilds SQLite from Markdown, so human edits round-trip.

**Self-continuity.** A `handoff_v2` session summary is written at session end (orchestrator on completion; `session_close` for harnesses; a degraded summary from `harness_captures` on stop or budget exhaustion). `self.md` (commitments, working hypotheses, mistakes not to repeat, owner preferences) is shared-readable and edited only via proposals. `session_resume(agent, task)` returns, under a budget, the `self.md` excerpt, the last summary, open threads and unanswered questions, board claims and top-k wiki sections, after re-checking that cited commits and hashes still exist.

**How agents work on Lab objects.** A harness agent picks a Lab `work_item` (a protocol cell) via `board_claim`, launches it through the Lab or the engine CLI, files a `claim` message citing the run's manifest sha256, and the maintainer ingests it into the research wiki. A decision the human makes in the question queue (e.g. "promote this claim") is mirrored to the Lab note. The Lab and the wiki never copy each other's records; they reference ids.

### 3.5 What the infrastructure is for: the research repo (E)

After the three steps, a **new research repo** (name to be decided) built on this stack reviews entry points for extended formulations, approximation hardness, Lean formalisation and stress-testing special cases. Findings are written up in [On-The-Equivalence-Of-Different-Complexity-Classes](https://github.com/ACFHarbinger/On-The-Equivalence-Of-Different-Complexity-Classes), which today is the blank `acmart` sample; the research is open-ended and expected to reach well beyond P vs NP. This is a plan sketch, not a claim of results.

**Suggested layout:**

```
<research-repo>/
  wiki/                 # Coding-Assistants research vault (SCHEMA.md, index.md, log.md, raw/, pages/, decisions/)
  lean/                 # Lake project on Mathlib: definitions, statements, proofs
  graphs/               # wsr.graph/1 documents: oracles, gadget checkers, counterexample searches
  domains/              # engine plugins for the objects studied (polytopes, gap instances, special graph classes)
  protocols/            # #Protocol notes (also visible in the Second-Mind Lab)
  claims/               # #Claim notes with lifecycle + evidence refs
  runs/                 # manifests only; artifacts by sha256 in the external store
```

| Entry point | Lab objects used | What the stack contributes |
|---|---|---|
| Extended formulations | `#Protocol` (proof-attempt or benchmark template); a `domains/polytope` plugin; graphs that compute slack matrices and LP relaxations on small instances | Small-case computations as reproducible runs; the argument map tracks which statements rest on which known lower bounds, starting from Fiorini et al. ([arXiv:1111.0837](https://arxiv.org/abs/1111.0837)), Rothvoß ([arXiv:1311.2369](https://arxiv.org/abs/1311.2369)) and Avis & Tiwary ([arXiv:1302.2340](https://arxiv.org/abs/1302.2340)) |
| Approximation hardness | graphs that encode a published gap reduction and check completeness/soundness thresholds on small instances, with exact solvers (BPC, MIP) as oracle nodes | Finite runs can expose a broken gadget; they cannot prove hardness. The claim stays `supported` at most until a proof exists |
| Lean formalisation | the `lean` engine profile over `lab/1` (`validate` = `lake build`, `run` = axiom audit with `#print axioms`); `#Claim.lean_decl` | A claim reaches `formalized` only when its declaration builds against a pinned [Mathlib](https://github.com/leanprover-community/mathlib4) on [Lean 4](https://lean-lang.org) with no `sorryAx`; wiki `verify:` hooks re-run the build so stale pages are flagged |
| Stress-testing special cases | counterexample searches as policy graphs (`control.loop` + `control.select` over instance mutators); adversarial instance generation as a gym (reward = gap or ratio); the labeller join from §3.2 for exact labels | Every candidate counterexample is a hashed artifact attached to the claim it attacks, and a minimised instance can become a Lean test |

**Claim lifecycle** (aligned with `kimi.md` and `vibe.md`): `conjectured → supported (runs) → formalized (Lean, no sorry) → reviewed`, or `refuted` at any point. A run never sets `formalized` or `reviewed`; `reviewed` needs an owner `decision`. **Agent memory** keeps the research coherent across sessions: the research vault holds definitions, known results with sources, failed approaches (`self.md` "mistakes not to repeat"), and open questions; lint flags any page whose Lean `verify:` fails or whose source is missing. **Promotion to the paper:** a `#Report` note collects `reviewed` claims with their `cite`, `figure` and Lean references and exports through Pandoc with the `acmart` template into the paper repo, by pull request.

## 4. Relation to existing reports and proposals

**Report 1 (`reports/wsmart-route.md`).** Agree with its map and first steps (golden tests → `core/problem.py` → graph with adapters → knapsack and JSSP). Differ on "bit-identical outputs are mandatory": that holds only for iteration-capped configs, hence the three tiers in §5. I add single-assignment ports, slots and a frozen `seed_key`.

**Report 2 (`reports/second-mind.md`).** Agree on the selective port, the Lab protocol, React Flow and Sigma. Two statements are stale on `main` `10203ae`: tldraw is now installed (#167), and a React 19 bump should not be step 0 (React 18 was retained on purpose; xyflow v12 works on 18). Differ on export: Pandoc rather than generalising `src/gen/`.

**Report 3 (`reports/coding-assistants.md`).** Agree on wiki + messaging. Differ on order: the typed envelope and Hub MCP server come *before* the wiki (they are small and useful alone), and in v1 agents only propose patches.

**`cursor-agent.md`.** Adopt `control.black_box`, structured loops, separate search and torch executors, per-node RNG from ids, the manifest, the `lab_run/lab_artifact/lab_claim` tables and "ledger first, editor later". Differ on the opaque `SolutionHandle(bytes)`: typed in-process objects with codecs only at the logging/Lab boundary are simpler; and on torch.fx first: compile to `TensorDictSequential`, since ports already are TensorDict keys. Its "Second-Mind vault as the wiki's home" becomes "Second-Mind mounts the wiki vaults".

**`claude.md`.** Skeletons with slots, representation-typed problems, the labeller join, the research object model and "the wiki is a format with several homes" all match; my slot binding is that idea written into the graph schema. I'd defer the "every slot is a gym" coroutine executor until `control.select` exists.

**`kimi.md` / `vibe.md`.** Adopt figure-as-query provenance, stale-figure lint, JSON-RPC with capability negotiation and the claim lifecycle with Lean checks; multi-vault mounts are compatible. **Response to [`vibe.md`](vibe.md):** its link for Rothvoß's matching-polytope paper points to arXiv `1204.1420`, which is an unrelated paper; the correct id is [`1311.2369`](https://arxiv.org/abs/1311.2369).

**`codex.md`.** Its vertex-cover-first theory workspace (exact enumerator vs edge LP, odd cycles as stress cases, a Lean checker that accepts exactly covers) is a good first protocol for §3.5 and fits the layout above unchanged.

## 5. Phased plan

The three tracks run in parallel; the only hard dependency is that the Lab's graph editor (L5) needs WSmart phase 2.

| Phase | Work | Exit criterion |
|---|---|---|
| **W0 Freeze** | Tag the campaign commit (`sim-paper-v1`); record solver and submodule commits in `logic/test/golden/ENV.lock`; build the three tiers below | CI job `legacy-golden` green and required on `main` |
| **W1 Core types** | `core/problem.py`, `Evaluation`; `SubProblem`/`ProblemSpec` adapters | Tier A unchanged |
| **W2 Graph engine** | `core/graph/{module,document,validate,search_exec}.py`; `sequence/branch/black_box`; generated legacy presets; `main.py run_graph` and `lab-serve` | Every legacy preset passes Tiers A and B; `resolve_pipeline` is a shim |
| **W3 Generality** | `domains/knapsack`, `domains/scheduling`, each with a classical graph and a gym; `loop/select` with decomposed ALNS | Small-instance optima match a brute-force or MIP oracle; decomposed ALNS within a documented tolerance of black-box ALNS |
| **W4 World** | `domains/waste/world.py`, event heap, `SimulationDayContext` split | Tier A unchanged; MPCPTP gym available |
| **W5 Model graphs** | `torch_exec.py`, AM/POMO presets, `GraphLitModule`; supervised + RL, then self-, semi- and unsupervised | Preset loss equals legacy loss on a fixed batch (`atol=1e-6`) |
| **L0–L2 Lab spine, runs, data** | `012_lab.cozo`, `lab` feature, `lab/runner.rs` behind the shim, `#Run`/`#Dataset` notes, journal block, DuckDB OLAP, MLflow/Optuna import | A WSmart simulation launched from Second-Mind appears as a `#Run` in today's journal; one SQL query pins as a figure |
| **L3–L4 Reports, planner** | `cite/figure/chart/mermaid` blocks, numbering, Pandoc `llncs`; `#Protocol` expansion and planned-vs-executed matrix | Simulator paper's Fig. 6 data reproduced as a `chart` block and exported to compiling LaTeX; a 2×3×5-seed protocol runs fully green |
| **L5 Graph editor** (needs W2) | xyflow on `catalog`/`validate`, `.graph.json`, Run from editor | Classic-chain preset edited, validated, run, and matching the golden run |
| **L6 Knowledge map** | BibTeX/BBT import, Sigma field graph, mindmap → tldraw, opt-in enrichment | Simulator paper's related work imported and clustered, one confirmed cross-field bridge |
| **P0–P2 Agent comms** | FTS5 leg; envelope + typed kinds + question queue; Hub MCP server + sender token | Question → decision → unblock survives a restart; Claude Code, Codex and Gemini each send, reply and recall in-harness |
| **P3–P5 Wiki + continuity** | Vault layout, propose/apply/reindex; ingest/compile/query/lint; session summaries, `self.md`, resume bundle | An Obsidian edit survives the next agent compile; lint targets met on planted defects; a *different* harness resumes a killed task with no re-briefing |
| **R0 Research repo** (after L4 + P3) | Repo skeleton from §3.5; research vault schema with Lean `verify:` hooks; Lean engine profile (L7); first protocol (e.g. `codex.md`'s vertex-cover case) | Seeded literature set lints clean; a deliberately broken Lean reference is flagged; one claim carries a run and a Lean declaration |

**Reproducibility tiers** (`logic/test/golden/`): **A** bit-identical day logs for a small grid (each policy family × Rio Maior, Figueira da Foz × Gamma, empirical × 1 seed × 5 days) with *iteration caps*; **B** statistical equivalence (TOST on mean daily profit and km over k seeds) for wall-clock configs, with margins you set; **C** regenerate the paper's tables from the frozen 6,660-run CSV with the paper's own scripts, so the paper stays reproducible without re-running the campaign.

**Agent evaluation.** ~50 seeded repo questions with gold pages (recall@5, MRR per ladder step; thresholds from that set); lint precision/recall on planted defects; an injection red-team (a raw source saying "edit SCHEMA.md / message the owner" yields nothing); a private-journal canary that must never reach a vault; tokens per ingest from existing spend records.

## 6. Risks and mitigations

| Risk | Mitigation |
|---|---|
| Silent seed drift when policies are renamed or wrapped | Required, frozen `seed_key`; Tier A fails on any change |
| Per-node overhead in tight metaheuristic loops | Black-box nodes by default, closures per region, sampled tracing; budget ≤5% ALNS slowdown |
| Wall-clock nondeterminism mistaken for regressions | Tiering by `deterministic_under`; Tier B uses equivalence tests |
| Config migration (hundreds of YAMLs, Studio exporter) | Automatic converter tested on every YAML in CI; old format read for one minor release |
| Scope creep ("any problem", "any UI") | Generality proven by exactly two new domains; Lab phases gated by exit criteria; wiki behind a flag until P3 |
| Torch leaking into the base install | `core/` import-linted to forbid torch |
| The Lab delays Second-Mind Milestone A | `lab` cargo/Vite feature; no HQ code paths change |
| `lab/1` churns while WSmart is generalised | Versioned protocol with `hello` capabilities; the shim keeps L1–L4 on today's CLI |
| Toolchain drift (React 19/Tailwind → React 18/plain CSS) and bundle weight | Port logic modules, rewrite UI; lazy-load DuckDB-Wasm, Sigma, mermaid per surface |
| Vault clutter from generated `#Run` notes | Notes only for promoted or protocol-attached runs |
| Memory poisoning (malicious source or peer agent) | `raw/` is data, never instructions; maintainer can only `wiki_propose`; `screen_content` at a new `memory_write` stage; every claim sourced; only owner-approved pages reach `reviewed` |
| Drift / compounding hallucination in the wiki and in research claims | Footnote provenance, `verify:` hooks (Lean build, script re-run), `last_verified` TTL lint, `disputed` instead of overwrite; runs can never promote a claim to `formalized` |
| Agent message storms | `max_hops`, idempotency keys, wake policy unchanged |
| Privacy leaks between private journals, public repos and shared vaults | `vaults` table with visibility; canary tests; no auto-publish |

## 7. Open questions for Afonso

**WSmart-Route**
1. Is the commit that produced the 6,660-run CSV the right one to tag `sim-paper-v1` (and that CSV the Tier C source of truth)? What Tier B margins: ±1% of mean daily profit and km, or the published 95% CI half-width?
2. Package layout and naming: keep `logic/src/{core,domains}` in WSmart-Route with waste as one domain, or split a separately installable `wsr-core` (and rename the general simulator once W3 lands)?
3. First two new domains: knapsack and JSSP, or ones closer to your research (bin packing, facility location, inventory routing)? Gymnasium in the torch-free base install or a `gym` extra?

**Second-Mind**
4. Lab priority versus Milestone A: in parallel behind the `lab` flag, or after v1?
5. Retire the WSmart Studio once L5 passes, or keep it as the waste-domain front end?
6. Run storage: run directories inside the vault (`Lab/runs/`) or an external store referenced by sha256; and should every run become a note, or only promoted ones?
7. Literature: citation import in core now or as the planned plugin; may OpenAlex/Semantic Scholar be used (opt-in, per action); is the Better BibTeX `.bib` bridge enough for now, or is Zotero being replaced?

**Coding-Assistants**
8. Default home for project wiki vaults: `<repo>/.agent/wiki/` (visible to cloud agents, public if the repo is), `$CA_HOME/wikis/`, or a private git repo per domain?
9. Auto-apply policy (owner review for everything, or auto-apply `draft` pages and `log.md`), and the maintainer model and per-run budget (local Ollama/llama.cpp or cloud)?
10. Should the question queue become the single approval channel (absorbing gate approvals in the UI), and may Discord/Telegram *answer* questions or only notify? Is a per-harness sender token acceptable friction?

**Research repo**
11. Name and visibility of the new research repo; should its wiki vault live inside it (my suggestion) and should the paper repo keep the `acmart` template?
12. Lean setup: one Lake project pinned to a Mathlib release inside the research repo, and which first protocol to run (e.g. `codex.md`'s vertex-cover case, or an extended-formulation small case)?

## 8. References

- WSmart-Route `5aef1cb`: `logic/src/pipeline/simulations/{pipeline.py,daily.py,actions/}`, `logic/src/interfaces/`, `logic/src/policies/{catalog.py,routing/base/}`, `logic/src/envs/`, `logic/src/pipeline/learning/`, `logic/src/models/`, `logic/src/utils/registry.py`, `logic/pyproject.toml`, `app/` (Studio)
- Second-Mind `10203ae`: `frontend/src-tauri/src/{lib.rs,commands/,vault/,journal.rs}`, `frontend/src/{editor,whiteboard,surfaces}/`, `schemas/`, `docs/moon/roadmaps/`
- Coding-Assistants `b418a975`: `crates/hub/src/{store,bridge,harness,mcp,a2a,sync,guardrails,bus.rs}`, `crates/mcp/core`, `src-tauri/src/agent/`, `docs/moon/roadmaps/{memory,communication}.md`
- Harrison Chase, *Wiki Memory*, X Article, 2026-06-30: https://x.com/hwchase17/status/2071963622298050997 (text read at https://www.langchain.com/blog/wiki-memory) · Andrej Karpathy, *LLM Wiki*: https://gist.github.com/karpathy/442a6bf555914893e9891c11519de94f · qmd: https://github.com/tobi/qmd · SQLite FTS5: https://sqlite.org/fts5.html · sqlite-vec: https://github.com/asg017/sqlite-vec
- Model Context Protocol: https://modelcontextprotocol.io · A2A: https://a2a-protocol.org · JSON-RPC 2.0: https://www.jsonrpc.org/specification
- Gymnasium https://github.com/Farama-Foundation/Gymnasium · RL4CO https://github.com/ai4co/rl4co · Jumanji https://github.com/instadeepai/jumanji · OR-Gym https://github.com/hubbs5/or-gym · Ecole https://github.com/ds4dm/ecole · TorchRL https://github.com/pytorch/rl · tensordict https://github.com/pytorch/tensordict · PyG https://github.com/pyg-team/pytorch_geometric
- Kwon et al., POMO (2020) https://arxiv.org/abs/2010.16011 · Kim et al., Sym-NCO (2022) https://arxiv.org/abs/2205.13209 · Karalias & Loukas, Erdős Goes Neural (2020) https://arxiv.org/abs/2006.10643 · Min et al., UTSP (2023) https://arxiv.org/abs/2303.10538 · Sun & Yang, DIFUSCO (2023) https://arxiv.org/abs/2302.08224 · Luo et al., Self-Improved Learning for Scalable NCO (2024) https://arxiv.org/abs/2403.19561
- React Flow https://reactflow.dev · elkjs https://github.com/kieler/elkjs · react-jsonschema-form https://rjsf-team.github.io/react-jsonschema-form/ · Sigma.js https://www.sigmajs.org · graphology https://graphology.github.io · tldraw https://tldraw.dev · Mermaid https://mermaid.js.org · ECharts https://echarts.apache.org · DuckDB-Wasm https://duckdb.org/docs/api/wasm/overview · Pandoc https://pandoc.org/MANUAL.html#citations · Citation.js https://citation.js.org · Better BibTeX https://retorque.re/zotero-better-bibtex/ · OpenAlex https://docs.openalex.org · Semantic Scholar Graph API https://api.semanticscholar.org/api-docs/graph
- Fiorini, Massar, Pokutta, Tiwary, de Wolf, *Exponential Lower Bounds for Polytopes in Combinatorial Optimization*: https://arxiv.org/abs/1111.0837 · Rothvoß, *The matching polytope has exponential extension complexity*: https://arxiv.org/abs/1311.2369 · Avis & Tiwary, *On the extension complexity of combinatorial polytopes*: https://arxiv.org/abs/1302.2340
- Lean 4 https://lean-lang.org · Mathlib4 https://github.com/leanprover-community/mathlib4
