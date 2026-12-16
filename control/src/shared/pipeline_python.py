"""Resolve a Python interpreter that can import pipeline dependencies (Pillow, NumPy, ...)."""

from __future__ import annotations

import os
import shutil
import subprocess
import sys
from pathlib import Path

from common.paths import data_root, repo_root

_DEFAULT_PROBE = "import PIL, numpy"


def _imports(probe: str, python: str) -> bool:
    if not python:  # sys.executable can be empty, and Path("") exists
        return False
    found = shutil.which(python) if python == "python3" else Path(python).exists()
    if not found:
        return False
    probe_run = subprocess.run(
        [python, "-c", probe],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
        check=False,
    )
    return probe_run.returncode == 0


def resolve_pipeline_python(*, probe: str = _DEFAULT_PROBE) -> str:
    """The first interpreter that runs ``probe`` (default: import Pillow and NumPy).

    Tried in order: ``ROGUE_PLAY_PIPELINE_PYTHON``, ``ROGUE_PLAY_STYLE_PYTHON``, the host
    repository's ``pipeline/.venv``, the pyiqa venv under the data root, ``sys.executable``,
    ``python3``. ``sys.executable`` when none passes the probe.
    """
    candidates: list[str] = []
    for key in ("ROGUE_PLAY_PIPELINE_PYTHON", "ROGUE_PLAY_STYLE_PYTHON"):
        if env_py := os.environ.get(key, "").strip():
            candidates.append(env_py)
    candidates.extend(
        [
            str(repo_root() / "pipeline" / ".venv" / "bin" / "python"),
            str(data_root() / "venvs" / "pyiqa-0.1.15" / "bin" / "python"),
            sys.executable,
            "python3",
        ]
    )
    for py in dict.fromkeys(candidates):
        if _imports(probe, py):
            return py
    return sys.executable
