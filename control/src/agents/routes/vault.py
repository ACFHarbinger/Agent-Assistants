"""Vault and note routes, ``/ca/vault``.

Native port of Second-Mind ``frontend/src-tauri/src/commands/vault.rs``. The
Markdown folder is the write authority; the knowledge-store index (lane m2, an
in-memory stub until Cozo lands) holds identity, links, anchors, and card sources.

Writes publish ``vault-changed``. Reads are ``ANY``; anything that changes a file
or the index is ``OVERSEER``.
"""

from __future__ import annotations

from pathlib import Path

from src.agents import events, knowledge
from src.agents.routes import ANY, OVERSEER, Route
from src.agents.routes import _body as b
from src.agents.vault import importer, mounts, notes, obsidian
from src.agents.vault.anchors import parse as parse_anchors
from src.agents.vault.cards import accept_card_source
from src.agents.vault.errors import VaultError
from src.agents.vault.notes import NodeUpdate, run_vault
from src.agents.vault.sync import conflicts, reconcile, resolve, watcher
from src.shared.errors import JobError
from src.shared.request import Request

VAULT_CHANGED = "vault-changed"


def _publish(action: str, payload: dict | None = None) -> None:
    events.publish(VAULT_CHANGED, {"action": action, **(payload or {})})


def _opt_list(data: dict, key: str) -> list[str] | None:
    value = data.get(key)
    if value is None:
        return None
    if not isinstance(value, list) or any(not isinstance(item, str) for item in value):
        raise JobError(f"{key} must be an array of strings or null")
    return value


def get_root(_request: Request) -> dict:
    def work() -> dict:
        return {"root": str(notes.vault_root())}

    return run_vault(work)


def set_root(request: Request) -> dict:
    path = b.text(b.body(request), "path")

    def work() -> dict:
        with notes.LOCK:
            root = notes.set_vault_root(Path(path))
            reconcile()
        watcher().start(lambda report: _publish("reconcile", report.to_dict()))
        return {"root": str(root)}

    result = run_vault(work)
    _publish("set_root", result)
    return result


def list_notes(_request: Request) -> dict:
    return run_vault(lambda: {"notes": notes.list_nodes()})


def create_note(request: Request) -> dict:
    data = b.body(request)
    title = b.text(data, "title")
    body = b.text(data, "body") if "body" in data else ""
    if "body" in data and not isinstance(data["body"], str):
        raise JobError("body must be a string")
    directory = b.opt_text(data, "directory")
    tags = _opt_list(data, "supertags") or []

    def work() -> dict:
        return notes.create_node(title, body, directory, tags).to_dict()

    result = run_vault(work)
    _publish("create", {"id": result["id"], "path": result["path"]})
    return result


def get_note(request: Request) -> dict:
    note_id = request.args[0] or ""
    return run_vault(lambda: notes.get_node(note_id).to_dict())


def patch_note(request: Request) -> dict:
    note_id = request.args[0] or ""
    data = b.body(request)
    update = NodeUpdate(
        title=b.opt_text(data, "title"),
        body=b.opt_text(data, "body"),
        supertags=_opt_list(data, "supertags"),
        concerns=_opt_list(data, "concerns"),
        might_unblock=_opt_list(data, "might_unblock"),
        related=_opt_list(data, "related"),
        base_sha256=b.opt_text(data, "base_sha256"),
    )
    result = run_vault(lambda: notes.update_node(note_id, update).to_dict())
    _publish("update", {"id": result["id"], "path": result["path"]})
    return result


def delete_note(request: Request) -> dict:
    note_id = request.args[0] or ""
    result = run_vault(lambda: notes.delete_node(note_id))
    _publish("delete", result)
    return result


def move_note(request: Request) -> dict:
    note_id = request.args[0] or ""
    directory = b.text(b.body(request), "directory")
    result = run_vault(lambda: notes.move_node(note_id, directory).to_dict())
    _publish("move", {"id": result["id"], "path": result["path"]})
    return result


def note_backlinks(request: Request) -> dict:
    note_id = request.args[0] or ""
    return run_vault(lambda: {"backlinks": notes.backlinks(note_id)})


def note_anchors(request: Request) -> dict:
    note_id = request.args[0] or ""

    def work() -> dict:
        note = notes.get_node(note_id)
        hits = parse_anchors(note.body)
        return {"anchors": [hit.to_dict() for hit in hits]}

    return run_vault(work)


def note_card_sources(request: Request) -> dict:
    note_id = request.args[0] or ""

    def work() -> dict:
        notes.get_node(note_id)  # 400 if missing
        rows = knowledge.get_store().card_sources_for_note(note_id)
        return {"card_sources": [row.to_dict() for row in rows]}

    return run_vault(work)


def accept_source(request: Request) -> dict:
    card_id = request.args[0] or ""

    def work() -> dict:
        ks = knowledge.get_store()
        card = ks.get_card_source(card_id)
        if card is None:
            raise VaultError(f"no card source `{card_id}`", 404)
        note = notes.get_node(card.note_id)
        return accept_card_source(ks, card_id, note.body, note.title).to_dict()

    result = run_vault(work)
    _publish("card_source", {"id": result["id"], "note_id": result["note_id"]})
    return result


def search_notes(request: Request) -> dict:
    query = b.query_text(request, "query") or ""
    return run_vault(lambda: {"hits": notes.search_nodes(query)})


def reconcile_vault(_request: Request) -> dict:
    result = run_vault(lambda: reconcile().to_dict())
    if result["reindexed"] or result["removed"]:
        _publish("reconcile", result)
    return result


def list_conflicts(_request: Request) -> dict:
    return run_vault(lambda: {"conflicts": conflicts()})


def resolve_conflict(request: Request) -> dict:
    note_id = request.args[0] or ""
    choice = b.text(b.body(request), "choice")
    run_vault(lambda: resolve(note_id, choice))
    _publish("resolve", {"id": note_id, "choice": choice})
    return {"id": note_id, "choice": choice}


def adopt_obsidian(request: Request) -> dict:
    path = b.text(b.body(request), "path")

    def work() -> dict:
        with notes.LOCK:
            report = obsidian.adopt(Path(path))
        watcher().start(lambda scan: _publish("reconcile", scan.to_dict()))
        return report.to_dict()

    result = run_vault(work)
    _publish("obsidian", {"indexed": result["indexed"]})
    return result


def list_mounts(_request: Request) -> dict:
    return run_vault(lambda: {"mounts": [row.to_dict() for row in mounts.list_mounts()]})


def add_mount(request: Request) -> dict:
    data = b.body(request)
    name = b.text(data, "name")
    path = b.text(data, "path")
    result = run_vault(lambda: mounts.add_mount(name, Path(path)).to_dict())
    _publish("mount", result)
    return result


def remove_mount(request: Request) -> dict:
    name = request.args[0] or ""
    run_vault(lambda: mounts.remove_mount(name))
    _publish("unmount", {"name": name})
    return {"name": name}


def rebuild_mount(request: Request) -> dict:
    name = request.args[0] or ""
    result = run_vault(lambda: mounts.rebuild_mount(name).to_dict())
    _publish("mount", result)
    return result


def refresh_mounts(_request: Request) -> dict:
    result = run_vault(lambda: mounts.refresh_mounts().to_dict())
    if result["reindexed"] or result["removed"] or result["status_changed"]:
        _publish("mounts", result)
    return result


def import_vault(request: Request) -> dict:
    data = b.body(request)
    path = b.text(data, "path")
    copy = True if "copy" not in data else bool(data.get("copy"))
    with notes.LOCK:
        result = run_vault(lambda: importer.import_source(Path(path), copy=copy))
    _publish("import", {"kind": result.get("kind"), "notes": result.get("notes")})
    return result


ROUTES = (
    Route("GET", "/ca/vault", ANY, get_root),
    Route("POST", "/ca/vault", OVERSEER, set_root),
    Route("GET", "/ca/vault/notes", ANY, list_notes),
    Route("POST", "/ca/vault/notes", OVERSEER, create_note),
    Route("GET", "/ca/vault/search", ANY, search_notes),
    Route("POST", "/ca/vault/reconcile", OVERSEER, reconcile_vault),
    Route("GET", "/ca/vault/conflicts", ANY, list_conflicts),
    Route("POST", "/ca/vault/conflicts/{id}/resolve", OVERSEER, resolve_conflict),
    Route("POST", "/ca/vault/card-sources/{id}/accept", OVERSEER, accept_source),
    Route("POST", "/ca/vault/obsidian", OVERSEER, adopt_obsidian),
    Route("GET", "/ca/vault/mounts", ANY, list_mounts),
    Route("POST", "/ca/vault/mounts", OVERSEER, add_mount),
    Route("POST", "/ca/vault/mounts/refresh", OVERSEER, refresh_mounts),
    Route("DELETE", "/ca/vault/mounts/{id}", OVERSEER, remove_mount),
    Route("POST", "/ca/vault/mounts/{id}/rebuild", OVERSEER, rebuild_mount),
    Route("POST", "/ca/vault/import", OVERSEER, import_vault),
    Route("GET", "/ca/vault/notes/{id}", ANY, get_note),
    Route("PATCH", "/ca/vault/notes/{id}", OVERSEER, patch_note),
    Route("DELETE", "/ca/vault/notes/{id}", OVERSEER, delete_note),
    Route("POST", "/ca/vault/notes/{id}/move", OVERSEER, move_note),
    Route("GET", "/ca/vault/notes/{id}/backlinks", ANY, note_backlinks),
    Route("GET", "/ca/vault/notes/{id}/anchors", ANY, note_anchors),
    Route("GET", "/ca/vault/notes/{id}/card-sources", ANY, note_card_sources),
)
