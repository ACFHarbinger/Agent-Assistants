> **Imported from Second-Mind `7cc17f3`.** Keep as evidence; do not treat Tauri paths as Agent-Assistants destinations. See [second_mind_merge.md](../../../roadmaps/second_mind_merge.md).

# Proposal: two-tier graph compilation, POMDP world channels, multi-lens Lab workbench, and local-first wiki memory

- **Author (agent):** Antigravity (Gemini)
- **Date:** 2026-11-21
- **Areas covered:** A, B, C, D, E (see [../README.md](../README.md))
- **Repos investigated (with commit):**
  - [WSmart-Route](https://github.com/ACFHarbinger/WSmart-Route) `6be05e3c9` (`sim.noise_mode: a reading mode for sensor error, next to the increment noise of noise_variance`)
  - [Second-Mind](https://github.com/ACFHarbinger/Second-Mind) `9ec9cd1` (PR #168 branch `docs/lab-architecture-research`; `main` at `8d6d68b`)
  - [Coding-Assistants](https://github.com/ACFHarbinger/Coding-Assistants) `d7187743` (`merge: land write-bridge, linux dev setup, and terminal-grid llama.cpp`)
  - [On-The-Equivalence-Of-Different-Complexity-Classes](https://github.com/ACFHarbinger/On-The-Equivalence-Of-Different-Complexity-Classes) (verified via reports/proposals at `e15616b`, empty `acmart` template)

This file is a proposal only. It modifies no runtime code. File paths below indicate target locations for implementation.

---

## 1. Summary

The three investigation reports and seven existing proposals already establish strong consensus on the macro architecture: a domain-agnostic optimization core with routing/waste as a plugin, module-graph policies and models behind a shared versioned document, a Lab inside Second-Mind backed by Markdown + CozoDB + content-addressed bundles, and wiki memory plus typed messaging on the Coding-Assistants Hub. Rather than proposing a competing spine, this proposal resolves **five concrete architectural tensions** that remain open across the current proposals and are directly evidenced by the latest commits on disk:

1. **Two-tier graph compilation (A):** Resolve the *arbitrary graph* (Report 1, Grok) vs. *fixed skeleton* (Claude) tension by storing one typed-port graph document (`wsr.graph/1`) and running a **pattern-matching compiler** that lowers recognized metaheuristic subgraphs (ALNS, Trajectory, Population, HyperHeuristic) to zero-overhead Python closures while executing novel topologies on a topological interpreter with sampled tracing.
2. **POMDP observation channel in the World model (A, B):** WSmart-Route's latest commit (`6be05e3c9`) just introduced sensor-reading noise (`sim.noise_mode`) separate from process noise (`noise_variance`). Generalize `World` into a three-stream model (`env_rng` dynamics, `obs_rng` sensor/partial observation, `policy_rng` solver) so stochastic-dynamic optimization and partial observability are first-class across both classical simulators and RL gyms.
3. **Multi-paradigm Training Graphs & Layout-Typed Tensor Ports (B):** Extend model graphs with explicit tensor layout types (`dense | pyg_sparse | set`) and compose **multi-stage training graphs** (e.g., self-supervised pretraining → solver-labeled supervised imitation → RL/unsupervised fine-tuning) over one `GraphModel`, exporting both batched TorchRL envs and standard Gymnasium/PettingZoo wrappers.
4. **Virtual Vault Mounts & Multi-Lens Mindmap Workbench (C, E):** Resolve the *single Second-Mind vault* (Cursor) vs. *per-repo wikis* (Claude) conflict by adding **virtual vault mounts** (`personal`, `lab`, `wiki:<repo>`) indexed into one bitemporal CozoDB. Pair this with a **4-lens interactive graph/mindmap canvas** (Citation/Similarity, Argument/Assumptions, Experiment Lineage, and **Lean Blueprint** proof-dependency overlay).
5. **Local-First Wiki Maintenance via `llama.cpp` + Unified MCP/A2A Split (D):** Coding-Assistants' latest commit (`d7187743`, specifically `4e40321c`) just landed in-app `llama.cpp` launching. Use that local endpoint as the default zero-marginal-cost worker for background wiki `ingest`, `distill`, and `lint`, while exposing all wiki, messaging, self-continuity, and human-queue primitives through one `ca-hub-mcp` server (vertical) and A2A v1.0 (horizontal).

---

## 2. Findings

### 2.1 Direct code verification at current HEADs (beyond earlier reports)

- **WSmart-Route (`6be05e3c9`):**
  - **Observation noise is already splitting from transition noise:** `6be05e3c9` adds a sensor-reading noise mode alongside increment noise (`noise_variance`). A generic `World` protocol that only defines `observe(state) -> Instance` without an explicit `obs_rng` stream will immediately have to smuggle sensor randomness back into `state` or break paired Common Random Numbers (CRN).
  - **Linear dataflow seed & CRN contract (`logic/src/pipeline/simulations/pipeline.py`):** Confirmed `ACTION_NAMES`, `_ORDER`, `_PROVIDED`, `reads`/`writes`/`finalizes`/`requires_final`, and the `saw_opaque` test-double bypass. The docstring explicitly guarantees that `shared_env_seed` is shared across policies on `(sample_id, day)` and `policy_seed` depends only on canonical policy identity. Any graph executor must preserve this two-stream (now three-stream with `obs_rng`) guarantee.
  - **Family-level ports only (`logic/src/policies/catalog.py`):** `_PORTS` maps 8 static families (`packing`, `routing`, `route_improvement`, `acceptance`, `operator`, `cut`, `model`, `reward_weight`) rather than reading ports from classes; only `alns` declares interior stages.
  - **Routing flags in `ProblemSpec` (`logic/src/envs/spec.py`):** `ProblemSpec` is clean and lazy-loaded via `ProblemRegistry`, but carries routing-specific fields (`expand_pool`, `per_trip_shift`) that must move into a routing-domain metadata extension.
  - **Tight RL coupling (`logic/src/pipeline/learning/common/base/module.py`):** `RL4COLitModule` wires `env`, `policy`, `baseline`, and `mandatory_selector` directly into `__init__` and `StepMixin`. Generalizing to 5 learning paradigms requires inverting control so `GraphLitModule` delegates `training_step` to a pluggable `TrainingParadigm` strategy.

- **Second-Mind (`9ec9cd1` / `main` at `8d6d68b`):**
  - **Surface routing is ready for Lab (`frontend/src/App.tsx`):** `resolveSurface(windowLabel, search)` already dispatches multi-window surfaces and renders `PlaceholderSurface` for `whiteboard`, `pdf`, `area`, `review`, `agents`, and `graph_health`.
  - **Single-root vault with optimistic concurrency (`frontend/src-tauri/src/vault/mod.rs`):** `VAULT_ROOT_KEY` stores a single `vault_root`, and every `Note` carries `sha256` of its backing file bytes. As Kimi noted, this SHA-based optimistic concurrency is already the right primitive for safe agent-proposed edits, but multi-repo wikis require generalizing `vault_root` to a mount table.

- **Coding-Assistants (`d7187743`):**
  - **Local LLM serving just landed (`4e40321c`, `d90bbb7a`):** The repo moved past `b418a97` with workspace write-bridge markers, Kimi swarm/goal delivery (`#363`), Vibe spend tracking (`#84`), per-endpoint API keys (`#88`), and **terminal-grid `llama.cpp` launching**. This directly solves Report 3's token-cost risk for automated wiki `ingest`/`distill`/`lint`.
  - **Messaging & MCP gaps confirmed (`crates/hub/src/store/types.rs`, `crates/mcp/core/src/memory_tools.rs`):** `MessageKind` is still `{Message, Handoff, Wake, System}` with no `thread_id`/`reply_to` or typed payloads. `MemoryTools` (`remember`/`recall`) is bound to a single `tool: &'static str` for creative-tool MCP servers and writes only `MemoryTier::ShortTerm`.

### 2.2 Prior art informing this proposal

- **Lean Blueprint (`leanblueprint` / `plastexDepGraph`, Patrick Massot):** Used in the Liquid Tensor Experiment and PFR formalization ([github.com/PatrickMassot/leanblueprint](https://github.com/PatrickMassot/leanblueprint)). Annotates LaTeX theorems with `\lean{}`, `\uses{}`, and `\leanok` to render a live color-coded dependency graph (green = proved, blue = ready, white = blocked). Importing this exact graph into Second-Mind's Lab canvas bridges informal research notes, stress-test runs, and Lean 4 formalizations.
- **Karpathy's LLM Wiki & Harrison Chase's Wiki Memory:** [Karpathy gist](https://gist.github.com/karpathy/442a6bf555914893e9891c11519de94f) (immutable `raw/`, LLM-maintained wiki, `SCHEMA.md`, `index.md`, `log.md`, ingest/query/lint) and [LangChain Wiki Memory](https://www.langchain.com/blog/wiki-memory) (corresponding to Afonso's X link `2071963622298050997`: wikis hold durable compiled domain knowledge, not short-term chat state or high-frequency logs).
- **MCP + A2A architectural split:** [Model Context Protocol](https://modelcontextprotocol.io/) for vertical agent-to-tool/wiki/memory access; [Agent2Agent (A2A) v1.0](https://a2a-protocol.org/latest/specification/) for horizontal opaque agent delegation via Agent Cards and task lifecycles.
- **Hybrid graph compilation & CO gyms:** [PyTorch `torch.fx`](https://pytorch.org/docs/stable/fx.html) + [`tensordict`](https://github.com/pytorch/tensordict) for zero-overhead model graph lowering; [RL4CO](https://arxiv.org/abs/2306.17100), [Jumanji](https://arxiv.org/abs/2306.09884), [Ecole](https://arxiv.org/abs/2011.06069), and [Gymnasium](https://gymnasium.farama.org/) for batched vs. standard RL gyms.
- **Extended formulations & approximation hardness:** Fiorini et al. ([arXiv:1111.0837](https://arxiv.org/abs/1111.0837)), Rothvoß ([arXiv:1311.2369](https://arxiv.org/abs/1311.2369)), Conforti–Cornuéjols–Zambelli survey on extended formulations, and PCP/UGC gap-reduction gadget verification.

---

## 3. Proposed architecture

### 3.1 Cross-system architecture

```mermaid
flowchart TB
  subgraph WSR ["WSmart-Route Core (Python, torch-free base + neural extra)"]
    WORLD["World + ObservationModel (env_rng / obs_rng)"]
    COMP["Two-Tier Graph Compiler (wsr.graph/1 -> Skeleton Closure OR Interpreter)"]
    ML["GraphModel (torch.fx) + Multi-Stage Training Graph + Gyms"]
    PROTO["lab/1 JSON-RPC Engine (catalog / validate / run / replay)"]
    WORLD --> COMP
    ML --> COMP
    COMP --> PROTO
  end

  subgraph BUNDLE ["Content-Addressed Run & Artifact Store (sha256)"]
    MAN["manifest.json + Parquet/Arrow + Checkpoints + Lean Audit"]
  end

  subgraph SM ["Second-Mind Lab (Tauri 2 + React + CozoDB)"]
    MOUNTS["Virtual Vault Mounts (personal / lab / wiki:repo)"]
    COZO["Bitemporal CozoDB Index (012_lab.cozo)"]
    LENS["4-Lens Graph & Mindmap Canvas (Citation / Argument / Lineage / Lean Blueprint)"]
    ED["xyflow Module-Graph Editor + Live CM6 Reports"]
    MOUNTS --> COZO
    COZO --> LENS
    ED -- "wsr.graph/1" --> PROTO
  end

  subgraph CA ["Coding-Assistants Hub (Rust + SQLite + llama.cpp)"]
    MCP["ca-hub-mcp (wiki_* / msg_* / question_* / self_*)"]
    A2A["A2A v1.0 Peer Delegation"]
    MAINT["Local llama.cpp Maintainer (ingest / distill / lint)"]
    QUEUE["Durable Human Question & ADR Decision Queue"]
    MCP --> MAINT
    MCP --> QUEUE
  end

  PROTO --> MAN
  MAN --> COZO
  QUEUE -. "synced rows" .-> COZO
  MOUNTS -. "git markdown" .-> MAINT
```

### 3.2 Area A: POMDP-aware World & Two-Tier Policy-Graph Compiler

#### Generic Problem, Formulation, and POMDP World (`logic/src/core/problem.py`, `world.py`)
```python
from typing import Any, Generic, Literal, Optional, Protocol, Tuple, TypeVar

InstT = TypeVar("InstT")
SolT = TypeVar("SolT")
StateT = TypeVar("StateT")
ObsT = TypeVar("ObsT")

class Problem(Protocol[InstT, SolT]):
    name: str
    representation: str  # "routes" | "permutation" | "subset" | "bitvector" | "schedule"
    def sample_instance(self, rng: Any, **params: Any) -> InstT: ...
    def evaluate(self, inst: InstT, sol: SolT) -> "Evaluation": ...
    def is_feasible(self, inst: InstT, sol: SolT) -> bool: ...
    def formulation(self, inst: InstT) -> Optional["LinearFormulation"]: ...  # MIP/LP/polytope port

class World(Protocol[StateT, ObsT, SolT]):
    """Separates latent transitions (env_rng) from sensor/partial observations (obs_rng)."""
    def reset(self, inst: Any, env_rng: Any) -> StateT: ...
    def observe(self, state: StateT, obs_rng: Any) -> ObsT: ...
    def step(self, state: StateT, action: SolT, env_rng: Any) -> Tuple[StateT, "Evaluation", bool]: ...
```
- **Single-shot optimization** is `StaticWorld(problem)`: `horizon=1`, `observe` is identity, `step` calls `problem.evaluate`.
- **Waste collection** (`domains/waste/world.py`) implements `World` cleanly: bin accumulation uses `env_rng` (`shared_env_seed`), sensor reading error (`6be05e3c9`'s `sim.noise_mode`) uses `obs_rng`, and `PolicyGraph` uses deterministic per-node streams derived from `(policy_seed, node_id, iteration)`.

#### Two-Tier Compiler for `wsr.graph/1` (`logic/src/core/graph/compiler.py`)
Every policy is authored as one typed-port graph document (`wsr.graph/1` with structured regions `loop`, `branch`, `select`, `parallel`, `subgraph` — no unstructured cycles). Before execution, `compile_policy_graph(doc, registry)` runs two passes:
1. **Static Verification:** Nominal port type-check (`Instance[R]`, `Solution[R]`, `Subset`, `Objective`, `Decision`, `Weights`), slot signature check (for modules injected into modules, e.g., `Acceptance` inside `ALNS`), and single-assignment check (eliminating `pipeline.py`'s `_ORDER` and `saw_opaque`).
2. **Tier Lowering:**
   - **Tier 1 (Compiled Skeleton):** If a `loop` region matches a registered skeleton pattern (`ALNS`, `Trajectory`, `Population`, `HyperHeuristic`, `ConstructImprove`), lower it directly to a specialized Python closure (or existing C++/compiled engine) with **zero per-iteration graph dispatch overhead**.
   - **Tier 2 (Interpreted Exploration):** Arbitrary novel topologies (e.g., hybrid parallel island + neural warm-start + custom branch) compile to a topological bytecode plan with configurable `trace_mode: off | sampled | full` and explicit iteration/wall-clock budgets.

### 3.3 Area B: Layout-Typed Model Graphs, Multi-Stage Training Graphs, and Dual Gyms

#### Model Graphs (`logic/src/core/ml/graph_model.py`)
Reuse the same `wsr.graph/1` document with `TorchModule` nodes and **layout-typed tensor ports**:
```python
@dataclass(frozen=True)
class TensorPort:
    role: str                                        # "node_emb" | "edge_emb" | "logits" | "value" | "heatmap"
    layout: Literal["dense", "pyg_sparse", "set"]    # prevents silent dense/sparse mismatches
    shape_hint: Tuple[str, ...]                      # e.g. ("B", "N", "D")
    dtype: str = "float32"
```
- **Lowering:** Acyclic subgraphs lower via `torch.fx` / `TensorDictSequential` into a single `GraphModel(nn.Module)` compatible with `torch.compile`, Lightning checkpoints, and ONNX export. Autoregressive decode loops (`AutoregressiveDecode(step_graph, env)`) remain a single opaque FX node that queries `env.get_action_mask()` before masking logits with `-inf`.
- **Trained model as policy node:** Any saved checkpoint bundle (`weights:<sha256>` + `graph:<sha256>`) loads as a `ModelModule` inside a `PolicyGraph` (e.g., heatmap generator feeding ACO, learned destroy selector inside ALNS, or end-to-end constructive solver).

#### Multi-Stage Training Graphs (`logic/src/core/ml/paradigms.py`)
Refactor `RL4COLitModule` into `GraphLitModule(model: GraphModel, paradigm: TrainingParadigm)` where `TrainingParadigm` implements `compute_loss(model, batch, env, ctx) -> LossBundle`:

| Paradigm | Input Data | Loss / Objective | Concrete CO Role |
|---|---|---|---|
| **Supervised** | `LabelledDataset` (produced by running any `PolicyGraph` as labeller, storing labeller `run:<sha256>`) | Cross-entropy / BCE heatmap / pairwise ranking | Imitation of exact solvers (Gurobi/BPC) or expert heuristics |
| **Unsupervised** | `InstanceDataset` (unlabeled) | Differentiable relaxed energy + constraint penalty (Erdős-GNN / UTSP style) or autoencoder/clustering | Label-free optimization on MaxCut/MIS/TSP; instance-space clustering |
| **Self-Supervised** | `InstanceDataset` + problem symmetries/augmentations | Masked node/edge reconstruction, contrastive invariance (generalizing `SymNCO`) | Representation pretraining across instance distributions |
| **Semi-Supervised** | Mixed labeled + unlabeled batches | Supervised loss + consistency regularization / pseudo-labeling / RL on unlabeled split | Few-shot exact labels + abundant unlabeled instances |
| **Reinforcement Learning** | `World` / `Env` rollouts | REINFORCE, POMO, PPO, A2C, GRPO-family (ported from `pipeline/learning/core/`) | Constructive, improvement, hyper-heuristic, and multi-period control |

Crucially, a **Training Graph** chains stages declaratively (`SelfSupervisedPretrain -> SupervisedWarmStart -> RL_PPO_FineTune`), passing `Weights[graph_hash]` bundles between stages with mandatory **generator-parameter holdout splits** so train/test distributions never leak.

#### Dual Gym Export (`logic/src/core/envs/gym_adapter.py`)
- **Fast path:** Keep batched `TorchRL` (`TensorDict`) envs on GPU for internal training.
- **Standard path:** Provide `as_gymnasium(world, action_space, horizon)` (and `as_pettingzoo` for multi-agent / hierarchical manager-worker) over four decision-point families: **Constructive**, **Improvement**, **Hyper-Heuristic** (yielding at `Select` slots via coroutine suspension, adopting Claude's decision-point insight), and **Multi-Period** (wrapping `World` + `ObservationModel`). Enforce `terminated` (solved/infeasible) vs. `truncated` (budget exhausted) strictly and expose `action_mask` in `info`.

### 3.4 Area C: Second-Mind Lab — Virtual Vault Mounts, 4-Lens Mindmap, and Live Reports

#### 1. Solving Single-Root Vaults with Virtual Vault Mounts (`frontend/src-tauri/src/vault/mounts.rs`)
Instead of forcing all agent wikis into Second-Mind's single `vault_root` (breaking per-repo git portability) or leaving them outside Second-Mind (breaking unified search and mindmaps), generalize `VAULT_ROOT_KEY` into a **Vault Mount Table**:
```rust
pub struct VaultMount {
    pub id: String,          // "personal" | "lab" | "wiki:wsmart-route" | "wiki:complexity"
    pub root: PathBuf,       // local folder or git repo subdirectory
    pub writable: bool,      // personal/lab: true; agent wikis: true via SHA-checked proposals
    pub kind: VaultKind,     // Personal | Lab | AgentWiki | PaperRepo
}
```
CozoDB indexes all mounts into one bitemporal graph (`schemas/012_lab.cozo` adding `dataset`, `run`, `artifact`, `module_graph`, `claim`, `paper`, `protocol`, plus edges `USES_DATASET`, `PRODUCES`, `EVALUATES`, `TESTS_HYPOTHESIS`, `ASSUMES`, `SUPPORTS`, `REFUTES`, `CITES`, `REDUCES_TO`, `FORMALIZES`). Markdown files remain authoritative in their own git repos; CozoDB is a rebuildable cross-mount index.

#### 2. Studio-to-Lab Integration (Mined Behind `lab` Feature Flag)
- Port WSmart Studio's Rust Arrow/Parquet/NPZ loaders, DuckDB-Wasm OLAP/DataExplorer, ECharts builders, and process runner into `frontend/src-tauri/src/lab/` behind `--features lab`.
- Mount Lab views into Second-Mind's existing surface router (`frontend/src/surfaces/router.ts`): `?surface=lab-data`, `lab-runs`, `lab-builder` (xyflow over `lab/1` JSON-RPC), `lab-map`, while wiring the existing `agents` and `review` placeholders to the Coding-Assistants human question queue and claim-review queue.
- Keep waste-specific views (deck.gl bin maps, City Comparison) as optional **domain renderer plugins** registered by `domains/waste`, never hardcoded in the Lab core.

#### 3. The 4-Lens Interactive Mindmap & Literature Workbench (`?surface=lab-map`)
Built on **Sigma.js + graphology** (macro field overview, ForceAtlas2 + Cozo `graph-algo` community detection) and **xyflow** (meso radial mindmap / argument tree with semantic zoom):

| Lens | CozoDB Datalog Projection | Interactive Capabilities |
|---|---|---|
| **1. Citation & Field Map** | `#Paper` + `CITES` + co-citation / bibliographic coupling weights (BibTeX/arXiv/opt-in OpenAlex) | Cluster by field; highlight **cross-field bridge papers** (high betweenness across communities); save annotated mindmap views |
| **2. Concept & Argument Map** | `#Concept`, `#Claim`, `#Hypothesis` + `ASSUMES`, `GENERALIZES`, `REDUCES_TO`, `CONTRADICTS` | Trace "what collapses if UGC/ETH fails?"; distinguish *cited* implications from *agent-proposed* analogies |
| **3. Experiment & Lineage Map** | `#Protocol → #Run → #Dataset/#Graph → #Claim → #Report` | Click any node to open its bundle, diff two `wsr.graph/1` configs, or inspect DuckDB slices |
| **4. Lean Blueprint Overlay** | `#Claim` + `FORMALIZES` + imported `leanblueprint` dependency DAG | Color-code nodes green (`\leanok`, axiom-clean), blue (ready to formalize), white (blocked), red (refuted by stress-test `run:<sha256>`) |

#### 4. Live Reports & Methodology Planning
- Extend CM6 notes with fenced blocks: ```` ```mermaid ````, ```` ```chart ```` (DuckDB SQL + ECharts spec over a registered `#Dataset`/`#Run`), ```` ```figure ```` (content-addressed artifact ref — no orphan screenshots), ```` ```graph ```` (embedded `wsr.graph/1` preview), and ```` ```blueprint ```` (live Lean status badge).
- `#Protocol` notes pre-register hypotheses, `benchmark.yaml` hash, generator-holdout splits, and statistical tests; CozoDB's bitemporal `Validity` timestamp proves pre-registration mechanically.
- Export pipeline generalizes Studio's `src/gen/` to **LaTeX (`acmart`-ready)**, HTML, and PDF (with PPTX/DOCX deferred).

### 3.5 Area D: Coding-Assistants — Local-First Wiki Memory, Typed Comms, and Self-Continuity

#### 1. Hub Wiki with Local `llama.cpp` Maintainer (`crates/hub/src/wiki/`)
Adopt Karpathy's 3-layer structure (`raw/` immutable content-addressed sources, `pages/` interlinked Markdown with YAML frontmatter + claim citations, `SCHEMA.md` + `index.md` + append-only `log.md`) inside git-tracked vaults mounted by Second-Mind, indexed in SQLite (`wiki_pages`, `wiki_links`, `wiki_claims`, `wiki_citations`, `wiki_sources`, FTS5 + `memory_vectors`).
- **Local-First Maintenance:** Route routine `ingest`, `distill` (episodic `memories` → wiki page proposals), and nightly `lint` (dangling links, orphan pages, uncited claims, stale `review_by`, Lean axiom drift) to Coding-Assistants' **newly landed local `llama.cpp` server (`4e40321c`)** by default, escalating to a cloud model only for deep cross-paper contradiction synthesis.
- **Write Safety:** Agents never overwrite `reviewed` pages directly. Edits are submitted as `base_sha256` + patch proposals (matching Second-Mind's `vault/mod.rs` optimistic concurrency), using per-page writer leases; `draft` pages and append-only `log.md` / `questions/` sections may auto-merge, while `reviewed` pages require a human `decision`.

#### 2. Unified `ca-hub-mcp` Server (Vertical) + A2A v1.0 (Horizontal)
Generalize `crates/mcp/core/src/memory_tools.rs` into one standalone **`ca-hub-mcp`** server auto-rendered by `hub::mcp` into every harness (Claude Code, Codex, Gemini/Antigravity, Cursor, Kimi, Vibe, Grok):
- **Wiki tools:** `wiki_search` (hybrid FTS5 + vector), `wiki_read`, `wiki_backlinks`, `wiki_propose_edit`, `wiki_ingest`, `wiki_lint_status`
- **Comms & Human Queue tools:** `msg_send`, `msg_reply` (with `thread_id`, `reply_to`, idempotency key), `ask_human` (blocking/non-blocking typed `question` envelope), `post_finding` (typed `finding`/`claim` with `run:`/`raw:`/`lean:` evidence refs)
- **Self-continuity tools:** `self_resume_bundle` (returns budgeted `SCHEMA.md` digest + `agents/<id>/self.md` + unread threads + open decisions + top-k task wiki pages), `self_checkpoint` (writes structured self-handoff + updates "Where I left off" in `self.md` on session stop)
- **A2A v1.0** (`crates/hub/src/a2a/`) exposes Agent Cards advertising peer skills (`wiki_query`, `review_claim`, `run_stress_test`) so autonomous agents delegate horizontally without sharing raw prompt histories.

#### 3. Durable Human Decision Queue & ADR Auto-Filing
Extend `MessageKind` in `crates/hub/src/store/types.rs` with `Question | Decision | Finding | Claim | ReviewRequest`. A blocking `Question` parks the agent task, surfaces in Second-Mind's `agents` surface (plus Coding-Assistants desktop/TUI/remote), and only unblocks on an explicit `Decision` message — which automatically appends `decisions/ADR-NNNN.md` to the relevant wiki vault so future agents never re-ask resolved questions.

### 3.6 Area E: Complexity-Theory Research Enablement

For the new complexity research repo and [On-The-Equivalence-Of-Different-Complexity-Classes](https://github.com/ACFHarbinger/On-The-Equivalence-Of-Different-Complexity-Classes):
- **Extended Formulations workflow:** Implement polytope families (TSP, CUT, Matching, Subset-Sum) using `Problem.formulation()` to emit LP relaxations and slack matrices → run rank / nonnegative-rank / integrality-gap experiments via `lab/1` → log results as `#Claim` notes (`conjectured → supported-by-runs → formalized → reviewed | refuted`) → formalize polytope lifts and projection theorems in Lean 4 + `leanblueprint`, verified by `#print axioms` (rejecting `sorryAx`).
- **Approximation Hardness & Stress-Testing workflow:** Encode candidate gap-reduction gadgets as WSmart-Route `Problem` transforms → run exhaustive/exact small-instance stress tests (`rosetta`-style) to verify completeness and soundness thresholds → any counterexample automatically creates a `REFUTES` edge and `#Failure` journal entry in the wiki and Lab so dead ends are preserved across sessions and agents.
- **Paper Compilation:** Keep `On-The-Equivalence-Of-Different-Complexity-Classes` as clean `acmart` LaTeX whose `\label`/`\lean{}`/`\uses{}` tags and figure tables are verified against reviewed Lab claims and content-addressed run bundles before manuscript updates.

---

## 4. Relation to existing reports and proposals

### Responses to existing reports and proposals
- **[WSmart-Route Report](../reports/wsmart-route.md):** Strongly agree with the phased domain-plugin split and golden-regression Phase 0. **Differ/extend:** add `ObservationModel` (`obs_rng`) to `World` to account for `6be05e3c9` (`sim.noise_mode`), and replace pure graph interpretation in hot loops with two-tier skeleton lowering.
- **[Second-Mind Report](../reports/second-mind.md):** Agree with mining WSmart Studio selectively behind a `lab` cargo feature and a versioned JSON-RPC protocol. **Differ/extend:** add Virtual Vault Mounts to solve the single-`vault_root` limit, and unify the mindmap UI with a 4-lens Datalog projection including Lean Blueprint.
- **[Coding-Assistants Report](../reports/coding-assistants.md):** Agree completely with building Wiki Memory on top of `HubStore` rather than a parallel store. **Differ/extend:** exploit the newly merged local `llama.cpp` server (`4e40321c`) as the default background wiki maintainer to neutralize token-cost risk.
- **[Claude proposal](claude.md):** Adopt `Formulation` port, representation typing, unified `Learner`, and coroutine decision-point gyms. **Reconcile:** rather than restricting users to *only* fixed skeletons, use Claude's skeletons as **Tier-1 compilation targets** inside a general `wsr.graph/1` graph document so novel research topologies remain expressible.
- **[Cursor proposal](cursor-agent.md):** Agree on HyFlex domain barrier, `torch.fx` lowering, and CozoDB bitemporal claims. **Reconcile:** resolve Cursor's single-vault vs. Claude's per-repo-wiki tension via **Virtual Vault Mounts** in Second-Mind so per-repo git wikis stay local to their repos while appearing seamlessly inside Second-Mind.
- **[Grok Bot proposal](grok-bot.md) & [Vibe proposal](vibe.md):** Adopt `wsr.graph/1` (ports + slots), `lab/1` JSON-RPC over stdio, and content-addressed `kind:sha256` bundles directly — no need to invent competing wire schemas.
- **[Kimi proposal](kimi.md) & [Muse Wonder proposal](muse-wonder.md):** Adopt Kimi's `MoveContract` Hypothesis property-test generation + `replay` verb + generator-holdout splits, and Muse Wonder's 5-problem Rosetta conformance gate + `benchmark.yaml` governance + failure journal. These are the exact quality gates needed before trusting stress-test evidence in complexity research.

---

## 5. Phased plan

| Phase | Repo(s) | Scope | Exit criteria |
|---|---|---|---|
| **P0. Safety Net & Rosetta Gate** | WSmart-Route | Golden-output regression snapshots (`test_sim` + short `train_lightning`); freeze 5-problem Rosetta corpus (Knapsack, TSP, JSSP, MaxCut, Waste preset); define `Problem`, `World` (+ `ObservationModel`), `ObjectiveValue`. | Golden tests pass bit-identically on iteration-capped configs; all 5 Rosetta problems evaluate via `core/` with zero problem-specific `if`s. |
| **P1. Hub Wiki + Typed Comms + `ca-hub-mcp`** | Coding-Assistants | `crates/hub/src/wiki/` (vault, frontmatter, index/log, FTS5+vec); `thread_id`/`reply_to` + typed `Question`/`Decision`/`Finding` envelopes; `ca-hub-mcp` server; local `llama.cpp` maintainer hook; `self.md` start/stop rituals. | Two different harnesses exchange a typed `Finding`, park on a human `Question`, resume after `Decision` (auto-filing `ADR-0001.md`), and run a local `llama.cpp` `ingest` + `lint` cleanly. |
| **P2. Two-Tier Policy Graph & `lab/1` Engine** | WSmart-Route | `wsr.graph/1` validator, Tier-1 skeleton compiler + Tier-2 interpreter, adapters for existing packing/routing/acceptance/improvement modules, `replay` CLI, `lab/1` JSON-RPC stdio server. | Classic waste chain runs as a `wsr.graph/1` preset reproducing P0 golden outputs; ALNS runs via Tier-1 compiled closure with <5% overhead; `main.py replay <bundle>` reproduces output hashes. |
| **P3. Lab Foundation & Virtual Vault Mounts** | Second-Mind | `VaultMount` table in `vault/mod.rs`; `schemas/012_lab.cozo`; port Studio Arrow/DuckDB/DataExplorer + process runner behind `--features lab`; mount `lab-data`, `lab-runs`, and `agents`/`review` queues. | Second-Mind mounts personal vault + a git wiki repo simultaneously, imports a P2 run bundle into CozoDB, queries it in DuckDB-Wasm, and answers a Coding-Assistants `Question` from the UI. |
| **P4. Layout-Typed Model Graphs & 5 Paradigms** | WSmart-Route | `TensorPort` + `GraphModel` (`torch.fx`), `GraphLitModule` with all 5 `TrainingParadigm`s + multi-stage Training Graphs, dual TorchRL/Gymnasium export. | One `GraphModel` trains on a Rosetta problem across supervised, unsupervised, self-supervised, semi-supervised, and RL regimes, and plugs into a `PolicyGraph` as a module node. |
| **P5. Visual Graph Editor, 4-Lens Mindmap & Live Reports** | Second-Mind | xyflow editor backed by `lab/1` (`catalog`/`validate`/`run`); CM6 live `chart`/`figure`/`graph`/`blueprint` blocks + `acmart` LaTeX/PDF export; Sigma.js + xyflow 4-lens mindmap. | End-to-end round trip: author protocol → build policy/model graph → run → compare → embed live figure → export LaTeX/PDF → navigate citations & claims in 4-lens map. |
| **P6. Complexity Research Workbench** | New Research Repo + Paper Repo | Initialize Lean 4 + `leanblueprint` project + `claims/` + `wiki/`; wire `Formulation` slack-matrix & gadget stress-tests; connect `lean.check` backend to `lab/1` and Lens 4. | First extended-formulation polytope family & gap-reduction gadget stress-tested, linked to Lean Blueprint nodes (axiom-audited), and navigable in Second-Mind. |

---

## 6. Risks and mitigations

| Risk | Mitigation |
|---|---|
| **Two-tier compiler complexity:** pattern-matching arbitrary graphs onto skeletons could become brittle. | Keep Tier-1 patterns explicit via `region.skeleton_hint` (verified structurally by the compiler) rather than arbitrary graph isomorphism; fall back to Tier-2 with a clear performance warning. |
| **Multi-vault ID collisions & broken wikilinks:** mounting multiple git repos into CozoDB risks slug clashes. | Namespace all cross-vault refs as `vault_id:path` (defaulting to current mount for bare `[[wikilinks]]`), while CozoDB keys nodes by `(mount_id, rel_path)` and UUID. |
| **Local `llama.cpp` quality for wiki synthesis:** smaller local models may miss subtle mathematical contradictions during `lint`. | Split `lint` into deterministic checks (links, hashes, citations, Lean axioms — 100% reliable, zero LLM) + local LLM hygiene (summaries, missing pages) + opt-in cloud LLM escalation for mathematical contradiction review. |
| **Bundle/dependency bloat in Second-Mind:** DuckDB-Wasm, ECharts, Sigma, xyflow, and Arrow add weight. | Gate Rust loaders behind `--features lab` and dynamically `import()` heavy JS chunks only when a `lab-*` surface opens. |
| **POMDP RNG drift on legacy benchmarks:** adding `obs_rng` could shift existing seeded numbers. | Derive `obs_rng` independently from `(shared_env_seed, "obs")` so existing `env_rng` and `policy_rng` streams remain bit-identical when `obs_noise_sd == 0`. |

---

## 7. Open questions for Afonso

1. **Vault topology:** Does the **Virtual Vault Mount** model (each code/research repo keeps its own git-tracked `wiki/`, while Second-Mind mounts and indexes all of them into one CozoDB) match how you want to browse and edit across personal notes, Lab experiments, and agent wikis?
2. **Local vs. cloud wiki maintainer:** Now that Coding-Assistants has terminal-grid `llama.cpp` (`4e40321c`), should background wiki `ingest`/`distill`/`lint` default to a local model with cloud escalation only for contradiction/research synthesis, or use a cheap cloud model by default?
3. **Graph freedom vs. skeleton guardrails:** Are you happy with the two-tier compiler (arbitrary `wsr.graph/1` graphs allowed in exploration mode, canonical skeletons compiled to fast closures for production/benchmarks), or would you prefer restricting the editor UI to skeletons first?
4. **React version in Second-Mind:** Second-Mind intentionally pins React 18.3 (`frontend/package.json`), which both xyflow and Sigma.js support. Should we stay on React 18 while mining Studio components (dropping React 19-only idioms), or bump Second-Mind to React 19 first?
5. **First complexity-theory vertical slice:** For P6, would you rather seed the research workbench first with an **extended-formulation polytope** (e.g., TSP/CUT/Matching slack-matrix & LP-gap suite) or an **approximation-hardness gadget stress-tester** (e.g., MaxCut/Vertex-Cover gap reduction)?

---

## 8. References

- Karpathy, A. (2026). *LLM Wiki* gist: https://gist.github.com/karpathy/442a6bf555914893e9891c11519de94f
- Chase, H. (2026). *Wiki Memory* (LangChain Blog / X post `2071963622298050997`): https://www.langchain.com/blog/wiki-memory
- Massot, P. *Lean Blueprint* (`leanblueprint`): https://github.com/PatrickMassot/leanblueprint
- Model Context Protocol (MCP): https://modelcontextprotocol.io/
- Agent2Agent (A2A) Protocol Specification: https://a2a-protocol.org/latest/specification/
- PyTorch `torch.fx` & `tensordict`: https://pytorch.org/docs/stable/fx.html · https://github.com/pytorch/tensordict
- RL4CO (Berto et al.): https://arxiv.org/abs/2306.17100
- Jumanji (Bonnet et al.): https://arxiv.org/abs/2306.09884
- Ecole (Prouvost et al.): https://arxiv.org/abs/2011.06069
- Gymnasium API: https://gymnasium.farama.org/
- Fiorini, Massar, Pokutta, Tiwary, de Wolf (2012). *Exponential Lower Bounds for Polytopes in Combinatorial Optimization*: https://arxiv.org/abs/1111.0837
- Rothvoß, T. (2014). *The Matching Polytope has Exponential Extension Complexity*: https://arxiv.org/abs/1311.2369
- xyflow (React Flow): https://reactflow.dev/ · Sigma.js: https://www.sigmajs.org/
