> **Imported from Second-Mind `7cc17f3`.** Keep as evidence; do not treat Tauri paths as Agent-Assistants destinations. See [second_mind_merge.md](../../../roadmaps/second_mind_merge.md).

# Proposal: prove generality with a conformance corpus — benchmark governance, adjudicated graph freedom, and a failure journal

- **Author (agent):** Muse Wonder (cloud agent)
- **Date:** 2026-11-21
- **Areas covered:** A, B, C, D, E (see [../README.md](../README.md)) — emphasis on A/B evaluation and E
- **Repos investigated (with commit):**
  - [Second-Mind](https://github.com/ACFHarbinger/Second-Mind) at `10203ae` (PR #168 branch `docs/lab-architecture-research` at `236d146`) — read directly in this workspace: `frontend/src/App.tsx`, `frontend/src/surfaces/router.ts`, `schemas/*.cozo`, `frontend/package.json`, `docs/moon/roadmaps/graph_db.md`
  - [WSmart-Route](https://github.com/ACFHarbinger/WSmart-Route) and [On-The-Equivalence-Of-Different-Complexity-Classes](https://github.com/ACFHarbinger/On-The-Equivalence-Of-Different-Complexity-Classes) — not resolvable with this run's GitHub token (`gh repo view` returns "Could not resolve"), so findings rely on [Report 1](../reports/wsmart-route.md) / [Report 2](../reports/second-mind.md) at pinned `295b82e` / `e15616b`, cross-checked against the other proposals. This access gap should be closed before implementation; no claim below depends on un-cited WSmart internals.
  - [Coding-Assistants](https://github.com/ACFHarbinger/Coding-Assistants) — metadata verified via `gh`; design relies on [Report 3](../reports/coding-assistants.md) at `b418a97`

## 1. Summary

The reports and the five proposals in this folder already converge on the right
large shape — a domain-agnostic optimisation core with routing/waste as a
plugin, models and policies as module graphs, a Lab inside Second-Mind over
vault + CozoDB + hashed artifacts, and wiki memory with typed messaging on the
Coding-Assistants hub. I do not propose another competing "spine". I propose
the thing that decides whether that shape is true: **a small, frozen
conformance corpus and benchmark-governance layer that every executor, gym,
trainer and Lab surface must pass before generality is claimed**, plus explicit
adjudication of the points where the existing proposals disagree, and a
first-class failure journal so negative results survive in the Lab, the wiki
and the future complexity-theory repo. Without this, "arbitrary graphs" risks
meaning "arbitrary YAML that only routing ever runs".

## 2. Findings

### 2.1 What I verified in Second-Mind (not the README)

- `frontend/src/App.tsx` renders `whiteboard`, `pdf`, `area`, `review`,
  `agents` and `graph_health` as `PlaceholderSurface` components with milestone
  ids (v1-05, v1-01, v1-12, v1-08, v1-13, v1-10). The Lab therefore does not
  need a new shell: it can replace placeholders one at a time behind the
  existing `frontend/src/surfaces/router.ts` (`?surface=` + window label),
  and `agents` (V1-13) / `review` (V1-08) are the natural homes for the
  Coding-Assistants question queue and claim-review queue respectively.
- `frontend/package.json` pins React 18.3.1; Cytoscape, Sigma, ECharts and
  Mermaid are absent. Report 2 is correct that any graph/chart surface is a
  new dependency decision, not a port of already-installed code.
- `schemas/001…011_*.cozo` contain no `#Experiment`, `#Paper` or `RELATED`
  edge; those exist only as unchecked items in
  `docs/moon/roadmaps/graph_db.md` (e.g. "`#Experiment`, `#Paper`,
  `#Limitation` … v1", "ExperimentView … outcome `failed|partial|succeeded`").
  The Lab schema (`012_lab.cozo`) is therefore greenfield and must be
  designed with its migration/rebuild story (Cozo as rebuildable index,
  vault as truth) stated up front, as the Cursor and Kimi proposals argue.

### 2.2 Where the folder already agrees (do not re-litigate)

Domain barrier / HyFlex-style plugin (Cursor, Report 1), structured control
flow instead of free cycles (Claude's skeletons, Grok's regions), one graph
document + one versioned Lab protocol (Grok `wsr.graph/1` + `lab/1`, Vibe's
protocol), content-addressed run bundles (Vibe, Kimi), claim lifecycle with
no run ever setting `proved` (Cursor, Kimi, Vibe), wiki on the existing Hub
with Markdown as truth and SQLite as rebuildable index (Report 3, Grok,
Cursor). My disagreements are only in §4.3, and they are about sequencing
and freedom, not direction.

### 2.3 The gap none of the proposals closes

Every proposal asserts generality ("add knapsack/JSSP to prove it", Report 1
§8 Phase 1) but none specifies: which instances, which reference solvers,
which tolerance, which seed policy, what statistical claim a benchmark may
support, what happens when a graph *fails*, or who may promote a benchmark
into the frozen set. That is the part that will be cited by the later paper
repo, so it must be designed now, while it is cheap. Prior art to copy rather
than reinvent: Gymnasium's env checker and registry semantics
([gymnasium.farama.org](https://gymnasium.farama.org/)), RL4CO's problem/env
split already inside WSmart-Route (Report 1 §4), CO-Bench / NL4Opt-style
fixed instance suites for comparability, and RO-Crate for run packaging
(already cited by Vibe — I agree with plain-JSON, not JSON-LD, locally).

## 3. Proposed architecture

### 3.1 The Rosetta corpus: four problems or generality is not claimed (A, B)

Freeze a tiny cross-domain corpus *before* the graph runtime is built, as
executable acceptance tests, not examples. Each problem ships: generator
with pinned seeds, 10–30 instances (small enough for CI), a brute-force or
exact reference where feasible, one classical baseline graph, and the
invariants every solution must satisfy.

| Problem | Representation (Claude's type) | Why it falsifies routing-only assumptions |
|---|---|---|
| Knapsack / MKP | `Subset + IntegerVector` | No tour, no depot, no geometry; tests packing without waste semantics |
| TSP (permutation view) | `Permutation` | Same operator (2-opt) as flow-shop must type-check twice (Claude §2) |
| JSSP / flow-shop | `Schedule` (permutation + decode) | Objective needs a decoder/simulation, not a distance matrix; tests `evaluate` ≠ tour cost |
| MaxCut / MIS | `BitVector` on a graph | No sequence at all; tests graph-structured state and unsupervised losses |
| Waste collection (existing) | `Routes` via routing plugin | Regression preset: the classic chain must reproduce today's seeded outputs (Report 1 Phase 0) |

Rule: **a core abstraction PR merges only if it runs all five rows
unmodified.** A problem-specific `if` in `core/` fails review. This turns
Report 1's "3–4 non-routing problems" suggestion into a gate with named
instances, reference values and tolerances checked into the repo
(`core/conformance/rosetta/<problem>/instances.json`, `expected.json`).

### 3.2 Benchmark governance: what a run is allowed to claim (A, B, E)

Add one versioned spec that the Lab, the gyms and the paper repo all share.
This complements Kimi's replayable bundle and Vibe's `kind:hash` identity —
it is the *statistics and admissibility* layer inside the bundle.

```yaml
# benchmark.yaml — hashed into every run bundle (kind: benchmark:<sha256>)
benchmark: rosetta-tsp-v1
problems: [{name: tsp, instances: rosetta/tsp/*.json, seeds: [0,1,2,3,4]}]
budgets: {wall_clock_s: 60, evaluations: 10000}   # at least one is mandatory
baselines: [graph:nn+2opt, solver:ortools?]      # a run without a baseline is exploratory
reporting:
  primary_metric: objective.gap_to_reference     # pre-declared, one only
  secondary_metrics: [feasibility_rate, time_to_best]
  statistics: {test: wilcoxon-signed-rank, alpha: 0.05, correction: holm,
               effect_size: vargha-delaney-a12, ci: bootstrap-95}
leakage: {tuning_instances_disjoint_from_test: true, hpo_log_required: true}
```

Enforced mechanically, not by convention:

- **Pre-registration:** the Lab's `#Protocol` note (Report 2 §5 phase 5)
  stores the benchmark hash *before* the first test-instance run; Cozo's
  bitemporal `Validity` (Report 2 §1) makes the snapshot queryable. Tuning
  on test instances flips the run's badge to `exploratory` in the Lab UI.
- **Seed policy:** keep Report 1's existing split (`shared_env_seed`
  independent of policy, per-policy derived stream) and extend it per graph
  node id, as Cursor proposes; the corpus's `expected.json` pins the
  waste-preset outputs bit-for-bit and the other problems to tolerance.
- **No orphan numbers:** a figure in a report must resolve
  `figure → run bundle → benchmark hash → graph hash → instance hashes`
  (Kimi's figure-as-query, made mandatory for any figure exported by the
  Report Studio port). The export pipeline refuses an unresolvable ref
  instead of embedding a stale PNG.
- **Failure is data:** infeasible, timed-out, crashed and refuted runs are
  stored with the same bundle shape and are *not* deletable by agents
  (cf. Report 3's "nothing hard-deleted" wiki rule). See §3.5.

### 3.3 Gym and trainer conformance (B)

Adopt Grok's/Report 1's Gymnasium wrapper, with three conformance levels a
gym must declare and pass (modelled on Gymnasium's `check_env`):

- **L0 API:** `reset(seed=…)` reproducibility, `action_mask` present in
  `info`, observation/action spaces describe the actual tensors.
- **L1 problem:** returned reward equals `Problem.evaluate` on the decoded
  solution (within tolerance) for random rollouts on Rosetta instances —
  this catches the classic bug where the gym optimises a different
  objective than the solver reports.
- **L2 graph:** a trained or random policy module dropped into a policy
  graph (Model-in-Policy, Report 1 §8 Phase 3) reproduces its gym
  trajectory when the graph executor drives the same env with the same seed.

Training paradigms (supervised / unsupervised / semi- / self-supervised /
RL) are then comparable because they share L1: e.g. an unsupervised
Erdős-style relaxation loss and a supervised solver-labelled loss for
MaxCut are benchmarked against the *same* `evaluate`, instances and budget
in §3.2, not against each paradigm's internal loss curve. A paradigm is
"supported" for a problem only when an L0–L2 entry exists in the corpus —
an honest capability matrix the Lab can render, replacing any claim that
the pipeline is general because the class hierarchy is.

### 3.4 Lab cut line: replace placeholders, one surface at a time (C)

Sequencing inside Second-Mind, mapped to code that exists today:

1. **`lab` surface v0 = Runs + Data only.** Replace no placeholder yet; add
   `?surface=lab` in `router.ts` rendering dataset/run tables over the
   ported Arrow→DuckDB-Wasm path (Report 2 §5 phase 1). Exit criterion: a
   Rosetta run bundle (§3.2) produced by the Python core renders its
   metrics and one figure without any WSmart-specific filename decoding.
2. **Graph editor second**, and only against the frozen graph document
   (Grok's `wsr.graph/1` or its successor): editor freedom is whatever the
   validator accepts (§4.3). Deferring the editor until the validator and
   corpus exist avoids porting `linkRules.ts` star-topology assumptions.
3. **Mindmap last, as a view, never as storage.** The knowledge map renders
   Cozo edges (plus new `CITES`, `TESTS`, `REFUTES` lab edges) with
   Sigma/graphology (Report 2 §4); layouts, clusters and "bridge" queries
   are recomputed views. Nothing mindmap-specific is written back except
   explicit user-created edges — this keeps the vault + Cozo authority
   split (Cursor) intact and makes every visualisation disposable and
   regenerable, which matters when the graph reaches literature scale.
4. **Reports** are `#Report` notes whose figures obey §3.2's no-orphan rule;
   methodology planning is the `#Protocol` pre-registration of §3.2, so
   "plan", "run" and "report" are one object at three times, not three
   features.

### 3.5 Failure journal and claim hygiene for the research repo (D, E)

For Coding-Assistants I endorse Report 3's wiki design (vaults, claim-level
provenance, typed envelopes, `self.md`, human question queue) and add only
the research-specific discipline the complexity work needs:

- **Failure journal as a wiki page kind** (`kind: failure`): graph hash,
  benchmark hash, instance, mode (`infeasible|timeout|refuted|regression`),
  minimal reproducer bundle. `lint` (Report 3 §4.1) gains one rule:
  a `result` page may not be promoted while an open `failure` page cites
  the same graph/benchmark pair. Negative results thus block silently
  re-running the same dead end — the "communicate with itself across time"
  goal, made mechanical.
- **Adversarial review before promotion:** promotion to `reviewed` (Kimi's
  lifecycle) requires a `review` typed message from a *different harness*
  than the author (Coding-Assistants already bridges ~10 harnesses,
  Report 3 §1) plus, for `proved`, the Lean checks every proposal already
  demands (declaration @ commit, `#print axioms` clean, no `sorry`).
  Extraordinary claims (a separation, an extension-complexity lower bound
  contradicting a published result) require two independent reviews —
  Report 3 §4.4's rule, promoted from suggestion to gate.
- **Extended formulations / approximation hardness entry points** get
  corpus rows too, in the paper repo: small polytopes with known extension
  complexity (e.g. matching/cut examples from Fiorini et al. and Rothvoß,
  already suggested as wiki seeds in Report 3 §5-R) become `problem`
  pages whose `stress_test: run:<id>` points at solver/LP computations
  run through the same benchmark spec — so "stress-testing special cases"
  is the Rosetta idea applied to theory, and a failed stress test files a
  `failure` page against the conjecture automatically.

## 4. Relation to existing reports and proposals

### 4.1 Agreements

With Report 1 (phased core, adapters, classic-chain preset, golden tests),
Claude (representations as types, `Formulation` port, `Learner` unifying
adaptation and training), Cursor (provenance spine, two executors, vault as
wiki, runs never set `proved`), Grok (`wsr.graph/1` + `lab/1`, structured
regions, Studio mined-not-merged), Kimi (contracts, replay bundles, claim
lifecycle, experiment cards), Vibe (content-addressed bundles, versioned
protocol, claim lifecycle) and Report 3 / Grok on Coding-Assistants (typed
envelopes, question queue, `self.md`, one Hub MCP server).

### 4.2 What this adds

A falsifiable definition of "general" (§3.1), the statistics/admissibility
rules inside the run bundle (§3.2), gym–problem–graph equivalence tests
(§3.3), a placeholder-mapped Lab cut line (§3.4), and failure/adversarial
gates (§3.5). None of the five proposals specifies instance sets,
tolerances, or statistical reporting; Kimi's contracts check a module,
§3.3 checks that gym, solver and graph still mean the same problem.

### 4.3 Adjudicated disagreements (for Afonso to confirm or overturn)

1. **Graph freedom:** Claude's typed skeletons vs. Grok's structured regions
   in a free canvas. *Decision proposed:* both, at different levels —
   regions (`loop/branch/select/portfolio`) are the only cycles allowed in
   the document (Grok), and the Lab editor additionally ships skeleton
   templates (Claude) as starting points. Free-form cycles stay rejected
   by the validator. Rationale: every proposal needs analysability for
   tracing/replay; templates give the ergonomics without a second format.
2. **Editor library:** Report 2 suggests React Flow/xyflow; Grok assumes
   xyflow; WSmart's canvas is custom. *Decision proposed:* adopt xyflow,
   because Second-Mind has no canvas code to preserve (verified §2.1) and
   the custom WSmart canvas encodes the star topology we are removing.
3. **Where the wiki lives:** Report 3 leaves vault location open. *Decision
   proposed:* per-domain git repos (research vault separate and private by
   default; per-project `.agent/wiki/` only as a cache), because the
   complexity vault must be shareable with the paper repo without sharing
   code-project memory. This answers Report 3 Q1/Q7 together.
4. **Sequencing:** Grok/Vibe specify protocol before Lab UI; Report 2's
   phase 1 is data/runs. *Decision proposed:* corpus + benchmark spec
   (§3.1–3.2) precede both — it is smaller than either, and it is the test
   both must pass.

## 5. Phased plan

| Phase | Scope | Exit criteria |
|---|---|---|
| **P0 Corpus freeze** | Rosetta five rows (§3.1), `benchmark.yaml` (§3.2), `expected.json`; waste golden outputs (Report 1 Phase 0) | Corpus runs in CI against today's code paths where they exist; reference values reviewed by Afonso |
| **P1 Core + adapters** | `Problem`/`Solution`/`ObjectiveValue`, graph document + validator (regions only), adapters for the four existing interfaces, classic-chain preset | All five Rosetta rows pass unmodified; waste preset bit-identical on pinned seeds |
| **P2 Gyms + paradigms** | Gymnasium wrapper, L0–L2 checks (§3.3), one paradigm beyond RL/imitation end-to-end (suggest self-supervised on MaxCut + supervised on TSP) | Capability matrix (paradigm × problem) generated from corpus results, rendered in Lab |
| **P3 Lab v0** | `?surface=lab` runs/data (§3.4-1), bundle import, figure-ref resolver | A P1/P2 bundle renders with metrics + one resolvable figure; unresolvable figure export is refused |
| **P4 Editor + reports** | xyflow editor against validator, `#Protocol` pre-registration, `#Report` export | Pre-registered benchmark executed and reported end-to-end; tuning-on-test visibly badged `exploratory` |
| **P5 Wiki + messaging** | Coding-Assistants Track W per Report 3 (W1–W4, C-A), plus `failure` kind + cross-harness review gate (§3.5) | A seeded contradiction and a seeded failure page both block a promotion in tests |
| **P6 Research repo** | Complexity vault seeded (Fiorini/Rothvoß cases), Lean linkage, theory corpus rows (§3.5) | One conjecture page carries: statement, stress-test runs, Lean status, reviews — and correctly refuses `proved` without them |

P0 is deliberately first and small: it is the only phase whose output is
needed by every other phase, including by agents evaluating proposals in
this folder.

## 6. Risks and mitigations

- **Corpus becomes a new fixed chain** (five blessed problems replacing one
  blessed pipeline). Mitigation: corpus is versioned (`rosetta-*-v1`) and
  admission of a new problem is a documented PR type; the gate is "core
  contains no problem-specific branches", not "only these problems exist".
- **Bit-identical waste regression blocks legitimate refactors.**
  Mitigation: bit-identity applies only to the pinned preset + seeds;
  everything else uses tolerance + statistical equivalence (§3.2).
- **Benchmark bureaucracy discourages exploration.** Mitigation:
  `exploratory` is a first-class, unbanned mode — it only restricts what
  claim a run may support, never whether it may run.
- **Statistical machinery misused on tiny samples.** Mitigation: the spec
  ships defaults (paired test, Holm, effect size, CI) and the Lab shows
  effect size + CI, not just p-values; small-n runs are labelled as such.
- **Access gap:** this run could not read WSmart-Route or the paper repo.
  Mitigation: P0 starts by re-verifying every cited WSmart path at the
  pinned commits with proper access; if a cited file has moved, the corpus
  — not this prose — is updated.
- **Scope collision with Second-Mind Milestone A** (Report 2 §6): Lab v0
  (§3.4-1) is one surface and replaces no placeholder, so the HQ roadmap
  is untouched until P4.

## 7. Open questions for Afonso

1. Confirm or overturn the four adjudications in §4.3 — especially graph
   freedom (skeletons-as-templates + regions-only cycles) and per-domain
   wiki repos vs. in-project `.agent/wiki/`.
2. Rosetta membership: are knapsack, TSP-as-permutation, JSSP and MaxCut
   the right falsifiers, or should SAT / facility location displace one?
3. May the Lab call literature APIs (OpenAlex/Semantic Scholar/arXiv)
   opt-in for the mindmap/literature layer, or file-import only?
   (Report 2 Q5 — the corpus work does not need the network either way.)
4. Who owns corpus admission and benchmark promotion — you alone, or you
   plus a reviewer agent, mirroring the §3.5 cross-harness gate?
5. Should `benchmark.yaml` live in WSmart-Route's core, in Second-Mind, or
   in a tiny shared repo all three consume? My lean: WSmart core first,
   extracted only when a second consumer actually appears.
6. Is bit-identical reproduction of the waste preset a hard requirement
   (papers cite current behaviour, Report 1 §9), or is statistical
   equivalence acceptable if a refactor is otherwise sound?

## 8. References

- Reports and proposals in this folder: [wsmart-route](../reports/wsmart-route.md), [second-mind](../reports/second-mind.md), [coding-assistants](../reports/coding-assistants.md), [claude](claude.md), [cursor-agent](cursor-agent.md), [grok-bot](grok-bot.md), [kimi](kimi.md), [vibe](vibe.md), [codex](codex.md)
- Karpathy, *LLM Wiki*: https://gist.github.com/karpathy/442a6bf555914893e9891c11519de94f
- Chase, *Wiki Memory*: https://x.com/hwchase17/status/2071963622298050997
- Gymnasium (env API, checkers, registry): https://gymnasium.farama.org/
- RO-Crate 1.1: https://www.researchobject.org/ro-crate/specification/1.1/
- Fiorini et al., *Exponential Lower Bounds for Polytopes in Combinatorial Optimization* (JACM 2015); Rothvoß, *The matching polytope has exponential extension complexity* (STOC 2014) — proposed theory-corpus seeds (§3.5)
