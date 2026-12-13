# Knowledge-archive Python API

Second-Mind documented this page as mkdocstrings stubs for the
`second_mind` package (CAS services and AI pipelines). That package is not
in this repository. The native-port destinations are control workers:

| Second-Mind | Agent-Assistants |
| ----------- | ---------------- |
| `middleware/src/second_mind/cas/` | `control/src/agents/workers/` (MW-CAS) |
| `middleware/src/second_mind/ai/` | `control/src/agents/workers/` (MW-AI) |

Stdlib `control/src` cannot import SymPy or PyTorch; those stay in a worker
process (`CA_WORKER_PYTHON` / repo `.venv`). See
[`.agent/AGENTS.md`](../../../.agent/AGENTS.md) and
[`second_mind_merge.md`](../../moon/roadmaps/second_mind_merge.md).

When the worker modules exist, this page can grow real signatures. Until
then treat the headings below as the capability list, not as import paths.

## CAS server

SymPy FastAPI (or equivalent local HTTP) for Math-Graphs derivation checks.
Localhost only. Not on the v1 morning-switch launch path.

## AI export

GNN training helpers and ONNX export. Later than v1; embeddings for dormant
matching are the graph/cozo lane (V1-04), not this page.
