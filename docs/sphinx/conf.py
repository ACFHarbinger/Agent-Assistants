"""Sphinx configuration for the knowledge-archive Python workers.

Second-Mind generated this reference from ``middleware/src/second_mind/``.
After the native port, CAS and AI export live as control workers (third-party
packages are not allowed in stdlib ``control/src``). Point autoapi at the
worker package once the middleware lane lands it.

Run (after the worker package exists)::

    sphinx-build -b html docs/sphinx site/sphinx-api
"""
from __future__ import annotations

import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
# Planned drop point; the middleware lane owns the package layout.
WORKER_SRC = REPO_ROOT / "control" / "src"
sys.path.insert(0, str(WORKER_SRC))

project = "Agent-Assistants — knowledge-archive Python"
author = "ACFHarbinger"
release = "0.1.0"
html_title = "Knowledge-archive Python reference"
copyright = "2026, ACFHarbinger"

extensions = [
    "autoapi.extension",
    "sphinx.ext.napoleon",
    "sphinx.ext.viewcode",
    "sphinx.ext.intersphinx",
    "sphinx_copybutton",
]

# Until CAS/AI workers exist, autoapi_dirs may be empty on a fresh checkout.
# The merge map row MW-API records that. Do not resurrect middleware/src.
_autoapi = REPO_ROOT / "control" / "src" / "agents" / "workers"
autoapi_dirs = [str(_autoapi)] if _autoapi.is_dir() else []
autoapi_type = "python"
autoapi_options = [
    "members",
    "undoc-members",
    "show-inheritance",
    "show-module-summary",
]
autoapi_ignore = ["**/test_*.py", "**/__pycache__/**"]
autoapi_add_toctree_entry = True
autoapi_keep_files = False

napoleon_google_docstring = True
napoleon_numpy_docstring = False

intersphinx_mapping = {
    "python": ("https://docs.python.org/3/", None),
}

html_theme = "furo"
exclude_patterns = ["_build", "Thumbs.db", ".DS_Store"]
nitpicky = False
