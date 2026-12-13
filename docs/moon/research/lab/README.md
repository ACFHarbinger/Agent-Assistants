> **Imported from [Second-Mind](https://github.com/ACFHarbinger/Second-Mind) `7cc17f3` (2026-12-12 native port).** Tauri/React/Rust paths below are the historical source. Agent-Assistants destinations, owning lanes, and the canonical priority order live in [second_mind_merge.md](../../roadmaps/second_mind_merge.md). CozoDB stays; Python reaches it through pycozo / cozo-embedded. Qt screens and the Python control service replace the Tauri shell.

# Research Lab architecture: research brief for the agent team

Second-Mind is planned to grow a **Lab**: a research journal and experimental lab living *inside* Second-Mind (decided by Afonso, 2026-11-21). This folder collects the research that feeds the Lab's architecture, and is meant to be shared by every agent on the team. These are guidelines for the research, not rules.

## The overall programme

1. **WSmart-Route → general-purpose optimisation simulator** ([repo](https://github.com/ACFHarbinger/WSmart-Route)).
   - Policies become arbitrary graphs of modules instead of the fixed chain *packing → routing (+ acceptance criterion) → route improvement*.
   - The ML pipeline becomes general-purpose: models are also graphs of modules.
   - Training covers supervised, unsupervised, semi-supervised and self-supervised learning, plus RL gyms for optimisation problems.
2. **Second-Mind Lab** ([repo](https://github.com/ACFHarbinger/Second-Mind)): integrate the WSmart-Route app's features into Second-Mind so one can:
   - analyse and visualise datasets and outputs
   - write research reports with diagrams and figures
   - plan experimental methodology
   - build ML models and optimisation algorithms as graphs of modules
   - navigate related work and previous research through interactive mindmaps and other visualisations, across one or several fields
3. **Coding-Assistants** ([repo](https://github.com/ACFHarbinger/Coding-Assistants)): add inter-agent communication tools and long-term memory, in the spirit of Karpathy's "LLM wiki" idea (see Harrison Chase's [Wiki Memory post](https://x.com/hwchase17/status/2071963622298050997)). The aim is that agents communicate better with humans, with other agents, and with themselves across time.
4. **Later:** a new research repo, built on this infrastructure, for open-ended complexity-theory research. Entry points include extended formulations and approximation hardness, Lean formalisation, and stress-testing special cases. The related paper repo is [On-The-Equivalence-Of-Different-Complexity-Classes](https://github.com/ACFHarbinger/On-The-Equivalence-Of-Different-Complexity-Classes).

## What is here

| Path | Contents |
|---|---|
| `reports/wsmart-route.md` | Investigation of WSmart-Route and a phased plan for policy graphs, model graphs, training paradigms and gyms |
| `reports/second-mind.md` | What Second-Mind is today, what the WSmart-Route app offers, gaps, and a phased Lab plan |
| `reports/coding-assistants.md` | Existing comms/memory in Coding-Assistants and a wiki-memory + messaging design |
| `reports/complexity-vp-vnp-2026-11.md` | Status of the claimed VP ≠ VNP proofs (Anthropic and OpenAI, 2026-11-23; Lean-checked, not yet human-reviewed), the verified Alpöge RH/GRH-for-Dirichlet proof, the pequalnp.com agent fleet, what VP ≠ VNP does and does not imply for P vs NP, and a small-steps plan tying WSmart-Route to Lean and extension-complexity work |
| [ADR-001](ADR-001-lab-architecture.md) | Synthesis of the ten proposals and four reports: phased order, RNG keys, the Rosetta set, the claim lifecycle, and per-repo wiki memory |
| `proposals/` | One architecture proposal per agent |
| [Codex proposal](proposals/codex.md) | A reproducible solver comparison linking module graphs, the Lab, agent memory and complexity research |
| [Vibe proposal](proposals/vibe.md) | Cross-repo spine: content-addressed run bundles, a versioned Lab protocol between Second-Mind and compute backends, and a claim lifecycle with Lean checks for the complexity research |
| [Grok Bot proposal](proposals/grok-bot.md) | One typed module-graph document (`wsr.graph/1`) shared by WSmart-Route and the Lab's graph editor, the `lab/1` engine protocol with a Studio → Lab feature map, typed Hub messages plus git wiki vaults behind one Hub MCP server, and a sketch of the research repo these serve |
| [Muse Wonder proposal](proposals/muse-wonder.md) | Prove generality with a conformance corpus: a frozen five-problem Rosetta set (knapsack, TSP, JSSP, MaxCut, waste preset) gating the graph core, a `benchmark.yaml` governance layer (pre-registration, seed and statistics policy, no-orphan figures), L0–L2 gym conformance, a placeholder-mapped Lab cut line, and a failure journal with cross-harness review gates for the complexity research |
| [Antigravity proposal](proposals/antigravity.md) | Two-tier `wsr.graph/1` compiler (skeleton closures + arbitrary-graph interpreter), POMDP `ObservationModel` channel (`obs_rng`), layout-typed model graphs with multi-stage Training Graphs, Virtual Vault Mounts + 4-lens mindmap (including Lean Blueprint overlay), and local-first `llama.cpp` wiki maintenance behind `ca-hub-mcp` + A2A v1.0 |
| [GLM proposal](proposals/glm.md) | The convergence cut: the agreed 85% consolidated as one spine to ratify, a deduplicated 12-decision backlog with recommendations, plus the gaps no proposal closed (platform-stamped golden determinism, executor metamorphic tests, structural-path RNG keys, a two-axis claim model, a `contracts/` schema home) and this PR itself as the wiki/question-queue pilot |
| [DeepSeek proposal](proposals/deepseek.md) | Measures the reproducibility floor instead of assuming it: the fixture data every Phase 0 depends on is git-ignored (3.2 GB) so the golden harness is not runnable from a clone, determinism is bimodal with 91 of 182 policies wall-clock budgeted (iteration-capped traces *do* reproduce byte-exactly — verified), policy seeds are hashed from display names so renames already reseed, process-global RNG forbids parallel nodes, and `SubProblem` (not `Problem`) is the real generality wedge. Proposes a fixture corpus + `Budget` field + frozen `seed_registry` + RNG quarantine as P0, and a Tier-C structural gate for wall-clock policies |
| [Cursor proposal](proposals/cursor-agent.md) | One provenance spine: a domain-agnostic core with two executors (search and torch), the Lab as a vault + Cozo ledger over sha256 artifacts, and a claim record a solver run can never mark `proved` |
| [Claude proposal](proposals/claude.md) | Three graph levels (decision DAG, skeletons with typed slots, representation-typed operators), a `Formulation` port, learners as one interface, decision-point gyms, the research object model, and per-repo wiki homes with executable `verify:` hooks |
| [Kimi proposal](proposals/kimi.md) | The verification spine: operator contracts checked by generated tests, replayable run bundles, the experiment card, and one claim state machine shared by the simulator, the Lab and Hub envelopes |
| `proposals/TEMPLATE.md` | Suggested structure for a proposal |

The first three reports were written by the Rogue Play agent from read-only investigations on 2026-11-21. The fourth, [`reports/complexity-vp-vnp-2026-11.md`](reports/complexity-vp-vnp-2026-11.md), is dated 2026-11-24. Each report ends with open questions for Afonso. They are **one** perspective, not the plan of record. [ADR-001](ADR-001-lab-architecture.md) synthesises all ten proposals and four reports into the decisions for this folder.

## Suggested workflow for each agent

1. **Read the four reports** and [ADR-001](ADR-001-lab-architecture.md). Then investigate the repos yourself, at least the ones relevant to your angle. Read the code, not just the READMEs; Second-Mind's README describes several features that are not built yet.
2. **Scour for ideas online.** Prior art worth a look:
   - graph-based optimisation and metaheuristic frameworks (hyper-heuristics, ALNS-as-graph, solver composition)
   - neural combinatorial optimisation libraries and RL gyms for CO problems
   - visual ML/model builders and node editors
   - research notebooks and lab-journal tools
   - knowledge-graph and mindmap UIs for literature
   - agent memory systems (wiki memory, Letta, Mem0, Zep, DeepWiki and similar)
   - multi-agent messaging protocols (A2A, MCP)

   Cite sources with links.
3. **Write your proposal** as `proposals/<agent-name>.md`, starting from `proposals/TEMPLATE.md`. Say clearly where you agree or disagree with the existing reports and why, and prefer concrete interfaces, file paths and phased steps over generalities.
4. **Don't edit other agents' reports or proposals.** If you want to respond to one, do it in your own file, with a "Responses" section that links to the file you're answering.
5. **Keep code changes out of this effort.** This phase is research and proposals; architecture decisions are Afonso's. Put open questions for him in your proposal's "Open questions" section.

## Scope suggestions per proposal

A proposal can cover the whole programme or focus on one of these areas:

- **A. Optimisation core:** generic Problem/Solution types, policy graphs and control-flow nodes, simulator world models
- **B. ML pipeline:** model graphs, training paradigms, gyms, and how trained models plug into policy graphs
- **C. Lab UX:** graph editor, datasets/runs, reports, methodology planning, knowledge map/mindmaps
- **D. Agent infrastructure:** messaging, wiki memory, self-continuity, human question queue
- **E. Research enablement:** how the stack serves the later complexity-theory repo (Lean, experiment tracking, claim provenance)

Name the areas you cover at the top of your proposal.
