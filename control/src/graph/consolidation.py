"""Human-in-the-loop queue for proposed graph merges and edges."""

from __future__ import annotations

import json
import uuid
from dataclasses import dataclass
from datetime import UTC, datetime
from pathlib import Path
from typing import Any, Literal

from src.agents.store._sql import load_sql

from .schema import Edge, GraphError, check_edge_rule
from .storage import SQLiteStore

_SQL = load_sql("consolidation", Path(__file__).resolve().parent / "sql")

ProposalKind = Literal["merge_nodes", "add_edge"]
Status = Literal["pending", "approved", "rejected"]


@dataclass(frozen=True)
class ConsolidationItem:
    id: str
    kind: ProposalKind
    status: Status
    payload: dict[str, Any]
    proposed_by: str
    proposed_at: str
    reviewed_by: str | None
    reviewed_at: str | None
    note: str


def _now() -> str:
    return datetime.now(UTC).replace(microsecond=0).isoformat().replace("+00:00", "Z")


class ConsolidationQueue:
    def __init__(self, store: SQLiteStore) -> None:
        self.store = store

    def propose_merge(
        self,
        *,
        canonical_id: str,
        duplicate_id: str,
        proposed_by: str,
        note: str = "",
    ) -> ConsolidationItem:
        if canonical_id == duplicate_id:
            raise ValueError("canonical and duplicate must differ")
        payload = {
            "canonical_id": canonical_id,
            "duplicate_id": duplicate_id,
            "note": note,
        }
        return self._enqueue("merge_nodes", payload, proposed_by)

    def propose_edge(self, edge: Edge, proposed_by: str) -> ConsolidationItem:
        validate_proposed_edge(self.store, edge)
        payload = {"edge": edge.model_dump(mode="json")}
        return self._enqueue("add_edge", payload, proposed_by)

    def _enqueue(
        self, kind: ProposalKind, payload: dict[str, Any], proposed_by: str
    ) -> ConsolidationItem:
        item = ConsolidationItem(
            id=f"cq:{uuid.uuid4().hex[:12]}",
            kind=kind,
            status="pending",
            payload=payload,
            proposed_by=proposed_by,
            proposed_at=_now(),
            reviewed_by=None,
            reviewed_at=None,
            note="",
        )
        self.store.conn.execute(
            _SQL["insert_item"],
            (
                item.id,
                kind,
                "pending",
                json.dumps(payload, sort_keys=True),
                proposed_by,
                item.proposed_at,
                "",
            ),
        )
        self.store.conn.commit()
        return item

    def list_items(self, status: Status | None = "pending") -> list[ConsolidationItem]:
        if status:
            rows = self.store.conn.execute(_SQL["list_items_by_status"], (status,)).fetchall()
        else:
            rows = self.store.conn.execute(_SQL["list_items"]).fetchall()
        return [_row_to_item(r) for r in rows]

    def approve(self, item_id: str, reviewer: str, graph: Any) -> ConsolidationItem:
        item = self._get_pending(item_id)
        if item.kind == "merge_nodes":
            graph._apply_merge(
                item.payload["canonical_id"],
                item.payload["duplicate_id"],
            )
        elif item.kind == "add_edge":
            edge = Edge.model_validate(item.payload["edge"])
            graph.add_edge(edge, overwrite=True)
        else:
            raise GraphError(f"unknown proposal kind {item.kind!r}")
        return self._set_status(item_id, "approved", reviewer, "")

    def reject(self, item_id: str, reviewer: str, note: str = "") -> ConsolidationItem:
        self._get_pending(item_id)
        return self._set_status(item_id, "rejected", reviewer, note)

    def _get_pending(self, item_id: str) -> ConsolidationItem:
        item = self._get_any(item_id)
        if item.status != "pending":
            raise GraphError(f"item {item_id!r} is already {item.status}")
        return item

    def _set_status(
        self, item_id: str, status: Status, reviewer: str, note: str
    ) -> ConsolidationItem:
        self.store.conn.execute(_SQL["set_status"], (status, reviewer, _now(), note, item_id))
        self.store.conn.commit()
        return self._get_any(item_id)

    def _get_any(self, item_id: str) -> ConsolidationItem:
        row = self.store.conn.execute(_SQL["get_item"], (item_id,)).fetchone()
        if not row:
            raise KeyError(f"no consolidation item {item_id!r}")
        return _row_to_item(row)


def _row_to_item(row: tuple) -> ConsolidationItem:
    return ConsolidationItem(
        id=row[0],
        kind=row[1],
        status=row[2],
        payload=json.loads(row[3]),
        proposed_by=row[4],
        proposed_at=row[5],
        reviewed_by=row[6],
        reviewed_at=row[7],
        note=row[8] or "",
    )


def validate_proposed_edge(store: SQLiteStore, edge: Edge) -> None:
    src = store.get_node(edge.source)
    tgt = store.get_node(edge.target)
    if src is None or tgt is None:
        raise ValueError(f"missing endpoint for edge {edge.id}")
    check_edge_rule(edge.type, src.type, tgt.type)
