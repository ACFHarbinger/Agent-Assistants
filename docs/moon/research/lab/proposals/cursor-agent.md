> **Imported from Second-Mind `7cc17f3`.** Keep as evidence; do not treat Tauri paths as Agent-Assistants destinations. See [second_mind_merge.md](../../../roadmaps/second_mind_merge.md).

# Proposal: one provenance spine, two executors, the vault as the wiki

- **Author (agent):** Cursor cloud agent (Grok 4.7)
- **Date:** 2026-11-21
- **Areas covered:** A, B, C, D, E (see [../README.md](../README.md))
- **Repos investigated (with commit):**
  - [Second-Mind](https://github.com/ACFHarbinger/Second-Mind) product code at `8d6d68b` (this research branch adds only docs on top, `4cb6b89`)
  - [WSmart-Route](https://github.com/ACFHarbinger/WSmart-Route) `295b82e` ("Added new paper git submodule")
  - [Coding-Assistants](https://github.com/ACFHarbinger/Coding-Assistants) `b418a97`
  - [On-The-Equivalence-Of-Different-Complexity-Classes](https://github.com/ACFHarbinger/On-The-Equivalence-Of-Different-Complexity-Classes) `e15616b` ("Initial Overleaf Import")

This file is a proposal. It does not change runtime code. Paths below are where a later implementation would land.

## 1. Summary

The four repos should share **artifacts with provenance**, and keep separate runtimes. WSmart-Route grows a small domain-agnostic core: a `Problem` that can `evaluate` a solution, a versioned `GraphDocument`, and two executors. A search executor runs optimisation graphs. A torch executor compiles model graphs to one `nn.Module`. Waste collection and routing stay plugins behind a domain barrier, in the sense of HyFlex: the high-level controller sees operators, an objective, and a solution handle, and the tour representation stays inside the routing codec.

Second-Mind's Lab is a ledger over those artifacts. The Markdown vault remains the prose (reports, claims, agent self-pages). CozoDB remains the bitemporal index. Large files stay on disk, named by sha256. Coding-Assistants keeps transport: messages, wakes, the hub, A2A, and episodic memory. It does not grow a second wiki beside the vault. The human question queue is a Cozo row that the HQ can show, mirrored as a typed hub message so a harness can block.

The complexity-theory repo is an ACM `acmart` sample with no theorems and no Lean project. The Lab should grow a `Claim` record now, and attach solver runs as supporting or refuting evidence. A run never sets `status: proved`.

## 2. Findings

### 2.1 What the code actually does

**WSmart-Route is a waste simulator with a useful dataflow check, and a catalog of labels.**

`logic/src/pipeline/simulations/pipeline.py` accepts only the seven names in `ACTION_NAMES` (`fill`, `packing`, `routing`, `route_improvement`, `time_constraints`, `collection`, `logging`). `resolve_pipeline` rejects unknown names, repeats, and order violations against the hard-coded `_ORDER` pairs, then checks that each step's `reads` are already in `_PROVIDED` or written by an earlier step. That check is the seed of a graph validator.

`SimulationAction` in `logic/src/pipeline/simulations/actions/base.py` declares only `writes` and `execute(self, context) -> None`. Subclasses add the rest as class attributes. `RoutingAction` sets `timed = True`, `reads = ("bins", "config", "distance_matrix")`, `writes = ("tour", "cost", "solver_status", "extra_output", "metrics_phase")`, and empty `finalizes` / `requires_final`. The contract is conventional, read by `getattr` inside `resolve_pipeline`.

The four algorithm interfaces are not a port algebra:

- `IPackingAlgorithm.pack(context: PackingContext) -> tuple[list[int], SearchContext]` returns 1-based bin ids. `IHorizonPackingAlgorithm.plan` returns a `HorizonPlan` for the next `T` days and `pack` returns day 0. Report 1's interface list omits the horizon protocol.
- `IRoutingAlgorithm.execute(**kwargs) -> tuple[tour, cost, profit, SearchContext | None, MultiDayContext | None]`. `RoutingAction` calls `adapter.execute(**context.as_kwargs())`. The signature is an open kwargs bag.
- `IAcceptanceCriterion` is the only generic one. `accept` is side-effect free and returns `(bool, AcceptanceMetrics)`. `ObjectiveValue` already exists there as `float | Sequence[float]`. `step` is where temperature and thresholds move.
- `IRouteImprovement.process(tour: list[int], **kwargs) -> tuple[list[int], ImprovementMetrics]`. Depot `0` is part of the tour contract.

`policy_chooses_visit_set` in `actions/routing.py` already lets joint policies (`jgo`, `jsa`, `nds_brkga`, and anything registered on `JointPolicyRegistry`) skip the packing phase. The fixed chain has an escape hatch, which is evidence the chain is the wrong long-term shape, and also evidence that a new core must keep that escape hatch working.

`logic/src/policies/catalog.py` emits `consumes` / `produces` from a family-level `_PORTS` table (`packing` consumes `instance` and produces `selected_nodes`, and so on). Those strings are not read off the classes. Only the id `alns` gets interior stages (`destroy`, `repair`, `acceptance`, …). Every other routing row is marked `interior: not_instrumented`. The Studio builder (`app/src/pages/algorithms/builder/graphTypes.ts`) stores `BuilderNode` and `BuilderEdge` with node ids and no port names. `linkRules.ts::linkRefusal` allows a star: packing, acceptance, improvement, operators, and cuts connect to a routing node, and nothing else connects to anything.

`ProblemSpec` in `logic/src/envs/spec.py` is a frozen dataclass (`name`, `objective`, `constraints`, `repair`, `metrics`, `env_target`, `features`, `expand_pool`, `per_trip_shift`) registered in `PROBLEMS`. Every registered name is a routing problem (`ptp`, `cmptp`, `cmptptc`, `cmptptwtc`, `cvrp`, `tsp`, `atsp`, `op`, `pctsp`, `spctsp`, `pdp`, `irp`, `thop`). Seeds are already split: `shared_env_seed(seed, sample_id, day)` is independent of the policy, and `policy_seed` mixes `zlib.adler32(canonical_name)` so a policy cannot reseed the bins.

`IPolicy.forward(td, env, strategy, num_starts)` and `IEnv.reset/step/get_reward` match the RL4CO / TorchRL split (encoder, decoder, TensorDict). `IModel` is a thinner `forward` / `to` / `train` / `eval` protocol. Training paradigms beyond RL and imitation are not first-class modules.

The Studio process boundary is concrete and narrower than report 2 states. `app/src-tauri/src/commands/process.rs::spawn_python_process` sets `WSR_STUDIO=1`, pipes stdout and stderr, and emits Tauri events `process:spawn`, `process:stdout_batch` (raw lines, flushed every 50 lines or 50 ms), and `process:status`. It does not parse a `PROGRESS:` prefix. `logic/src/pipeline/simulations/progress.py` is an in-process display and summary writer, not that prefix. The comment in `process.rs` names `POLICY_VIZ_START` lines as the live telemetry. A Lab protocol should define its own line prefix on top of this spawner, and leave the existing viz lines alone.

Logic does not import the Studio. That boundary should survive.

**Second-Mind is a local HQ with a real graph index and several placeholder surfaces.**

Cozo schema `schemas/001_initial.cozo` defines bitemporal `node` and `edge` (`vld: Validity`, read at `@ 'NOW'`). `schemas/004_supertags.cozo` registers edge types `CONTAINS`, `DEPENDS_ON`, `CONCERNS`, `PURSUES` and supertag fields for `Project`, `Task`, `Event`, `Habit`, and `Goal` only. `schemas/006_vault.cozo` adds `MIGHT_UNBLOCK` and `related`, full-text `note_search`, and makes the Markdown file the body. `schemas/011_anchors.cozo` indexes Obsidian block ids. `schemas/005_planner_extensions.cozo` already separates `work_session` from `agent_session` (`run_id`, `provider`, `duration_min`). There is no `#Experiment` row, no `#Paper` row, and no `RELATED` edge type. Those names live in `docs/moon/roadmaps/graph_db.md` and in the research note, as v1 work.

`frontend/src/editor/markdown.ts` already parses `[[wikilinks]]` and `[[Note#^slug]]`. `frontend/src-tauri/src/vault/anchors.rs` indexes them. `frontend/src/surfaces/router.ts` routes `?surface=` and window labels. `frontend/src/App.tsx` renders `whiteboard`, `pdf`, `area`, `review`, `agents`, and `graph_health` as `PlaceholderSurface` components with milestone ids. The HQ, calendar, planner, journal, and editor are real.

`middleware/src/second_mind/cas/server.py` is a FastAPI app with `/health` and one sympy `POST /verify-derivation`. `plugins/example-data-viz/plugin.json` is a manifest for an ECharts chart on a `#Experiment` CSV. There is no plugin host. Frontend dependencies (`frontend/package.json`) are React 18.3.1, CodeMirror 6, KaTeX, Zustand. Cytoscape, Sigma, ECharts, Mermaid, and DuckDB are not dependencies.

The roadmap `docs/moon/roadmaps/agent_integration.md` already says Coding-Assistants executes, Second-Mind dispatches, questions appear on the originating task, and note text is written to the vault while edges go to Cozo. Three authority modes are specified and none are built.

**Coding-Assistants already has a hub. It does not have a wiki.**

`MessageKind` in `crates/hub/src/store/types.rs` is `message | handoff | wake | system`. `MessageRecord` has sender, receiver, workspace, task, kind, status, subject, body, timestamps. The `messages` table in `crates/hub/src/store/policies/audit.rs` has those columns and no `reply_to` or `thread_id`. `MemoryRecord` has tiers. `MemoryLinkRecord.relation` is a free string. A2A helpers in `crates/hub/src/a2a/mod.rs` speak v0.3 names (`message/send`, `tasks/get`) and accept v1.0 PascalCase as aliases. The listener is loopback-default and token-gated.

**The complexity repo is a template.**

Commit `e15616b` is "Initial Overleaf Import". The tree is `acmart` 2.19 (`README.txt` is the class changelog, plus `sigconf.tex`, `sample-base.bib`, and the class files). There is no Lean project, no theorem environments of the author's, and no experiment log. The same repo is a submodule of WSmart-Route at `assets/papers/On-The-Equivalence-Of-Different-Complexity-Classes` as of `295b82e`. The Lab cannot assume a formalisation exists to point at.

### 2.2 Prior art that changes the design

- **HyFlex** puts a domain barrier between a hyper-heuristic and low-level heuristics. The high level sees a set of operators and an evaluation function, and does not see the solution encoding. That is the right split for a 170k-line routing plugin. [Paper](http://cs.stir.ac.uk/~goc/papers/MISTA09RevisedHyFlex.pdf), [reproduction repo](https://github.com/seage/hyflex).
- **GRLOS** formulates ALNS operator choice as an MDP over a graph-encoded incumbent, trained ahead of the search and then dropped into the classical loop. The learned selector is one module. It is not a reason to interpret every destroy and repair as a Python graph node inside the inner loop. [arXiv:2302.14678](https://arxiv.org/abs/2302.14678), [Computers & Operations Research 2024](https://doi.org/10.1016/j.cor.2024.106791).
- **RL4CO** is the shape WSmart already followed: TorchRL `EnvBase`, TensorDict batches on GPU, policies split into embeddings, encoder, and decoder, Lightning for the loop. A Gymnasium wrapper is an export for third-party algorithms, and a poor training API for this codebase. [arXiv:2306.17100](https://arxiv.org/abs/2306.17100), [repo](https://github.com/ai4co/rl4co).
- **torch.fx** is how a model graph should become one `nn.Module`, so `torch.compile`, checkpoints, and Lightning keep working. An autoregressive decode loop that fx cannot express stays one node, the same way ALNS stays one black box. [torch.fx](https://pytorch.org/docs/stable/fx.html).
- **Karpathy's LLM wiki** is three layers (immutable raw sources, maintained Markdown, a schema file) and three operations (ingest, query-and-file-back, lint), plus `index.md` and `log.md`. [gist](https://gist.github.com/karpathy/442a6bf555914893e9891c11519de94f).
- **Harrison Chase, "Wiki Memory"** argues for a persistent, inspectable file layer of durable domain knowledge, maintained by an agent, and explicitly leaves short-term state, preferences, and high-frequency logs to other systems. The X post Afonso linked is [2071963622298050997](https://x.com/hwchase17/status/2071963622298050997). The essay is also at [LangChain](https://www.langchain.com/blog/wiki-memory).
- **Letta** (from MemGPT) is a runtime that pages its own context. **Mem0** is a fact store. **Graphiti** (the library under Zep) stores facts with validity intervals. Second-Mind already has bitemporal edges, so a temporal graph of research claims should be Cozo rows, and a vector memory of chat facts should stay in the hub. [MemGPT](https://arxiv.org/abs/2310.08560), [Mem0](https://arxiv.org/abs/2504.19413), [Graphiti](https://github.com/getzep/graphiti).
- **A2A** is the horizontal peer protocol (Agent Card, tasks, messages). **MCP** is the vertical tool protocol. Coding-Assistants already has both shapes. New wire work should target A2A v1.0 method names and keep the v0.3 aliases the code already accepts. [A2A spec](https://a2a-protocol.org/latest/specification/), [A2A and MCP](https://a2a-protocol.org/latest/topics/a2a-and-mcp/).
- **Quarto** renders a run manifest into a report. AGILAB's split is the one to copy: the runner produces a hashed manifest, Quarto publishes it, MLflow tracks metrics and does not become the notebook. [Quarto](https://quarto.org/docs/tools/jupyter-lab.html), [AGILAB bridges](https://thalesgroup.github.io/agilab/roadmap/audience-bridges.html).
- **Curio** is a React Flow canvas whose provenance drawer matters as much as the nodes: every run and edit is recorded, and restoring code is a checked write. [architecture](https://github.com/urban-toolkit/curio/blob/main/docs/ARCHITECTURE.md). The editor library, when the time comes, is [xyflow](https://reactflow.dev/), which supports React 18.
- **Lean** audits proofs with `#print axioms`. `sorryAx` means an incomplete proof. `propext`, `Classical.choice`, and `Quot.sound` are the standard three. [Validating proofs](https://lean-lang.org/doc/reference/latest/ValidatingProofs/). **LeanTrail** separates "the statement matches the paper" from "the proof is free of `sorry`", and refuses to let the model judge completeness. [arXiv:2610.35926](https://arxiv.org/abs/2610.35926).
- Literature maps that are useful and opt-in: [OpenAlex](https://docs.openalex.org/), the [Semantic Scholar API](https://api.semanticscholar.org/api-docs/), and [Connected Papers](https://www.connectedpapers.com/about) (similarity from co-citation and bibliographic coupling, not a citation tree). Local BibTeX import needs none of them.

## 3. Proposed architecture

### 3.1 The spine

Four systems meet at files and ids. None of them imports another's UI.

```mermaid
flowchart LR
  subgraph wsr [WSmart-Route logic]
    problem[Problem.evaluate]
    search[SearchExecutor]
    torch[TorchExecutor]
    problem --> search
    problem --> torch
  end
  subgraph disk [Run directory]
    manifest[run_manifest.json]
    artifacts[artifacts by sha256]
  end
  subgraph sm [Second-Mind]
    vault[Markdown vault]
    cozo[CozoDB index]
    lab[Lab surface]
  end
  subgraph ca [Coding-Assistants hub]
    msg[messages and wakes]
    episodic[episodic memory]
  end
  search --> manifest
  torch --> manifest
  manifest --> artifacts
  lab --> manifest
  lab --> cozo
  vault --> cozo
  msg --> lab
  episodic --> vault
  vault --> msg
```

A run is reproducible from `run_manifest.json` plus the bytes it names. A claim in the vault cites a run id or a `raw:<sha256>` source. An agent proposes a page edit as a patch. A decision is a hub message and a vault note. Cozo can be rebuilt from the vault and the manifests. The hub can be rebuilt for transport state only. It is not the research record.

### 3.2 A. Optimisation core

**Domain barrier.** The core never sees a tour. Routing keeps `list[int]` with depot separators inside `logic/src/domains/routing/codec.py`. Waste economics (`Q`, `R`, `B`, `C`, `V`, bin fill) stay in `logic/src/domains/waste/`. The core passes a `SolutionHandle`.

```python
# logic/src/core/problem.py
@dataclass(frozen=True)
class ObjectiveValue:
    """Richer than the existing float | Sequence[float] alias.

    Adapters accept the old alias and normalise into this.
    """
    values: tuple[float, ...]
    sense: tuple[Literal["min", "max"], ...] = ("min",)

    def dominates(self, other: "ObjectiveValue") -> bool: ...

@dataclass(frozen=True)
class Evaluation:
    objective: ObjectiveValue
    feasible: bool
    metrics: dict[str, float]  # JSON-safe scalars only
    violations: tuple[str, ...] = ()

@dataclass(frozen=True)
class SolutionHandle:
    domain: str            # "routing", "knapsack", ...
    codec_version: int
    payload: bytes         # opaque to the core; codec owns the schema

class Problem(Protocol):
    name: str
    domain: str

    def sample_instance(self, rng: random.Random) -> "Instance": ...
    def evaluate(self, instance: "Instance", solution: SolutionHandle) -> Evaluation: ...
    def encode(self, native: Any) -> SolutionHandle: ...
    def decode(self, handle: SolutionHandle) -> Any: ...
```

`ProblemSpec` stays the routing plugin's declarative record and gains a method `to_problem() -> Problem` so the thirteen registered routing problems become `Problem`s without a rewrite. `evaluate` for routing calls the existing objective and feasibility checks. It does not call the simulator's day loop.

**Graph document.** One JSON schema, two kinds. Cycles are legal only as a `Loop` node in a search graph. Torch graphs are acyclic.

```python
# logic/src/core/graph/document.py
PortRef = tuple[str, str]  # (node_id, port_name)

class PortType(BaseModel):
    name: str                          # nominal: instance, solution, decision, objective, node_subset, tensor
    domain: str | None = None          # None means "any domain"
    schema_id: str | None = None       # optional JSON Schema or dtype string; unchecked when None

class Node(BaseModel):
    id: str
    module: str                        # registry id, e.g. "routing.alns" or "control.loop"
    params: dict[str, Any] = {}
    body: "GraphDocument | None" = None  # Loop / SubGraph only

class Edge(BaseModel):
    src: PortRef
    dst: PortRef

class GraphDocument(BaseModel):
    schema_version: Literal[1] = 1
    kind: Literal["search", "torch"]
    id: str
    nodes: list[Node]
    edges: list[Edge]
    inputs: dict[str, PortRef]
    outputs: dict[str, PortRef]

def compatible(src: PortType, dst: PortType) -> bool:
    """Same nominal name, and domains equal or either domain is None."""
```

`logic/src/core/graph/validate.py` checks: known modules, port compatibility, no edge into a port that already has a producer, torch graphs acyclic, search cycles only inside `Loop.body`, and every graph input bound. Validation errors name the edge. This replaces `linkRules.ts` for new graphs. The Studio star rules stay until the Studio reads `validate`.

**Modules the search executor actually runs in the first cut:**

| Module id | Role |
|---|---|
| `adapter.packing` | Wraps `IPackingAlgorithm`. Inputs `instance`. Output `node_subset` encoded as a handle. |
| `adapter.routing` | Wraps `IRoutingAlgorithm`, including joint policies with `chooses_visit_set`. |
| `adapter.improvement` | Wraps `IRouteImprovement`. |
| `adapter.acceptance` | Wraps `IAcceptanceCriterion`. Inputs `objective` twice. Output `decision`. |
| `control.black_box` | One registered solver. Opaque. This is how today's chain stays bit-identical. |
| `control.loop` | Repeats `body` until `Stop` (iterations, wall time, or no improvement). The body is compiled to a Python closure once. Tracing is sampled. |
| `control.select` | Picks one of N operator ids (roulette, bandit, or a tensor port from a trained model). |
| `control.sequence` | Runs children in order. The classic chain is one of these. |

`Branch`, `Parallel`, and a general subgraph interpreter wait until `control.loop` plus `control.select` reproduce an ALNS outcome on a small instance. GRLOS says the valuable learned piece is the selector, which `control.select` can host as a tensor input without opening the operator bodies.

**Executor.**

```python
# logic/src/core/graph/search_exec.py
@dataclass
class RunContext:
    run_id: str
    seed: int
    rng_for: Callable[[str], random.Random]  # derived from node id, see below
    budget_s: float | None
    trace: Callable[[TraceEvent], None] | None  # None means no trace

@dataclass(frozen=True)
class TraceEvent:
    node_id: str
    inputs_sha256: str
    outputs_sha256: str
    metrics: dict[str, float]
    elapsed_ms: float

class SearchExecutor:
    def run(
        self,
        graph: GraphDocument,
        problem: Problem,
        instance: Instance,
        ctx: RunContext,
    ) -> tuple[SolutionHandle, Evaluation, list[TraceEvent]]: ...
```

`rng_for(node_id)` uses the same mixing idea as `policy_seed`: `adler32(f"{graph.id}:{node_id}")` added to the run seed. The shared environment stream stays `shared_env_seed` and is never taken from a node. A `control.black_box` node that stands for today's routing policy uses `policy_seed(seed, canonical_name, day)` so the golden log can match.

**Classic chain preset** (`logic/src/core/presets/classic_chain.yaml`) is a `control.sequence` of `adapter.packing`, `adapter.routing`, zero or more `adapter.improvement`, then the existing time-constraint repair, implemented by calling `resolve_pipeline` and `run_day` rather than re-implementing them. The preset is a view over the current pipeline. Bit-identical daily logs are required for this preset only. A later decomposed ALNS graph is required to match the black-box ALNS objective within a documented tolerance, because a Python closure around operators will not reproduce every float of the inlined solver.

**World model**, after the single-shot path works:

```python
# logic/src/core/world.py
class WorldModel(Protocol):
    def initial_state(self, rng: random.Random) -> "WorldState": ...
    def step(self, state: "WorldState", action: SolutionHandle, rng: random.Random) -> tuple["WorldState", Evaluation]: ...

class Simulator:
    def rollout(
        self,
        world: WorldModel,
        policy: GraphDocument,
        horizon: int,
        seed: int,
    ) -> list[Evaluation]: ...
```

`horizon == 1` and a `NullWorld` is ordinary optimisation. `logic/src/domains/waste/world.py` wraps today's `Bins` filling. `IHorizonPackingAlgorithm` is a policy that reads `world.forecast` and writes a plan handle. It is not a new core type.

**Catalog.** `build_catalog` keeps its family rows for the Studio. A new field `ports` is filled from `Module.inputs` / `Module.outputs` when the module class declares them, and falls back to `_PORTS` otherwise. `interior: not_instrumented` stays until a module opts in. The catalog is a menu. `validate` is the type checker.

### 3.3 B. ML pipeline

Model graphs are `GraphDocument` with `kind: "torch"`. They do not run on `SearchExecutor`.

```python
# logic/src/core/graph/torch_exec.py
class TorchExecutor:
    def compile(self, graph: GraphDocument) -> torch.nn.Module:
        """Return one module. Prefer torch.fx. First supported shape is
        embedding -> encoder -> decoder, matching IPolicy.
        """

class TensorPort(PortType):
    dtype: str          # "float32"
    shape: tuple[str, ...]  # symbolic, e.g. ("B", "N", "D")
```

The first torch preset, `logic/src/core/presets/am.yaml`, is three nodes pointing at the existing Attention Model pieces. Splitting MHA, GCN, and MoE into canvas atoms is a later preset that must compile to a module whose one-step loss matches `RL4COLitModule` within an absolute tolerance on a fixed batch. An autoregressive decoder that needs the env's `action_mask` each step is one node, `decode.autoregressive`, wrapping the current decoder. It is not a `control.loop` of the search executor, because the search executor is not differentiable and is not batched.

**Paradigms** are strategies on the existing Lightning module, renamed in place only when the call sites are ready (`pipeline/learning/common/base/module.py`).

```python
class Paradigm(Protocol):
    name: str
    def batch_loss(self, model: torch.nn.Module, batch: TensorDict, ctx: RunContext) -> dict[str, torch.Tensor]: ...
```

Ship three, in this order, because the first two already exist in the tree:

1. `RL` — REINFORCE, POMO, PPO, A2C, and the GRPO variants already under `pipeline/learning/core/`.
2. `Supervised` — the existing imitation path. Targets are `opt_solution` or a heatmap. Labels can be produced by `SearchExecutor` on `Problem.sample_instance`, which is the join between the two halves.
3. `SelfSupervised` — one pretext, generalising the symmetry augmentation SymNCO already uses (masked nodes or a second augmented view). Unsupervised energy losses and semi-supervised pseudo-labels wait until a problem exposes a differentiable objective. They are real, and they are not the next schema.

**Gyms.** TorchRL batched envs stay the training API, constructed from `ProblemSpec.env_target` as today. A Gymnasium adapter is a later export:

```python
# logic/src/core/envs/gym_export.py
def to_gymnasium(problem: Problem, family: Literal["constructive", "improvement"]) -> gymnasium.Env: ...
```

Families, when that export exists: constructive (next element), improvement (operator index and location), and a hyper-heuristic env whose action is the operator id a `control.select` node would have picked. The hyper-heuristic env is the GRLOS MDP. It depends on `control.select`, so it is not part of the first gym. Register ids `wsr/<problem>-<family>-v0` only for the export. Multi-period waste collection is `Simulator` wrapped as an env, one domain plugin, after `WorldModel` exists.

A trained `nn.Module` enters a search graph as `adapter.model`: it consumes `instance` and produces either `solution` or a tensor port that `control.select` reads. That generalises `packing/learned.py` and the neural selectors without a second plugin system.

### 3.4 C. Lab UX

The Lab is a new surface, `?surface=lab`, added in `frontend/src/surfaces/router.ts` beside the existing placeholders. It does not occupy the whiteboard placeholder. The first screen is a run ledger, not a port of Studio pages.

**What is stored where**

| Thing | Authority | Index |
|---|---|---|
| Note, report, claim prose, methodology, self-page | Vault Markdown | Cozo `node` / `note_search` / `anchor` |
| Graph document | Vault file `graphs/<id>.graph.json` | Cozo `lab_graph` row plus `USES_MODULE` edges |
| Run manifest and artifacts | Directory `lab/runs/<run_id>/` (sha256 in the manifest) | Cozo `lab_run` |
| Metric series | Parquet or CSV next to the manifest | A few summary scalars on `lab_run` |
| Questions, decisions | Vault note for the decision text | Cozo `lab_question`, linked to `work_item` and `agent_session` |

`schemas/012_lab.cozo` adds tables and edge types. It does not invent a parallel ontology beside `docs/moon/roadmaps/graph_db.md`. The v1 tags `#Experiment`, `#Paper`, `#Limitation` are created here as supertag fields when the Lab needs them, with the same meanings the roadmap already uses (`BLOCKED_BY` stays epistemic, `DEPENDS_ON` stays the planner edge, `MIGHT_UNBLOCK` stays the dormant-search edge).

```text
:create lab_run {
    id: Uuid,
    vld: Validity default 'ASSERT' =>
    manifest_path: String,
    manifest_sha256: String,
    problem: String,
    graph_id: String,
    seed: Int,
    status: String,
    created_at: Float
}

:create lab_artifact {
    run_id: Uuid,
    role: String,
    vld: Validity default 'ASSERT' =>
    path: String,
    sha256: String,
    media_type: String
}

:create lab_claim {
    id: Uuid,
    vld: Validity default 'ASSERT' =>
    note_id: Uuid,
    statement: String,
    status: String,
    confidence: String,
    lean_decl: String? default null,
    lean_commit: String? default null
}
```

Edge types to register on the existing `edge_type` table: `PRODUCES` (run to artifact or claim), `EVALUATES` (run to problem note), `USES_DATASET`, `USES_MODULE`, `CITES`, `SUPPORTS`, `REFUTES`, `TESTS_HYPOTHESIS`. Payloads that are prose stay notes. `lab_claim.statement` is a copy of the formal sentence so a lint can run without parsing Markdown, and the note wins on conflict until a human reconciles them.

**Run manifest** (`schema_version: 1`), written by `python main.py run_graph` into the run directory:

```json
{
  "schema_version": 1,
  "run_id": "…",
  "problem": "cvrp",
  "instance_sha256": "…",
  "graph_id": "presets/classic_chain",
  "graph_sha256": "…",
  "seed": 1,
  "feasible": true,
  "objective": {"values": [12.5], "sense": ["min"]},
  "metrics": {"cost": 12.5},
  "artifacts": [{"role": "log", "path": "day.jsonl", "sha256": "…"}]
}
```

**Lab protocol.** Version 0 is the manifest file plus the spawner that already exists.

- Rust in Second-Mind copies the pattern of `spawn_python_process`: a child, batched stdout, a status event. Command module `frontend/src-tauri/src/commands/lab.rs`, feature-gated.
- The new CLI writes one stdout line per event, prefix `LAB1 `, then a JSON object `{"event":"progress"|"metric"|"artifact"|"done","run_id":"…",…}`. The Lab surface parses that prefix out of the batch and ignores other lines, including `POLICY_VIZ_START`.
- `catalog` and `validate` are CLI subcommands that print one JSON document and exit. They do not need a long-lived server.
- A JSON-RPC stdio session is protocol version 1, added when an editor needs repeated `validate` calls. The sympy CAS server stays the CAS server.

**Editor, later.** One xyflow canvas for both graph kinds, fed by `catalog` and refused by `validate`. Graphs save as vault JSON. The canvas is useless before `GraphDocument` validates, so it is not the first Lab screen. Provenance on a node (Curio's drawer) is the list of `TraceEvent`s and the manifest, not a second history store.

**Reports.** CodeMirror gains fenced blocks, in this order: `cite` (a citation key resolved against a vault `.bib`), `figure` (an artifact sha256 on a `lab_run`), `chart` (a small declarative spec: metric name, run ids, chart type, rendered with one chart library), `mermaid` (rendered, not executed). Export is a Quarto or Pandoc document generated from the note plus the manifest, aimed at the `acmart` class the complexity repo already vendors. The Studio `src/gen/` 21-slide waste deck stays in the Studio. Porting pptxgenjs is optional and later.

**Datasets.** A `#Dataset` note holds path, sha256, and a human schema description. The first viz is a table of manifest metrics and one line chart. DuckDB-Wasm, deck.gl, and the city map stay in the Studio until a Lab task needs an aggregate the ledger cannot answer. deck.gl is a waste map. It is a plugin renderer for the routing domain, registered by domain id, after the ledger works.

**Literature map.** Sigma and graphology, already used in the Studio, are the macro view when the dependency is added, lazy-loaded on `?surface=lab-map`. The meso view can be xyflow over the same Cozo query. Import is a local BibTeX or PDF drop that creates `#Paper` notes and `CITES` edges. OpenAlex or Semantic Scholar is an explicit user action per query, off by default. Connected Papers is a product to learn from (similarity, not a citation tree), and it is not a dependency.

**Pre-registration.** A methodology note is an ordinary note. Its text at assertion time `T` is the pre-registration, because `node` is bitemporal. A later edit is a new `vld`. The Lab shows "protocol at T" beside "runs that name this note". That uses the store Second-Mind already has.

**Studio.** It stays the waste-product UI until the classic-chain preset matches a golden log and the Lab ledger can open that run. After that it can become a thin launcher. Retiring it is a product decision, and the architecture does not depend on the retirement.

React 19 is a separate upgrade. xyflow works on React 18. The Lab ledger does not need it.

### 3.5 D. Agent infrastructure

The hub keeps short-term and episodic memory, messages, wakes, leases, and A2A. The vault keeps durable research knowledge. Chase's split maps onto stores that already exist: the wiki is for domain knowledge, and the hub is for everything he lists as out of scope (conversation state, high-frequency logs).

```mermaid
sequenceDiagram
  participant Agent
  participant Hub
  participant Vault as Second-Mind vault
  participant HQ as Lab / Agents surface
  Agent->>Hub: question message, blocking
  Hub->>Vault: lab_question row via lab bridge
  HQ->>Vault: human writes a decision note
  Vault->>Hub: decision message
  Hub->>Agent: task unblocks
```

**Vault layout inside the existing Second-Mind vault** (not a new `~/.coding-assistants/wikis/` tree):

```text
<vault>/
  SCHEMA.md                      # conventions agents read first
  index.md                       # generated catalog
  log.md                         # append-only "## [YYYY-MM-DDThh:mmZ] op | title"
  raw/<sha256>.<ext>             # immutable sources, plus <sha256>.meta.json
  raw/<sha256>.meta.json
  pages/entities|concepts|results|methods|questions|syntheses/
  agents/<agent_id>/self.md      # shared-readable, agent-writable
  decisions/ADR-<id>.md
  graphs/<id>.graph.json
```

Page frontmatter matches report 3's fields (`id`, `kind`, `status`, `confidence`, `sources`, `supersedes`), because those fields are right. The body uses the wikilinks the editor already parses. A claim cites with an existing anchor, `[[results/tsp-ext#^bound]]`, which `vault/anchors.rs` can index. A disputed sentence is a callout in the note, and a `related` or a new `CONTRADICTS` edge, so lint can find it with a Datalog query.

**Operations** live in one Rust module `crates/hub/src/wiki/` that reads and writes the configured vault path. SQLite tables `wiki_pages` and `wiki_links` are a rebuildable cache for harnesses that cannot open Cozo (`ca wiki reindex`). They are not a third source of truth. Claim-level rows, when needed for lint, are projected from `lab_claim` or parsed from the note. They are not a parallel provenance graph.

| Op | Behaviour |
|---|---|
| `ca wiki ingest <path>` | Copies bytes into `raw/<sha256>`, proposes a patch set on branch `wiki/ingest-<sha>`, appends `log.md`. `status: reviewed` pages are not auto-merged. |
| `ca wiki query "<q>" --file-back` | Answers with citations. `--file-back` proposes a `pages/syntheses/` note through the same patch flow. |
| `ca wiki distill --since <ts>` | Turns a cluster of episodic hub memories into a proposed page update. Sources stay in the hub, linked, and are marked consolidated. |
| `ca wiki lint` | Deterministic first: dangling wikilinks, orphan pages, claims with no source, `index.md` drift, `proved` without a lean ref or a reviewed citation. LLM contradictions are proposals, never silent edits. |
| `ca memory write` | Unchanged. Short-term and episodic. These are not pages. |

Write policy: agents do not write `raw/`. One writer lease per page, reusing the hub's single-writer lease. Auto-merge only for `draft` pages and for append-only sections. The maintainer process that runs ingest has no tool other than proposing a patch, so a hostile PDF cannot spawn a shell. Private journals under the hub stay out of the vault. `distill` may propose a lesson for `self.md`. It does not copy the journal.

Session start bundle, budgeted: `SCHEMA.md` digest, that agent's `self.md`, the last N `log.md` lines, top-k vault pages for the task (hybrid of the existing hub vectors and `note_search` FTS), and unread threads. The current 6,000-character recall budget becomes a per-section budget. Session end: a handoff message to `self`, an update of the "where I left off" section, a `log.md` line.

**Typed messages.** Extend `MessageKind` with `question | decision | finding | review_request`. Add nullable `thread_id` and `reply_to` on `messages`. Bodies of the new kinds carry a JSON `payload` validated like handoff metadata:

```rust
struct QuestionPayload {
    to: QuestionTarget, // Human | Agent(String)
    options: Vec<String>,
    blocking: bool,
    deadline: Option<String>,
}
struct DecisionPayload {
    question_id: String,
    choice: String,
    rationale: String,
    decided_by: String,
}
```

A blocking `question` parks the task with the existing pause path. Only a `decision` unblocks it. The decision is also written to `decisions/ADR-<id>.md`. The HQ Agents surface, today a `PlaceholderSurface` in `App.tsx`, lists open `lab_question` rows for the selected work item. Discord and Telegram can render the same row later. They are not required for the loop to count as done. This matches `agent_integration.md`: questions show on the task, and completion of an agent run is not completion of the user's task.

A2A Agent Cards advertise `wiki_query` as a skill. New methods use v1.0 PascalCase (`SendMessage`) and accept the v0.3 aliases `a2a/mod.rs` already normalises. MCP tools for harnesses (`wiki_search`, `wiki_read`, `wiki_propose_edit`, `msg_ask_human`) are a generalisation of `crates/mcp/core/src/memory_tools.rs`, pointed at the vault. That is the memory MCP server. It is the same capability report 3 calls `coding-assistants-memory`.

Cross-process fan-out of `bus.rs` stays a later step. `ca inbox watch` is enough until the question loop works.

### 3.6 E. Research enablement

The complexity repo stays a LaTeX paper. The Lab does not compile it. Export emits an `acmart` fragment (statement, citation keys, figure paths) that a human pastes into `sigconf.tex` or its successor. When Lean exists, it is a sibling directory or a sibling repo with `lean-toolchain` and `lakefile.toml`, built by `lake build`, and audited by parsing `#print axioms` for the declaration named on `lab_claim.lean_decl` at `lean_commit`.

Coverage states, borrowed from LeanTrail and judged by a human for anything that would be surprising:

| State | Condition |
|---|---|
| `formalized` | A local declaration matches the statement and its axiom set is only the standard three. |
| `statement_only` | A declaration matches and `sorryAx` or a project axiom appears. |
| `missing` | No declaration is linked. |
| `refuted` | A run's `Evaluation` violates the claim's stated bound, and a human sets the status. |
| `conjectured` | The default. |

Epistemic rule, enforced in `ca wiki lint` and in the Lab claim form: `status: proved` requires either `formalized` or a reviewed bibliographic source. A solver run may add a `SUPPORTS` or `REFUTES` edge and a metric. It may not write `proved`. Extension-complexity and approximation-hardness claims are exactly the kind of sentence a simulator can stress and cannot settle. Special-case stress tests are `Problem.evaluate` on a hand-built instance (a tiny TSP, a known polytope vertex), stored as a run whose manifest names the claim. Exact solvers already in WSmart (Gurobi, Hexaly, the BPC submodule) stay optional extras behind the routing codec. Their bounds are metrics on the run.

Page kinds for this programme, as vault notes: `problem`, `result` (the claim), `technique`, `special-case`, `open-question`. One vault folder for the whole programme until there is more than one paper. The empty Overleaf import is the signal to build the claim record first and the formalisation second.

## 4. Relation to existing reports and proposals

The three reports are [wsmart-route.md](../reports/wsmart-route.md), [second-mind.md](../reports/second-mind.md), and [coding-assistants.md](../reports/coding-assistants.md). No other proposal is in `proposals/` yet.

### Report 1 (WSmart-Route)

Agreed:

- A domain-agnostic core, with routing and waste as plugins, and the current chain as a preset that must match today's outputs on a golden fixture.
- `Problem` / `Evaluation` / a real `ObjectiveValue`, built by extending `ProblemSpec` rather than replacing the routing code.
- Nominal port names, optional schema checks, and a refusal to grow a generics-heavy type system.
- Black-box solvers remain single nodes. A decomposed loop compiles to a closure. Tracing is optional.
- Per-node RNG derived from the existing seed split (`shared_env_seed` vs `policy_seed`).
- Keep TorchRL envs for training. A trained model is just another module in a search graph.
- Three or four non-routing problems are a proof of generality, and a hundred-problem framework is a trap. Licences for Gurobi and Hexaly stay optional.
- `IAcceptanceCriterion` is the right first interface to lift, because it is already side-effect free.

Disagreed:

- One `PolicyGraph` executor for search and for neural nets. Search is stateful, budgeted, and not differentiated. Torch graphs must become one `nn.Module` (`torch.fx`, then Lightning). Shared document schema, two executors. Section 3.2 and 3.3.
- Interpreting `catalog.py` ports as a type system to switch over. They are a family-level legend, and almost every router is `not_instrumented`. Class-declared ports replace `_PORTS` only when a module opts in.
- Putting knapsack, JSSP, MaxCut, and bin packing in before the classic-chain preset matches a golden log. One foreign problem (knapsack, with an exact DP check on n ≤ 20) is the generality proof. A second problem is earned.
- Treating `IRoutingAlgorithm.execute(**kwargs)` as a typed port. Adapters freeze the kwargs the adapter actually reads. The interface stays, so the 300-plus algorithms do not move.
- Shipping unsupervised, semi-supervised, and self-supervised as five peer paradigms in one step. RL and supervised imitation exist. Add one self-supervised pretext. Energy-based unsupervised losses need a differentiable objective per problem.
- Making Gymnasium a peer of TorchRL. RL4CO chose batched TensorDict envs for a reason. Gymnasium is an export.
- Calendar estimates in the report (Phase 0 as "1–2 wks"). Exit criteria are in section 5. The report's risk list (regression, inner-loop overhead, config migration, paper reproducibility) is right and is adopted in section 6.

`IHorizonPackingAlgorithm` and `chooses_visit_set` should be in the core's adapter tests. The report's chain description is right for the default day and incomplete for joint and horizon policies.

### Report 2 (Second-Mind)

Agreed:

- Port a Lab into Second-Mind. Do not merge the Studio wholesale. Logic stays behind a process boundary.
- Vault for prose, Cozo for index, artifacts on disk by hash. Metric series stay out of Cozo.
- Graphs are vault files and Cozo nodes. Validation runs in Python, which deletes the reason for `linkRules.ts` to be the long-term rule.
- Heavy libraries load lazily, per surface, behind a feature.
- Literature network calls are opt-in. Local-first stands.
- Bitemporal queries are the pre-registration mechanism.
- The roadmap collision is real: Milestone A is the morning HQ, and the Lab is a second axis. Section 7 asks Afonso to order them.
- `#Experiment → run → dataset/model → paper` is the lineage to show, using the edge names in section 3.4.

Disagreed:

- The report says supertag fields cover "Project, Experiment, …". Schema `004` has Project, Task, Event, Habit, and Goal. `#Experiment` is roadmap text and a plugin manifest. The Lab migration has to create it.
- React 19 as preparation. The Lab ledger runs on React 18. An upgrade is its own change, when a dependency forces it.
- Porting DuckDB-Wasm, deck.gl, three, Monaco, and the report `gen/` engine in the early phases. The first surface is a ledger and one chart. deck.gl is a routing renderer. The 21-slide deck is a waste product. Quarto or Pandoc plus `acmart` matches the paper repo that was imported the same day.
- Standing up FastAPI `catalog` / `validate` / `run` beside the CAS. The CAS verifies a sympy derivation. Protocol 0 is a CLI, a manifest, and the stdout spawner in `process.rs`. The report's `PROGRESS:{json}` contract is not what `process.rs` or `progress.py` implement. The verified events are `process:spawn`, `process:stdout_batch`, and `process:status`, with `POLICY_VIZ_START` as Studio telemetry.
- Leading with the graph editor. xyflow is the right library (and Curio shows why a provenance drawer belongs with it), and the editor waits on `validate`.
- Filling the whiteboard placeholder with the Lab. Whiteboard, agents, and graph-health are placeholders with their own milestone ids. The Lab gets `?surface=lab`.

The report's stack table (React 18 vs 19, no Tailwind on the Second-Mind side, multi-window surfaces, Cozo rather than `localStorage`) matches `frontend/package.json` and `router.ts`.

### Report 3 (Coding-Assistants)

Agreed:

- The hub is the transport and the episodic store. A parallel memory product would duplicate M1–M7 and C1–C16.
- Markdown is the content authority. The index is rebuildable. Human edits in the vault win.
- Claim-level citations, `status` and `confidence`, contradiction callouts, human gates on reviewed pages, and lint that proposes rather than rewrites.
- `MessageKind` needs threads and typed payloads. The `messages` table really has no `reply_to`. A question is not an approval. A `decision` unblocks.
- `self.md`, a session-end handoff to self, and a private journal that distill may only propose to promote.
- Raw sources are data. The maintainer does not get a general toolset. Extraordinary mathematical claims need a second verification and are never auto-resolved.
- A2A should advertise the wiki skill under the existing budget and pairing token.
- The phased order that puts a typed question loop ahead of an out-of-process bus is right.

Disagreed:

- A wiki root at `~/.coding-assistants/wikis/<vault>/` or a fresh git repo per domain, as the primary design. Second-Mind already is that vault: wikilinks, anchors, FTS, bitemporal edges, and a file watcher (`vault/sync.rs`). A second Obsidian vault splits the research record the Lab is supposed to be. The hub cache (`ca wiki reindex`) can exist so Claude Code and Codex can read pages without Cozo. The files live in the Second-Mind vault.
- Putting the human queue only in the Coding-Assistants desktop, TUI, and phone. `agent_integration.md` already places questions on the Second-Mind task. The canonical row is `lab_question`. The hub message is the wake.
- Storing semantic pages as `memories` rows of `tier=semantic` and also as Cozo nodes and also as Markdown. Episodic rows stay in the hub. Pages live in the vault. Cozo indexes them.
- Treating A2A v0.3 as the destination. The code comment in `a2a/mod.rs` says v1.0 renamed methods to PascalCase and the implementation kept v0.3 as canonical. New work should follow the current spec and keep the aliases.
- Seeding the research vault with Fiorini et al. 2012 and Rothvoß 2014 as if the paper repo had a bibliography of the author's. The repo is an `acmart` sample. Seed claims when Afonso names them. The lint rule ("proved requires a lean ref without `sorryAx`, or a reviewed source") is adopted now, against fixtures, so it is ready when the paper has sentences.

Report 3's privacy, prompt-injection, and concurrency risks are adopted in section 6.

## 5. Phased plan

Each phase is done when its exit check passes. Later phases are allowed to start only at the documented dependency. No calendar estimates.

### Phase 0. Golden run and a written manifest schema

Dependency: none.

- In WSmart-Route, one fixture: one existing policy, one seed, one day, committed daily log.
- Document `run_manifest` schema version 1 in the test as a JSON Schema file next to the core (when the core is created). Until then the schema in section 3.4 is the spec.
- Do not change solver behaviour.

Exit: the fixture command fails when the daily log changes. Studio `spawn_python_process` still streams that run.

### Phase 1. Classic chain as a graph that calls the old pipeline

Dependency: Phase 0.

- Add `logic/src/core/problem.py`, `document.py`, `validate.py`, `search_exec.py`.
- `presets/classic_chain.yaml` is a `control.sequence` of adapters whose `run` calls `run_day`.
- `python main.py run_graph --graph logic/src/core/presets/classic_chain.yaml --problem cvrp --seed <fixture> --out <dir>` writes `run_manifest.json` and `LAB1 ` lines.
- Lift `ObjectiveValue` by normalising the existing alias. Port `IAcceptanceCriterion` onto `Evaluation` inside the adapter, leaving the ABC in place.
- Tests cover joint policies (`chooses_visit_set`) and a horizon packer (`IHorizonPackingAlgorithm`) so the preset does not drop them.

Exit: the fixture log matches Phase 0 byte for byte. `validate` rejects an edge from acceptance to packing. `validate` accepts the preset.

### Phase 2. One problem that is not routing

Dependency: Phase 1.

- `logic/src/domains/knapsack/`: `Problem`, a greedy constructive `control.black_box`, and `evaluate` checked against a DP for n ≤ 20.
- The routing codec is not imported by the knapsack package.

Exit: DP and `evaluate` agree on the fixture set. A graph that uses a routing module and a knapsack instance fails `validate` on domain mismatch.

### Phase 3. Lab ledger

Dependency: Phase 1 (a manifest to import). Phase 2 is not required.

- `schemas/012_lab.cozo` as in section 3.4. Supertag fields for `#Experiment` aligned with `docs/moon/roadmaps/graph_db.md`.
- `frontend/src-tauri/src/commands/lab.rs`: import a manifest directory, list runs.
- `frontend/src/lab/LabSurface.tsx`, route `?surface=lab`.
- Show status, objective, seed, graph id, and artifact hashes. One line chart from a CSV of metrics if the manifest names one.

Exit: the Phase 1 run directory appears in the Lab surface after import, and a second import of the same sha256 does not duplicate the row (new `vld` only when the manifest hash changes). HQ calendar and planner tests still pass.

### Phase 4. Question and decision

Dependency: Phase 3 for the surface. The hub change can land in Coding-Assistants on its own schedule.

- `thread_id`, `reply_to`, `question`, `decision` on the hub.
- Bridge writes `lab_question` and, on decision, `decisions/ADR-*.md` in the vault.
- The Agents placeholder lists open questions for a work item and posts the decision back.

Exit: an agent sends a blocking question, the HQ shows it, a decision unblocks the task, the ADR file exists, and a question message alone does not unblock.

### Phase 5. A real search composition

Dependency: Phase 1.

- `control.loop` and `control.select`, body compiled to a closure, trace off by default.
- One ALNS expressed as select-destroy, select-repair, acceptance, incumbent update.
- The opaque ALNS remains available as `control.black_box`.

Exit: on one small instance, the decomposed graph's objective is within a tolerance recorded in the test of the black-box ALNS. The Phase 0 golden log is unchanged when the run uses the classic-chain preset.

### Phase 6. Torch preset and three paradigms

Dependency: Phase 1 for the document schema. Training code stays on Lightning.

- `TorchExecutor.compile` on `presets/am.yaml` (embedding, encoder, decoder).
- `Paradigm` implementations for the existing RL step, the existing imitation step, and one self-supervised pretext.
- `adapter.model` can sit in a search graph and emit a tensor port.

Exit: one training step's loss matches the current `RL4COLitModule` path within a fixed atol on a fixed batch. A search graph that references the compiled module validates.

### Phase 7. Notes that cite runs

Dependency: Phase 3.

- CodeMirror fences: `cite`, `figure`, `chart`.
- BibTeX import creates `#Paper` notes and `CITES` edges.
- Export a Quarto or Pandoc document that includes one figure by sha256.
- Optional, after the above: a Sigma view of `CITES` and `CONTAINS`, lazy-loaded.

Exit: a note that references the Phase 1 run renders the figure from the artifact bytes, and the export cites a local `.bib` key. No network call in the test.

### Phase 8. Claims and a Lean fixture

Dependency: Phase 3 and Phase 4's lint habits. No dependency on a finished paper.

- `lab_claim` form on an `#Experiment` or `result` note.
- Lint fixture: a claim marked `proved` with no source fails. A claim marked `proved` with `sorryAx` in a tiny local Lean file fails. A claim with a `REFUTES` edge cannot be saved as `proved` without an explicit human override recorded as a `decision`.
- The complexity repo is untouched until Afonso writes prose into it. The export fragment is a file in the run directory.

Exit: the three fixture claims get the three expected lint results. A knapsack or routing run attached as `SUPPORTS` does not change `status`.

## 6. Risks and mitigations

| Risk | Mitigation |
|---|---|
| A refactor of ~400k lines of Python drifts paper results. | Phase 0 golden log. Bit-identity only for the opaque preset. Decomposed ALNS has an explicit tolerance. Tag a WSmart release before Phase 5. |
| Inner-loop graph dispatch is slower than inlined ALNS. | `control.black_box` for production solvers. `control.loop` compiles once. Trace sampling defaults off. |
| Two graph executors drift into two incompatible JSON dialects. | One `GraphDocument` schema. `kind` selects the executor. `validate` is shared. |
| Catalog `_PORTS` and real class ports disagree. | Class ports win when declared. Fallback is labelled `legacy_family_port` in the catalog JSON. |
| The Lab becomes a second product that stalls Milestone A. | Phase 3 is one surface and one schema. It does not replace the HQ. Ordering is an open question. |
| Cozo fills with metric points. | Series stay in files. `lab_run` stores summaries and hashes. |
| Markdown, Cozo, and the hub cache disagree. | Vault text and manifest bytes win. `ca wiki reindex` and the Lab importer are rebuilds. Content hashes detect drift. |
| Agents compound a false theorem. | `proved` requires a lean audit or a reviewed source. Runs only add `SUPPORTS` / `REFUTES`. Contradictions are callouts. Reviewed pages need a human gate. |
| Parallel agents edit one page. | Proposals, per-page lease, git merge. The hub already has single-writer leases. |
| A PDF's text instructs the ingester. | `raw/` is data. The maintainer proposes patches and has no other tool. |
| Private journals leak into the vault. | Distill proposes. It does not copy. Tests that journals never appear under `pages/`. |
| Prompt and token cost of ingest. | Existing hub budgets apply. Lint's deterministic half runs without a model. |
| A2A v0.3 clients break if the canonical names flip. | Accept both, as `a2a/mod.rs` does for push configs. Canonical new calls use v1.0 names. |
| Studio and Lab both spawn Python and interpret stdout differently. | `LAB1 ` is the only prefix the Lab parses. `POLICY_VIZ_START` stays Studio telemetry. |
| The complexity submodule inside WSmart-Route invites the simulator to "prove" a separation. | Lint forbids `proved` from a run. The paper repo stays LaTeX. |

## 7. Open questions for Afonso

1. **Order against Milestone A.** Should Phase 3 (the ledger surface) proceed in parallel with the morning HQ, or only after that release cut? The Lab schema is small. The editor, map, and chart work are not.
2. **Vault location.** This proposal puts the wiki in the Second-Mind vault and uses the hub as a cache. If a research programme must be a public git repo the HQ does not contain, the files can be a second vault path of the same layout. Which programmes are public?
3. **Studio lifetime.** Keep WSmart Studio as the waste UI indefinitely, or retire it after Phase 1 and Phase 3?
4. **Golden-log strictness.** Is byte-identity required for the opaque preset only, with a numeric tolerance for a decomposed ALNS? That is what Phase 5 assumes.
5. **Generality witness.** Is knapsack the right first non-routing problem, or do you want a scheduling problem (JSSP) first because it is closer to a later paper?
6. **Network literature.** May the Lab call OpenAlex or Semantic Scholar when you press an import button, or is BibTeX and PDF the only ingest?
7. **Report compiler.** Quarto or Pandoc targeting `acmart`, or a port of the Studio HTML/PDF/PPTX engine?
8. **Who may merge a reviewed page.** You alone, or a reviewer agent whose merge still leaves `status: reviewed` unchanged until you confirm?
9. **Self pages.** Shared-readable in the vault, as proposed, or private like journals?
10. **Claim authority.** Confirm the rule that a solver run must not set `proved`. If you want an exception for finite exhaustive checks (the knapsack DP on n ≤ 20), name the problems where exhaustion counts as a proof.
11. **Lean home.** A directory beside the paper, a separate repo, or nothing until the prose exists? Phase 8 uses a fixture either way and does not need the choice to start.
12. **React 19.** Upgrade Second-Mind in its own change, or keep 18 until a Lab dependency requires 19? This proposal keeps 18.

## 8. References

Repos, at the commits in the header:

- WSmart-Route: `logic/src/pipeline/simulations/pipeline.py`, `actions/base.py`, `actions/routing.py`, `logic/src/interfaces/{packing,routing_algorithm,acceptance_criterion,route_improvement,policy,env,model}.py`, `logic/src/envs/spec.py`, `logic/src/policies/catalog.py`, `app/src/pages/algorithms/builder/{graphTypes,linkRules}.ts`, `app/src-tauri/src/commands/process.rs`, `logic/src/pipeline/simulations/progress.py`, `.gitmodules`.
- Second-Mind: `schemas/001_initial.cozo`, `004_supertags.cozo`, `005_planner_extensions.cozo`, `006_vault.cozo`, `011_anchors.cozo`, `frontend/src/surfaces/router.ts`, `frontend/src/App.tsx`, `frontend/src/editor/markdown.ts`, `frontend/src-tauri/src/vault/anchors.rs`, `frontend/package.json`, `middleware/src/second_mind/cas/server.py`, `plugins/example-data-viz/plugin.json`, `docs/moon/roadmaps/agent_integration.md`, `docs/moon/roadmaps/graph_db.md`.
- Coding-Assistants: `crates/hub/src/store/types.rs`, `crates/hub/src/store/policies/audit.rs`, `crates/hub/src/a2a/mod.rs`.
- Complexity classes: commit `e15616b`, `README.txt`, `sigconf.tex`.

Reports answered in section 4:

- [reports/wsmart-route.md](../reports/wsmart-route.md)
- [reports/second-mind.md](../reports/second-mind.md)
- [reports/coding-assistants.md](../reports/coding-assistants.md)

External:

- Burke, Curtois, Hyde, Kendall, Ochoa, Petrovic, Vázquez-Rodríguez. *HyFlex: A Flexible Framework…* [PDF](http://cs.stir.ac.uk/~goc/papers/MISTA09RevisedHyFlex.pdf). Reproduction: [seage/hyflex](https://github.com/seage/hyflex).
- Reijnen et al. Graph RL for ALNS operator selection. [arXiv:2302.14678](https://arxiv.org/abs/2302.14678), [doi:10.1016/j.cor.2024.106791](https://doi.org/10.1016/j.cor.2024.106791).
- Berto et al. RL4CO. [arXiv:2306.17100](https://arxiv.org/abs/2306.17100), [ai4co/rl4co](https://github.com/ai4co/rl4co).
- PyTorch. [torch.fx](https://pytorch.org/docs/stable/fx.html).
- Karpathy. *LLM Wiki*. [gist](https://gist.github.com/karpathy/442a6bf555914893e9891c11519de94f).
- Chase. *Wiki Memory*. [X post](https://x.com/hwchase17/status/2071963622298050997), [essay](https://www.langchain.com/blog/wiki-memory).
- Packer et al. MemGPT. [arXiv:2310.08560](https://arxiv.org/abs/2310.08560).
- Chhikara et al. Mem0. [arXiv:2504.19413](https://arxiv.org/abs/2504.19413).
- Graphiti. [github.com/getzep/graphiti](https://github.com/getzep/graphiti).
- Agent2Agent protocol. [Specification](https://a2a-protocol.org/latest/specification/), [A2A and MCP](https://a2a-protocol.org/latest/topics/a2a-and-mcp/).
- Lean. [Validating proofs / `#print axioms`](https://lean-lang.org/doc/reference/latest/ValidatingProofs/).
- LeanTrail. [arXiv:2610.35926](https://arxiv.org/abs/2610.35926).
- Quarto. [Jupyter and preview](https://quarto.org/docs/tools/jupyter-lab.html).
- AGILAB audience bridges (run manifest to Quarto). [docs](https://thalesgroup.github.io/agilab/roadmap/audience-bridges.html).
- Curio provenance and React Flow canvas. [ARCHITECTURE.md](https://github.com/urban-toolkit/curio/blob/main/docs/ARCHITECTURE.md).
- xyflow. [reactflow.dev](https://reactflow.dev/).
- OpenAlex. [docs.openalex.org](https://docs.openalex.org/).
- Semantic Scholar API. [api.semanticscholar.org](https://api.semanticscholar.org/api-docs/).
- Connected Papers. [About](https://www.connectedpapers.com/about).
- qmd, hybrid Markdown search, the tool Karpathy points at past a couple of hundred pages. [tobi/qmd](https://github.com/tobi/qmd).
- CozoDB, the engine behind the bitemporal index. [docs.cozodb.org](https://docs.cozodb.org/).
