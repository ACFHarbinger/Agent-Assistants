> **Imported from Second-Mind `7cc17f3`.** Keep as evidence; do not treat Tauri paths as Agent-Assistants destinations. See [second_mind_merge.md](../../../roadmaps/second_mind_merge.md).

# Report 1 (Rogue Play agent): WSmart-Route: investigation and generalisation plan

Repo: https://github.com/ACFHarbinger/WSmart-Route (HEAD `295b82e`, "Added new paper git submodule").
Local clone: a local clone of `WSmart-Route` (shallow clone, read-only; submodules not fetched).
Scope: read-only investigation. Nothing was modified or pushed.

---

## 1. Size and languages

| Lang | Files | Lines |
|---|---|---|
| Python | 2,485 | ~398k (of which `logic/src/policies/` alone is 897 files / ~172k) |
| TypeScript/TSX (app) | 424 | ~72k |
| Rust (Tauri core) | 38 | ~7.7k |
| YAML (Hydra configs) | 231 | ~7.2k |
| Markdown docs | 351 | ~107k |

Python stack: Python ≥3.10 (uv workspace: root `pyproject.toml` → member `logic/`), Hydra/OmegaConf configs, numpy/pandas/scipy, networkx, scikit-learn.
Optional `neural` extra: torch 2.13, torchrl 0.13, tensordict 0.13, torch-geometric, PyTorch Lightning, wandb. The base install has no torch, so classical solvers run without it.
Solvers/libraries: Gurobi, Hexaly, OR-Tools, PyVRP, ALNS. The C++ submodules HGS-CVRP and BPC-CPTP (`logic/src/submodules/`) and WSmart-Bin-Analysis are separate repos.
Tracking: SQLite run store (`logic/src/tracking/core/schema.sql`, `store.py`), MLflow bridge, ZenML bridge, Optuna/DEHB/Ray Tune HPO.
Quality: ruff, black, mypy, pyrefly, pytest + hypothesis, mutmut (`mutants/`), pip-audit, pre-commit.

## 2. Architecture overview

```
main.py / __main__.py           → CLI dispatch (Hydra + argparse) → logic/src/controllers/
logic/src/
  interfaces/      Protocols/ABCs: IPackingAlgorithm, IRoutingAlgorithm, IAcceptanceCriterion,
                   IRouteImprovement, IEnv, IModel, IPolicy, plus context/ dataclasses
  policies/        Classical algorithms: packing/ (~37), routing/ (~108 families: exact,
                   matheuristics, metaheuristics, hyper-heuristics, learning-guided),
                   acceptance_criteria/ (~30), route_improvement/ (~30), helpers/operators/
                   (destroy/repair/crossover/LS ...), packing_and_routing/ (joint), vectorized/,
                   catalog.py (generated module catalogue with ports, for the Studio)
  envs/            torchrl-based RL envs (RL4COEnvBase → RoutingEnv / ImprovementEnvBase):
                   ptp, cmptp, cmptptc, cmptptwtc, cvrp, tsp, atsp, op, pctsp, spctsp, pdp, irp, thop,
                   tsp_kopt; spec.py = ProblemSpec + ProblemRegistry
  models/          Neural CO models: core/ (AM, TAM, MoE, POMO-style, MatNet, MDAM, PolyNet, DACT,
                   N2S, NeuOpt, DeepACO, GFACS, GLOP, NARGNN, pointer net), subnets/ (encoders,
                   decoders, embeddings, modules, factories), meta/ (HRL manager, hypernet,
                   weight-adjustment RNN)
  pipeline/
    simulations/   Multi-day simulator: daily.py (run_day), pipeline.py (validated step order),
                   actions/ (Fill, Packing, Routing, RouteImprovement, TimeConstraint, Collect, Log),
                   states/ (initializing/running/finishing state machine), bins/ (Bins, filling,
                   prediction), checkpoints/, repository/
    learning/      Lightning RL: common/base/module.py (RL4COLitModule), core/ (REINFORCE, PPO,
                   A2C, POMO, SymNCO, imitation, adaptive imitation, GRPO variants: dr_grpo, gdpo,
                   gspo, sapo), hpo/, meta/ (HRL, bandits, multi-objective weight strategies)
    features/      train / eval / test engines (+ ZenML pipelines)
  data/            generators (waste.py), distributions (spatial + statistical), network
                   (euclidean/haversine/OSM/Google distance), datasets
  configs/         dataclass configs (Hydra structured)
  tracking/        run store, hooks, profiling, MLflow/ZenML/Lightning integrations
logic/configs/     YAML: tasks/, envs/, models/, policies/ (216 YAML files)
app/               WSmart-Route Studio (Tauri 2 + React 19), see §6
.agent/            multi-agent coordination files (bus/, tasks/, rules/, reports/). Possibly relevant to Coding-Assistants.
```

Boundary rule (`AGENTS.md` §3.3): Logic never depends on the Studio. The Studio only invokes Logic through `main.py` CLI subprocesses and reads output files.

Key CLI entry points: `python main.py gen_data …`, `train_lightning model=am env.name=…`, `eval …`, `test_sim --policies … --days 31`, `test_suite`, plus HPO/meta-train tasks (`logic/configs/tasks/*.yaml`). The `justfile` holds many recipes.

## 3. Policies and the fixed chain

### 3.1 Interfaces (`logic/src/interfaces/`)
- `packing.py` `IPackingAlgorithm.pack(context: PackingContext) -> (selected_bin_ids, SearchContext)`.
  - `PackingContext` (`interfaces/context/packing_context.py`, ~90 fields) is entirely waste-specific: `current_fill`, `accumulation_rates`, `revenue_kg`, `bin_density`, `overflow_penalty_frac`, sector clustering, calendars, Whittle/CVaR/rollout params…
- `routing_algorithm.py` `IRoutingAlgorithm.execute(**kwargs) -> (tour, cost, profit, SearchContext, MultiDayContext)`.
- `acceptance_criterion.py` `IAcceptanceCriterion.setup / accept(current_obj, candidate_obj) -> (bool, metrics) / step(...) / get_state`. It is side-effect-free and fairly generic already.
- `route_improvement.py` `IRouteImprovement.process(tour: List[int], **kwargs) -> (tour, ImprovementMetrics)`.
- `context/search_context.py` `SearchContext` is an immutable ledger with slots hard-coded to the phases: `selection_metrics`, `construction_metrics`, `acceptance_trace`, `improvement_metrics`. `SearchPhase` is an enum of those phases.

### 3.2 How the chain runs (`logic/src/pipeline/simulations/`)
- `daily.py::run_day(context: SimulationDayContext)` builds the command list from `pipeline.py::resolve_pipeline(names)` and executes the commands sequentially on one mutable `SimulationDayContext`.
  - `SimulationDayContext` is a ~70-field dataclass full of waste fields: `bins`, `overflows`, `waste_type`, `sum_lost`, `tour`, `profit`…
- `pipeline.py` already has a dataflow contract that is the seed of a graph engine:
  - `ACTION_NAMES = (fill, packing, routing, route_improvement, time_constraints, collection, logging)`
  - Each `SimulationAction` declares `reads`, `writes`, `finalizes`, `requires_final` and `timed` (e.g. `RoutingAction.reads=("bins","config","distance_matrix")`, `writes=("tour","cost",…)`).
  - `resolve_pipeline` validates a linear order with the hard-coded `_ORDER` pairs and a read-before-write check against `_PROVIDED`. Steps can be dropped, but there are no branches, loops, repeats or fan-in/fan-out (a repeated step is rejected).
- The **acceptance criterion is not a pipeline stage.** It is injected into the routing policy's config (`acceptance_criterion: {method: bmc, params: …}` inside the routing YAML; `actions/policy_config.py` builds and injects it). The metaheuristic calls it inside its own loop (e.g. `policies/routing/meta_heuristics/adaptive_large_neighborhood_search/alns_hooks.py:176`).
- **Route improvement** is a flat list (`route_improvement: [...]` in the policy YAML). `actions/route_improvement.py` applies the improvers sequentially through `RouteImproverFactory`.
- **Packing** is referenced from the routing YAML too (`packing: other/packing/pk_lookahead.yaml`). In effect a "policy" is one routing YAML that nests its packing, acceptance and improvement sections. Example: `logic/configs/policies/routing/meta_heuristics/policy_hgs_alns.yaml`.
- Routing implementations subclass `policies/routing/base/base_routing_policy.py::BaseRoutingPolicy` and implement `_run_solver(sub_dist_matrix, sub_wastes, capacity, revenue, cost_unit, values, mandatory_nodes)`. `_load_area_params` (via `load_area_and_waste_type_params`) pulls Q/R/B/C/V (capacity, revenue/kg, density, cost/km, bin volume) from area/waste-type tables. This waste economics sits in the base class of every router.
- Registries: `logic/src/utils/registry.py` (`Registry` with lazy targets, tags, `create(name, cfg)`) and generated `_manifest.py` files per stage (`gen/gen_registry_manifests.py`).
- `policies/catalog.py` already emits **typed ports** for the Studio (`_PORTS`: packing consumes `instance`, produces `selected_nodes`; routing produces `routes`; acceptance consumes `incumbent`+`candidate`, produces `decision`; operator; cut; model…). This is the natural starting point for a module-graph type system.
- `packing_and_routing/` (JGO, JSA, NDS-BRKGA) are joint policies that bypass the chain, which shows the chain is already too rigid.

### 3.3 Studio's builder
`app/src/pages/algorithms/builder/`:
- `graphTypes.ts`: `BuilderNode {uid, entryId, family, parameters}`, `BuilderEdge`.
- `linkRules.ts::linkRefusal`: star topology only. Packing, acceptance, improvement, operators and cuts may link only to a routing node.
- `exportCompositionYaml.ts`: flattens the graph back into the nested routing YAML.

So the UI already draws graphs, but the backend can only execute one fixed shape.

## 4. ML pipeline

- **Envs**: `envs/base/base.py::RL4COEnvBase(torchrl.EnvBase)` is TensorDict-based, with `_reset_instance`, `_step`, `_get_reward`, `_get_action_mask`.
  - Subclasses: `RoutingEnv` (constructive) and `ImprovementEnvBase` (improvement, e.g. `tsp_kopt.py`).
  - `envs/spec.py::ProblemSpec(name, objective, constraints, repair, metrics, env_target, features, expand_pool, per_trip_shift)` with a lazy `PROBLEMS` registry. This is a good general abstraction, but all 13 registered problems are routing ones.
- **Models**: an RL4CO-style encoder/decoder.
  - `models/subnets/factories/` implement `NeuralComponentFactory.create_encoder/create_decoder` (attention, gcn, gac, ggac, mlp, moe, nar, tgc, mdam, gfacs). Decoders are chosen by string via `_DECODER_TARGETS`.
  - `models/subnets/modules/` hold the atoms: MHA, flash attention, GCN, gated GCN, MPNN, MoE layers, hyper-connections, normalization.
  - Embeddings are per-problem context embeddings (`subnets/embeddings/context/{ptp,cmptp,generic}.py`).
  - Composition is fixed: init-embedding → encoder → decoder (+ optional critic). There is no general module graph.
- **Training**: `pipeline/learning/common/base/module.py::RL4COLitModule` (Lightning).
  - Mixins: `DataMixin` (on-the-fly generated datasets), `OptimizationMixin`, `StepMixin`.
  - `StepMixin.shared_step` runs: env.reset → optional packing "mandatory selector" → policy rollout → optional PBRS reward shaping → `calculate_loss` (abstract).
  - Algorithms live in `pipeline/learning/core/`: reinforce, ppo, a2c, pomo, symnco, imitation, adaptive_imitation, dr_grpo, gdpo, gspo, sapo, mvmoe_*. Baselines are in `common/baselines`.
  - Model registry: `pipeline/features/train/model_factory/` (builder, registry, constructive/ppo/hrl/imitation).
  - Meta / hierarchical: `pipeline/learning/meta/` (HRL manager-worker, contextual bandits, TD learning, hypernet, multi-objective weight strategies).
  - HPO: `pipeline/learning/hpo/` (Optuna, DEHB, Ray Tune, ZenML; Hyp-RL).
- **Paradigms present**: RL (many variants) and supervised imitation of expert solvers. SymNCO's symmetry loss is a weak form of self-supervision. **Absent**: unsupervised, semi-supervised and self-supervised (contrastive/masked) pretraining as first-class paradigms. There is no Gymnasium API wrapper (envs are torchrl only and batched).
- **Data**: `data/generators/waste.py` (waste instance generator), `data/distributions/` (spatial clusters/GMM + gamma/beta/Bernoulli-gamma/empirical fill distributions), `data/network/` (distance backends: euclidean, haversine, OSM, Google), and datasets saved as `.pkl`/`.npz`.

## 5. Tests and CI

- Python tests live in `logic/test/{unit,integration,e2e,properties,fixtures}`: 442 `test_*.py` files.
  - Markers: `unit`, `fast`, `slow`, `integration`, `e2e`. Hypothesis property tests are included, and mutation testing is in `mutants/`.
- App tests live in `app/tests/{unit,component,integration}` (vitest) and `app/cypress/e2e`, about 50 files in total.
- CI is defined in `.github/workflows/ci.yml`, mirrored in `.forgejo/` and `.gitea/`.
  - Jobs: quality-checks (pre-commit, ruff, `check_hpo_jobs.py`, `check_params_refs.py`, pip-audit, mypy); e2e; integration; fast-unit with coverage; slow-unit; cloud SDK matrix; release-smoke.
  - Other workflows: `docs.yml`, `package-and-build.yml` (PyInstaller specs in `ci/`), and `sync-to-public.yml`.
- Validation scripts are in `logic/validation/` and `logic/gates/`.

## 6. The Studio app (to be folded into Second-Mind later)

- **Stack**: Tauri 2 desktop app. The Rust core (`app/src-tauri/src`, ~7.7k LOC) uses tokio, arrow/arrow-ipc 54, ndarray-npy, memmap2, csv, zip, reqwest and keyring.
  - The frontend is React 19 + TS + Vite + Tailwind, with Zustand stores (persisted).
  - Charts and views: ECharts, deck.gl + MapLibre (geo routes), Sigma.js + graphology + ForceAtlas2 (graphs), React-Three-Fiber (3D loss landscapes), DuckDB-Wasm + Apache Arrow (in-browser OLAP).
  - Editors and documents: Monaco (YAML), KaTeX/MathJax + marked (math/markdown), docx/jspdf/pptxgenjs/exceljs (exports).
- **Entry points**: `app/src/main.tsx` → `App.tsx`. Navigation is mode-based (`store/app.ts` `AppMode`, hash deep links via `hooks/app/useHashSync.ts`) with no router. Run with `npm run tauri:dev` / `just studio`.
- **Pages** (`app/docs/PAGES.md`):
  - **Monitor**: Simulation Digital Twin (live `.jsonl` day logs, deck.gl map, day scrubber, Rust file watcher), Training Monitor (loss, grad norms, LR, checkpoints), Process Monitor.
  - **Analysis**: Simulation Summary, Benchmark Analysis (Pareto, heatmaps, parallel coordinates), City Comparison, OLAP Explorer (SQL + pivots on DuckDB), Data Explorer (NPZ/tensor slices, histograms/KDE), Experiment Tracker (MLflow), HPO Tracker (Optuna), ZenML pipeline view, Algorithm Registry.
  - **Algorithms**: Algorithm Builder (node-graph composer, `components/algorithms/builder/{BuilderCanvas,ModulePalette,ModuleInspector}.tsx`) and Algorithm Visualizer (trace flow / inspector of a policy run).
  - **Launch**: Simulation Launcher, Training & HPO Hub, Data Generation, Evaluation Runner, Report Studio (native report/PPTX/HTML/PDF generation engine in `app/src/gen/`, see `app/docs/GEN_PIPELINE.md`).
  - **Files**: Output Browser, Config Editor (Monaco + Hydra validation), System Tools.
  - **Cloud**: Cloud Launcher, Cloud Monitor, Cloud Analysis.
  - **Settings**.
  - Global UX: Ctrl+K command palette, shortcuts, global filter bar, onboarding tour, toasts.
- **IPC pattern** (`app/docs/ARCHITECTURE.md`): the frontend never touches the filesystem or network directly; everything goes through `invoke()`.
  - Long Python jobs are spawned through `spawn_python_process` and stream `process-output` / `process-exit` events. Progress uses `PROGRESS:{json}` stdout markers.
  - Bulk data crosses the boundary as Arrow IPC bytes into DuckDB-Wasm.
  - Command groups live in `src-tauri/src/commands/`: algorithms, arrow, corpus, data, tensor, hpo, mlflow, zenml, policies, process, sim_watcher, telemetry, cloud, system.
- **Most reusable for Second-Mind**:
  - the Arrow → DuckDB-Wasm analytics stack (OLAP explorer, pivots, auto-charting)
  - the Data Explorer
  - the experiment/HPO trackers
  - the Report Studio generation engine (reports and decks with figures)
  - the graph builder canvas (generalise it into a module-graph editor)
  - Sigma/graphology graph views (usable for mind maps / related-work graphs)
  - the process-spawning and progress protocol
  - the Monaco config editor
- **Waste-specific (drop or abstract)**: the geo route maps, the City Comparison page, the Digital Twin's bin semantics, and the day-log parsers in `utils/sim`.

## 7. Waste-specific coupling points that block generalisation

1. **`SimulationDayContext`** (`pipeline/simulations/daily.py`): a ~70-field god-object with bins, overflows, waste_type, tour, profit, collected kg. Every action mutates it.
2. **`PackingContext`** (~90 waste fields) and **`IPackingAlgorithm`**, which returns "bin IDs".
3. **Solution representation is hard-coded to routes**:
   - `List[int]` tours with depot `0` separators in `IRoutingAlgorithm` and `IRouteImprovement`
   - `tour` / `cost` fields throughout
   - `get_daily_results` maps tours to bin IDs
4. **Economics in the router base class**: `BaseRoutingPolicy._load_area_params` → `load_area_and_waste_type_params(area, waste_type)` (Q, R, B, C, V; revenue-per-%-fill scaling). The `_run_solver` signature takes `sub_wastes`, `capacity`, `revenue`, `cost_unit`.
5. **Fixed phase vocabulary**:
   - `SearchContext` has hard-coded slots per phase and a `SearchPhase` enum.
   - `pipeline.py` has `ACTION_NAMES`, `_ORDER` and `_PROVIDED`.
   - `_STAGE_KEYS` in `actions/policy_config.py`.
6. **Nested YAML policy schema**: the routing YAML embeds its packing, acceptance and improvement sections (P-13 mapping format; migration script `logic/migration/convert_policy_yaml.py`).
7. **Metrics**: `envs/common/metrics.py::DayOutcome` (kg, km, overflows, lost_kg), `envs/common/objectives.py::Economics`.
8. **Simulator dynamics**: `pipeline/simulations/bins/` (Bins filling and prediction) is the only "world model". The multi-day loop (`states/running.py`) assumes daily bin dynamics.
9. **Envs/models**: only routing problems; per-problem context embeddings; `StepMixin._apply_packing` (packing inside training); decoders assume pointer/node-selection actions.
10. **Term spread** (files mentioning "waste"): policies 475, pipeline/simulations 23, envs 19, data 20, models 13, learning 16. "depot" appears in 312 policy files. Most of the algorithm code (172k lines) is routing-specific by nature and should stay as one "routing" domain plugin, not be rewritten.
11. **Studio**: `linkRules.ts` (star topology), `exportCompositionYaml.ts` (nested YAML), and the map/day-log views.

**Already-general assets worth keeping**:
- `ProblemSpec` / `ProblemRegistry`
- `Registry` with lazy targets and tags
- the generated manifests and `catalog.py` with ports
- the read/write contracts on `SimulationAction`
- `IAcceptanceCriterion` (only needs a generic `ObjectiveValue`)
- the TensorDict/torchrl env base
- the Lightning module split (data / optim / step)
- HPO / tracking / ZenML / MLflow

## 8. Proposed phased design

Guiding principle: build a domain-agnostic core (`core/`: graph runtime, typed ports, problem/solution protocols, simulator loop, ML graph + trainers). Move everything waste/routing into domain plugins (`domains/routing`, `domains/waste`). The existing behaviour then becomes one graph preset, and that preset must reproduce today's results bit-for-bit (seeded regression).

### Phase 0: safety net (1–2 wks)
- Golden-output regression tests: run `test_sim` for a fixed set of policies, seeds and days, and snapshot the daily logs.
  - Also run a short `train_lightning` run with a fixed seed and snapshot the reward curve.
- Freeze the public CLI and output formats the Studio depends on (`.jsonl` day logs, `PROGRESS:` markers).
- Add pydeps cycle checks (already on the roadmap, `docs/moon/roadmaps/architecture.md` §A).

### Phase 1: generic problem and solution layer
```python
# core/problem.py
class Problem(Protocol):
    name: str
    def sample_instance(self, rng) -> "Instance": ...
    def evaluate(self, inst, sol) -> "Evaluation": ...        # objective(s) + feasibility + metrics dict
    def is_feasible(self, inst, sol) -> bool: ...
    solution_type: type["Solution"]

class Solution(Protocol):            # routing: RoutesSolution; knapsack: BitVector; scheduling: Permutation...
    def copy(self) -> "Solution": ...
    def to_json(self) -> dict: ...

@dataclass(frozen=True)
class ObjectiveValue:                 # replaces float/tuple; supports multi-objective + lexicographic
    values: tuple[float, ...]; sense: tuple[Literal["min","max"], ...]
```
- Extend `ProblemSpec` into `Problem` (it keeps `objective`, `constraints`, `repair`, `metrics`, `env_target`).
- Make the routing problems plugins.
- Add 3–4 non-routing problems early to prove generality: knapsack/MKP, TSP-as-permutation, JSSP/flow-shop, MaxCut/MIS (graph), bin packing, facility location.

### Phase 2: module-graph policy runtime (replaces the fixed chain)
```python
# core/graph/port.py
@dataclass(frozen=True)
class PortType: name: str; schema: type | None = None     # "Instance[CVRP]", "Solution[Routes]", "NodeSubset", "Decision", "Objective"

# core/graph/module.py
class Module(ABC):
    inputs:  ClassVar[dict[str, PortType]]
    outputs: ClassVar[dict[str, PortType]]
    params_cls: ClassVar[type]          # dataclass, for Hydra + Studio inspector
    stateful: ClassVar[bool] = False    # e.g. acceptance temperature, ALNS weights
    def setup(self, ctx: "RunContext") -> None: ...
    @abstractmethod
    def __call__(self, ctx: "RunContext", **inputs) -> dict[str, Any]: ...

# core/graph/graph.py
@dataclass
class Node: id: str; module: str; params: dict; 
@dataclass
class Edge: src: tuple[str, str]; dst: tuple[str, str]   # (node, port)
@dataclass
class PolicyGraph:
    nodes: list[Node]; edges: list[Edge]
    inputs: dict[str, tuple[str,str]]; outputs: dict[str, tuple[str,str]]
    def validate(self, registry) -> None: ...  # port type-check, cycles only inside Loop nodes

# control-flow modules (make metaheuristics expressible as graphs)
class Loop(Module):        # body: PolicyGraph; until: StopCriterion (iters/time/no-improve); carries state ports
class Branch(Module):      # predicate -> one of N subgraphs
class Select(Module):      # bandit/roulette/adaptive weights over N operator subgraphs (ALNS, hyper-heuristics)
class Parallel(Module):    # fan-out + reduce (portfolio, islands)
class SubGraph(Module):    # reuse a saved graph as one node
```
- The **executor** runs a topological schedule with explicit `RunContext` (rng streams per node, derived from the existing `shared_env_seed` / `policy_seed`; a tracer; a time budget). Telemetry is emitted per node and generalises `SearchContext` into a `Trace` of `(node_id, inputs_digest, outputs_digest, metrics)`.
- **Adapters, so the existing 300+ algorithms work unchanged**:
  - `PackingModule(IPackingAlgorithm)`: `Instance, State → NodeSubset`
  - `RoutingModule(IRoutingAlgorithm)`: `Instance, NodeSubset → Solution[Routes]`
  - `ImprovementModule(IRouteImprovement)`: `Solution → Solution`
  - `AcceptanceModule(IAcceptanceCriterion)`: `incumbent, candidate → Decision`
  - `OperatorModule` for each entry in `helpers/operators/*` (destroy/repair/LS/crossover)
- **The existing chain is one preset**: `presets/classic_chain.yaml` = Packing → Routing → [Improvement…] → TimeConstraint repair. Black-box routers stay single nodes. Over time, decompose metaheuristics (ALNS = `Loop(Select(destroy_i) → Select(repair_j) → Acceptance → UpdateIncumbent)`) so acceptance stops being config-injected.
- **Config**: graph YAML (nodes/edges), versioned, with a converter from the current nested policy YAML (extend `logic/migration/convert_policy_yaml.py`). Keep `_manifest.py` generation, but add `inputs`/`outputs` from class attributes. `catalog.py` already emits ports, so switch it to read the real ones.
- **Simulator loop**: generalise the multi-day loop into `Simulator(world: WorldModel, policy: PolicyGraph, horizon, metrics)`, where `WorldModel.step(state, action, rng) -> (state, outcome)`. The `Bins` dynamics become `domains/waste/world.py`. Deterministic single-shot optimisation is the special case `horizon=1`. `SimulationDayContext` splits into `WorldState` (domain) plus the graph's port values.
- **Studio**: replace `linkRules.ts` with port-type compatibility from the catalog. Export graph YAML instead of nested YAML, and add a "run graph" CLI (`main.py run_graph graph.yaml --problem … --instances …`).

### Phase 3: general ML pipeline (models as module graphs)
- **Model graphs**: the same `PolicyGraph` machinery, with `nn.Module`-backed nodes (`TorchModule(Module, nn.Module)`) and typed tensor ports (`NodeEmb[B,N,D]`, `EdgeEmb`, `GraphEmb`, `Logits[B,N]`, `Value[B]`). Compile the graph into one `nn.Module` (`GraphModel`) so Lightning, torch.compile and checkpoints work as before.
  - Reuse `models/subnets/modules/*` (MHA, GCN, GatedGCN, MPNN, MoE, normalisation, hyper-connections) as atomic nodes.
  - Express the existing models (AM, POMO, MatNet, DeepACO…) as presets.
  - Use a PyG-style batching contract (`Batch` with `x, edge_index, edge_attr, batch`), plus a dense TensorDict path for attention models.
- **Heads and decoding** become nodes: `PointerDecoder`, `NodeClassifier`, `EdgeScorer` (heatmap / NAR), `ValueHead`, `Autoregressive(step_graph, env)` loop node. The `env` provides `action_mask`.
- **Training paradigms** as `Trainer` strategies over a shared Lightning core (refactor `RL4COLitModule` → `GraphLitModule(paradigm=...)`):
```python
class Paradigm(ABC):
    def batch_loss(self, model: GraphModel, batch, ctx) -> dict[str, Tensor]: ...
Supervised(target="opt_solution" | "heatmap", loss=CE|BCE|ranking)     # solver-labelled data (existing imitation)
Unsupervised(loss=EnergyLoss)  # e.g. Erdős-GNN / differentiable relaxation of the objective + penalty; clustering/AE
SelfSupervised(pretext=MaskedNode|Contrastive(symmetry/augment)|SolutionReconstruction)  # SymNCO aug generalised
SemiSupervised(labelled=Supervised, unlabelled=PseudoLabel|ConsistencyReg|RL-on-unlabelled)
RL(algo=REINFORCE|POMO|PPO|A2C|GRPO-family, baseline=...)   # existing core/ algorithms ported
```
  - Datasets: `InstanceDataset` (unlabelled, generated on the fly by `Problem.sample_instance`) and `LabelledDataset` (instances plus solver solutions/costs, produced by running any PolicyGraph as a labeller, which ties the two halves together).
- **RL gyms**:
  - Keep the torchrl batched envs for training speed.
  - Add `core/envs/gym.py`, which wraps any `Problem` plus an `ActionSpace` design into a Gymnasium env (single-instance, with `observation_space` as dict/graph and `action_mask` in `info`), and a VectorEnv.
  - Env families:
    - **Constructive**: choose the next element (routing node, knapsack item, job).
    - **Improvement**: choose operator × location; this generalises `tsp_kopt` / `ImprovementEnvBase`.
    - **Hyper-heuristic**: choose the next module in a PolicyGraph `Select` node. This makes the policy graph itself an RL env and unifies parts 1 and 2.
    - **Multi-period / sequential decision**: wrap `Simulator(world, …)`, so waste collection becomes one stochastic-dynamic gym.
  - Register them with `gymnasium.register("wsr/<problem>-<family>-v0")`.
- **Model-in-policy**: a trained `GraphModel` is just another Module in a PolicyGraph (e.g. a heatmap feeding ACO, a learned packing rule, a neural operator selector), which generalises today's `packing/learned.py`, `route_improvement/learned.py` and `neural_selector.py`.

### Phase 4: Studio and experiment layer
- A generic graph editor (policy graphs and model graphs share the canvas).
- Run/compare any problem; per-problem renderers via a plugin registry (routes map for routing, Gantt for scheduling, bar chart for knapsack).
- An experiment spec (problem × instances × graphs × seeds) feeding the existing benchmark/Pareto views.
- This is the layer that later folds into Second-Mind.

## 9. Risks
- **Regression risk is high**: ~400k LOC of Python, many seeded comparisons in papers. Golden tests (Phase 0) and a "classic chain" preset with bit-identical outputs are mandatory before refactoring.
- **Performance**: per-node dispatch overhead inside tight metaheuristic loops (ALNS runs thousands of iterations). Keep black-box routers as single nodes. For decomposed loops, compile the `Loop` body into a plain Python closure and keep tracing optional and sampled.
- **Type-system over-engineering**: start with nominal port names plus optional schema checks; avoid generics hell.
- **RNG/reproducibility**: per-node RNG streams must be derived deterministically from graph-node ids to keep the existing seeding guarantees (`pipeline.py` shared env seed vs policy seed).
- **Config migration**: 216 YAMLs, P-13 nested format, and the Studio exporter. Ship an automatic converter and keep reading the old format for a deprecation window.
- **Scope creep**: generic gyms and paradigms for "any" problem. Prove generality with 3–4 concrete non-routing problems rather than abstract design.
- **External solver licences** (Gurobi, Hexaly) and C++ submodules complicate CI for new domains. Keep them optional extras.
- **Studio coupling**: the day-log `.jsonl` schema and `PROGRESS:` markers are a contract. Version them.
- **Paper reproducibility**: papers in `assets/papers/*` (one is literally "Open-Source-Python-Combinatorial-Optimization-Simulator") cite current behaviour. Tag a release before the refactor.

## 10. Suggested first concrete steps (no code written yet)
1. Golden regression harness for `test_sim` and a short training run.
2. `core/problem.py` + `ObjectiveValue`, and port `IAcceptanceCriterion` onto it (smallest generic win).
3. `core/graph/` (Module, PolicyGraph, validate, executor), with adapters for the four existing interfaces. Express today's default `day_pipeline` as a graph and verify identical outputs.
4. Add knapsack + JSSP problems, each with a constructive gym and one classical policy graph, as generality proof.
5. Then `GraphModel` + the `Paradigm` refactor of `RL4COLitModule`.
