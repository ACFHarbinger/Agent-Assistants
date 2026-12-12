"""Planner graph and work items: port of Second-Mind ``planner/tests.rs`` and ``items/tests.rs``."""

from __future__ import annotations

import unittest
from uuid import uuid4

from src.agents.knowledge.errors import KnowledgeError
from src.agents.knowledge.store import CONCERNS, CONTAINS, DEPENDS_ON, PURSUES, KnowledgeStore
from src.agents.planner import graph, items
from src.agents.planner.calendar import Schedule


def item(store: KnowledgeStore) -> object:
    return items.create(store, "task", "x", None, 0, 1.0)["id"]


def uid(value: str):
    from uuid import UUID

    return UUID(value)


class GraphTests(unittest.TestCase):
    def setUp(self) -> None:
        self.store = KnowledgeStore()

    def test_planner_edge_types_are_registered(self) -> None:
        a = uid(item(self.store))
        b = uid(item(self.store))
        for edge_type in (CONTAINS, DEPENDS_ON, CONCERNS, PURSUES):
            graph.link(self.store, a, b, edge_type, 1.0)
        with self.assertRaises(KnowledgeError) as caught:
            graph.link(self.store, a, b, "CITES", 1.0)
        self.assertEqual(caught.exception.kind, "invalid")

    def test_link_is_idempotent(self) -> None:
        a = uid(item(self.store))
        b = uid(item(self.store))
        first = graph.link(self.store, a, b, DEPENDS_ON, 1.0)
        self.assertEqual(graph.link(self.store, a, b, DEPENDS_ON, 2.0), first)

    def test_prerequisites_are_transitive(self) -> None:
        a, b, c = uid(item(self.store)), uid(item(self.store)), uid(item(self.store))
        graph.link(self.store, a, b, DEPENDS_ON, 1.0)
        graph.link(self.store, b, c, DEPENDS_ON, 1.0)
        self.assertEqual(set(graph.prerequisites(self.store, a)), {b, c})
        self.assertEqual(graph.prerequisites(self.store, c), [])

    def test_depends_on_rejects_cycles(self) -> None:
        a, b, c = uid(item(self.store)), uid(item(self.store)), uid(item(self.store))
        graph.link(self.store, a, b, DEPENDS_ON, 1.0)
        graph.link(self.store, b, c, DEPENDS_ON, 1.0)
        for from_, to in ((a, a), (b, a), (c, a)):
            with self.assertRaises(KnowledgeError) as caught:
                graph.link(self.store, from_, to, DEPENDS_ON, 1.0)
            self.assertEqual(caught.exception.kind, "constraint")

    def test_contains_rejects_cycles_and_second_parents(self) -> None:
        project, sub, task, other = (
            uid(item(self.store)),
            uid(item(self.store)),
            uid(item(self.store)),
            uid(item(self.store)),
        )
        graph.link(self.store, project, sub, CONTAINS, 1.0)
        graph.link(self.store, sub, task, CONTAINS, 1.0)
        with self.assertRaises(KnowledgeError):
            graph.link(self.store, task, project, CONTAINS, 1.0)
        with self.assertRaises(KnowledgeError):
            graph.link(self.store, other, task, CONTAINS, 1.0)

    def test_unlinking_frees_the_child_for_a_new_parent(self) -> None:
        old, new, task = uid(item(self.store)), uid(item(self.store)), uid(item(self.store))
        edge = graph.link(self.store, old, task, CONTAINS, 1.0)
        graph.unlink(self.store, edge)
        graph.link(self.store, new, task, CONTAINS, 2.0)
        progress = graph.progress(self.store)
        self.assertEqual(progress[new]["total"], 1)
        self.assertEqual(progress[old]["total"], 1)

    def test_ready_and_blocked_follow_prerequisite_status(self) -> None:
        a, b = uid(item(self.store)), uid(item(self.store))
        graph.link(self.store, a, b, DEPENDS_ON, 1.0)
        self.assertEqual(graph.blocked(self.store), [a])
        self.assertEqual(graph.ready(self.store), [b])
        graph.set_status(self.store, b, "done", 5.0)
        self.assertEqual(graph.blocked(self.store), [])
        self.assertEqual(graph.ready(self.store), [a])
        graph.set_status(self.store, b, "todo", 6.0)
        self.assertEqual(graph.blocked(self.store), [a])
        graph.set_status(self.store, b, "dropped", 7.0)
        self.assertEqual(graph.ready(self.store), [a])

    def test_status_is_the_latest_event_and_is_validated(self) -> None:
        a = uid(item(self.store))
        graph.set_status(self.store, a, "done", 10.0)
        graph.set_status(self.store, a, "in_progress", 5.0)
        self.assertEqual(graph.current_status(self.store, a), "done")
        self.assertIsNone(graph.current_status(self.store, uuid4()))
        with self.assertRaises(KnowledgeError):
            graph.set_status(self.store, a, "finished", 11.0)

    def test_progress_rolls_up_leaves_through_nested_projects(self) -> None:
        project, sub = uid(item(self.store)), uid(item(self.store))
        t1, t2, t3, t4 = (
            uid(item(self.store)),
            uid(item(self.store)),
            uid(item(self.store)),
            uid(item(self.store)),
        )
        graph.link(self.store, project, t1, CONTAINS, 1.0)
        graph.link(self.store, project, sub, CONTAINS, 1.0)
        for task in (t2, t3, t4):
            graph.link(self.store, sub, task, CONTAINS, 1.0)
        graph.set_status(self.store, t1, "done", 2.0)
        graph.set_status(self.store, t2, "done", 2.0)
        graph.set_status(self.store, t4, "dropped", 2.0)
        progress = graph.progress(self.store)
        self.assertEqual(progress[project], {"done": 2.0, "total": 3})
        self.assertEqual(progress[sub], {"done": 1.0, "total": 2})
        self.assertEqual(progress[t1], {"done": 1.0, "total": 1})
        self.assertEqual(progress[t3], {"done": 0.0, "total": 1})
        self.assertNotIn(t4, progress)

    def test_project_with_only_dropped_leaves_has_no_progress_row(self) -> None:
        project, task = uid(item(self.store)), uid(item(self.store))
        graph.link(self.store, project, task, CONTAINS, 1.0)
        graph.set_status(self.store, task, "dropped", 2.0)
        self.assertNotIn(project, graph.progress(self.store))

    def test_due_count_covers_only_open_items_through_the_horizon(self) -> None:
        due, complete, later = uid(item(self.store)), uid(item(self.store)), uid(item(self.store))
        graph.set_status(self.store, complete, "done", 2.0)
        for nid, due_at in ((due, 90.0), (complete, 95.0), (later, 120.0)):
            items.set_schedule(self.store, nid, Schedule(due_at=due_at))
        self.assertEqual(graph.due_count(self.store, 100.0), 1)
        self.assertEqual(graph.due_count(self.store, 50.0), 0)

    def test_edge_history_counts_versions(self) -> None:
        a, b = uid(item(self.store)), uid(item(self.store))
        edge = graph.link(self.store, a, b, DEPENDS_ON, 1.0)
        self.assertEqual(self.store.version_count("edge", edge), 1)
        graph.unlink(self.store, edge)
        self.assertEqual(self.store.version_count("edge", edge), 2)
        self.assertFalse(self.store.edges[edge].live)


def titles(rows: list[dict]) -> list[str]:
    return [row["title"] for row in rows]


class ItemTests(unittest.TestCase):
    def setUp(self) -> None:
        self.store = KnowledgeStore()

    def task(self, title: str, parent=None) -> dict:
        return items.create(self.store, "task", title, parent, 0, 1.0)

    def test_create_seeds_todo_and_links_the_parent(self) -> None:
        project = items.create(self.store, "project", " Thesis ", None, 2, 1.0)
        item = self.task("Write intro", uid(project["id"]))
        self.assertEqual(project["title"], "Thesis")
        self.assertEqual(item["status"], "todo")
        self.assertEqual(item["kind"], "task")
        self.assertEqual(item["parent"], project["id"])
        self.assertFalse(item["blocked"])
        self.assertEqual(item["progress"], {"done": 0.0, "total": 1})
        with self.assertRaises(KnowledgeError):
            items.create(self.store, "task", "  ", None, 0, 1.0)

    def test_areas_are_roots_and_kinds_nest_in_one_direction(self) -> None:
        area = items.create(self.store, "area", "Signal processing", None, 0, 1.0)
        project = items.create(self.store, "project", "Filter bank", uid(area["id"]), 0, 1.0)
        item = self.task("Derive", uid(project["id"]))
        subtask = self.task("Lemma", uid(item["id"]))
        self.assertEqual(subtask["parent"], item["id"])
        for kind, parent in (("area", area["id"]), ("area", project["id"]), ("project", item["id"])):
            with self.assertRaises(KnowledgeError) as caught:
                items.create(self.store, kind, "x", uid(parent), 0, 1.0)
            self.assertEqual(caught.exception.kind, "constraint")
        with self.assertRaises(KnowledgeError):
            items.move_item(self.store, uid(area["id"]), uid(project["id"]), 2.0)
        with self.assertRaises(KnowledgeError) as caught:
            items.create(self.store, "task", "x", uuid4(), 0, 1.0)
        self.assertEqual(caught.exception.kind, "not_found")

    def test_a_refused_create_leaves_nothing_behind(self) -> None:
        item = self.task("Task")
        with self.assertRaises(KnowledgeError):
            items.create(self.store, "project", "Nested", uid(item["id"]), 0, 1.0)
        self.assertEqual(len(items.list_items(self.store)), 1)

    def test_done_is_refused_while_a_prerequisite_is_open(self) -> None:
        write, review, read = self.task("Write"), self.task("Review"), self.task("Read")
        items.add_prerequisite(self.store, uid(write["id"]), uid(read["id"]), 1.0)
        items.add_prerequisite(self.store, uid(write["id"]), uid(review["id"]), 1.0)
        result = items.change_status(self.store, uid(write["id"]), "done", 2.0)
        self.assertEqual(result["outcome"], "blocked")
        self.assertEqual(titles(result["blockers"]), ["Read", "Review"])
        self.assertEqual(items.get(self.store, uid(write["id"]))["status"], "todo")
        applied = items.change_status(self.store, uid(write["id"]), "in_progress", 2.0)
        self.assertEqual(applied["outcome"], "applied")
        items.change_status(self.store, uid(read["id"]), "done", 3.0)
        items.change_status(self.store, uid(review["id"]), "dropped", 3.0)
        done = items.change_status(self.store, uid(write["id"]), "done", 4.0)
        self.assertEqual(done["item"]["status"], "done")
        with self.assertRaises(KnowledgeError):
            items.change_status(self.store, uid(write["id"]), "finished", 5.0)
        with self.assertRaises(KnowledgeError):
            items.change_status(self.store, uuid4(), "done", 5.0)

    def test_prerequisites_can_be_added_listed_and_removed(self) -> None:
        a, b, c = self.task("A"), self.task("B"), self.task("C")
        items.add_prerequisite(self.store, uid(a["id"]), uid(b["id"]), 1.0)
        items.add_prerequisite(self.store, uid(b["id"]), uid(c["id"]), 1.0)
        self.assertEqual(titles(items.prerequisites_of(self.store, uid(a["id"]))), ["B", "C"])
        with self.assertRaises(KnowledgeError):
            items.add_prerequisite(self.store, uid(c["id"]), uid(a["id"]), 1.0)
        self.assertTrue(items.get(self.store, uid(a["id"]))["blocked"])
        items.remove_prerequisite(self.store, uid(a["id"]), uid(b["id"]))
        self.assertEqual(items.prerequisites_of(self.store, uid(a["id"])), [])
        self.assertFalse(items.get(self.store, uid(a["id"]))["blocked"])
        items.remove_prerequisite(self.store, uid(a["id"]), uid(b["id"]))

    def test_schedule_is_validated_replaced_and_cleared_with_history(self) -> None:
        item = self.task("Submit")

        def schedule(due: float) -> Schedule:
            return Schedule(due_at=due, tz="Europe/Lisbon")

        scheduled = items.set_schedule(self.store, uid(item["id"]), schedule(100.0))
        self.assertEqual(scheduled["schedule"]["due_at"], 100.0)
        moved = items.set_schedule(self.store, uid(item["id"]), schedule(200.0))
        self.assertEqual(moved["schedule"]["due_at"], 200.0)
        with self.assertRaises(KnowledgeError):
            items.set_schedule(
                self.store, uid(item["id"]), Schedule(starts_at=50.0, ends_at=40.0, due_at=100.0, tz="Europe/Lisbon")
            )
        with self.assertRaises(KnowledgeError):
            items.set_schedule(
                self.store, uid(item["id"]), Schedule(ends_at=40.0, due_at=100.0, tz="Europe/Lisbon")
            )
        self.assertIsNone(items.set_schedule(self.store, uid(item["id"]), None)["schedule"])
        self.assertEqual(self.store.version_count("schedule", uid(item["id"])), 3)

    def test_move_item_reparents_and_refuses_cycles_without_side_effects(self) -> None:
        old = items.create(self.store, "project", "Old", None, 0, 1.0)
        new = items.create(self.store, "project", "New", None, 0, 1.0)
        sub = items.create(self.store, "project", "Sub", uid(old["id"]), 0, 1.0)
        task = self.task("Task", uid(sub["id"]))
        moved = items.move_item(self.store, uid(sub["id"]), uid(new["id"]), 2.0)
        self.assertEqual(moved["parent"], new["id"])
        self.assertEqual(items.get(self.store, uid(new["id"]))["progress"]["total"], 1)
        self.assertEqual(items.tree(self.store, uid(old["id"]))["children"], [])
        with self.assertRaises(KnowledgeError):
            items.move_item(self.store, uid(new["id"]), uid(sub["id"]), 3.0)
        self.assertIsNone(items.get(self.store, uid(new["id"]))["parent"])
        self.assertEqual(items.get(self.store, uid(sub["id"]))["parent"], new["id"])
        self.assertIsNone(items.move_item(self.store, uid(task["id"]), None, 4.0)["parent"])
        self.assertIsNone(items.move_item(self.store, uid(task["id"]), None, 5.0)["parent"])

    def test_list_filters_and_orders(self) -> None:
        area = items.create(self.store, "area", "Area", None, 0, 1.0)
        project = items.create(self.store, "project", "Project", uid(area["id"]), 0, 1.0)
        urgent = items.create(self.store, "task", "Urgent", uid(project["id"]), 5, 1.0)
        later = self.task("Later", uid(project["id"]))
        sooner = self.task("Sooner", uid(project["id"]))
        loose = self.task("Loose")
        items.set_schedule(self.store, uid(later["id"]), Schedule(due_at=300.0))
        items.set_schedule(self.store, uid(sooner["id"]), Schedule(due_at=100.0))
        items.add_prerequisite(self.store, uid(later["id"]), uid(sooner["id"]), 1.0)
        items.change_status(self.store, uid(urgent["id"]), "done", 2.0)
        by = lambda filt: titles(items.list_items(self.store, filt))
        self.assertEqual(by({"parent": uid(project["id"])}), ["Urgent", "Sooner", "Later"])
        self.assertEqual(by({"inbox": True}), ["Loose"])
        self.assertEqual(by({"kind": "task", "ready": True}), ["Sooner", "Loose"])
        self.assertEqual(by({"blocked": True}), ["Later"])
        self.assertEqual(by({"status": "done"}), ["Urgent"])
        self.assertEqual(by({"due_through": 150.0}), ["Sooner"])
        self.assertEqual(titles(items.ready_items(self.store)), ["Sooner", "Area", "Loose", "Project"])

    def test_tree_nests_children_with_rolled_up_progress(self) -> None:
        area = items.create(self.store, "area", "Area", None, 0, 1.0)
        project = items.create(self.store, "project", "Project", uid(area["id"]), 0, 1.0)
        a = self.task("A", uid(project["id"]))
        self.task("B", uid(project["id"]))
        items.change_status(self.store, uid(a["id"]), "done", 2.0)
        root = items.tree(self.store, uid(area["id"]))
        self.assertEqual(root["item"]["progress"], {"done": 1.0, "total": 2})
        self.assertEqual(len(root["children"]), 1)
        self.assertEqual(root["children"][0]["item"]["title"], "Project")
        self.assertEqual([n["item"]["title"] for n in root["children"][0]["children"]], ["A", "B"])
        with self.assertRaises(KnowledgeError):
            items.tree(self.store, uuid4())

    def test_linking_notes_and_filtering_by_linked_note(self) -> None:
        t1, t2 = self.task("Task 1"), self.task("Task 2")
        note_id = self.store.create_note("Note A", 1.0)
        items.link_note(self.store, uid(t1["id"]), note_id, 2.0)
        self.assertEqual(items.linked_notes(self.store, uid(t1["id"])), [note_id])
        self.assertEqual(items.linked_notes(self.store, uid(t2["id"])), [])
        self.assertEqual(titles(items.list_items(self.store, {"linked_note": note_id})), ["Task 1"])
        items.unlink_note(self.store, uid(t1["id"]), note_id)
        self.assertEqual(items.linked_notes(self.store, uid(t1["id"])), [])
        self.assertEqual(items.list_items(self.store, {"linked_note": note_id}), [])

    def test_dismiss_inbox_item_marks_dropped_and_clears_from_inbox(self) -> None:
        item = self.task("Inbox candidate")
        self.assertEqual(titles(items.list_items(self.store, {"inbox": True})), ["Inbox candidate"])
        dismissed = items.dismiss_inbox_item(self.store, uid(item["id"]), 2.0)
        self.assertEqual(dismissed["status"], "dropped")
        self.assertEqual(items.list_items(self.store, {"inbox": True}), [])
        self.assertEqual(
            titles(items.list_items(self.store, {"inbox": True, "status": "dropped"})),
            ["Inbox candidate"],
        )

    def test_top_level_projects_are_not_inbox_items(self) -> None:
        project = items.create(self.store, "project", "Thesis", None, 0, 1.0)
        items.create(self.store, "area", "Maths", None, 0, 1.0)
        self.task("Loose")
        self.task("Filed", uid(project["id"]))
        self.assertEqual(titles(items.list_items(self.store, {"inbox": True})), ["Loose"])


if __name__ == "__main__":
    unittest.main()
