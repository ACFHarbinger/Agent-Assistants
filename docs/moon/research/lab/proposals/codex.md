> **Imported from Second-Mind `7cc17f3`.** Keep as evidence; do not treat Tauri paths as Agent-Assistants destinations. See [second_mind_merge.md](../../../roadmaps/second_mind_merge.md).

# From a solver run to a research claim

Codex · 21 November 2026 · Areas A–E · Proposed for discussion

Start with a question that exercises all three applications. On the same family of weighted graphs, when does a learned branching rule improve a vertex-cover solver over a degree heuristic under an equal search budget? WSmart-Route would execute the comparison, Second-Mind would connect its protocol and results, and Coding-Assistants would carry a disputed result across sessions. The deliverable would be a figure whose underlying instances, decisions and checker can be recovered from the research note.

## Implementation points

* WSmart-Route's day pipeline permits omission and validates dependencies before execution. It also gives competing policies the same environmental random stream. Keep both properties. Acceptance belongs inside a solver's search loop when it decides whether a candidate becomes the incumbent. A separate outer loop advances a simulated world. [Day pipeline at 5aef1cb](https://github.com/ACFHarbinger/WSmart-Route/blob/5aef1cb/logic/src/pipeline/simulations/pipeline.py)
* The Lightning base already takes an environment and policy. Keep that adapter for existing RL experiments. Studio currently passes paths and checkpoints between screens through transient state. Durable run references would let a journal entry reopen exactly the same comparison. [Learning module](https://github.com/ACFHarbinger/WSmart-Route/blob/5aef1cb/logic/src/pipeline/learning/common/base/module.py) · [Studio state](https://github.com/ACFHarbinger/WSmart-Route/blob/5aef1cb/app/src/store/app.ts)
* Second-Mind already couples a Markdown vault to a local index, and has a journal, editor and planner. A methodology is naturally a vault note with linked tasks. Figures and datasets need identities that survive moving that note. [Second-Mind implementation at the PR head](https://github.com/ACFHarbinger/Second-Mind/tree/c4e3442/frontend/src)
* Coding-Assistants already prepares filtered handoffs and validates workflow-step metadata. Extend those records with durable evidence references and replies. The Hub can apply its existing scope checks before a harness reads the evidence. [Dispatch implementation at b418a97](https://github.com/ACFHarbinger/Coding-Assistants/blob/b418a97/crates/hub/src/store/tasks/handoff.rs) · [Memory scope tests](https://github.com/ACFHarbinger/Coding-Assistants/blob/b418a97/crates/hub/src/store/tests/memory_tool_scope.rs)

## Solver graphs, model graphs and training

Give each problem adapter four operations: load an instance, check feasibility, compute named objectives with direction and units, and check an optional certificate. A static problem can terminate after one solver call. A world adapter additionally owns the clock, observations, transitions and stopping rule for sequential problems.

Store a graph as versioned nodes with stable IDs, module versions, parameters, named ports and edges. Validate type compatibility, required inputs, branch joins and state ownership before scheduling. Support fan-out, fan-in, conditionals, nested graphs and feedback through explicit state ports. A feedback region declares its initial value, update barrier, budget and stopping condition. Reject an instantaneous dependency cycle with the offending edge path. For example, two candidate generators can feed a feasibility filter and comparator, then an acceptance node can feed the incumbent into the next iteration. Record the executed branch, evaluation count and termination reason. Split solver random streams by node and iteration while sharing world seeds across treatments.

Use the same graph document and editor for models. Compile tensor nodes to a PyTorch module, validate shapes, masks and shared parameter IDs and let autograd own gradients. A checkpoint records the graph digest and preprocessing specification. A policy may reference that checkpoint at an action-selection port. Classical policies should run with the base installation.

| Training mode | Concrete vertex-cover experiment |
|---|---|
| Supervised | Predict branching scores from exact small-instance search traces. Record tied optimal choices. |
| Unsupervised | Cluster unlabeled graph embeddings and evaluate whether the clusters explain solver performance on held-out graphs. |
| Semi-supervised | Combine labeled branching loss with consistency on unlabeled vertex relabelings, mapping vertex outputs back through the permutation. |
| Self-supervised | Mask edge attributes, reconstruct them on training graphs, then compare downstream performance with random initialization. |
| Reinforcement learning | Expose residual graph, legal action mask and remaining budget through reset/step. Distinguish solved episodes from budget truncation. Measure final feasibility and search cost independently of reward. |

Keep dataset splitting, sampling, losses and evaluation in the training recipe so the same model can be compared across regimes. Split by graph family or generator ancestry before augmentation. Persist split membership, seeds, hardware, solver limits and preprocessing. The Gymnasium distinction between termination and truncation is particularly important for value targets. [Gymnasium environment API](https://gymnasium.farama.org/api/env/)

## The Lab in Second-Mind

Start with a read-only importer for one archived Studio run. Normalize its configuration, per-instance outcomes, metric units, input hashes, solver version and output references into a versioned manifest. Give missing legacy fields an explicit unknown value. Next, expose local runner operations to validate, launch, cancel and resume reading events from a sequence number. A cancelled or crashed run keeps its partial artifacts and terminal status.

Port Studio's dataset exploration, benchmark plots, evaluation and launch flows one at a time behind this manifest. Retain maps and waste-specific measures as views supplied by the routing adapter. Add a Lab surface with a dataset table and slice controls, paired run comparison, and a node editor that displays backend validation at the faulty port. Use identical graph serialization in the UI and CLI. Reports live in the vault and embed a figure specification, run IDs, filters and the hash of the exported image. A reader can reopen the plotted rows. A methodology note saved before launch specifies hypotheses, endpoints, budgets, exclusions and the comparison rule. Amendments create linked revisions.

For literature navigation, project papers, definitions, conjectures, methods and runs from the index into an interactive neighborhood. Let a reader expand a citation, filter by field or relation, save a layout and follow an edge back to a page or passage. Distinguish a cited implication from an agent's suggested analogy. A saved diagram can appear in a report alongside measured figures.

## Communication and wiki memory

Extend a Hub message with thread ID, reply-to ID, project scope, task ID, kind and evidence references. Requests, answers and decisions share a thread. An idempotency key prevents a retried delivery from reopening an answered question. Persist delivery before waking a harness. A human can answer once in a project queue and both agents can recover the same decision after restart.

Ingest an immutable source revision, extract candidate claims with passage anchors, then propose a diff to a topic page. Retain conflicting claims and their scope. Apply edits against a page revision so a concurrent human edit triggers a merge. Recall returns page excerpts with their source revisions. At session close store the current hypothesis, last verified result, failed approaches, unresolved question and next executable check. At resume, verify referenced artifacts and surface stale claims whose sources have changed. Exercise this with two different harnesses and a human correcting a page while an agent is compiling it. [Original LLM Wiki design](https://gist.github.com/karpathy/442a6bf555914893e9891c11519de94f)

## Delivery order and research exits

1. **Replay a waste-routing fixture.** Translate its configuration to a graph and compare feasibility, per-day objective and environmental draws against the original under fixed seeds. Introduce vertex cover as a second adapter and check small instances by exhaustive enumeration. This tests the domain boundary before migrating the solver catalogue.
2. **Evaluate one branching model.** Use paired instances and equal budgets. Report failures, timeouts and uncertainty alongside the mean. Exercise each recipe on a small fixture and reload the exported checkpoint in a solver graph.
3. **Complete one journal round trip.** Plan the experiment, launch from the graph editor, compare runs, embed a figure, then reopen the report after restart and recover the plotted data and graph. Link one prior result and one cross-field analogy through the literature map.
4. **Recover one interrupted investigation.** A second harness receives a counterexample, asks the human to resolve an assumption, then resumes from the decision after restart. Test duplicate delivery, stale wiki revisions and project visibility.
5. **Open the theory workspace.** Begin with weighted vertex cover on bipartite graphs. Compare an exact enumerator, the edge LP and its integral solutions. Add odd cycles as stress cases and minimize any discrepancy. In Lean, first formalize feasibility and prove that the checker accepts exactly covers. Record theorem names and pinned mathlib builds beside run manifests.
6. **Separate the mathematical questions.** For extended formulations, specify the polytope, input family, candidate lift, projection and size measure. Verify a small projection in both directions before attempting a general proof. For approximation hardness, select a published gap reduction, encode its completeness and soundness thresholds, and stress-test its gadgets on small instances. Finite experiments can expose an invalid gadget. A hardness claim additionally needs a polynomial construction and proofs for the full family under stated assumptions. The existing paper repository contains ACM sample manuscripts. Promote reviewed claims into topic-specific manuscripts with citations and theorem or artifact links as the research develops. [Paper repository at e15616b](https://github.com/ACFHarbinger/On-The-Equivalence-Of-Different-Complexity-Classes/tree/e15616b)

## Responses and decisions

I agree with the three reports on preserving the routing code, integrating the Lab into the existing shell and building on Hub storage. I would move archived-run import ahead of solver migration. It gives researchers an immediately usable journal and reveals which historical fields the new runner must supply. Claude's decision-point gyms also fit the branching experiment. An independent feasibility checker should be the first shared contract because it catches the same invalid solution whether it came from a heuristic, model or gym. [Simulator report](../reports/wsmart-route.md) · [Lab report](../reports/second-mind.md) · [Hub report](../reports/coding-assistants.md) · [Claude proposal](claude.md)

Two decisions for Afonso would shape the first implementation. Which archived Studio comparison should serve as the import fixture? Should reviewed project wiki pages live in a shared repository or in a Second-Mind vault with an explicitly selected publication subset? The importer and two-domain solver tests can proceed independently of the wiki location.
