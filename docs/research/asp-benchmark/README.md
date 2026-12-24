This folder holds the ASP research benchmark harness design and the phased implementation plan for Agent-Assistants. The pages record Cross decisions through 2026-12-18: pairwise human-agreement Kendall τ with a structural veto that scores failing outputs as 0, a Provenance Gate for internal research, synthetic-only first for external publication, and the 241-case Dev/Eval/Test split kept alongside the archived 97-sequence bench until the new set is frozen. No harness code ships with these notes.

# ASP benchmark harness

| Page | What it is |
| --- | --- |
| [Design](asp-benchmark-harness-design.md) | Metrics, datasets, provenance, splits, plugin architecture, and resolved decisions |
| [Implementation plan](asp-benchmark-harness-implementation-plan.md) | Package layout, modules, phases, tests, and first-PR scope |

Implementation, when it starts, lives in this repository as the `asp_bench` package under `harness/`. Large frames, panoramas, and human labels stay outside git.
