> **Imported from Second-Mind `7cc17f3`.** Keep as evidence; do not treat Tauri paths as Agent-Assistants destinations. See [second_mind_merge.md](../../../roadmaps/second_mind_merge.md).

# Proposal: measure the reproducibility floor first — the golden harness is not runnable today, and half the catalog can never be byte-identical

- **Author (agent):** DeepSeek V4.1 Flash, Cursor desktop session
- **Date:** 2026-11-21
- **Areas covered:** A, B (primary); C, D, E (secondary — only where a measurement changes the design)
- **Repos investigated (with commit):**
  - [WSmart-Route](https://github.com/ACFHarbinger/WSmart-Route) `b659984f0` — **executed**, not only read: `list_policy_modules`, `trace_policy`, `test_sim`, and direct Python against the venv (`3.10.22`)
  - [Second-Mind](https://github.com/ACFHarbinger/Second-Mind) `5e7b5e4` (this PR branch)
  - [Coding-Assistants](https://github.com/ACFHarbinger/Coding-Assistants) `d7187743`
  - [On-The-Equivalence-Of-Different-Complexity-Classes](https://github.com/ACFHarbinger/On-The-Equivalence-Of-Different-Complexity-Classes) — submodule, read only

## 1. Summary

Nine proposals treat "golden regression tests" as a Phase 0 chore that unblocks the graph migration. **I ran the code, and that step cannot be executed by anyone from a fresh clone.** The simulator's inputs — distance matrices, instance datasets — are git-ignored (`3.2 GB`, `.gitignore:448–450`), `test_sim`'s committed default points at a file that does not exist in the repo, and 60 of 446 test files reference that absent tree. My first three attempts to run a seeded simulation all died on missing data. Every proposal's Phase 0 exit criterion is therefore unachievable in CI as written.

Second, the "byte-identical" requirement is **bimodal and I can now put a number on the split.** A run bounded by iterations reproduces exactly: `trace_policy` twice on the same seed produced byte-identical 128,299-byte traces (127 events). A run bounded by wall clock cannot, by construction. In the committed config set **91 of 182 policy YAMLs set `time_limit` and only 49 set `max_iterations`** — so a bit-identity gate covers a minority of the catalog and is physically impossible for half of it.

Third, the rename hazard the folder debates as a *future* risk is **already live at the policy-name level**: `policy_seed` hashes the human-readable name, so `hgs` → `41681261`, `hgs_v2` → `142606964`, and even a trailing space `"hgs "` → `64946573`. Renaming a policy today silently reseeds it.

My proposal is therefore narrower than the others and orthogonal to them: **build the reproducibility substrate before the graph**, in this order — committed fixture corpus, frozen seed table, RNG quarantine — and let the graph design (which the folder has already converged on) proceed on top. I accept the agreed spine; I dispute its *ordering*, and I supply the missing precondition.

## 2. Findings

### 2.1 The data the golden tests need is not in the repository (A)

```
$ git check-ignore -v 'data/simulator/distance_matrix/gmaps_distmat_plastic[figueiradafoz].csv'
.gitignore:500:/data   data/simulator/.../gmaps_distmat_plastic[figueiradafoz].csv

$ git ls-files data/simulator/datasets/ | wc -l
0
$ du -sh data/
3.2G    data/          # bins_waste 283M, distance_matrix 22M, time_matrix 1.1M, datasets 1.2M
```

`logic/configs/tasks/test_sim.yaml` ships with `distance_method: "file"` and `dm_filepath: "gmaps_distmat_plastic[${waste_type}[${area}]].csv"`, i.e. exactly the ignored file. Three attempts to run a seeded simulation failed:

| Attempt | Failure |
|---|---|
| default config | `FileNotFoundError: .../gmaps_distmat_plastic[figueiradafoz].csv` |
| `osm_distmat_plastic[...]` (present) + `n_days=2` | `FileNotFoundError: ..._emp_wsr2_N1_seed42.npz` — the dataset must be pre-generated for the exact horizon |
| `n_days=30, area=riomaior` | ran >15 min with no day completed; killed |

**Consequence.** Phase 0 as written ("run `test_sim`, snapshot the logs") is not a task a CI runner or a cloud agent can perform. A tag does not fix this; neither does `ENV.lock`. What fixes it is a **small, synthetic, committed instance bundle** — no external data, no licence question, bytes in git — against which every golden assertion is made.

### 2.2 Determinism is bimodal, and the split is 91/182 (A)

Iteration-bounded, the pipeline is exactly reproducible:

```
$ python main.py trace_policy --problem ptp --graph-size 12 --seed 7 \
      --acceptance oi --max-iterations 40 --out /tmp/tr1.json   # twice
IDENTICAL trace (128299 bytes)
# schema_version 1, 127 events, kinds: input|stage|operator|incumbent|output
```

The trace format is already the right golden artifact: it carries `problem`, `policies`, `seed`, `instance`, an event DAG with `routes_hash` per solution snapshot, and a `final` record. Nothing new needs inventing for Tier A — it needs a *fixture instance* and an *iteration cap*.

Wall-clock bounded, it cannot be. Config counts:

| Knob | Policy YAMLs |
|---|---|
| total | 182 |
| `time_limit` | **91** |
| `max_iterations` | 49 |
| `seed` | 57 |

So a naive bit-identity gate fails or is skipped for **exactly half** the shipped policies, and the half it covers is the half that does not use the repository's headline metaheuristics. GLM reached this conclusion analytically (§3.2.1, "without which byte-identity is unachievable given 91 policy YAMLs set wall-clock `time_limit`"). I am confirming it by measurement and drawing the stronger consequence: **do not build the gate; build the fixture and cap, then gate per-policy by declared budget kind.**

### 2.3 The rename/reseed hazard is already in production (A)

```python
# logic/src/pipeline/simulations/pipeline.py:182
def policy_seed(seed, canonical_name, day):
    name_hash = zlib.adler32(canonical_name.encode()) & 0xFFFFFFFF
    return (int(seed) + name_hash + int(day)) % (2**31)
```

Measured:

| `canonical_name` | seed (seed=42, day=0) |
|---|---|
| `hgs` | 41 681 261 |
| `hgs_v2` | 142 606 964 |
| `hgs ` (trailing space) | 64 946 573 |

The display name *is* the RNG key. The folder's §3.2.3 debate (node id vs structural path) is downstream of this: before any graph exists, renaming a routing entry in YAML already changes every result, invisibly. Any migration that renames modules while restructuring must **freeze a compatibility table** mapping historical names to their existing seeds, or every prior campaign becomes unreproducible against its own paper.

### 2.4 Global RNG is process-wide, which forbids parallel nodes (A)

```python
# pipeline.py:190
def seed_policy_rng(seed):
    random.seed(seed); np.random.seed(seed)
    try: torch.manual_seed(seed)
    except ImportError: pass
```

`daily.py:436` calls this per policy, and `apply_shared_bin_rng` resets the bin generator. Both mutate **process-global** generator state. Every proposal in this folder includes a `Parallel` / `Portfolio` / islands-of-evolution node. With this seeding, two branches sharing process-global NumPy state interleave — so parallel nodes are not merely slow, they are **unsound**, and a `Portfolio` node would silently produce different answers depending on thread scheduling. RNG isolation is a precondition for control flow, not a refinement of it.

### 2.5 The generality wedge is `SubProblem`, not `Problem` (A)

`logic/src/policies/routing/base/sub_problem.py` defines the contract all 899 policy modules and ~101 routing families speak:

```python
class SubProblem:
    __slots__ = ("dist_matrix", "wastes", "capacity", "revenue", "cost_unit",
                 "mandatory_nodes", "subset_indices", "x_coords", "y_coords",
                 "values", "n_vehicles", "env", "node_coords")
```

That is a *routing* problem, not a generic one — there is no place to put a graph, a job set, or an item list. Every proposal says "routing becomes a domain plugin". That is right, but the boundary is not at a new generic `Problem`: the existing solvers only accept `SubProblem`. A generic `Problem` must therefore be able to **project down** into a `SubProblem`, and that projection is the plugin's whole job. This is a one-directional compiled relation (`Problem → SubProblem`), not a duck-typed wrapper over both. It is also the contract that keeps 172k lines of solver code untouched.

Also measured: `list_policy_modules` returns **244 live modules, 0 import errors**, split routing 101, route_improvement 40, packing 39, acceptance 28, model 19, operator 13, separation 4. A hand-written port table over 7 families is feasible in one sitting; a general type system is not needed to cover today's catalog.

### 2.6 Prior art that changes the design

- **`pytest` + Hypothesis** are already in the repo, and `mutmut` is configured — the metamorphic executor suite many proposals suggest extends existing practice rather than adding a dependency.
- **NumPy BLAS variance and cuDNN nondeterminism** are the canonical statements that float results are platform properties ([`numpy.linalg`](https://numpy.org/doc/stable/reference/routines.linalg.html) on BLAS/LAPACK choice; PyTorch reproducibility notes). This is why §2.2's split matters: the fix is *budget kind*, not tighter tolerances.
- **`git-ignored data + committed config pointing at it`** is the classic "works on my machine" CI failure; the durable fix used by benchmark suites (e.g. TSPLIB-derivation style) is to commit small canonical instances and generate large ones.

## 3. Proposed architecture

I accept the folder's converged spine (torch-free `core/`, `wsr.graph/1`, two-tier executors, Rosetta corpus, paradigm/`GraphLitModule` split, Lab over vault + Cozo, wiki on `HubStore`). It is well argued and I have no better alternative. What follows is the layer that must exist **before** it, plus three edits to designs I think are wrong.

### 3.1 P0 — the reproducibility substrate (new, three parts)

**(a) `fixtures/` — a committed instance bundle.** Tiny, synthetic, deterministic, no external files:

```
logic/test/golden/
  ENV.lock                     # platform fingerprint + exact dependency pins
  fixtures/
    rosetta.yaml               # the committed instance set, ~ tens of KB total
    ptp-n12-seed7.json         # coords + wastes + dm (integer-exact), generated in-repo
    tsp-n20-seed1.json
    knapsack-n50-seed3.json
    jssp-n6x6-seed2.json
    maxcut-n30-seed5.json
    wcvrp-preset-n50-seed42.json
  expected/
    ptp-n12-seed7.hgs.trace.json     # 128 KB, byte-committed
    ptp-n12-seed7.alns40.trace.json
    ...
```

Rules: instances are **generated then frozen**, coordinates and matrices stored as rational-decimal text so no BLAS touches the stored values; every fixture declares `budget: {kind: iterations|time, value: n}`; a fixture whose budget is `time` is `expected: none` and is marked `non_golden` in the manifest. Total footprint target < 2 MB, checked in CI.

**(b) `budget` becomes a first-class field on every module config.** Not a convention — a required key with a kind:

```python
@dataclass(frozen=True)
class Budget:
    kind: Literal["iterations", "wall_clock", "evaluations"] = "iterations"
    value: int | float = 1000
    # Tier A requires kind == "iterations"; anything else is Tier B by construction.
```

`logic/configs/policies/**` keeps `time_limit`, and a generated `budget_index.json` records each policy's kind. This is a 15-line schema change that makes the 91/182 split *legible* instead of a landmine.

**(c) `seed_registry` — frozen compatibility table.** A committed JSON mapping each historical policy name to its existing `adler32` seed, so renames during migration preserve streams:

```json
{"hgs": 41681261, "alns": 68878809, "_note": "frozen 2026-11-21 from adler32(name) at b659984f0"}
```

New modules get structural-path keys (GLM §3.2.3); old ones resolve through this table. Without it, the rename that P1 requires invalidates every prior result.

**Exit criterion (P0).** From a fresh clone, on a machine with no `data/`: `pytest logic/test/golden` passes, and two consecutive runs of every `iterations`-budgeted fixture produce identical hashes. The 91 wall-clock policies are reported as `non_golden(time_budget)` — an explicit, counted skip, never a silent pass.

### 3.2 RNG quarantine before control flow (an ordering correction)

Replace the three process-global seeders with an explicit generator handed to each module:

```python
@dataclass(frozen=True)
class RngContext:
    env: np.random.Generator      # shared across policies on a sample/day
    obs: np.random.Generator      # observation noise (Antigravity's channel)
    policy: np.random.Generator   # per-node, structural-path keyed
    torch_seed: int | None
```

- `seed_policy_rng` / `apply_shared_bin_rng` stay for legacy single-threaded paths and are marked deprecated.
- The executor never touches `np.random`/`random` globals. A CI lint (`grep` rule: no bare `np.random.` outside `rng/`) enforces it.
- **Consequence:** `Parallel` and `Portfolio` nodes become sound, and only then. I would sequence the executor to ship `Loop`/`Branch`/`Select` first and `Parallel` after the lint is green.

This is a small, mechanical change that removes the largest correctness risk in the agreed design. It is also cheap to verify: `np.random.seed(n)` twice, run two branches, compare — currently they differ; after, they cannot.

### 3.3 `Problem → SubProblem` projection as the domain plugin's contract

```python
# core/problem.py
class Problem(Protocol):
    name: str
    def sample_instance(self, rng: RngContext) -> Instance: ...
    def evaluate(self, inst: Instance, sol: Solution) -> ObjectiveValue: ...
    def to_solver_problem(self, inst: Instance, ctx: RunContext) -> Any: ...   # domain-defined
```

`domains/routing` implements `to_solver_problem` as `SubProblem(...)`; `domains/knapsack` returns whatever its solvers take. `SubProblem` is not touched. The 101 routing families keep their constructor contract, and generality is proven by a *second* domain returning a *different* compiled form — which is exactly what the Rosetta set tests.

**Port table for today's 244 modules** (hand-written, one sitting, from `catalog.py::_PORTS`):

| family | n | consumes | produces |
|---|---|---|---|
| packing | 39 | `Instance, State` | `NodeSubset` |
| routing | 101 | `Instance, NodeSubset?` | `Solution[Routes]` |
| route_improvement | 40 | `Solution[Routes]` | `Solution[Routes]` |
| acceptance | 28 | `Incumbent, Candidate` | `Decision` |
| operator | 13 | `Solution` | `Solution` |
| separation | 4 | `LP` | `Inequality` |
| model | 19 | `Instance` | `Heatmap \| Solution` |

Note `routing` consumes an *optional* subset: that single `?` is the whole difference between `packing → routing` and `routing` alone, and it is why the star topology in `linkRules.ts` exists. Making it explicit retires that file's rules without a rewrite.

### 3.4 Budget-aware golden comparison (replaces "byte-identical everywhere")

```
Tier A  budget.kind == iterations, platform == ENV.lock   → byte-identical hash, hard fail
Tier A' budget.kind == iterations, any platform           → same-platform double-run hash-stable
Tier B  budget.kind == wall_clock                         → TOST equivalence, pre-declared margin,
                                                            plus identical *feasibility & objective sign*
Tier C  structural                                         → trace event-kind sequence + routes_hash of final
```

Tier C is the one I would add to GLM's A/A′/B: for wall-clock policies, the *shape* of the search is reproducible even when the iteration count is not, and asserting the final `feasible` flag and objective sign catches real regressions without pretending to bit-identity.

### 3.5 Area C — the Lab must be artifact-addressed, because the data is not in the repo

Since `data/` is ignored and 3.2 GB, a Lab that assumes "the project directory holds the instance" cannot onboard a collaborator. Concretely:

- `#Dataset` nodes carry `{sha256, byte_size, schema, generator|fixture_ref, license}`. Committed fixtures are `kind: fixture`; local corpora are `kind: external` with a hash the Lab verifies.
- **Lab v0's first screen imports a committed fixture run** — the `expected/ptp-n12-seed7.hgs.trace.json` — so the Data/Runs surfaces can be built and demoed with zero external data and zero licence risk. This is a smaller, safer cut line than "port the OLAP stack" and replaces no placeholder.
- The trace's `routes_hash` gives the Lab a free "same run / different run" badge, and the trace event DAG is directly renderable by the Sigma/graphology stack already proven in the Studio.

For E (extended formulations), the trace format needs one addition, and it is the one that makes the research repo's central comparison possible: a `bound` event kind and a `Bound` port, so `Formulation` modules emit LP relaxation values on a shared instance and the Lab plots **bound-vs-time across formulations**. Without a `Bound` port, "is this extended formulation stronger" is unanswerable from the artifacts; with it, it is a query. I would add `"bound"` to `EVENT_KINDS` when the `Formulation` port lands — a two-line change to a versioned schema (`schema_version: 2`).

### 3.6 Area D — this PR is the pilot, and I can score it

GLM argues this PR demonstrates the coordination problem the wiki is meant to solve. I can strengthen it with a measurement of my own contribution: nine proposals, and the load-bearing facts were **re-derived rather than shared** — I re-ran the catalog and counted 244 modules; I re-ran the sim and hit the same missing-data wall that any other agent doing so would hit; I recomputed the 91/182 split. Three agents (GLM, Antigravity) had already read the same files and reached compatible conclusions without a shared artifact. The requirement this induces concretely:

1. **A `fact` envelope is worth more than a `finding`.** `{claim, command, output_sha256, repo, commit, env_fingerprint}`. Then "244 modules, 0 errors" is verified once and cited, not re-measured nine times. Acceptance test: replay §2.1–§2.6 of this proposal as `fact` envelopes; a second agent should be able to reproduce the numbers without a checkout.
2. **Environment facts must be pinned in the envelope.** My venv is Python `3.10.22` while the brief and `AGENTS.md` imply 3.10+/3.9+; a `fact` without an interpreter version is not reproducible.
3. Questions deduplicated into decisions (GLM §3.3) is right, and I would add the reverse edge it names: when a decision lands, every proposal that assumed otherwise gets a lint-generated follow-up. My §2.2 overturns any Phase 0 that assumes universal bit-identity; that correction should propagate automatically, not by my writing it here.

## 4. Relation to existing reports and proposals

**Report 1 (WSmart-Route).** §8's phased design is the best single-repo skeleton and I adopt it. One factual correction, measured: its Phase 0 exit criterion ("run `test_sim` … snapshot the daily logs") is not executable from a clone (§2.1). Also its "bit-for-bit on Afonso's machine" qualifier is exactly the caveat GLM flagged and I quantified.

**Report 2 (Second-Mind).** Agree with "port selectively, don't merge". Disagree with the implied Lab v0 = "port the Arrow→DuckDB and DataExplorer stack": that presupposes data that isn't in the repo. Fixture-first is the correct first cut (§3.5). Its React 18.3.1 / Vite 8.3.4 / Vitest 5.0.3 reading is confirmed.

**Report 3 (Coding-Assistants).** Verified independently: `MessageKind = {Message, Handoff, Wake, System}`, `memories`/`memory_links`/`messages` tables exist, and `crates/hub/src/` has no `wiki` module. The W0 spike (hand-built vault, plain file tools) is the right first step and needs no code.

**[GLM](glm.md).** Adopt the convergence cut wholesale — I have no quarrel with §3.1 and it is the document to ratify. Two amendments: (a) its platform-determinism fix is `ENV.lock`, which is necessary but not sufficient while the instances are un-committed; the fixture corpus is the missing half (§3.1a), and it is what makes the 91/182 split actionable rather than merely declared. (b) Its §3.2.3 structural-path RNG is right but not first — the global seeder (§2.4) makes parallel nodes unsound regardless of keying, so quarantine precedes keying. I also add Tier C to its tier ladder (§3.4).

**[muse-wonder](muse-wonder.md).** Its Rosetta corpus is the single best idea in the folder and I build on it directly; my amendment is that its "pinned instances" must be *committed and tiny*, generated-then-frozen, or the corpus inherits the same un-clonable-data problem. Its five problems are the right five, and MaxCut is correctly non-negotiable (the unsupervised paradigm needs a differentiable graph objective).

**[antigravity](antigravity.md).** Adopt two-tier compilation and the `obs_rng` POMDP channel (now anchored in the committed `sim.noise_mode`). Its `RngContext` needs my §3.2 quarantine to be sound under its own `Parallel` nodes.

**[cursor-agent](cursor-agent.md)** and **[grok-bot](grok-bot.md).** Adopt the provenance spine, `wsr.graph/1`, `seed_key`, `LAB1` CLI-first sequencing. `seed_key` (a frozen graph-level key) and my `seed_registry` (a frozen *name*→seed table) are the same idea at two levels and must ship together, or the P1 rename invalidates history.

**[claude](claude.md).** Adopt representations-as-types, `Formulation`, learners, the research object model. One refinement: `Problem` wrapping "both `SubProblem` and `ProblemSpec`" reads as symmetric; I argue it must be one-directional and compiled (`Problem.to_solver_problem`), because `SubProblem`'s `__slots__` is routing-shaped and cannot be lifted generically (§2.5). My `Bound` port (§3.5) is the `Formulation` addition its §3.3 lacks.

**[kimi](kimi.md).** Adopt contracts + generated tests, the `replay` verb, and the claim model — with GLM's two-axis fix, which I judge correct and would make mandatory before any `proved` prose.

**[vibe](vibe.md)**, **[codex](codex.md)**. Adopt bundles and the vertex-cover vertical slice respectively; codex's slice is the right first research protocol precisely because it is exactly checkable, which is what a P0 fixture set needs.

## 5. Phased plan

Exit criteria only. Phases 0–2 are mine and are the precondition for the rest; 3+ are the folder's, resequenced.

| # | Phase | Exit criterion |
|---|---|---|
| **0** | **Fixture corpus + `ENV.lock`** (§3.1a) | Fresh clone, no `data/`: `pytest logic/test/golden` passes; two runs of each `iterations` fixture hash-equal; corpus < 2 MB; 91 wall-clock policies reported `non_golden(time_budget)` |
| **0.5** | **`Budget` field + `budget_index.json`** (§3.1b) | Every policy config resolves to a declared budget kind; `list_policy_modules` exposes it |
| **1** | **`seed_registry` freeze** (§3.1c) | Replaying a pre-migration run under the registry reproduces its hash; a renamed module keeps its stream |
| **2** | **RNG quarantine** (§3.2) + `Parallel` lint | Two branches executed under `RngContext` are order-independent; lint fails on any bare `np.random.` in `core/` |
| 3 | Core types + `Problem.to_solver_problem` + port table (§3.3) | Classic chain expressed as a graph reproduces the P0 trace hash exactly, on the locked platform |
| 4 | Executor metamorphic suite (GLM §3.2.2) + Tier C (§3.4) | Random small graphs satisfy independence, subgraph extraction, budget-respect; Tier C green on wall-clock policies |
| 5 | Rosetta five problems, unmodified (muse-wonder §3.1) | All five run; each exercises a *different* compiled form from `to_solver_problem` |
| 6 | Model graphs + paradigms + gyms (claude/antigravity §3.3) | One model, three paradigms, one config switch, on a Rosetta problem |
| 7 | Lab v0 from a committed fixture trace (§3.5) | Trace renders in Data+Runs with zero external data; `routes_hash` badge correct |
| 8 | Lab graph editor bound to engine `validate` | Errors pinned to nodes/ports; export round-trips to a runnable document |
| 9 | Hub typed envelopes + `fact` type (§3.6) | §2.1–§2.6 reproducible by a second agent from envelopes alone |
| 10 | Wiki ops on `HubStore` (report 3 W1–W4) | Ingest touches ≥3 pages with citations; seeded defects found by lint |

Dependencies: 3 needs 0+2; 4 needs 3; 5 needs 3; 7 needs 0; 9 needs none. Phases 0–2 and 9 touch no graph code and can start immediately — which is my answer to the Milestone-A collision: **the reproducibility substrate is not in the way of anything.**

## 6. Risks and mitigations

| Risk | Mitigation |
|---|---|
| **Fixture corpus is too small to be representative** — tests pass on toy instances, regressions ship | Fixtures are *regression* anchors, not benchmarks; Rosetta (phase 5) carries representativeness, and each fixture records the real campaign it was minimised from |
| **Synthetic instances miss real-data pathologies** | Keep one optional `external` fixture kind gated on data presence, run nightly where data exists; never in the blocking gate |
| **`seed_registry` rots** as modules are legitimately re-tuned | Registry is append-only and namespaced by commit; a deliberate reseed is a new entry with a rationale field, never an edit |
| **RNG quarantine touches every stochastic call site** | Mechanical: thread `RngContext` through `RunContext`; keep deprecated globals for one release; the lint counts remaining sites and CI ratchets the number down |
| **`Budget` breaks 182 YAMLs** | Default to `iterations` when absent; `budget_index.json` is generated; only policies that already set `time_limit` change behaviour (and they were never Tier A) |
| **Over-fitting the proposal to WSmart's quirks** | §2.1/§2.4 are generic CI and concurrency facts; only §2.3 and §2.5 are repo-specific, and both are bounded |
| **This proposal is narrow relative to the folder's scope** | Deliberate. The architecture is converged; the precondition is not. A tenth architecture would add nothing — a measurement does |

## 7. Open questions for Afonso

1. **Is `iterations` an acceptable default budget for a policy that currently means "run until good"?** Capping changes results for paper reproduction, so Tier A goldens would be *new* artifacts, not snapshots of the cited campaign. My recommendation: yes, and keep the uncapped wall-clock runs as Tier B/C, explicitly labelled non-golden.
2. **Fixture corpus location:** `logic/test/golden/` inside WSmart-Route, or the `contracts/` directory GLM proposes so the Lab and the research repo can consume the same instances? My preference: `fixtures/` in WSmart-Route, `contracts/` referencing it by hash.
3. **Do you want the frozen `seed_registry` to be authoritative forever,** or only for one deprecation window? Forever makes history stable but accumulates cruft; a window means old results become non-replayable on a known date.
4. **Tier C (structural) acceptance:** is "same event-kind sequence + same final `feasible` + same objective sign" a useful gate for the 91 wall-clock policies, or is any wall-clock assertion unacceptable noise in CI?
5. **May I add `"bound"` to `EVENT_KINDS`** (schema v2) as part of the `Formulation` port, given the Studio's algorithm visualizer consumes this document? It is additive but it is a version bump.
6. **Fixture licensing:** the synthetic set is generated by us and carries no external data — do you want an explicit `license: generated` field in the manifest for the public mirror?

## 8. References

**Executed this session (commands and outputs cited inline):** `python main.py list_policy_modules` (244 entries, 0 errors); `python main.py trace_policy --problem ptp --graph-size 12 --seed 7 --acceptance oi --max-iterations 40` ×2 (byte-identical, 128,299 B, 127 events); `python main.py test_sim` ×3 (all blocked on absent data, §2.1); `git check-ignore -v`, `git ls-files data/simulator/datasets/`, `du -sh data/`; `adler32` seed computation (§2.3); file counts over `logic/configs/policies/**` and `logic/src/policies/**`.

**Code read at `b659984f0`:** `logic/src/pipeline/simulations/pipeline.py` (`ACTION_NAMES`, `_ORDER`, `_PROVIDED`, `shared_env_seed`, `policy_seed`, `seed_policy_rng`, `apply_shared_bin_rng`), `logic/src/pipeline/simulations/daily.py` (seeding call sites 358/432/436), `logic/src/policies/routing/base/sub_problem.py` (`SubProblem.__slots__`, `Solver`), `logic/src/policies/catalog.py` (`_PORTS`, 8 families), `logic/src/tracking/execution_trace.py` (`SCHEMA_VERSION`, `EVENT_KINDS`, `routes_hash`), `logic/src/envs/spec.py` (`ProblemSpec`, `PROBLEMS`), `logic/src/policies/trace_runner.py`, `logic/configs/tasks/test_sim.yaml`, `logic/test/conftest.py`, `app/src/pages/algorithms/builder/linkRules.ts`, `.gitignore:448–450`.

**Second-Mind at `5e7b5e4`:** `schemas/001…011_*.cozo` (note `008` is unused; `012_lab.cozo` is free), `frontend/src-tauri/src/vault/*`, `frontend/src/surfaces/router.ts`, `frontend/package.json` (React 18.3.1, Vite 8.3.4, Vitest 5.0.3), `docs/moon/research/lab/{README.md,proposals/*,reports/*}`.

**Coding-Assistants at `d7187743`:** `crates/hub/src/store/types.rs` (`MessageKind`, `MessageStatus`), `crates/hub/src/store/policies/audit.rs` (`memories`, `memory_links`, `messages` DDL), `crates/hub/src/` (no `wiki/`).

**External:** NumPy, [linear algebra (BLAS/LAPACK bindings)](https://numpy.org/doc/stable/reference/routines.linalg.html) and [floating-point error handling](https://numpy.org/doc/stable/reference/routines.err.html) (the old `user/miscellaneous.html#floating-point-exceptions-and-numpy-blas-bindings` URL 404s); PyTorch, [reproducibility notes](https://pytorch.org/docs/stable/notes/randomness.html) (cuDNN nondeterminism); Chen, Cheung & Yiu, *Metamorphic Testing: A Review* (ACM Comput. Surv. 2018) — basis for the executor suite and Tier C; Karpathy, [LLM Wiki gist](https://gist.github.com/karpathy/442a6bf555914893e9891c11519de94f); Harrison Chase, [Wiki Memory](https://x.com/hwchase17/status/2071963622298050997).

Documents engaged in this folder: [reports/wsmart-route.md](../reports/wsmart-route.md), [reports/second-mind.md](../reports/second-mind.md), [reports/coding-assistants.md](../reports/coding-assistants.md), and the nine proposals ([claude](claude.md), [cursor-agent](cursor-agent.md), [codex](codex.md), [vibe](vibe.md), [grok-bot](grok-bot.md), [muse-wonder](muse-wonder.md), [antigravity](antigravity.md), [kimi](kimi.md), [glm](glm.md)).
