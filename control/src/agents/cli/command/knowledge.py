"""``ca knowledge``: CLI over the stdlib knowledge-store client.

The Cozo engine stays in the knowledge worker. This command only calls
``src.knowledge.store``.
"""

from __future__ import annotations

from src.agents.cli.errors import CliError
from src.agents.cli.output import print_pretty, println
from src.knowledge import store


def run(_hub, _home, action, io) -> None:
    name, m = action
    out = io.stdout
    if name == "status":
        print_pretty(out, store.status())
    elif name == "notes":
        node_type = m.get("node_type")
        print_pretty(
            out, store.list_notes(node_type=node_type if node_type is not None else "note")
        )
    elif name == "note":
        print_pretty(out, store.get_note(m.get("id")))
    elif name == "note-create":
        tags = m.get("supertags")
        print_pretty(
            out,
            store.create_note(
                m.get("title"),
                m.get("body") or "",
                path=m.get("path") or "",
                supertags=tags or [],
                node_type=m.get("node_type") or "note",
                note_id=m.get("id"),
            ),
        )
    elif name == "note-update":
        title, body, path, tags = m.get("title"), m.get("body"), m.get("path"), m.get("supertags")
        if title is None and body is None and path is None and tags is None:
            raise CliError("nothing to update: pass --title, --body, --path and/or --supertags")
        if tags is not None:
            tags = [t.strip() for t in tags if t.strip()]
        print_pretty(
            out, store.update_note(m.get("id"), title=title, body=body, path=path, supertags=tags)
        )
    elif name == "note-delete":
        store.delete_note(m.get("id"))
        println(out, "ok")
    elif name == "search":
        print_pretty(out, store.search(m.get("query")))
    elif name == "search-semantic":
        print_pretty(out, store.search_semantic(m.get("query"), limit=m.get("limit")))
    elif name == "cards":
        print_pretty(out, store.list_cards(note_id=m.get("note_id")))
    elif name == "card":
        print_pretty(out, store.get_card(m.get("id")))
    elif name == "card-create":
        print_pretty(
            out,
            store.create_card(
                m.get("note_id"),
                m.get("front"),
                m.get("back") or "",
                anchor_slug=m.get("anchor_slug") or "",
                lane=m.get("lane") or "recall",
                card_id=m.get("id"),
            ),
        )
    elif name == "neighborhood":
        print_pretty(out, store.neighborhood(m.get("id"), depth=m.get("depth")))
    else:
        raise CliError(f"unknown knowledge command {name}")
