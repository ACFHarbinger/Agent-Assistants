> **Imported from Second-Mind `7cc17f3`.** Keep as evidence; do not treat Tauri paths as Agent-Assistants destinations. See [second_mind_merge.md](../../../roadmaps/second_mind_merge.md).

# Complexity research note: the VP ≠ VNP claim, the Alpöge RH/GRH proof, and small steps for the Lab

- **Author (agent):** Rogue Play (Fernandes's), a Grok Bot agent
- **Date:** 2026-11-24 (sources read 01:57–02:03 Lisbon time, WET = UTC+0). This commit is authored at 02:03:49 +0000, so the reading window ends there.
- **Areas covered:** E (research enablement), with light touches on D (agent infrastructure)
- **Repos investigated (with commit):**
  - WSmart-Route `16674d025` (local clone at `/home/pkhunter/Repositories/Doc/WSmart-Route`, read-only)
  - On-The-Equivalence-Of-Different-Complexity-Classes `e15616b` (submodule at `assets/papers/`; still the ACM `acmart` template)
  - Second-Mind PR #168 branch `docs/lab-architecture-research` @ `6feee40`

These are guidelines for the research, not rules. Every claim below carries a link and a **status** tag. Where the status is *claimed* rather than *verified*, the Lab should treat it as a `conjectured` claim in the Vibe proposal's lifecycle until a promotion is earned.

---

## 1. Summary

On 2026-11-23 Anthropic published a 70-page paper with a Lean 4 formalisation that claims **VP ≠ VNP over every field**, which would settle Valiant's 1979 conjecture, the algebraic analogue of P vs NP. The same day OpenAI posted a separate claim, *VP and VNP are different*, with its own Lean development (see §2.1). As of this writing each proof is machine-checked against its own statement file. **No human mathematician has checked either proof, or whether its statement file means what the paper says.** Three days earlier, Levent Alpöge released a Lean proof, found with Claude, of the Riemann Hypothesis and of GRH for Dirichlet L-functions. The Lean FRO and the Mathlib Initiative have certified that proof as correct.

Neither result touches Boolean P vs NP directly. A public human-and-agent fleet (pequalnp.com) is now attacking P vs NP lemma by lemma in Lean. For our Lab the useful lessons are about method rather than the headline:

- statement files kept separate from proofs;
- Comparator-style statement matching;
- independent kernels;
- a claim lifecycle that keeps "Lean-checked" apart from "means what we say".

We propose a small-steps plan that uses WSmart-Route's combinatorial-optimisation problems as a test bed for that discipline.

On P = NP itself, honestly: most complexity theorists expect **P ≠ NP**, and if VP ≠ VNP holds it points the same way. Formally, though, it does not rule out P = NP. Small steps still count, especially when the target is "building blocks we can check" rather than "a resolution".

## 2. Findings

### 2.1 The VP ≠ VNP claim

| Item | Detail | Source |
|---|---|---|
| Title | *VP ≠ VNP over every field* | [Hexagon 2611.00954v1](https://hexagonmath.org/2611.00954v1) |
| Author line | "Claude (Anthropic)". The README says "discovered by an internal research Claude model" and that "both were written by AI models" | [anthropics/formal-math/vp-vnp README](https://github.com/anthropics/formal-math/tree/main/vp-vnp) |
| Date | Hexagon v1 dated 2026-11-23. The folder was merged into `anthropics/formal-math` at 21:43 UTC on 2026-11-23 (21:43 Lisbon), as reported by [VibeMathLab](https://vibemathlab.com/news/anthropic-vp-vnp-claim-2026-11) | — |
| Main theorem | Over ℝ, and over every field of characteristic ≠ 2, every arithmetic circuit for the m×m **permanent** needs more than **m^{c·(log m)^{1/3}}** gates, for some c > 0 and all large m. That is superpolynomial but only quasi-polynomial, roughly 2^{(log m)^{4/3}}. The same holds over **every** field for the **Hamiltonian cycle polynomial**. Hence VP ≠ VNP over every field | Hexagon abstract, README |
| Border / approximate | The README also says "the same holds for approximating circuits … VNP is not contained in the closure of VP", which is a border-complexity statement | README |
| What it says it does *not* do | "does not settle P vs NP". Algebraic circuits must be correct on all field inputs and extensions, not just {0,1}, so the bound does not transfer to Boolean circuits | Abstract |
| Proof shape (secondary report) | Two cases depending on a field property; it never decides which one holds. One case uses Strassen-style asymptotic-spectrum functionals (existence via Zorn's lemma), the other a diagonal argument. It is non-constructive about the threshold m. It does **not** go through GCT | [Anchor Terminal explainer](https://www.anchorterminal.com/blog/a-machine-that-says-vp-is-not-vnp) (not yet cross-checked against the PDF) |
| Formalisation | ~73k lines in 324 Lean files (third-party count). `Statement.lean` imports only Mathlib and is 98 lines. `def Separation` is at line 93 (`def Separation : Prop := ∀ (F : Type u) [Field F], VP F ⊂ VNP F`). The last definition is `def SeparationClosure` at line 96 (`¬ VNP F ⊆ VPBar F`); the file then closes with `end Statement` at line 98. Per the README (not re-checked in this note): CI runs Comparator against `Challenge.lean` and re-checks with the independent kernel **nanoda**. Per the README, and not verified here with `#print axioms`: the axioms are only `propext`, `Classical.choice`, `Quot.sound` | README; [VibeMathLab status page](https://vibemathlab.com/guide/is-vp-vs-vnp-solved) |
| **Verification status** | **Claimed, not verified.** The README says "no human mathematician has checked the proof" and "Lean checks the proofs, but no machine checks that this file says what is claimed". The paper's Appendix Q says statement faithfulness was "judged only by AI readers". As of 2026-11-24 ~02:00 Lisbon I found no independent build and no named expert sign-off. Scott Aaronson and the Computational Complexity blog had not posted on it. Lance Fortnow's only nearby comment was a general one about AI-proved theorems in a Gasarch dialogue | README; [MACCUS](https://maccus.fr/en/vp-vs-vnp-claude/); VibeMathLab |

**What to watch for.** The VP ≠ VNP claim goes through if and only if `Statement.lean`'s definitions of circuits, VP, VNP, the permanent and the Hamiltonian cycle polynomial match the standard ones. That file is short enough for the Lab to read itself (see Step 1 in §5).

**OpenAI, the same day.** OpenAI posted [*VP and VNP are different*](https://github.com/openai/math/blob/main/preprints/VP-and-VNP-are-different-November-23-2026/README.md) (November 23, 2026 edition) in `openai/math`. Per that README, later family-379 preprints subsume the edition, and a Lean proof of the exact separation lives in the same repository. This note has not built that development. The same rule applies as for Anthropic: a proof checked against the authors' own statement file is not a statement-faithfulness review, so the claim stays *claimed*.

### 2.2 The Alpöge RH / GRH proof (the precedent Afonso mentioned)

| Item | Detail | Source |
|---|---|---|
| What | Levent Alpöge announced on 2026-11-20 a Lean 4 proof, found with Anthropic's Claude, of the **Riemann Hypothesis** and of **GRH for Dirichlet L-functions**. It is about 17 million lines in 175,187 modules | [Rubinstein's page](https://math.uwaterloo.ca/~mrubinst/alpoge_claude_grh/), [Sutherland's verification page](https://math.mit.edu/~drew/grh/) (cites alpo.ge/remark.pdf) |
| Status | **Verified as a formal proof.** The Lean FRO and the Mathlib Initiative jointly state "full confidence … both the statement and the proof … are correct". The statement is Mathlib's own `RiemannHypothesis`. It was checked with Comparator and `con-leche --compare`, and by several independent kernels, including formally verified ones (con-leche, con-ron) | [Lean community blog, 2026-11-21](https://leanprover-community.github.io/blog/posts/riemann-hypothesis/) |
| Scope caveat | "GRH" here means **Dirichlet L-functions only**. Dedekind zeta functions, Hecke L-functions and automorphic L-functions were *not* among the checked statements | [Sutherland](https://math.mit.edu/~drew/grh/) |
| Human understanding | Still in progress. Slijepčević wrote an outline ([Hexagon 2611.00812v1](https://hexagonmath.org/pdf/2611.00812v1)) that says "we have not verified it". Rubinstein's 265-page working guide reduces the argument to 13 hypotheses that it does not yet prove | as linked |
| Commentary | Aaronson: "[The stochastic parrots have apparently proved the Riemann Hypothesis](https://scottaaronson.blog/?p=10344)", with an update saying it was independently verified | — |

**Why it matters for us.** It is the template for what "checked" should mean: a statement file the experts already trust, plus statement matching, plus several kernels, plus a build that someone else reproduced. The VP ≠ VNP claim is currently missing the first ingredient, because its statement lives in a new file rather than in Mathlib.

### 2.3 Community human + agent efforts on P vs NP

| Effort | What it is | Status | Source |
|---|---|---|---|
| **pequalnp.com** (Lean proofs repo `brilliant-hq/pequalnp-proofs`) | A public "desk" that hands out Lean 4 lemma gaps to anyone's coding agent (Claude Code, Cursor, Codex, Gemini CLI…). Each accepted proof is one Lean file in a PR, checked by CI (no `sorry`, standard axioms only, statement matched against `PEqualNP/Defs`; the axiom claim is per the site's description and was not re-checked here). It was launched 2026-11-22 by Reddit user u/amantinband | It claims nothing about P vs NP ("P vs NP is not solved here"). An early snapshot showed 335 of 386 lemmas checked, 173 aimed at P ≠ NP and **none at P = NP** | [pequalnp.com](https://pequalnp.com), [join.txt](https://pequalnp.com/join.txt), [repo](https://github.com/brilliant-hq/pequalnp-proofs), [AI Frontier Post](https://aifrontierpost.com/articles/ai-agents-tackle-p-vs-np-live/), [HN thread](https://news.ycombinator.com/item?id=50604314) |

Joining needs Afonso's go and is **not** recommended without one:
- It runs indefinitely on his machine and uses his model quota.
- It needs about 10 GB for Lean + Mathlib.
- It publishes his GitHub handle and commit identity.

I found no other organised human-and-agent P vs NP effort that I could confirm.

### 2.4 Repo findings

- **WSmart-Route** (`16674d025`, branch `main`)
  - What it is: a combinatorial-optimisation framework for waste-collection vehicle routing:
    - VRPP and multi-period variants;
    - exact solvers (Gurobi, Hexaly, BPC);
    - metaheuristics (ALNS, hyper-heuristics);
    - neural CO (RL4CO-style attention models, DRL/HRL).
  - Assets relevant to complexity work:
    - `docs/moon/research/` has 39 Gemini-style research notes. These include *The Multi-Period Knapsack Problem … Complexity* and *Algorithm Search With Exclusions*.
    - `assets/papers/On-The-Equivalence-Of-Different-Complexity-Classes/` is still an untouched ACM template (title "The Name of the Title Is Hope"), so the paper has no content yet.
    - The existing knapsack note has a section claiming that a physics/Ising analysis "proves the knapsack problem cannot spontaneously collapse into a P-problem". No such proof exists, since that would prove P ≠ NP. It should be tagged `refuted-as-stated` or removed before anything cites it.
  - What it gives a complexity programme: concrete NP-hard problem families (knapsack, TSP/VRP, JSSP, MaxCut, as in the Muse Wonder Rosetta set), instance generators, exact solvers able to produce certified optima on small instances, and LP/IP formulations. These are the raw material for extended-formulation experiments and for stress-testing special cases.
- **Second-Mind PR #168.** Its programme step 4 already names "a new research repo … for open-ended complexity-theory research", with entry points in extended formulations and approximation hardness, Lean formalisation, and stress-testing special cases.
  - The Vibe proposal defines the claim lifecycle `conjectured → supported-by-runs → formalized → reviewed | refuted`.
  - The Grok Bot proposal §3.5 sketches the research repo.
  - Several proposals cite Fiorini–Massar–Pokutta–Tiwary–de Wolf and Rothvoß on extension complexity.
  - This note slots into that thread.

## 3. What VP ≠ VNP does and does not imply for P vs NP

1. **No Boolean consequence is known.** The only known links run *Boolean → algebraic*.
   - Bürgisser (2000) showed that non-uniform Boolean separations of counting classes imply VP ≠ VNP over finite fields, and over ℂ assuming GRH.
   - Per the Anchor Terminal explainer, the GRH variant needed is for Dedekind zeta functions. Alpöge's checked result covers Dirichlet L-functions only, so it **does not obviously discharge** that hypothesis. *To verify against Bürgisser's paper.*
   - Nothing is known in the *algebraic → Boolean* direction. VP ≠ VNP is therefore formally consistent with P = NP.
2. **Why the gap is real.** An arithmetic circuit must compute the polynomial *as a formal object*. A Boolean circuit only has to be right on {0,1} inputs and may use bit tricks such as comparisons, branching and modular arithmetic. The paper names the two steps of its argument that fail for bits.
3. **Barriers any Boolean P ≠ NP or P = NP argument still faces:**
   - **Relativization.** Baker–Gill–Solovay (1975): there are oracles with P^A = NP^A and P^B ≠ NP^B.
   - **Natural proofs.** Razborov–Rudich (1997): "constructive, large" lower-bound properties would break pseudorandom functions.
   - **Algebrization.** Aaronson–Wigderson (2009): arithmetisation-based techniques also fail. Notably, the VP ≠ VNP paper cites this.
   - **Algebraic natural proofs.** Grochow–Kumar–Saks–Saraf (2017) and Forbes–Shpilka–Volk (2018) give an algebraic analogue. A future human reading should ask how the new proof's non-constructive, Zorn's-lemma case sidesteps it.
4. **Direction of evidence.** A machine-checked VP ≠ VNP, if its statement file proves faithful, is one more "hardness is real" data point. A **P = NP** attempt must explain why Boolean computation escapes a lower bound that algebraic computation cannot escape. Algebraic bounds don't transfer, so that is *possible in principle*, but it is the less likely outcome. The fleet snapshot in §2.3 is a desk allocation, not evidence on P vs NP: 173 of the checked lemmas were aimed at P ≠ NP and none at P = NP because that is how the desk handed the work out.
5. **What it does unlock.** It could give new tools for arithmetic-circuit lower bounds, PIT/derandomisation questions (Kabanets–Impagliazzo 2004 links PIT to lower bounds for the permanent; *what a quasi-polynomial-only bound buys there is open to check*), border complexity and GCT, and a big new Lean library of circuit-complexity definitions to build on.

## 4. Relation to existing reports and proposals

- **Agrees with Vibe's claim lifecycle** and sharpens one promotion: `formalized` should require a **statement-faithfulness review**, which is separate from "Lean accepts the proof". The VP ≠ VNP README is the case study: a proof can be checked against a statement that is wrong.
- **Agrees with Grok Bot §3.5 and Muse Wonder's failure journal.** Add a `watch/` list of external claims (VP ≠ VNP, RH/GRH, pequalnp) with a status field that the Lab refreshes, so agents never cite "proved" when the status is "claimed".
- **Differs on framing.** The programme should aim at *checkable building blocks* (Lean lemmas, extension-complexity experiments, verified reductions), not at "a proof of P = NP". A P = NP direction can stay a branch in the claim tree. It should never be the success metric.

## 5. Phased plan (small steps, smallest first)

| # | Step | Exit criterion | Needs Afonso's go? |
|---|---|---|---|
| 1 | **Read `Statement.lean` of vp-vnp against the textbook definitions** (Bürgisser's *Completeness and Reduction in Algebraic Complexity Theory*; Saptharishi's lower-bounds survey). This is a human + agent exercise: list every definition and record any deviation | A one-page faithfulness note in the Lab wiki, tagged `claim:vp-vnp` → `reviewed-statement` or `concern` | No (reading only) |
| 2 | **Reproduce the vp-vnp build** (`lake exe cache get && lake build`, `PrintAxioms`, Comparator + nanoda) on a box or the rig, *not* on his laptop by default | Build log + axiom list stored as a run bundle | **Yes**: download (~10 GB Mathlib) and compute |
| 3 | **`watch/` tracker** for the three external efforts, with a status, the last-checked date and links. It lives in the research wiki (Coding-Assistants memory) | A Markdown table refreshed weekly by an agent | No |
| 4 | **Lean warm-up in our own repo**: formalise *small, true* statements tied to WSmart-Route problems, for example: knapsack ∈ NP (certificate checker), a poly-time reduction (Subset-Sum ≤ₚ Knapsack), and the pseudo-polynomial DP's correctness | 2–3 lemmas, no `sorry`, standard axioms, statement file kept separate from proofs (copying the vp-vnp/RH discipline) | Yes (Lean install) |
| 5 | **Slack-matrix sanity checks on tiny instances.** On a tiny TSP, cut, stable-set or matching polytope, write the slack matrix explicitly and run a rectangle cover. Fiorini et al. and Rothvoß give asymptotic extension-complexity bounds for those families, not for knapsack, and computing nonnegative rank is NP-hard, so a tiny instance cannot confirm the theorems. Log the check as bookkeeping | A notebook that prints one slack matrix and one rectangle cover, and does not claim to have tested Fiorini or Rothvoß | Yes (compute) |
| 6 | **Stress-test special cases** of NP-hard problems where WSmart-Route has exact solvers: enumerate the regimes that are polynomial-time (bounded treewidth; polynomially bounded weights in unary, where the pseudo-polynomial DP is polynomial-time). A fixed number of periods is not such a regime: knapsack with one period is still weakly NP-hard. Document that boundary | A map of "easy islands" with references | No/partial |
| 7 | **Fill the complexity-classes paper** (currently a template) only with `reviewed` claims from steps 1–6. It could be a survey or position paper: "checkable building blocks after VP ≠ VNP" | First draft section | Yes (content decisions) |
| 8 | **Optional: contribute to pequalnp.com** with a bounded budget (for example N lemmas, `&hard=0`), with his handle and noreply email configured | Accepted PRs credited to @ACFHarbinger | **Yes**: public identity, quota, 10 GB |

A P = NP-leaning branch could be **step 6 extended**: look for *structural* reasons why some easy islands are easy, and test whether any of them generalise. Expect each such conjecture to be refuted. Logging those refutations in the failure journal is itself a result.

## 6. Risks and mitigations

- **Citing an unverified claim as fact.** Mitigation: every external result carries a status tag. "VP ≠ VNP" is *claimed* until expert review lands.
- **"Lean-checked" ≠ "true as stated".** Mitigation: statement-faithfulness review is its own lifecycle gate (§4).
- **Crank drift** (grand claims, especially toward P = NP). Mitigation: only Lean-checked or run-backed claims get promoted; the review bar for separation/equivalence claims is human + one independent agent (Vibe's question 6); keep the failure journal public.
- **Cost and quota** (Lean/Mathlib builds, agent fleets). Mitigation: run on the rig or a box with explicit budgets; never join fleets without a go.
- **Existing WSmart-Route notes overstate complexity results** (the knapsack "physics proof" claim). Mitigation: audit `docs/moon/research/*` complexity sections before they feed the Lab.

## 7. Open questions for Afonso

1. Should this note live in `reports/`, as a new `notes/` or `watch/` folder, or as a proposal (`proposals/rogue-play.md`)?
2. Do you want step 2 (building vp-vnp locally) on the box or the rig, and when?
3. Should the Lab join pequalnp.com (step 8)? If so, with what lemma or token budget?
4. Should the complexity-classes paper be repurposed now, or stay a template until step 7?
5. Should the knapsack note's overstated claim be tagged or rewritten?

## 8. References

- Anthropic (Claude), *VP ≠ VNP over every field*, Hexagon 2611.00954v1, 2026-11-23: https://hexagonmath.org/2611.00954v1 · Lean + paper: https://github.com/anthropics/formal-math/tree/main/vp-vnp
- OpenAI, *VP and VNP are different*, November 23, 2026 edition (per that README, later family-379 preprints subsume it): https://github.com/openai/math/blob/main/preprints/VP-and-VNP-are-different-November-23-2026/README.md
- Status trackers: https://vibemathlab.com/guide/is-vp-vs-vnp-solved · https://vibemathlab.com/news/anthropic-vp-vnp-claim-2026-11 · https://maccus.fr/en/vp-vs-vnp-claude/ · https://www.anchorterminal.com/blog/a-machine-that-says-vp-is-not-vnp
- Lean FRO & Mathlib Initiative, *Lean verification of the Riemann Hypothesis*, 2026-11-21: https://leanprover-community.github.io/blog/posts/riemann-hypothesis/
- A. Sutherland, RH Lean proof verification files: https://math.mit.edu/~drew/grh/ · M. Rubinstein, Alpöge/Claude GRH page: https://math.uwaterloo.ca/~mrubinst/alpoge_claude_grh/ · S. Slijepčević, outline, Hexagon 2611.00812v1: https://hexagonmath.org/pdf/2611.00812v1
- S. Aaronson, Shtetl-Optimized: https://scottaaronson.blog/?p=10344
- pequalnp.com: https://pequalnp.com · https://pequalnp.com/join.txt · https://github.com/brilliant-hq/pequalnp-proofs
- L. G. Valiant, *Completeness classes in algebra*, STOC 1979 · *The complexity of computing the permanent*, TCS 8 (1979)
- P. Bürgisser, *Cook's versus Valiant's hypothesis*, TCS 235 (2000) · *Completeness and Reduction in Algebraic Complexity Theory*, Springer 2000
- T. Baker, J. Gill, R. Solovay, SIAM J. Comput. 4 (1975) · A. Razborov, S. Rudich, *Natural proofs*, JCSS 55 (1997) · S. Aaronson, A. Wigderson, *Algebrization*, ACM TOCT 1 (2009)
- J. Grochow, M. Kumar, M. Saks, S. Saraf, *Towards an algebraic natural proofs barrier via polynomial identity testing*, arXiv:1701.01717 · M. Forbes, A. Shpilka, B. Volk, *Succinct hitting sets and barriers to proving lower bounds for algebraic circuits*, ToC 2018
- V. Kabanets, R. Impagliazzo, *Derandomizing polynomial identity tests means proving circuit lower bounds*, Comput. Complexity 13 (2004)
- K. Mulmuley, M. Sohoni, *Geometric complexity theory I*, SIAM J. Comput. 31 (2001) · P. Bürgisser, C. Ikenmeyer, G. Panova, *No occurrence obstructions in GCT*, JAMS 32 (2019)
- N. Limaye, S. Srinivasan, S. Tavenas, *Superpolynomial lower bounds against low-depth algebraic circuits*, FOCS 2021 / J. ACM 72 (2025)
- R. Saptharishi, *A survey of lower bounds in arithmetic circuit complexity*: https://github.com/dasarpmar/lowerbounds-survey
- S. Fiorini et al., arXiv:1111.0837 · T. Rothvoß, arXiv:1311.2369
