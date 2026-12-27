"""Control's paths: the data root (``common.paths.data_root`` plus the one-time folder rename)
and the folder the host keeps its workflows in."""

from __future__ import annotations

from pathlib import Path

from common import paths as common_paths

# Newest first; only the workflows moved, the locks and prompts beside the old place did not.
_WORKFLOW_PLACES = (
    ("generation", "output", "workflows"),
    ("pipeline", "data", "comfyui", "workflows"),
)


def data_root() -> Path:
    root = common_paths.data_root()
    _migrate_legacy_desk_dir(root)
    return root


def workflows_dir() -> Path:
    """Where the host repository keeps its ComfyUI workflow files.

    ``generation/output/workflows`` since the host moved them; a host that still has them under
    ``pipeline/data/comfyui/workflows`` is read from there. With neither, the new place: the
    caller finds no folder and lists nothing, and nothing is created.
    """
    root = common_paths.repo_root()
    for parts in _WORKFLOW_PLACES:
        directory = root.joinpath(*parts)
        if directory.is_dir():
            return directory
    return root.joinpath(*_WORKFLOW_PLACES[0])


def _migrate_legacy_desk_dir(root: Path) -> None:
    """One-time move of ``<data>/desk/`` (pre-rename) to ``<data>/dashboard/``."""
    legacy, current = root / "desk", root / "dashboard"
    if legacy.is_dir() and not current.exists():
        try:
            legacy.rename(current)
        except OSError:
            pass
