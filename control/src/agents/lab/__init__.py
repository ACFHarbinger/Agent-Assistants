"""Second-Mind Research Lab, ported into control.

ADR-001 (``Second-Mind/docs/moon/research/lab/ADR-001-lab-architecture.md``) is
the decision record. This package is the Lab's Python side:

* :mod:`src.agents.lab.claims` — claim records and promotion rules (ADR-001 §4)
* :mod:`src.agents.lab.status` — environment probe (vault, Python, WSmart-Route,
  hub agents, providers)
* :mod:`src.agents.lab.directions` — agents proposing research directions toward
  a goal and what to learn next, through CA's orchestrator
* :mod:`src.agents.lab.cozo` — rebuildable Cozo index seam (bindings live in
  the knowledge-store lane)

The vault file is the write authority for claim fields. Cozo, when wired, is a
rebuildable index of those files. Routes live in ``src.agents.routes.lab``.
"""

from .claims import (
    CLAIM_SUPERTAG,
    RUN_WRITABLE_FIELDS,
    STANDARD_AXIOMS,
    ClaimLint,
    ClaimRecord,
    ClaimReport,
    Evidence,
    EvidenceKind,
    is_claim,
)
from .claims_lint import apply_run_evidence, lint_claim, proved_prose
from .directions import propose_directions
from .goals import Goal, create_goal, get_goal, list_goals, list_proposals, save_proposal
from .status import lab_status
from .vault import lint_vault_claims, vault_root

__all__ = [
    "CLAIM_SUPERTAG",
    "RUN_WRITABLE_FIELDS",
    "STANDARD_AXIOMS",
    "ClaimLint",
    "ClaimRecord",
    "ClaimReport",
    "Evidence",
    "EvidenceKind",
    "Goal",
    "apply_run_evidence",
    "create_goal",
    "get_goal",
    "is_claim",
    "lab_status",
    "lint_claim",
    "lint_vault_claims",
    "list_goals",
    "list_proposals",
    "propose_directions",
    "proved_prose",
    "save_proposal",
    "vault_root",
]
