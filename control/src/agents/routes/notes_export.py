"""Vault note export and the ONNX placeholder, ``/ca/notes-export``.

Port of Second-Mind ``commands/export.rs``, ``commands/palette.rs::export_note_markdown``,
and ``second_mind.ai.export``. Hub memory export stays on ``/ca/export`` (existing family).

| Second-Mind command | Route | Role |
| --- | --- | --- |
| ``latex_export_support`` | ``GET /ca/notes-export/latex-support`` | ANY |
| ``export_note_markdown`` / ``export_note_latex`` | ``POST /ca/notes-export/note`` | OVERSEER |
| ``export_notes`` | ``POST /ca/notes-export/scope`` | OVERSEER |
| ``export_placeholder_onnx`` | ``POST /ca/notes-export/onnx-placeholder`` | OVERSEER |

Project scope needs note ids until the planner CONCERNS lane lands: pass ``note_ids``.
"""

from __future__ import annotations

from pathlib import Path

from src.agents import ai_export, events
from src.agents.routes import ANY, OVERSEER, Route
from src.agents.routes import _body as b
from src.agents.store.errors import invalid
from src.agents.vault_export import (
    ExportFormat,
    ExportScope,
    folder_name,
    load_vault_notes,
    scope_notes,
    scope_title,
    support,
    write_bundle,
    write_project,
)
from src.shared.errors import JobError
from src.shared.request import Request


def latex_export_support(_request: Request) -> dict:
    return support().as_dict()


def _directory(body: dict, hub) -> Path:
    raw = b.opt_text(body, "directory")
    if raw:
        path = Path(raw)
        if not path.is_absolute():
            raise JobError("directory must be an absolute path")
        return path
    return Path(hub.data_dir) / "exports"


def _vault_root(body: dict) -> Path:
    raw = b.text(body, "vault_root")
    path = Path(raw)
    if not path.is_absolute():
        raise JobError("vault_root must be an absolute path")
    if not path.is_dir():
        raise JobError("vault_root is not a directory")
    return path


def _format(body: dict) -> str:
    value = b.text(body, "format")
    if value not in (ExportFormat.MARKDOWN, ExportFormat.LATEX):
        raise JobError("format must be markdown or latex")
    return value


def _export_notes(notes, vault_root: Path, directory: Path, title: str, fmt: str, bulk: bool):
    if not notes:
        raise invalid("there are no notes to export here").job_error()
    folder = folder_name(title)
    if fmt == ExportFormat.MARKDOWN:
        return write_bundle(notes, vault_root, directory, f"{folder} (Markdown)")
    return write_project(notes, title, vault_root, directory, f"{folder} (LaTeX)", bulk)


def export_note(request: Request) -> dict:
    body = b.body(request)
    note_id = b.text(body, "id")
    fmt = _format(body)

    def work(hub):
        vault_root = _vault_root(body)
        directory = _directory(body, hub)
        notes = load_vault_notes(vault_root)
        found = [n for n in notes if n.id == note_id]
        if not found:
            raise invalid("only notes can be exported").job_error()
        note = found[0]
        if fmt == ExportFormat.MARKDOWN:
            report = write_bundle([note], vault_root, directory, folder_name(note.title))
        else:
            name = f"{folder_name(note.title)} (LaTeX)"
            report = write_project([note], note.title, vault_root, directory, name, False)
        events.publish("notes-export", report.as_dict())
        return report.as_dict()

    return b.with_hub(work)


def export_scope(request: Request) -> dict:
    body = b.body(request)
    fmt = _format(body)
    kind = b.text(body, "kind")
    if kind not in ("vault", "project"):
        raise JobError("kind must be vault or project")
    note_ids = body.get("note_ids") or []
    if note_ids is not None and not isinstance(note_ids, list):
        raise JobError("note_ids must be an array of strings")
    ids = tuple(str(i) for i in note_ids) if isinstance(note_ids, list) else ()
    if kind == "project" and not ids:
        raise JobError("project export needs note_ids until the planner CONCERNS lane lands")
    scope = ExportScope(kind=kind, id=b.opt_text(body, "id"), note_ids=ids)
    project_title = b.opt_text(body, "title")

    def work(hub):
        vault_root = _vault_root(body)
        directory = _directory(body, hub)
        notes = scope_notes(load_vault_notes(vault_root), scope)
        title = scope_title(scope, project_title)
        report = _export_notes(notes, vault_root, directory, title, fmt, bulk=True)
        events.publish("notes-export", report.as_dict())
        return report.as_dict()

    return b.with_hub(work)


def export_onnx_placeholder(request: Request) -> dict:
    body = b.body(request)
    raw = b.text(body, "path")
    path = Path(raw)
    if not path.is_absolute():
        raise JobError("path must be an absolute path")

    def work(hub):
        written = ai_export.export_placeholder_onnx(path)
        events.publish("notes-export", {"path": str(written), "kind": "onnx-placeholder"})
        return {"path": str(written)}

    return b.with_hub(work)


ROUTES = (
    Route("GET", "/ca/notes-export/latex-support", ANY, latex_export_support),
    Route("POST", "/ca/notes-export/note", OVERSEER, export_note),
    Route("POST", "/ca/notes-export/scope", OVERSEER, export_scope),
    Route("POST", "/ca/notes-export/onnx-placeholder", OVERSEER, export_onnx_placeholder),
)
