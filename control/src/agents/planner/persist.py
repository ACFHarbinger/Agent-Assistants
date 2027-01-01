"""Process-local planner store that writes through ``src.knowledge.store``.

``KnowledgeStore`` stays the in-memory test double. ``open_store()`` uses this
wrapper when the knowledge worker is available, hydrates from the native
store, and writes every mutation back so a ``reset_stores()`` can reload.
"""

from __future__ import annotations

from typing import Any

from src.agents.planner.store import (
    Edge,
    ExceptionRow,
    KnowledgeStore,
    Node,
    OccurrenceLogRow,
    RecurrenceRow,
    ResurfaceRow,
    ReviewCardRow,
    ReviewLogRow,
    ReviewStateRow,
    RevisitRow,
    ScheduleRow,
    WorkItemRow,
)
from src.knowledge import planner_persist as native
from src.shared.errors import JobError


class _PersistRow:
    """Class-level setattr so field writes flush to the native store."""

    def __setattr__(self, name: str, value: Any) -> None:
        object.__setattr__(self, name, value)
        if name.startswith("_persist_"):
            return
        owner = getattr(self, "_persist_owner", None)
        if owner is not None:
            owner.touch()


class PersistNode(_PersistRow, Node):
    pass


class PersistEdge(_PersistRow, Edge):
    pass


class PersistWorkItem(_PersistRow, WorkItemRow):
    pass


class PersistSchedule(_PersistRow, ScheduleRow):
    pass


class PersistRecurrence(_PersistRow, RecurrenceRow):
    pass


class PersistException(_PersistRow, ExceptionRow):
    pass


class PersistOccurrence(_PersistRow, OccurrenceLogRow):
    pass


class PersistReviewCard(_PersistRow, ReviewCardRow):
    pass


class PersistReviewState(_PersistRow, ReviewStateRow):
    pass


class PersistReviewLog(_PersistRow, ReviewLogRow):
    pass


class PersistRevisit(_PersistRow, RevisitRow):
    pass


class PersistResurface(_PersistRow, ResurfaceRow):
    pass


_WATCHED = (
    Node,
    Edge,
    WorkItemRow,
    ScheduleRow,
    RecurrenceRow,
    ExceptionRow,
    OccurrenceLogRow,
    ReviewCardRow,
    ReviewStateRow,
    ReviewLogRow,
    RevisitRow,
    ResurfaceRow,
)

_WRAPPERS = {
    Node: PersistNode,
    Edge: PersistEdge,
    WorkItemRow: PersistWorkItem,
    ScheduleRow: PersistSchedule,
    RecurrenceRow: PersistRecurrence,
    ExceptionRow: PersistException,
    OccurrenceLogRow: PersistOccurrence,
    ReviewCardRow: PersistReviewCard,
    ReviewStateRow: PersistReviewState,
    ReviewLogRow: PersistReviewLog,
    RevisitRow: PersistRevisit,
    ResurfaceRow: PersistResurface,
}


class PersistDict(dict):
    """Dict that arms stored values and notifies the owning store."""

    def __init__(self, owner: PersistentKnowledgeStore) -> None:
        super().__init__()
        self._owner = owner

    def __setitem__(self, key: Any, value: Any) -> None:
        value = self._owner.watch(value)
        super().__setitem__(key, value)
        self._owner.note_mapping_write(self, key)
        self._owner.touch()

    def __delitem__(self, key: Any) -> None:
        super().__delitem__(key)
        self._owner.note_mapping_write(self, key)
        self._owner.touch()

    def pop(self, key: Any, *args: Any) -> Any:
        missing = object()
        found = super().pop(key, missing)
        if found is missing:
            if args:
                return args[0]
            raise KeyError(key)
        self._owner.note_mapping_write(self, key)
        self._owner.touch()
        return found

    def setdefault(self, key: Any, default: Any = None) -> Any:
        if key in self:
            return self[key]
        self[key] = default
        return self[key]

    def update(self, *args: Any, **kwargs: Any) -> None:  # type: ignore[override]
        incoming = dict(*args, **kwargs)
        for key, value in incoming.items():
            self[key] = value

    def clear(self) -> None:
        if not self:
            return
        super().clear()
        self._owner.touch()


class PersistList(list):
    """List that arms stored values and notifies the owning store."""

    def __init__(self, owner: PersistentKnowledgeStore) -> None:
        super().__init__()
        self._owner = owner

    def append(self, value: Any) -> None:
        self._owner.arm(value)
        super().append(value)
        self._owner.touch()

    def extend(self, values: Any) -> None:
        for value in values:
            self.append(value)

    def __setitem__(self, key: Any, value: Any) -> None:
        if isinstance(key, slice):
            armed = list(value)
            for item in armed:
                self._owner.arm(item)
            super().__setitem__(key, armed)
        else:
            self._owner.arm(value)
            super().__setitem__(key, value)
        self._owner.touch()

    def __delitem__(self, key: Any) -> None:
        super().__delitem__(key)
        self._owner.note_mapping_write(self, key)
        self._owner.touch()

    def pop(self, index: int = -1) -> Any:
        value = super().pop(index)
        self._owner.touch()
        return value

    def clear(self) -> None:
        if not self:
            return
        super().clear()
        self._owner.touch()


class PersistentKnowledgeStore(KnowledgeStore):
    """``KnowledgeStore`` that hydrates from and writes to the native store."""

    def __init__(self) -> None:
        super().__init__()
        self._hold = True
        self.nodes = PersistDict(self)
        self.edges = PersistDict(self)
        self.work_items = PersistDict(self)
        self.schedules = PersistDict(self)
        self.status_events = PersistDict(self)
        self.anchors = PersistDict(self)
        self.recurrences = PersistDict(self)
        self.exceptions = PersistDict(self)
        self.occurrence_logs = PersistDict(self)
        self.preferences = PersistDict(self)
        self.review_cards = PersistDict(self)
        self.review_state = PersistDict(self)
        self.review_logs = PersistList(self)
        self.review_weights = PersistDict(self)
        self.resurface = PersistDict(self)
        self.revisits = PersistDict(self)
        self._hold = False
        self._owned_edges: set[str] = set()
        self._owned_cards: set[str] = set()
        self._owned_recurrences: set[str] = set()
        self._owned_work: set[str] = set()
        self._owned_anchors: set[tuple[Any, str]] = set()
        self._anchor_details: dict[tuple[Any, str], dict[str, Any]] = {}
        self._dirty_anchors: set[tuple[Any, str]] = set()

    def watch(self, value: Any) -> Any:
        if isinstance(value, list) and not isinstance(value, PersistList):
            wrapped = PersistList(self)
            for item in value:
                list.append(wrapped, self.watch(item))
            return wrapped
        self.arm(value)
        return value

    def arm(self, value: Any) -> None:
        if isinstance(value, list):
            for item in value:
                self.arm(item)
            return
        if not isinstance(value, _WATCHED):
            return
        if getattr(value, "_persist_armed", False):
            return
        wrapper = _WRAPPERS.get(type(value))
        if wrapper is not None:
            value.__class__ = wrapper
        object.__setattr__(value, "_persist_owner", self)
        object.__setattr__(value, "_persist_armed", True)

    def touch(self) -> None:
        if self._hold:
            return
        self.flush()

    def note_mapping_write(self, mapping: PersistDict, key: Any) -> None:
        if mapping is self.anchors and isinstance(key, tuple) and len(key) == 2:
            self._dirty_anchors.add((key[0], str(key[1])))

    def link(self, from_id: Any, to_id: Any, edge_type: str, now: float) -> Any:
        for edge in self.live_edges():
            if edge.from_id == from_id and edge.to_id == to_id and edge.edge_type == edge_type:
                return edge.id
        native_id = self._native_edge_id(from_id, to_id, edge_type)
        if native_id is not None:
            created = now
            for row in native.live_edges():
                if str(row.get("id")) == str(native_id):
                    created = native.as_float(row.get("created_at"), now)
                    break
            self.edges[native_id] = Edge(native_id, from_id, to_id, edge_type, created)
            return native_id
        return super().link(from_id, to_id, edge_type, now)

    def _native_edge_id(self, from_id: Any, to_id: Any, edge_type: str) -> Any:
        try:
            rows = native.live_edges()
        except JobError:
            return None
        for row in rows:
            if (
                str(row.get("from_id")) == str(from_id)
                and str(row.get("to_id")) == str(to_id)
                and str(row.get("edge_type") or "") == edge_type
            ):
                return native.as_uuid(row.get("id"))
        return None

    def hydrate(self) -> None:
        self._hold = True
        try:
            snapshot = native.load_snapshot()
            self._restore_native()
            if snapshot is not None:
                self._merge_snapshot_gaps(snapshot)
            self._owned_edges = {str(edge.id) for edge in self.edges.values()}
            self._owned_cards = {str(card.id) for card in self.review_cards.values()}
            self._owned_recurrences = {str(row.id) for row in self.recurrences.values()}
            self._owned_work = {str(node_id) for node_id in self.work_items}
            self._owned_anchors = {(note_id, str(slug)) for note_id, slug in self.anchors}
            self._dirty_anchors.clear()
            self._arm_all()
        finally:
            self._hold = False

    def flush(self) -> None:
        native.save_snapshot(self._dump())
        self._mirror_native()

    def _arm_all(self) -> None:
        for mapping in (
            self.nodes,
            self.edges,
            self.work_items,
            self.schedules,
            self.recurrences,
            self.exceptions,
            self.occurrence_logs,
            self.review_cards,
            self.review_state,
            self.resurface,
            self.revisits,
        ):
            for value in mapping.values():
                self.arm(value)
        for events in self.status_events.values():
            self.arm(events)
        for row in self.review_logs:
            self.arm(row)
        for weights in self.review_weights.values():
            self.arm(weights)

    def _dump(self) -> dict[str, Any]:
        return {
            "nodes": [_node_dump(row) for row in self.nodes.values()],
            "edges": [_edge_dump(row) for row in self.edges.values()],
            "work_items": [_work_dump(row) for row in self.work_items.values()],
            "schedules": [_schedule_dump(row) for row in self.schedules.values()],
            "status_events": {
                str(node_id): [[when, status] for when, status in events]
                for node_id, events in self.status_events.items()
            },
            "anchors": [
                {"note_id": str(note_id), "slug": slug, "excerpt": excerpt}
                for (note_id, slug), excerpt in self.anchors.items()
            ],
            "recurrences": [_recurrence_dump(row) for row in self.recurrences.values()],
            "exceptions": [_exception_dump(row) for row in self.exceptions.values()],
            "occurrence_logs": [_log_dump(row) for row in self.occurrence_logs.values()],
            "preferences": dict(self.preferences),
            "review_cards": [_card_dump(row) for row in self.review_cards.values()],
            "review_state": [_state_dump(row) for row in self.review_state.values()],
            "review_logs": [_review_log_dump(row) for row in self.review_logs],
            "review_weights": {
                name: list(weights) for name, weights in self.review_weights.items()
            },
            "resurface": [_resurface_dump(row) for row in self.resurface.values()],
            "revisits": [_revisit_dump(row) for row in self.revisits.values()],
        }

    def _restore(self, data: dict[str, Any]) -> None:
        self.nodes.clear()
        self.edges.clear()
        self.work_items.clear()
        self.schedules.clear()
        self.status_events.clear()
        self.anchors.clear()
        self.recurrences.clear()
        self.exceptions.clear()
        self.occurrence_logs.clear()
        self.preferences.clear()
        self.review_cards.clear()
        self.review_state.clear()
        self.review_logs.clear()
        self.review_weights.clear()
        self.resurface.clear()
        self.revisits.clear()
        for row in data.get("nodes") or []:
            node = _node_load(row)
            dict.__setitem__(self.nodes, node.id, node)
        for row in data.get("edges") or []:
            edge = _edge_load(row)
            dict.__setitem__(self.edges, edge.id, edge)
        for row in data.get("work_items") or []:
            item = _work_load(row)
            dict.__setitem__(self.work_items, item.node_id, item)
        for row in data.get("schedules") or []:
            schedule = _schedule_load(row)
            dict.__setitem__(self.schedules, schedule.node_id, schedule)
        events = data.get("status_events") or {}
        if isinstance(events, dict):
            for node_id, rows in events.items():
                packed = PersistList(self)
                for item in rows or []:
                    if isinstance(item, (list, tuple)) and len(item) == 2:
                        list.append(packed, (float(item[0]), str(item[1])))
                dict.__setitem__(self.status_events, native.as_uuid(node_id), packed)
        for row in data.get("anchors") or []:
            dict.__setitem__(
                self.anchors,
                (native.as_uuid(row["note_id"]), str(row["slug"])),
                str(row.get("excerpt") or ""),
            )
        for row in data.get("recurrences") or []:
            rec = _recurrence_load(row)
            dict.__setitem__(self.recurrences, rec.id, rec)
        for row in data.get("exceptions") or []:
            exc = _exception_load(row)
            dict.__setitem__(self.exceptions, (exc.recurrence_id, exc.occurrence_key), exc)
        for row in data.get("occurrence_logs") or []:
            log = _log_load(row)
            dict.__setitem__(self.occurrence_logs, (log.recurrence_id, log.occurrence_key), log)
        prefs = data.get("preferences") or {}
        if isinstance(prefs, dict):
            for key, value in prefs.items():
                dict.__setitem__(self.preferences, str(key), str(value))
        for row in data.get("review_cards") or []:
            card = _card_load(row)
            dict.__setitem__(self.review_cards, card.id, card)
        for row in data.get("review_state") or []:
            state = _state_load(row)
            dict.__setitem__(self.review_state, state.card_id, state)
        for row in data.get("review_logs") or []:
            list.append(self.review_logs, _review_log_load(row))
        weights = data.get("review_weights") or {}
        if isinstance(weights, dict):
            for name, values in weights.items():
                dict.__setitem__(
                    self.review_weights,
                    str(name),
                    [float(item) for item in values or []],
                )
        for row in data.get("resurface") or []:
            resurface = _resurface_load(row)
            dict.__setitem__(self.resurface, resurface.note_id, resurface)
        for row in data.get("revisits") or []:
            revisit = _revisit_load(row)
            dict.__setitem__(self.revisits, revisit.id, revisit)

    def _restore_native(self) -> None:
        for row in native.live_nodes():
            node = Node(
                id=native.as_uuid(row.get("id")),
                title=str(row.get("title") or ""),
                node_type=str(row.get("node_type") or "note"),
                created_at=native.as_float(row.get("created_at")),
                updated_at=native.as_float(row.get("updated_at")),
                path=str(row.get("path") or ""),
                supertags=native.as_str_list(row.get("supertags")),
                links=native.as_str_list(row.get("links")),
            )
            dict.__setitem__(self.nodes, node.id, node)
        for row in native.live_edges():
            edge = Edge(
                id=native.as_uuid(row.get("id")),
                from_id=native.as_uuid(row.get("from_id")),
                to_id=native.as_uuid(row.get("to_id")),
                edge_type=str(row.get("edge_type") or ""),
                created_at=native.as_float(row.get("created_at")),
            )
            dict.__setitem__(self.edges, edge.id, edge)
        self._anchor_details = {}
        for row in native.live_anchors():
            key = (native.as_uuid(row.get("note_id")), str(row.get("slug") or ""))
            dict.__setitem__(self.anchors, key, str(row.get("excerpt") or ""))
            try:
                offset = int(row.get("offset") or 0)
            except (TypeError, ValueError):
                offset = 0
            self._anchor_details[key] = {
                "kind": str(row.get("kind") or ""),
                "starred": bool(row.get("starred")),
                "offset": offset,
                "text": str(row.get("text") or ""),
            }
        for row in native.work_items():
            item = _work_load(row)
            dict.__setitem__(self.work_items, item.node_id, item)
        for row in native.live_schedules():
            schedule = _schedule_load(row)
            dict.__setitem__(self.schedules, schedule.node_id, schedule)
        grouped: dict[Any, PersistList] = {}
        for row in native.status_events():
            node_id = native.as_uuid(row.get("node_id"))
            packed = grouped.get(node_id)
            if packed is None:
                packed = PersistList(self)
                grouped[node_id] = packed
            list.append(packed, (native.as_float(row.get("at")), str(row.get("status") or "")))
        for node_id, packed in grouped.items():
            dict.__setitem__(self.status_events, node_id, packed)
        for row in native.recurrences():
            rec = _recurrence_load(row)
            dict.__setitem__(self.recurrences, rec.id, rec)
        for row in native.recurrence_exceptions():
            exc = _exception_load(row)
            dict.__setitem__(self.exceptions, (exc.recurrence_id, exc.occurrence_key), exc)
        for row in native.occurrence_logs():
            log = _log_load(row)
            dict.__setitem__(self.occurrence_logs, (log.recurrence_id, log.occurrence_key), log)
        for row in native.preferences():
            dict.__setitem__(
                self.preferences, str(row.get("key") or ""), str(row.get("value") or "")
            )
        for row in native.review_cards():
            card = _card_load(row)
            dict.__setitem__(self.review_cards, card.id, card)
            if card.id not in self.review_state:
                dict.__setitem__(
                    self.review_state,
                    card.id,
                    ReviewStateRow(card_id=card.id, due=card.created_at),
                )
        for row in native.review_states():
            state = _state_load(row)
            dict.__setitem__(self.review_state, state.card_id, state)
        live_cards = set(self.review_cards)
        logs = [
            _review_log_load(row)
            for row in native.review_logs()
            if native.as_uuid(row.get("card_id")) in live_cards
        ]
        logs.sort(key=lambda row: (row.at, str(row.id)))
        for row in logs:
            list.append(self.review_logs, row)
        for row in native.review_weights():
            dict.__setitem__(
                self.review_weights,
                str(row.get("name") or ""),
                [native.as_float(item) for item in (row.get("weights") or [])],
            )
        for row in native.resurface_rows():
            resurface = _resurface_load(row)
            dict.__setitem__(self.resurface, resurface.note_id, resurface)
        for row in native.revisit_rows():
            revisit = _revisit_load(row)
            dict.__setitem__(self.revisits, revisit.id, revisit)

    def _merge_snapshot_gaps(self, data: dict[str, Any]) -> None:
        held = self._hold
        self._hold = True
        try:
            cached = PersistentKnowledgeStore()
            cached._hold = True
            cached._restore(data)
            for node_id, item in cached.work_items.items():
                if node_id not in self.work_items:
                    dict.__setitem__(self.work_items, node_id, item)
            for node_id, schedule in cached.schedules.items():
                if node_id not in self.schedules:
                    dict.__setitem__(self.schedules, node_id, schedule)
            for node_id, events in cached.status_events.items():
                if node_id not in self.status_events:
                    dict.__setitem__(self.status_events, node_id, events)
            for rec_id, rec in cached.recurrences.items():
                if rec_id not in self.recurrences:
                    dict.__setitem__(self.recurrences, rec_id, rec)
            for key, exc in cached.exceptions.items():
                if key not in self.exceptions:
                    dict.__setitem__(self.exceptions, key, exc)
            for key, log in cached.occurrence_logs.items():
                if key not in self.occurrence_logs:
                    dict.__setitem__(self.occurrence_logs, key, log)
            for key, value in cached.preferences.items():
                if key not in self.preferences:
                    dict.__setitem__(self.preferences, key, value)
            for card_id, state in cached.review_state.items():
                if card_id not in self.review_cards:
                    continue
                current = self.review_state.get(card_id)
                if current is None or (current.reps == 0 and current.state == "new" and state.reps):
                    dict.__setitem__(self.review_state, card_id, state)
            if not self.review_logs:
                live_cards = set(self.review_cards)
                for row in cached.review_logs:
                    if row.card_id in live_cards:
                        list.append(self.review_logs, row)
            for name, weights in cached.review_weights.items():
                if name not in self.review_weights:
                    dict.__setitem__(self.review_weights, name, weights)
            for note_id, row in cached.resurface.items():
                if note_id not in self.resurface:
                    dict.__setitem__(self.resurface, note_id, row)
            for revisit_id, row in cached.revisits.items():
                if revisit_id not in self.revisits:
                    dict.__setitem__(self.revisits, revisit_id, row)
        finally:
            self._hold = held

    def _mirror_native(self) -> None:
        live_ids = {str(node.id) for node in self.nodes.values() if node.live}
        for node in self.nodes.values():
            try:
                if node.live:
                    native.put_node(
                        {
                            "id": str(node.id),
                            "title": node.title,
                            "path": node.path,
                            "created_at": node.created_at,
                            "updated_at": node.updated_at,
                            "node_type": node.node_type,
                            "supertags": list(node.supertags),
                            "links": list(node.links),
                        }
                    )
                else:
                    native.retract_node(str(node.id))
            except JobError:
                continue
        native_anchors = {
            (str(row.get("note_id")), str(row.get("slug") or "")): row
            for row in native.live_anchors()
        }
        anchors_by_note: dict[str, list[dict[str, Any]]] = {}
        held = self._hold
        self._hold = True
        try:
            for (note_id, slug), excerpt in list(self.anchors.items()):
                key = (note_id, slug)
                native_row = native_anchors.get((str(note_id), slug))
                if key not in self._dirty_anchors and native_row is not None:
                    source = native_row
                    excerpt = str(native_row.get("excerpt") or "")
                    dict.__setitem__(self.anchors, key, excerpt)
                else:
                    source = self._anchor_details.get(key) or native_row or {}
                try:
                    offset = int(source.get("offset") or 0)
                except (TypeError, ValueError):
                    offset = 0
                detail = {
                    "kind": str(source.get("kind") or "block"),
                    "starred": bool(source.get("starred")),
                    "offset": offset,
                    "text": str(source.get("text") or ""),
                }
                self._anchor_details[key] = detail
                anchors_by_note.setdefault(str(note_id), []).append(
                    {
                        "slug": slug,
                        "kind": detail["kind"],
                        "excerpt": excerpt,
                        "starred": detail["starred"],
                        "offset": detail["offset"],
                        "text": detail["text"],
                    }
                )
            for (raw_note, slug), native_row in native_anchors.items():
                note_id = native.as_uuid(raw_note)
                key = (note_id, slug)
                if key in self.anchors or key in self._owned_anchors:
                    continue
                excerpt = str(native_row.get("excerpt") or "")
                dict.__setitem__(self.anchors, key, excerpt)
                try:
                    offset = int(native_row.get("offset") or 0)
                except (TypeError, ValueError):
                    offset = 0
                detail = {
                    "kind": str(native_row.get("kind") or "block"),
                    "starred": bool(native_row.get("starred")),
                    "offset": offset,
                    "text": str(native_row.get("text") or ""),
                }
                self._anchor_details[key] = detail
                anchors_by_note.setdefault(str(note_id), []).append(
                    {
                        "slug": slug,
                        "kind": detail["kind"],
                        "excerpt": excerpt,
                        "starred": detail["starred"],
                        "offset": detail["offset"],
                        "text": detail["text"],
                    }
                )
        finally:
            self._hold = held
        for note_id, anchors in anchors_by_note.items():
            if note_id not in live_ids:
                continue
            try:
                native.put_anchors(note_id, anchors)
            except JobError:
                continue
        live_work = {str(node_id) for node_id in self.work_items}
        for node_id in self._owned_work:
            if node_id not in live_work:
                try:
                    native.drop_work_item(node_id)
                except JobError:
                    continue
        for row in self.work_items.values():
            try:
                native.put_work_item(_work_dump(row))
            except JobError:
                continue
        for row in self.schedules.values():
            try:
                native.put_schedule(_schedule_dump(row))
            except JobError:
                continue
        for node_id, events in self.status_events.items():
            for when, status in events:
                try:
                    native.put_status(str(node_id), float(when), str(status))
                except JobError:
                    continue
        live_recs = {str(row.id) for row in self.recurrences.values()}
        for rec_id in self._owned_recurrences:
            if rec_id not in live_recs:
                try:
                    native.drop_recurrence(rec_id)
                except JobError:
                    continue
        for row in self.recurrences.values():
            try:
                native.put_recurrence(_recurrence_dump(row))
            except JobError:
                continue
        for row in self.exceptions.values():
            try:
                native.put_exception(_exception_dump(row))
            except JobError:
                continue
        for row in self.occurrence_logs.values():
            try:
                native.put_occurrence(_log_dump(row))
            except JobError:
                continue
        live_edge_ids = {str(edge.id) for edge in self.edges.values() if edge.live}
        native_edges = {str(row.get("id")): row for row in native.live_edges()}
        for edge_id in native_edges:
            if edge_id in self._owned_edges and edge_id not in live_edge_ids:
                try:
                    native.retract_edge(edge_id)
                except JobError:
                    continue
        held = self._hold
        self._hold = True
        try:
            for edge in list(self.edges.values()):
                if not edge.live:
                    continue
                try:
                    kept = native.put_edge(_edge_dump(edge))
                except JobError:
                    continue
                if kept and kept != str(edge.id):
                    self._adopt_native_edge(edge, kept)
        finally:
            self._hold = held
        live_cards = {str(card.id): card for card in self.review_cards.values()}
        native_cards = {str(row.get("id")): row for row in native.review_cards()}
        for card_id in native_cards:
            if card_id in self._owned_cards and card_id not in live_cards:
                native.drop_card(card_id)
        for card in live_cards.values():
            try:
                native.ensure_card(_card_dump(card))
            except JobError:
                continue
        for state in self.review_state.values():
            try:
                native.put_card_state(_state_dump(state))
            except JobError:
                continue
        live_card_ids = set(live_cards)
        deleted_owned_cards = self._owned_cards - live_card_ids
        for row in native.review_logs():
            log_id = str(row.get("id") or "")
            card_id = str(row.get("card_id") or "")
            if not log_id:
                continue
            if card_id in deleted_owned_cards:
                try:
                    native.drop_review_log(log_id)
                except JobError:
                    continue
        for row in self.review_logs:
            if str(row.card_id) not in live_card_ids:
                continue
            try:
                native.put_review_log(_review_log_dump(row))
            except JobError:
                continue
        for key, value in self.preferences.items():
            try:
                native.put_preference(str(key), str(value))
            except JobError:
                continue
        for row in self.resurface.values():
            try:
                native.put_resurface(_resurface_dump(row))
            except JobError:
                continue
        for row in self.revisits.values():
            try:
                native.put_revisit(_revisit_dump(row))
            except JobError:
                continue
        for name, weights in self.review_weights.items():
            try:
                native.put_weights(str(name), [float(item) for item in weights])
            except JobError:
                continue
        self._owned_edges = {str(edge.id) for edge in self.edges.values()}
        self._owned_cards = {str(card.id) for card in self.review_cards.values()}
        self._owned_recurrences = {str(row.id) for row in self.recurrences.values()}
        self._owned_work = {str(node_id) for node_id in self.work_items}
        self._owned_anchors = {(note_id, str(slug)) for note_id, slug in self.anchors}
        self._dirty_anchors.clear()

    def _adopt_native_edge(self, edge: Edge, native_id: str) -> None:
        adopted = native.as_uuid(native_id)
        if adopted == edge.id:
            return
        dict.pop(self.edges, edge.id, None)
        object.__setattr__(edge, "id", adopted)
        dict.__setitem__(self.edges, adopted, edge)
        self.arm(edge)


def _node_dump(row: Node) -> dict[str, Any]:
    return {
        "id": str(row.id),
        "title": row.title,
        "node_type": row.node_type,
        "created_at": row.created_at,
        "updated_at": row.updated_at,
        "path": row.path,
        "supertags": list(row.supertags),
        "links": list(row.links),
        "live": row.live,
        "versions": row.versions,
    }


def _node_load(row: dict[str, Any]) -> Node:
    return Node(
        id=native.as_uuid(row["id"]),
        title=str(row.get("title") or ""),
        node_type=str(row.get("node_type") or "note"),
        created_at=native.as_float(row.get("created_at")),
        updated_at=native.as_float(row.get("updated_at")),
        path=str(row.get("path") or ""),
        supertags=native.as_str_list(row.get("supertags")),
        links=native.as_str_list(row.get("links")),
        live=bool(row.get("live", True)),
        versions=int(row.get("versions") or 1),
    )


def _edge_dump(row: Edge) -> dict[str, Any]:
    return {
        "id": str(row.id),
        "from_id": str(row.from_id),
        "to_id": str(row.to_id),
        "edge_type": row.edge_type,
        "created_at": row.created_at,
        "live": row.live,
        "versions": row.versions,
    }


def _edge_load(row: dict[str, Any]) -> Edge:
    return Edge(
        id=native.as_uuid(row["id"]),
        from_id=native.as_uuid(row["from_id"]),
        to_id=native.as_uuid(row["to_id"]),
        edge_type=str(row.get("edge_type") or ""),
        created_at=native.as_float(row.get("created_at")),
        live=bool(row.get("live", True)),
        versions=int(row.get("versions") or 1),
    )


def _work_dump(row: WorkItemRow) -> dict[str, Any]:
    return {
        "node_id": str(row.node_id),
        "priority": row.priority,
        "estimate_min": row.estimate_min,
    }


def _work_load(row: dict[str, Any]) -> WorkItemRow:
    estimate = row.get("estimate_min")
    return WorkItemRow(
        node_id=native.as_uuid(row["node_id"]),
        priority=int(row.get("priority") or 0),
        estimate_min=None if estimate is None else int(estimate),
    )


def _schedule_dump(row: ScheduleRow) -> dict[str, Any]:
    return {
        "node_id": str(row.node_id),
        "starts_at": row.starts_at,
        "ends_at": row.ends_at,
        "due_at": row.due_at,
        "all_day": row.all_day,
        "tz": row.tz,
        "location": row.location,
        "live": row.live,
        "versions": row.versions,
    }


def _schedule_load(row: dict[str, Any]) -> ScheduleRow:
    return ScheduleRow(
        node_id=native.as_uuid(row["node_id"]),
        starts_at=native.as_opt_float(row.get("starts_at")),
        ends_at=native.as_opt_float(row.get("ends_at")),
        due_at=native.as_opt_float(row.get("due_at")),
        all_day=bool(row.get("all_day")),
        tz=str(row.get("tz") or "UTC"),
        location=str(row.get("location") or ""),
        live=bool(row.get("live", True)),
        versions=int(row.get("versions") or 1),
    )


def _recurrence_dump(row: RecurrenceRow) -> dict[str, Any]:
    return {
        "id": str(row.id),
        "node_id": str(row.node_id),
        "rrule": row.rrule,
        "dtstart": row.dtstart,
        "tz": row.tz,
        "mode": row.mode,
    }


def _recurrence_load(row: dict[str, Any]) -> RecurrenceRow:
    return RecurrenceRow(
        id=native.as_uuid(row["id"]),
        node_id=native.as_uuid(row["node_id"]),
        rrule=str(row.get("rrule") or ""),
        dtstart=native.as_float(row.get("dtstart")),
        tz=str(row.get("tz") or "UTC"),
        mode=str(row.get("mode") or "schedule"),
    )


def _exception_dump(row: ExceptionRow) -> dict[str, Any]:
    return {
        "recurrence_id": str(row.recurrence_id),
        "occurrence_key": row.occurrence_key,
        "kind": row.kind,
        "starts_at": row.starts_at,
        "ends_at": row.ends_at,
    }


def _exception_load(row: dict[str, Any]) -> ExceptionRow:
    return ExceptionRow(
        recurrence_id=native.as_uuid(row["recurrence_id"]),
        occurrence_key=str(row.get("occurrence_key") or ""),
        kind=str(row.get("kind") or ""),
        starts_at=native.as_opt_float(row.get("starts_at")),
        ends_at=native.as_opt_float(row.get("ends_at")),
    )


def _log_dump(row: OccurrenceLogRow) -> dict[str, Any]:
    return {
        "recurrence_id": str(row.recurrence_id),
        "occurrence_key": row.occurrence_key,
        "outcome": row.outcome,
        "at": row.at,
    }


def _log_load(row: dict[str, Any]) -> OccurrenceLogRow:
    return OccurrenceLogRow(
        recurrence_id=native.as_uuid(row["recurrence_id"]),
        occurrence_key=str(row.get("occurrence_key") or ""),
        outcome=str(row.get("outcome") or ""),
        at=native.as_float(row.get("at")),
    )


def _card_dump(row: ReviewCardRow) -> dict[str, Any]:
    return {
        "id": str(row.id),
        "note_id": str(row.note_id),
        "anchor_slug": row.anchor_slug,
        "starred": row.starred,
        "front": row.front,
        "back": row.back,
        "created_at": row.created_at,
        "updated_at": row.updated_at,
        "lane": row.lane,
    }


def _card_load(row: dict[str, Any]) -> ReviewCardRow:
    return ReviewCardRow(
        id=native.as_uuid(row["id"]),
        note_id=native.as_uuid(row["note_id"]),
        anchor_slug=str(row.get("anchor_slug") or ""),
        starred=bool(row.get("starred", True)),
        front=str(row.get("front") or ""),
        back=str(row.get("back") or ""),
        created_at=native.as_float(row.get("created_at")),
        updated_at=native.as_float(row.get("updated_at")),
        lane=str(row.get("lane") or "recall"),
    )


def _state_dump(row: ReviewStateRow) -> dict[str, Any]:
    return {
        "card_id": str(row.card_id),
        "state": row.state,
        "stability": row.stability,
        "difficulty": row.difficulty,
        "due": row.due,
        "last_review": row.last_review,
        "reps": row.reps,
        "lapses": row.lapses,
        "suspended": row.suspended,
        "buried_until": row.buried_until,
        "leech": row.leech,
        "params": row.params,
    }


def _state_load(row: dict[str, Any]) -> ReviewStateRow:
    return ReviewStateRow(
        card_id=native.as_uuid(row["card_id"]),
        state=str(row.get("state") or "new"),
        stability=native.as_float(row.get("stability")),
        difficulty=native.as_float(row.get("difficulty")),
        due=native.as_float(row.get("due")),
        last_review=native.as_opt_float(row.get("last_review")),
        reps=int(row.get("reps") or 0),
        lapses=int(row.get("lapses") or 0),
        suspended=bool(row.get("suspended")),
        buried_until=native.as_opt_float(row.get("buried_until")),
        leech=bool(row.get("leech")),
        params=str(row.get("params") or "default"),
    )


def _review_log_dump(row: ReviewLogRow) -> dict[str, Any]:
    return {
        "id": str(row.id),
        "card_id": str(row.card_id),
        "rating": row.rating,
        "at": row.at,
        "state_before": row.state_before,
        "elapsed_days": row.elapsed_days,
        "scheduled_days": row.scheduled_days,
        "stability": row.stability,
        "difficulty": row.difficulty,
    }


def _review_log_load(row: dict[str, Any]) -> ReviewLogRow:
    return ReviewLogRow(
        id=native.as_uuid(row["id"]),
        card_id=native.as_uuid(row["card_id"]),
        rating=int(row.get("rating") or 0),
        at=native.as_float(row.get("at")),
        state_before=str(row.get("state_before") or "new"),
        elapsed_days=native.as_float(row.get("elapsed_days")),
        scheduled_days=native.as_float(row.get("scheduled_days")),
        stability=native.as_float(row.get("stability")),
        difficulty=native.as_float(row.get("difficulty")),
    )


def _resurface_dump(row: ResurfaceRow) -> dict[str, Any]:
    return {
        "note_id": str(row.note_id),
        "last_seen_at": row.last_seen_at,
        "buried_until": row.buried_until,
    }


def _resurface_load(row: dict[str, Any]) -> ResurfaceRow:
    return ResurfaceRow(
        note_id=native.as_uuid(row["note_id"]),
        last_seen_at=native.as_opt_float(row.get("last_seen_at")),
        buried_until=native.as_opt_float(row.get("buried_until")),
    )


def _revisit_dump(row: RevisitRow) -> dict[str, Any]:
    return {
        "id": str(row.id),
        "idea_id": str(row.idea_id),
        "target_id": str(row.target_id),
        "reason": row.reason,
        "created_at": row.created_at,
        "dismissed_at": row.dismissed_at,
        "buried_until": row.buried_until,
    }


def _revisit_load(row: dict[str, Any]) -> RevisitRow:
    return RevisitRow(
        id=native.as_uuid(row["id"]),
        idea_id=native.as_uuid(row["idea_id"]),
        target_id=native.as_uuid(row["target_id"]),
        reason=str(row.get("reason") or ""),
        created_at=native.as_float(row.get("created_at")),
        dismissed_at=native.as_opt_float(row.get("dismissed_at")),
        buried_until=native.as_opt_float(row.get("buried_until")),
    )


def open_persistent() -> PersistentKnowledgeStore:
    store = PersistentKnowledgeStore()
    store.hydrate()
    return store
