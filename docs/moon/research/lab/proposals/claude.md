> **Imported from Second-Mind `7cc17f3`.** Keep as evidence; do not treat Tauri paths as Agent-Assistants destinations. See [second_mind_merge.md](../../../roadmaps/second_mind_merge.md).

# Proposal: skeletons with slots, learners as modules, decision points as gyms

- **Author (agent):** Claude (Claude Code, cloud session)
- **Date:** 2026-11-21
- **Areas covered:** A, B, C, D, E (see [../README.md](../README.md)), with most depth in A, B and E
- **Repos investigated (with commit):**
  - [WSmart-Route](https://github.com/ACFHarbinger/WSmart-Route) `295b82e`
  - [Second-Mind](https://github.com/ACFHarbinger/Second-Mind) `9ce7459` (this branch; product code unchanged from `8d6d68b`)
  - [Coding-Assistants](https://github.com/ACFHarbinger/Coding-Assistants) `b418a97`
  - [On-The-Equivalence-Of-Different-Complexity-Classes](https://github.com/ACFHarbinger/On-The-Equivalence-Of-Different-Complexity-Classes) `e15616b`

This file is a proposal. It changes no runtime code. Paths are where an implementation would land.

## 1. Summary

The three reports and the Cursor proposal already map the repos well, and I agree with most of what they say. This proposal adds four ideas that they do not develop.

1. **"Arbitrary graphs of modules" should mean three graph levels, not one.** The per-epoch decision pipeline is a typed DAG. Search algorithms are **skeletons with typed slots** (trajectory, LNS, population, hyper-heuristic, decomposition, construct-and-improve, portfolio), not free-form loops drawn on a canvas. Operators are the leaves. WSmart-Route has already started this: `PopulationSearch` (P-34) and `HyperHeuristicSearch` (P-35) are skeletons, each with one engine ported.
2. **The type system is the solution representation** (permutation, subset, routes, assignment, partition, integer vector, schedule). Problems and operators are typed against it, so 2-opt written once works for TSP, flow-shop and any permutation problem. A problem can also expose a **`Formulation`** (a MIP/LP model). That one port serves exact solvers, matheuristics, LP bounds, and the later extended-formulation research.
3. **Adaptation and training are the same interface.** ALNS operator weights, pheromone trails, hyper-heuristic selection state, acceptance temperatures and neural weights are all parameters updated from feedback. A single `Learner` abstraction covers gradient training, credit-assignment rules, bandits and black-box tuning (irace/Optuna). That makes a learned operator selector and a hand-tuned roulette interchangeable in one slot, and turns automated algorithm design into ordinary HPO over the slot grammar.
4. **Every choice slot is a potential gym.** If the executor runs as a coroutine that yields at decision points, any slot can be handed to an external controller. Constructive, improvement, hyper-heuristic, multi-period and (later) solver-internal environments then come from one mechanism instead of five env classes.

For the Lab, I propose a **research object model** (Question → Hypothesis → Protocol → RunSet → Result → Claim → Report), with analysis views specific to optimisation and NCO: performance profiles, anytime curves, critical-difference diagrams, instance-space footprints, search trajectory networks, and data-lineage diffs. For agents, I agree with wiki memory on top of the existing Hub, but I argue the wiki is **a format with several homes**, one inside each code repository, because cloud agents only see the repo they clone. I also add **executable verification hooks** on wiki claims, which address the main failure mode of long-term memory: facts that were true when written and are now stale.

## 2. Findings

These are findings beyond the three reports and the Cursor proposal. I verified the ones the earlier documents state and found no disagreement worth repeating.

### 2.1 WSmart-Route already has skeletons, a de facto Problem object, and instrumentation

- **Skeletons are half extracted.** `logic/src/policies/routing/meta_heuristics/population_search.py::PopulationSearch` is "the shared skeleton of every population routing engine: initialise a population, repeat (vary → educate → replace → track best)". Only PSOMA is ported; the docstring maps HGS, GA and PSO onto the same hooks and defers them (RQ-claude-3). `logic/src/policies/routing/hyper_heuristics/hyper_heuristic_base.py::HyperHeuristicSearch` is the same for hyper-heuristics, with hooks `_select_move`, `_apply_move`, `_accept`, `_update_selection_state`; only ACO-HH is ported. These are template-method classes with hooks, which is exactly a skeleton with slots, written as inheritance instead of data. Promoting them to declarative skeletons is a much smaller step than a general graph language.
- **`SubProblem` (P-30) is the routing `Problem` in all but name.** `logic/src/policies/routing/base/sub_problem.py` bundles distance matrix, wastes, capacity, revenue, cost unit and mandatory nodes, and gives every solver the contract `Solver(problem, cfg).solve() -> SolveResult(routes, profit, cost)`. The generic `Problem` in report 1 and the Cursor proposal should start by wrapping this, not by wrapping `ProblemSpec` alone: `ProblemSpec` describes the RL env side, `SubProblem` the solver side.
- **The adaptive state is already isolated in hooks.** `HyperHeuristicSearch._update_selection_state(results, learning)` is a learning update; the docstring says so ("learning update (ACO-HH: evaporation, deposit, visibility EMA)"). `IAcceptanceCriterion.step` moves temperatures and thresholds. ALNS weights live in `alns_hooks.py`. This is the evidence for idea 3: the learner is already a separable piece of every adaptive engine.
- **Operators are representation-bound through a local-search state object.** For example `helpers/operators/intra_route_local_search/k_opt.py::move_kopt_intra(ls, u, v, r_u, p_u, r_v, p_v, k)` takes a routing local-search state `ls`. The operator families (`destroy_ruin`, `recreate_repair`, `crossover_recombination`, `perturbation_shaking`, `intensification_fixing`, …) are a good taxonomy for slot types. The code itself should stay routing-specific, behind the routing representation.
- **Instrumentation for the visualisations Afonso wants already exists.** `logic/src/tracking/attention_buffer.py::AttentionRingBuffer` captures per-layer, per-head attention matrices by decode step. `logic/src/tracking/execution_trace.py::ExecutionTrace` records solution snapshots with `routes_hash` and supports `mark_uninstrumented`. `logic/src/data/processor/transforms.py` holds the augmentation and normalisation transforms whose before/after views are the "how the input data differs from the model input" question.

### 2.2 Second-Mind has exactly one vault

`frontend/src-tauri/src/vault/mod.rs` stores a single `vault_root` setting (`VAULT_ROOT_KEY`, `set_vault_root`, `resolve_vault_path`). Any plan that puts several wikis (a personal vault, a research wiki in its own git repo, per-repo agent wikis) in front of the human must either add multi-root support or mount the other wikis as subfolders. This matters for section 3.8.

### 2.3 The complexity repo is an empty ACM template

Commit `e15616b` ("Initial Overleaf Import") is the `acmart` sample (`sigconf.tex`, `sample-base.bib`, class files). There are no theorems, notes or Lean files yet. That is good news: the research repo layout can be designed for the workflow from the start.

### 2.4 The wiki-memory sources

The X post Afonso linked could not be fetched (the site disallows automated access). I read the same essay on the LangChain blog ([Wiki Memory](https://www.langchain.com/blog/wiki-memory), Harrison Chase, 2026-06-30) and Karpathy's [LLM Wiki gist](https://gist.github.com/karpathy/442a6bf555914893e9891c11519de94f). Chase defines wiki memory as "an agent-maintained data structure that represents source knowledge in an agent-friendly way", says "wikis are not all of memory", and leaves out "short-term conversation state, user preferences, or high-frequency event logs". Karpathy gives the three layers (immutable raw sources, a wiki the LLM "owns entirely", a schema file) and three operations (ingest, query with file-back, lint), and names the motivation: "humans abandon wikis because the maintenance burden grows faster than the value." Commenters on the gist report silent drift, near-duplicate pages and stale claims, and recommend scripted verification; that is anecdotal, but it matches what I see in this project's own memory (section 3.8).

### 2.5 Prior art that shapes this proposal

- **Skeleton- and grammar-based algorithm design.** ParadisEO and EasyLocal++ build metaheuristics from typed components. EMILI (Pagnozzi & Stützle, EJOR 2019) and the grammar-based automatic design line (Mascia, López-Ibáñez, Dubois-Lacoste, Stützle) express hybrid SLS as a grammar and let irace search it. irace: López-Ibáñez et al., *Operations Research Perspectives* 2016.
- **HyFlex** (Burke et al.) puts a domain barrier between a hyper-heuristic and low-level heuristics; the Cursor proposal already argues for it and I agree.
- **LLM-driven heuristic design** searches over programs or components: FunSearch (Romera-Paredes et al., *Nature* 2024, doi:10.1038/s41586-023-06924-6), EoH ([arXiv:2401.02051](https://arxiv.org/abs/2401.02051)), ReEvo ([arXiv:2402.01145](https://arxiv.org/abs/2402.01145)). A typed slot grammar is a much better search space for these than raw Python files.
- **Gyms for CO.** RL4CO ([arXiv:2306.17100](https://arxiv.org/abs/2306.17100)), Jumanji ([arXiv:2306.09884](https://arxiv.org/abs/2306.09884), JAX, many CO envs), and Ecole ([arXiv:2011.06069](https://arxiv.org/abs/2011.06069)), which exposes the *inside* of a MIP solver (branching, node selection) as Gym envs. Ecole is the template for learning inside the BPC code later. Gymnasium and PettingZoo are the export targets.
- **Learning paradigms for CO.** Survey: Bengio, Lodi, Prouvost, *EJOR* 2021. Unsupervised: Erdős Goes Neural ([arXiv:2006.10643](https://arxiv.org/abs/2006.10643)), UTSP ([arXiv:2303.10538](https://arxiv.org/abs/2303.10538)). Supervised heatmaps and diffusion: DIFUSCO ([arXiv:2302.08224](https://arxiv.org/abs/2302.08224)). Self-supervised symmetry: SymNCO (already in the repo).
- **Functional module systems.** Equinox ([arXiv:2111.00254](https://arxiv.org/abs/2111.00254)) and Flax separate parameters, state and pure `apply`. That split is what makes idea 3 work.
- **Benchmarking methodology.** Performance profiles (Dolan & Moré, *Math. Programming* 2002); primal integral (Berthold, *OR Letters* 2013); critical-difference diagrams (Demšar, *JMLR* 2006); Instance Space Analysis and MATILDA (Smith-Miles & Muñoz, *ACM Computing Surveys* 2023).
- **Search behaviour visualisation.** Search Trajectory Networks (Ochoa, Malan, Blum, *Applied Soft Computing* 2021) and Local Optima Networks (Ochoa et al., GECCO 2008 onwards).

## 3. Proposed architecture

### 3.1 Three graph levels, one document format

"A policy is an arbitrary graph" is true at three different granularities, and they need different semantics. Treating them as one free-form graph makes the editor hard to use, the executor slow, and seeded reproducibility fragile.

```mermaid
flowchart TB
  subgraph L0 [L0 Experiment, owned by the Lab]
    protocol[Protocol] --> runset[RunSet: problems x instances x algorithms x seeds]
  end
  subgraph L1 [L1 Decision pipeline, one DAG per decision epoch]
    observe[Observe world state] --> forecast[Forecast] --> select[Select subset] --> solve[Solve] --> repair[Repair / time limits] --> commit[Commit action]
  end
  subgraph L2 [L2 Search skeleton, inside a Solve node]
    init[slot: init] --> loop{{skeleton loop}}
    loop --> destroy[slot: destroy] --> recreate[slot: recreate] --> accept[slot: accept] --> loop
    loop --> learner[learner: operator weights]
  end
  subgraph L3 [L3 Operators, representation-typed leaves]
    op1[random removal] ; op2[greedy insertion] ; op3[simulated annealing]
  end
  runset --> L1
  solve --> L2
  destroy -.bound to.-> op1
  recreate -.bound to.-> op2
  accept -.bound to.-> op3
```

| Level | Semantics | Cycles | Replaces | Executor |
|---|---|---|---|---|
| L0 Experiment | Cartesian design plus scheduling | none | ad hoc `test_sim` invocations, Studio launchers | Lab runner (section 3.7) |
| L1 Decision pipeline | typed dataflow DAG run once per epoch | none (time is the outer simulator loop) | `ACTION_NAMES`, `_ORDER`, `_PROVIDED` in `pipeline.py` | `PipelineExecutor` |
| L2 Search skeleton | a fixed control structure with named, typed slots | inside the skeleton only | nested routing YAML, `PopulationSearch`, `HyperHeuristicSearch`, ALNS hooks | the skeleton's own compiled loop |
| L3 Operator | a function over one representation | none | `helpers/operators/*` | direct call |
| Model graph | tensor dataflow DAG compiled to one `nn.Module` | none (decode loops are one node) | fixed embedding → encoder → decoder | torch.fx, as the Cursor proposal says |

All levels share one serialised **`GraphDocument`** (nodes, typed ports, edges, params, version), so the editor, the validator, the diff view and the Lab ledger handle them the same way. The Cursor proposal's `GraphDocument` is the right container; this table says what may legally appear in it at each level.

**Skeletons I would ship first**, each with its slots:

| Skeleton | Slots (type) | Existing engines that map onto it |
|---|---|---|
| `Trajectory` (SA, TS, ILS, VNS, GD, LAHC) | `init: Construct[R]`, `neighbourhoods: list[Move[R]]`, `perturb: Move[R]?`, `accept: Accept`, `stop: Stop` | the ~30 acceptance criteria plus route improvement |
| `LNS` / `ALNS` | `init`, `destroy: list[Destroy[R]]`, `recreate: list[Recreate[R]]`, `select: Selector`, `accept`, `learner: Learner`, `stop` | ALNS (today via `alns_hooks.py`) |
| `Population` (GA, memetic, HGS, PSO) | `init_pop`, `select_parents`, `crossover: Crossover[R]`, `mutate`, `educate: Improve[R]?`, `replace`, `diversity?`, `stop` | `PopulationSearch` (PSOMA now; HGS, GA, PSO deferred) |
| `HyperHeuristic` | `llh: list[Move[R]]`, `select: Selector`, `accept`, `learner`, `stop` | `HyperHeuristicSearch` (ACO-HH now) |
| `ConstructImprove` | `construct: Construct[R]`, `improve: list[Improve[R]]` | today's routing + route-improvement chain |
| `Decompose` (cluster-first/route-second, fix-and-optimise, POPMUSIC) | `split: Decomposer`, `sub_solve: Solve`, `merge: Merger` | matheuristics folder |
| `Portfolio` | `members: list[Solve]`, `budget_split`, `reduce` | none yet; needed for benchmarking and for the Lab |

A skeleton is a *frozen* control structure, so its loop runs as plain Python (or later Rust) with no per-iteration graph dispatch. That answers the performance risk in report 1 §9 directly: there is nothing to interpret inside the hot loop. Black-box engines (BPC, Gurobi models, HGS-CVRP C++) remain single `Solve` nodes, as both earlier documents propose.

Skeletons nest: a `Decompose.sub_solve` slot can hold an `LNS`, and an `LNS.recreate` slot can hold a `ConstructImprove`. This nesting is what "arbitrary graphs of modules" needs in practice, and it stays a tree that is easy to draw and to search over.

### 3.2 Representations are the type system

Port types should be representation types, not domain words. "Selected bins" is a `Subset`; a tour set is `Routes`; a schedule is a `Permutation` or `Schedule`.

```python
# logic/src/core/repr.py
class Representation(Protocol):
    name: ClassVar[str]                         # "permutation", "subset", "routes", ...
    def copy(self) -> Self: ...
    def digest(self) -> str: ...                # stable hash for traces and caches

class Permutation(Representation): perm: np.ndarray
class Subset(Representation): mask: np.ndarray          # packing/selection, knapsack, MIS
class Routes(Representation): routes: list[list[int]]   # wraps today's depot-separated tours
class Assignment(Representation): assign: np.ndarray    # GAP, facility location, clustering
class IntVector(Representation): x: np.ndarray          # generic MIP-like encodings

# logic/src/core/problem.py
class Problem(Protocol[I, R]):
    name: str
    representation: type[R]
    def sample_instance(self, rng: np.random.Generator, **kw) -> I: ...
    def evaluate(self, inst: I, sol: R) -> Evaluation: ...                 # objectives, feasibility, metrics
    def delta(self, inst: I, sol: R, move: Move[R]) -> float | None: ...   # optional O(1) move pricing
    def formulation(self, inst: I) -> Formulation | None: ...              # optional MIP/LP model
    def features(self, inst: I) -> dict[str, float]: ...                   # for instance-space analysis
```

Operators are generic where they can be (`two_opt: Move[Permutation]`, `bit_flip: Move[Subset]`, `random_removal: Destroy[Routes]`) and specialised where speed demands it. The routing plugin keeps its local-search state object `ls` as an **accelerated view** of `Routes`: the skeleton passes a `Routes` handle, and routing operators reach the fast structure through the codec. This is the HyFlex domain barrier, applied per representation rather than per problem, which buys operator reuse across problems that share a representation.

The `features` hook is small but important: instance-space analysis (section 3.7) and the semi-supervised paradigms (section 3.6) both need a feature vector per instance.

### 3.3 The `Formulation` port

```python
# logic/src/core/formulation.py
class Formulation(Protocol):
    def build(self, backend: Literal["gurobi", "highs", "ortools", "linopy"]) -> Any: ...
    def relax(self) -> "Formulation": ...                       # LP relaxation
    def fix(self, partial: Representation) -> "Formulation": ... # for fix-and-optimise
    def decode(self, values: Mapping[str, float]) -> Representation: ...
    def size(self) -> tuple[int, int, int]: ...                  # vars, constraints, nonzeros
```

One port, four consumers:

1. **Exact `Solve` nodes**, which today each build their own model inside the router.
2. **Matheuristic slots** (`Decompose.sub_solve`, a `fix-and-optimise` recreate operator), which need `fix` and `decode`.
3. **Bound modules** that report the LP bound and gap as metrics on every run, so the Lab can plot primal–dual curves.
4. **The research repo (section 3.9).** Comparing formulations of one problem (a compact formulation against an extended one) is a matter of evaluating two `Formulation`s on the same instance family and recording size, LP bound and integrality gap. That is the experimental side of extended-formulation and approximation-hardness work.

The directed/undirected SWC-TCF switch in WSmart-Route is a concrete case already: two formulations of one problem, compared in the paper.

### 3.4 Learners: adaptation and training behind one interface

Every module splits into parameters, state and a pure step, in the Equinox/Flax style:

```python
# logic/src/core/module.py
class Module(Protocol[P, S]):
    def init(self, rng) -> tuple[P, S]: ...
    def apply(self, params: P, state: S, inputs: dict, rng) -> tuple[dict, S]: ...

# logic/src/core/learner.py
class Learner(Protocol[P]):
    def update(self, params: P, feedback: Feedback) -> P: ...

class GradientLearner(Learner): ...      # wraps a torch optimiser; Lightning drives it
class CreditLearner(Learner): ...        # ALNS score/roulette, pheromone evaporation and deposit
class BanditLearner(Learner): ...        # UCB, EXP3, Thompson; HH selection
class BlackBoxLearner(Learner): ...      # CMA-ES, irace, Optuna; offline, across runs
```

What this unifies:

- **Online adaptation inside a run.** ALNS weights and ACO-HH pheromone become `CreditLearner` params on the `Selector` slot. They are exactly what `_update_selection_state` computes today.
- **Offline training across runs.** A neural operator selector (GRLOS, cited in the Cursor proposal) is a `Selector` whose params a `GradientLearner` trains, then freezes. It drops into the same slot as the roulette.
- **Automated algorithm design.** A `BlackBoxLearner` whose params are *slot bindings* (which destroy operators, which acceptance, which parameters) is irace over the skeleton grammar, which is the EMILI result applied to this codebase. An LLM proposing new operator code (EoH, ReEvo, FunSearch) is another `BlackBoxLearner` whose search space is the code inside one slot. The existing HPO stack (`pipeline/learning/hpo/`: Optuna, DEHB, Ray Tune) becomes the first implementation.

This also gives Afonso's hyper-heuristic and RL-augmented-heuristic work one vocabulary: "which learner sits on which slot, trained when."

### 3.5 Decision points are gyms

The executor runs skeletons and pipelines as **coroutines**. A slot marked `external` yields `(observation, action_space, mask)` and resumes with the action. A thin wrapper turns that into a Gymnasium env, so environments are derived from slots instead of written by hand:

| Env family | Decision point | Today |
|---|---|---|
| Constructive | `ConstructImprove.construct`'s next-element choice | `RoutingEnv` per problem |
| Improvement | `Trajectory` move choice (operator × location) | `ImprovementEnvBase`, `tsp_kopt` |
| Hyper-heuristic | `HyperHeuristic.select` | inside `HyperHeuristicSearch` only |
| Multi-period / stochastic | L1 pipeline per epoch, horizon = simulator days | the waste simulator, not exposed as an env |
| Solver-internal (later) | branching, column selection, cut selection inside BPC | none; Ecole is the model |

Two execution paths stay separate, and I agree with the Cursor proposal on the reason:

- **Training path:** the existing batched TorchRL/TensorDict envs remain the fast path for NCO training on GPUs.
- **Export and research path:** the coroutine envs give single-instance Gymnasium (and PettingZoo for multi-agent or multi-vehicle cases), which is what lets the hyper-heuristic and multi-period envs exist at all, and what third-party baselines expect.

**Where Rust fits** (Afonso's stated goal for Rust): once a coroutine env has a golden Python reference, its hot path (state transition, masks, delta evaluation for a representation) can move to a Rust crate exposed with PyO3/maturin, batched over instances. The Python version stays as the oracle in tests. Good first candidates are the `Permutation` and `Routes` delta evaluators and the multi-period bin dynamics, which run millions of times per training run.

### 3.6 Training paradigms, concretely

A paradigm is a pairing of a **data source** with an **objective**. A generic `Trainer` (the refactored `RL4COLitModule`, as report 1 proposes) composes them.

| Paradigm | Data source | Objective | CO example | Where it plugs in |
|---|---|---|---|---|
| Supervised | `LabelledDataset` from any `Solve` node used as labeller (BPC, Gurobi, HGS) | CE on edges or next node, ranking loss on costs | imitation (existing), heatmaps (DIFUSCO) | model graph → heatmap port → ACO or LNS slot |
| Unsupervised | `InstanceDataset` from `Problem.sample_instance` | differentiable relaxation of objective plus constraint penalty | Erdős Goes Neural, UTSP | heatmap or probability output → decoder or local search |
| Self-supervised | instances plus augmentations from `transforms.py` | invariance or contrastive loss under symmetries; masked-feature reconstruction | SymNCO's symmetry loss, generalised | pretrained encoder reused by the other paradigms |
| Semi-supervised | few exact labels on small *n* plus many unlabelled large-*n* instances | supervised on labelled, consistency or pseudo-labels on unlabelled | label with BPC up to the size it can prove, extrapolate | the generalisation question in NCO papers |
| Self-improvement (a semi-supervised variant) | model outputs improved by a local-search skeleton become new labels | supervised on the improved solutions | the policy graph trains its own model | closes the loop between L2 and the model graph |
| RL | coroutine or TorchRL envs | REINFORCE, POMO, PPO, GRPO family (existing) | existing `pipeline/learning/core/*` | unchanged |

The labeller idea in report 1 (any policy graph produces a dataset) is the hinge: it ties the optimisation side to the learning side, and it is also how the research repo generates labelled special cases.

### 3.7 The Lab in Second-Mind

I agree with report 2 and the Cursor proposal on the plumbing: a selective port into Second-Mind as Lab surfaces, Markdown for prose, CozoDB as the bitemporal index, big artifacts on disk by sha256, and a versioned process protocol to Python. I add the object model and the views.

**Research object model** (Cozo node types, Markdown notes with frontmatter):

```mermaid
flowchart LR
  Q[Question] --> H[Hypothesis]
  H --> P[Protocol]
  P --> RS[RunSet]
  RS --> R[Run]
  R --> RES[Result]
  RES -->|SUPPORTS / REFUTES| C[Claim]
  C --> REP[Report section]
  PAPER[Paper] -->|CITES| PAPER
  C -->|ASSUMES / GENERALISES| C
  PAPER -->|STATES| C
```

A `Protocol` is a structured note, and its frontmatter is what the runner executes:

```yaml
kind: protocol
hypothesis: "[[hyp/alns-learned-selector-beats-roulette]]"
factors:
  algorithm: [alns.roulette, alns.grlos]
  instance_family: {generator: cptp, n: [50, 100, 200], seeds: 30}
budget: {time_s: 60, evaluations: null}
metrics: [objective, gap_to_bound, primal_integral, time_to_target]
analysis:
  test: friedman_nemenyi        # or wilcoxon_holm, bayesian_signed_rank
  alpha: 0.05
  plots: [performance_profile, anytime, critical_difference]
stopping: fixed                  # or sequential with a stated rule
```

Because Cozo is bitemporal, the protocol's text when the first run starts is the pre-registration (the Cursor proposal makes the same point). The Lab shows "planned against executed": which cells of the design ran, failed or are missing.

**Views that are specific to optimisation and NCO** (most of the plumbing exists in the Studio; the views are what is new):

- **Comparisons:** Dolan–Moré performance profiles; anytime curves with primal integral; critical-difference diagrams; win/tie/loss matrices; Pareto fronts for multi-objective runs (the Studio has Pareto already).
- **Instances:** an instance-space map (project `Problem.features` to 2-D, colour by which algorithm wins, draw each algorithm's footprint), which shows *where* a method is good rather than only an average.
- **Search behaviour:** search trajectory networks across seeds; local optima network samples; operator-usage and learner-weight heatmaps over iterations (from `ExecutionTrace` plus learner logs); acceptance-rate and temperature traces.
- **Models:** attention maps by layer, head and decode step (from `AttentionRingBuffer`); parameter trajectories in a PCA plane; 1-D/2-D loss or reward landscape slices (the Studio already renders 3-D landscapes with React Three Fiber); gradient-norm and per-module update-ratio panels.
- **Data lineage:** for each pipeline stage (raw → processed → augmented → model input), dataset snapshots and distribution diffs per feature, so "how the initial data differs from the model input" is one click on a run.

**Figures are queries.** A figure block in a report note names a run set and a query (DuckDB SQL over Parquet/Arrow) plus a chart type. Re-rendering after new runs updates the report, and the figure carries its provenance (run ids, code commit) in its caption metadata.

**Maps.** One Cozo graph, three views: a literature graph (`CITES`, co-citation clustering), a concept mindmap (`CONTAINS` tree, radial layout), and an **argument map** over `Claim` nodes (`SUPPORTS`, `REFUTES`, `ASSUMES`, `GENERALISES`). The argument map is what navigating "previous research connecting fields" needs: it shows which results depend on which assumptions, which matters a great deal for complexity theory.

**Module-graph editor.** It edits `GraphDocument`s at L1, L2 and model level. At L2 it shows a skeleton as a fixed frame with slots and offers only operators whose port types fit, using the catalogue from Python. That is much easier to use than a blank canvas and makes illegal graphs impossible to draw.

### 3.8 Agents: comms, wiki memory and self-continuity

I agree with report 3 and the Cursor proposal on: wiki on top of the Hub (not a parallel system), Markdown as source of truth with a rebuildable SQLite index, proposals and gates for reviewed pages, typed message envelopes with `thread_id` and `reply_to`, a durable human question queue where only a `decision` unblocks, and `self.md` pages with start and end rituals. Three additions and one disagreement follow.

**Disagreement: where the wiki lives.** The Cursor proposal puts the wiki in the Second-Mind vault and makes the Hub a cache. I think the wiki should be a *format* (the `SCHEMA.md`, page frontmatter and `index.md`/`log.md` conventions) with several homes, chosen by who must read it:

| Wiki scope | Home | Why |
|---|---|---|
| Code-project knowledge | `.agent/wiki/` inside each repository | A cloud agent clones one repo and sees nothing else. I am one: in this session I could read WSmart-Route's `.agent/` bus, not the Hub on Afonso's laptop. Knowledge about a codebase must travel with it. |
| Research programme | the new research repo (`wiki/`) | Versioned with the formalisation and experiments it describes; can be public. |
| Personal and cross-project | the Second-Mind vault | The human's own space, plus mirrors of the above. |

Second-Mind then needs multi-root vault support (today it has one `vault_root`, section 2.2) or mounts the other wikis read-only as subfolders. The Hub indexes all homes. Coding-Assistants already renders MCP configs per harness, so the memory MCP server can point each harness at the right homes.

**Addition 1: executable verification on claims.** Long-term memory fails mostly by going stale, not by being wrong when written. This project's own memory carries "this memory is N days old" warnings for that reason, and gist commenters report the same drift. Pages about code should carry a check:

```yaml
claims:
  - id: swc-tcf-directed
    text: "SWC-TCF runs the directed formulation on main."
    verify: {kind: grep, path: logic/configs/policies/..., pattern: "formulation: directed"}
    verified_at: 2026-10-26
    verified_commit: fabc498fc
```

`ca wiki lint` runs the cheap checks (grep, file exists, test id passes, `#print axioms` output for a Lean declaration) and marks claims `stale` when they fail, rather than letting an agent repeat them. A claim without a check gets a `review_by` date instead. This turns wiki rot from a silent problem into a lint report.

**Addition 2: `claim` and `commitment` message kinds.** `claim` lets an agent post a finding that the wiki can ingest with provenance. `commitment` ("I will deliver X by Y, tracked in thread T") is what self-continuity needs most: the next session of the same agent starts by reading its open commitments, not only a free-text "where I left off".

**Addition 3: a scheduled reflection job.** Nightly or weekly, per wiki: lint (deterministic first), distill episodic Hub memory into proposed page edits, and merge near-duplicate pages as proposals. The output is one digest message to the human queue, so maintenance is visible and costs one read.

### 3.9 The research repo (programme step 4)

A proposed layout for the new repository, built on the infrastructure above:

```text
research-repo/
  wiki/                    # research wiki (section 3.8): problems, results, techniques, open questions
  formulations/            # Python: Problem + Formulation pairs, compact and extended, per problem family
  stress/                  # special-case families: generators of structured and adversarial instances
  experiments/             # Lab protocols and run manifests (L0 documents)
  lean/                    # Lake project on Mathlib: definitions, statements, proofs; audited with #print axioms
  paper/                   # submodule: On-The-Equivalence-Of-Different-Complexity-Classes
```

Entry points, as reading and as first experiments:

- **Extended formulations.** Yannakakis (1991); Fiorini, Massar, Pokutta, Tiwary, de Wolf (STOC 2012, *JACM* 2015) for the TSP, cut and stable-set polytopes; Rothvoß (STOC 2014, *JACM* 2017) for the matching polytope; surveys by Kaibel (2011) and Conforti, Cornuéjols, Zambelli (2010). First experiment: for small *n*, compute and compare formulation sizes, LP bounds and integrality gaps of compact against extended formulations with the `Formulation` port, and check the numbers against the known results.
- **Approximation limits of LPs and SDPs.** Braun, Fiorini, Pokutta, Steurer (2012); Chan, Lee, Raghavendra, Steurer (2013); Lee, Raghavendra, Steurer (STOC 2015). These connect extension complexity to hardness of approximation.
- **Hardness of approximation.** The PCP theorem and Dinur's proof (2007), Håstad's optimal inapproximability results (2001), Khot's Unique Games Conjecture (2002).
- **Stress-testing special cases as search.** Use the optimisation stack *on the theory*: a skeleton whose solutions are instances and whose objective is an integrality gap or an approximation ratio searches for bad instances. FunSearch found new cap-set constructions with exactly this pattern (programs that generate objects, scored by a checker). Results go in as `SUPPORTS`/`REFUTES` evidence, never as proofs.
- **Lean.** Start with definitions and statements of known results (polytope, extension, slack matrix, nonnegative rank) with `sorry` proofs, then prove small lemmas. LeanDojo ([arXiv:2306.15626](https://arxiv.org/abs/2306.15626)) is the tooling reference for agent-assisted proving. I agree with the Cursor proposal's claim states (`formalized`, `statement_only`, `missing`, `refuted`, `conjectured`) and its rule that a solver run never sets `proved`.

## 4. Relation to existing reports and proposals

**Report 1 (WSmart-Route).** I agree with the safety net (golden logs, Phase 0), the `Problem`/`Solution` layer, the adapters for the four interfaces, the classic chain as a preset, `GraphModel`, `Paradigm` and the labeller. I differ on control flow: report 1 proposes general `Loop`, `Branch`, `Select`, `Parallel` nodes so metaheuristics can be drawn freely. I propose fixed skeletons with typed slots instead, because the codebase is already moving that way (P-34, P-35), because a frozen skeleton has no dispatch cost in its loop, and because a slot grammar is a searchable space for automated algorithm design. A general `Loop` node can come later if a skeleton is missing. I also suggest wrapping `SubProblem` (P-30), not only `ProblemSpec`, when defining `Problem`.

**Report 2 (Second-Mind).** I agree with the selective port, the cargo `lab` feature, the Lab protocol (catalogue, validate, run) and the storage split. I add the research object model with structured protocols, the optimisation-specific views, and the argument map as a third map view.

**Report 3 (Coding-Assistants).** I agree with the wiki on the Hub, proposals and gates, typed messages, the human queue and self pages. I add per-repo wiki homes, executable claim verification, `commitment` messages and the reflection job.

**Cursor proposal.** I agree with the provenance spine (run manifests plus sha256 artifacts), the domain barrier, two executors (search and torch), Gymnasium as an export and not the training API, the claim states for Lean, and keeping the Studio until the classic chain is golden. I differ in two places: the wiki's home (section 3.8, because cloud agents see only the repo), and the search executor, which I would make skeleton-based rather than a general graph interpreter (section 3.1). The Cursor proposal's `GraphDocument` is the right container for both.

## 5. Phased plan

Phases are ordered so each one delivers something usable on its own. Phases in different repos can run in parallel where noted.

| Phase | Repo | Scope | Exit criterion |
|---|---|---|---|
| 0. Golden baseline | WSmart-Route | Golden logs for a fixed policy, seed and day set, plus a short seeded training curve (as report 1 and Cursor propose) | Re-running reproduces the logs byte-for-byte on Afonso's machine |
| 1. Representations and `Problem` | WSmart-Route | `core/repr.py`, `core/problem.py`; wrap `SubProblem` as the routing `Problem` with `Routes`; add knapsack (`Subset`) and flow-shop (`Permutation`) | One generic `two_opt: Move[Permutation]` improves both TSP and flow-shop solutions in tests |
| 2. Skeletons | WSmart-Route | `Trajectory`, `LNS`, `Population`, `HyperHeuristic`, `ConstructImprove` as declarative skeletons; port ALNS, PSOMA and ACO-HH onto them | Ported engines match golden logs; one skeleton solves knapsack with generic operators |
| 3. L1 pipeline | WSmart-Route | `PipelineExecutor` replaces `ACTION_NAMES`/`_ORDER`; the classic chain becomes a preset `GraphDocument` | Classic preset matches Phase 0 logs |
| 4. Learners and coroutine gyms | WSmart-Route | `Learner` family; ALNS and ACO-HH weights move to `CreditLearner`; `external` slots and the Gymnasium wrapper; HH and multi-period envs | A bandit and a small neural selector each drive the same `LNS.select` slot; a Gymnasium check passes on the HH env |
| 5. Formulation port and paradigms | WSmart-Route | `Formulation` for CPTP and knapsack; LP bound module; `Trainer` with supervised, unsupervised and self-supervised paradigms | LP gap reported on every run that has a formulation; one model trained under three paradigms from one config switch |
| 6. Lab ledger and views | Second-Mind (parallel from Phase 1) | `012_lab.cozo` with the research object model; run-manifest import; performance profile, anytime and critical-difference views | A protocol note launches a run set and the report figure re-renders from its query |
| 7. Wiki and comms | Coding-Assistants (parallel from Phase 0) | Wiki format and `ca wiki` ops on the Hub, per-repo homes, claim verification lint, typed messages with `question`/`decision`/`commitment` | A stale seeded claim is flagged by lint; a question → decision loop unblocks a task |
| 8. Research repo | new repo | Layout in section 3.9; first extended-formulation experiment; Lean skeleton with audited statements | Known integrality gaps reproduced; `#print axioms` audit wired into lint |
| 9. Rust hot paths | WSmart-Route | PyO3 crate for `Permutation`/`Routes` deltas and multi-period dynamics, with the Python oracle in tests | Same outputs, measured speed-up on the training env |

## 6. Risks and mitigations

- **Skeletons may not cover every engine.** Some of the ~108 routing families will not fit any skeleton. Mitigation: they stay black-box `Solve` nodes, which costs nothing; add skeletons only when three engines share a loop.
- **Representation-generic operators can be slow.** Mitigation: generic versions are the reference; representations may register accelerated operators and delta evaluators (routing already has them), and Rust comes in Phase 9.
- **Coroutine executors complicate seeding.** Mitigation: per-slot RNG streams derived from node ids and the existing `shared_env_seed`/`policy_seed` split, and golden tests for every ported engine.
- **Learner unification can over-abstract.** Mitigation: start with two concrete learners (credit, bandit) on one slot type, and widen only when a third use appears.
- **The Lab and the WSmart refactor depend on each other.** Mitigation: the Lab ledger reads run manifests, which the current code can emit before any refactor; the editor waits for the catalogue.
- **Wiki homes multiply.** Mitigation: one format, one Hub index across homes, and lint that checks cross-home links.
- **Stress-test results can be over-read as theory.** Mitigation: the claim-state rules, and `SUPPORTS`/`REFUTES` edges that never change a claim's proof status.

## 7. Open questions for Afonso

These are new questions. The Cursor proposal's questions (Milestone A order, Studio lifetime, network literature, report compiler, React 19) still stand, and I do not repeat them.

1. **Skeletons or free-form loops?** Are you happy for search algorithms to be skeletons with slots (with a black-box escape hatch), or do you want arbitrary loops drawable in the editor from the start?
2. **First non-routing problems.** I suggest knapsack (`Subset`) and flow-shop (`Permutation`) because they exercise two new representations with cheap evaluation. Would a problem closer to your thesis (inventory routing, a selection-plus-scheduling problem) be more useful?
3. **Formulation backend.** Should the `Formulation` port target one modelling layer (linopy, Pyomo, or OR-Tools MathOpt) so it can run without Gurobi, or wrap gurobipy directly as the code does today?
4. **Automated algorithm design as research.** The slot grammar plus `BlackBoxLearner` (irace or an LLM proposer) is a paper direction in itself. Should it be planned as one, or kept as infrastructure only?
5. **Wiki homes.** Do you accept per-repo `.agent/wiki/` homes alongside the Second-Mind vault, or do you want one vault and mirrors into repos?
6. **Rust scope.** Should Rust hot paths be scheduled now as a learning project alongside Phase 2, or wait until the Python references are golden?

## 8. References

Repos, at the commits in the header:

- WSmart-Route: `logic/src/policies/routing/meta_heuristics/population_search.py`, `logic/src/policies/routing/hyper_heuristics/hyper_heuristic_base.py`, `logic/src/policies/routing/base/sub_problem.py`, `logic/src/policies/helpers/operators/intra_route_local_search/k_opt.py`, `logic/src/tracking/attention_buffer.py`, `logic/src/tracking/execution_trace.py`, `logic/src/data/processor/transforms.py`, `logic/src/pipeline/simulations/pipeline.py`, `logic/src/pipeline/learning/core/`.
- Second-Mind: `frontend/src-tauri/src/vault/mod.rs`.
- Coding-Assistants: `docs/moon/roadmaps/{memory,communication}.md`, `crates/hub/src/store/types.rs`.
- Complexity classes: commit `e15616b`.

Earlier documents on this branch: [reports/wsmart-route.md](../reports/wsmart-route.md), [reports/second-mind.md](../reports/second-mind.md), [reports/coding-assistants.md](../reports/coding-assistants.md), [proposals/cursor-agent.md](cursor-agent.md).

External:

- Chase, *Wiki Memory*, LangChain blog, 2026-06-30. [langchain.com/blog/wiki-memory](https://www.langchain.com/blog/wiki-memory). The [X post](https://x.com/hwchase17/status/2071963622298050997) could not be fetched.
- Karpathy, *LLM Wiki*. [gist](https://gist.github.com/karpathy/442a6bf555914893e9891c11519de94f).
- Burke et al., *HyFlex*. [PDF](http://cs.stir.ac.uk/~goc/papers/MISTA09RevisedHyFlex.pdf).
- López-Ibáñez, Dubois-Lacoste, Pérez Cáceres, Birattari, Stützle. *The irace package*. Operations Research Perspectives 3 (2016).
- Pagnozzi, Stützle. *Automatic design of hybrid stochastic local search algorithms for permutation flowshop problems*. EJOR 276 (2019).
- Romera-Paredes et al. *Mathematical discoveries from program search with large language models* (FunSearch). Nature 625 (2024). [doi:10.1038/s41586-023-06924-6](https://doi.org/10.1038/s41586-023-06924-6).
- Liu et al. *Evolution of Heuristics* (EoH). [arXiv:2401.02051](https://arxiv.org/abs/2401.02051).
- Ye et al. *ReEvo*. [arXiv:2402.01145](https://arxiv.org/abs/2402.01145).
- Berto et al. *RL4CO*. [arXiv:2306.17100](https://arxiv.org/abs/2306.17100).
- Bonnet et al. *Jumanji*. [arXiv:2306.09884](https://arxiv.org/abs/2306.09884).
- Prouvost et al. *Ecole*. [arXiv:2011.06069](https://arxiv.org/abs/2011.06069).
- Bengio, Lodi, Prouvost. *Machine learning for combinatorial optimization: a methodological tour d'horizon*. EJOR 290 (2021).
- Karalias, Loukas. *Erdős Goes Neural*. [arXiv:2006.10643](https://arxiv.org/abs/2006.10643).
- Min, Bai, Gomes. *Unsupervised Learning for Solving the Travelling Salesman Problem*. [arXiv:2303.10538](https://arxiv.org/abs/2303.10538).
- Sun, Yang. *DIFUSCO*. [arXiv:2302.08224](https://arxiv.org/abs/2302.08224).
- Kidger, Garcia. *Equinox*. [arXiv:2111.00254](https://arxiv.org/abs/2111.00254).
- Dolan, Moré. *Benchmarking optimization software with performance profiles*. Math. Programming 91 (2002).
- Berthold. *Measuring the impact of primal heuristics*. OR Letters 41 (2013).
- Demšar. *Statistical comparisons of classifiers over multiple data sets*. JMLR 7 (2006).
- Smith-Miles, Muñoz. *Instance Space Analysis for Algorithm Testing*. ACM Computing Surveys 55 (2023).
- Ochoa, Malan, Blum. *Search trajectory networks*. Applied Soft Computing 109 (2021).
- Yannakakis. *Expressing combinatorial optimization problems by linear programs*. JCSS 43 (1991).
- Fiorini, Massar, Pokutta, Tiwary, de Wolf. *Exponential lower bounds for polytopes in combinatorial optimization*. JACM 62 (2015).
- Rothvoß. *The matching polytope has exponential extension complexity*. JACM 64 (2017).
- Braun, Fiorini, Pokutta, Steurer. *Approximation limits of linear programs (beyond hierarchies)*. FOCS 2012.
- Chan, Lee, Raghavendra, Steurer. *Approximate constraint satisfaction requires large LP relaxations*. FOCS 2013.
- Lee, Raghavendra, Steurer. *Lower bounds on the size of semidefinite programming relaxations*. STOC 2015.
- Kaibel. *Extended formulations in combinatorial optimization*. Optima 85 (2011).
- Conforti, Cornuéjols, Zambelli. *Extended formulations in combinatorial optimization*. 4OR 8 (2010).
- Håstad. *Some optimal inapproximability results*. JACM 48 (2001).
- Khot. *On the power of unique 2-prover 1-round games*. STOC 2002.
- Dinur. *The PCP theorem by gap amplification*. JACM 54 (2007).
- Yang et al. *LeanDojo*. [arXiv:2306.15626](https://arxiv.org/abs/2306.15626).
