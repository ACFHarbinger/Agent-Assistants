"""Note export: Markdown bundles and LaTeX through pandoc.

Port of Second-Mind ``frontend/src-tauri/src/export``. Cozo and the planner CONCERNS
edge live in other lanes; this package takes notes as files (or ``ExportNote`` values)
and an optional list of concern edges for a project scope.
"""

from __future__ import annotations

from src.agents.vault_export.assets import (
    Assets,
    contained,
    create_unique_dir,
    folder_name,
    latex_image,
    relative_link,
    safe_file_name,
)
from src.agents.vault_export.latex import LatexSupport, find_pandoc, support, write_project
from src.agents.vault_export.markdown import heading_slug, write_bundle
from src.agents.vault_export.notes import (
    Dropped,
    ExportFormat,
    ExportNote,
    ExportReport,
    ExportScope,
    Resolver,
    load_vault_notes,
    project_note_ids,
    scope_notes,
    scope_title,
)

__all__ = [
    "Assets",
    "Dropped",
    "ExportFormat",
    "ExportNote",
    "ExportReport",
    "ExportScope",
    "LatexSupport",
    "Resolver",
    "contained",
    "create_unique_dir",
    "find_pandoc",
    "folder_name",
    "heading_slug",
    "latex_image",
    "load_vault_notes",
    "project_note_ids",
    "relative_link",
    "safe_file_name",
    "scope_notes",
    "scope_title",
    "support",
    "write_bundle",
    "write_project",
]
