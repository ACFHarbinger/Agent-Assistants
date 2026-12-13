# Python reference (Sphinx)

Comprehensive autoapi for the knowledge-archive Python workers that replace
Second-Mind's `middleware/src/second_mind/` package (CAS and AI export).

The public docs site stays the React reader in `docs/website`. This Sphinx
build is an optional local artifact, same split Second-Mind had between
MkDocs and Sphinx. Agent-Assistants retired MkDocs; `just verify` checks
Markdown links.

## Build locally

The middleware lane must land the worker packages first. Then:

```bash
sphinx-build -b html docs/sphinx site/sphinx-api
```

Open `site/sphinx-api/index.html`. `autoapi_dirs` in
[`docs/sphinx/conf.py`](../sphinx/conf.py) points at
`control/src/agents/workers/`.

## Relationship to the website

| Build | Scope |
| ----- | ----- |
| **docs/website** | Curated product Markdown (see `docs/moon/roadmaps/documentation.md`) |
| **Sphinx** | Auto-discovered worker API, once CAS/AI exist |

Feature map: [`MW-API`](../moon/roadmaps/second_mind_merge.md).
