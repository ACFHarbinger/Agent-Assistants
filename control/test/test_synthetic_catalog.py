"""Private pilot through the real HTTP gate, with a disposable launch capability."""

from __future__ import annotations

import importlib
import io
import json
import os
import threading
import time
import unittest
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
from contextlib import redirect_stderr
from unittest.mock import patch

from src.server.synthetic_catalog import CatalogSession

from support import ServerCase

MODULE = "pipeline.src.assets.provenance.dashboard_pilot"
HANDLE = "00000000-0000-4000-8000-000000000001"
TOKEN = "fixture-launch-capability"
CANARY = "fixture-visible-only-with-active-lease"


class BusyCatalog(ValueError):
    catalog_busy = True


class Fixture:
    def __init__(self, hybrid=False):
        self.label = "Synthetic"
        self.hybrid = hybrid

    def request(self, body):
        if body == {"op": "overview"}:
            return {"label": self.label}
        if set(body) == {"label"}:
            self.label = body["label"]
            return {"ok": True}
        if body == {"op": "busy"}:
            raise BusyCatalog(CANARY)
        raise ValueError(CANARY)

    def preview(self, ref_id):
        if ref_id != HANDLE:
            raise ValueError(CANARY)
        return b"\x89PNG\r\n\x1a\n"

    def close(self):
        self.label = "Closed"


class PilotTransport(ServerCase):
    def setUp(self):
        super().setUp()
        self.enterContext(patch.dict(os.environ, {
            "ROGUE_PLAY_HOT": str(self.home / "hot"), "ROGUE_PLAY_DATA": str(self.home / "data"),
        }))
        self.start()

    def start(self, rows=None, params=None, **options):
        options.setdefault("catalog_factory", Fixture)
        options.setdefault("catalog_token", TOKEN)
        return super().start(rows=rows, params=params, **options)

    def post(self, operation, body=None, token=None, lease=None):
        headers = {} if lease is None else {"X-Catalog-Lease": lease}
        status, response, data = self.call("POST", "/private/provenance/" + operation, body,
                                           token=token, headers=headers)
        self.assertEqual(response.headers.get_all("Cache-Control"), ["private, no-store"])
        return status, data

    def unlock(self, operator):
        status, data = self.post("unlock", token=operator)
        self.assertEqual(status, 200)
        self.assertEqual(data, {"mode": "synthetic", "lease": data["lease"]})
        return data["lease"]

    def test_explicit_mode_restricts_access_and_other_routes(self):
        self.assertEqual(self.post("unlock")[0], 401)
        self.assertEqual(self.post("unlock", token="other")[0], 401)
        self.assertIsNone(self.server.catalog_session._catalog)
        for method, path in (("GET", "/ca/health"), ("GET", "/catalog"), ("OPTIONS", "/catalog")):
            self.assertEqual(self.call(method, path, token=TOKEN)[0], 404)
        status, _, info = self.call("GET", "/health")
        self.assertEqual((status, info), (200, {"ok": True, "service": "ca-control"}))
        self.assertEqual(self.post("status", token=TOKEN)[0], 423)
        self.assertEqual(self.call("POST", "/private/provenance/unlock", {}, token=TOKEN,
                                   headers={"Origin": "http://example.test"})[0], 403)
        with patch.dict(os.environ, {"RP_SYNTHETIC_CATALOG": "1"}):
            self.start(catalog_factory=None, catalog_token=None)
            self.assertEqual(self.post("unlock", token=TOKEN)[0], 404)
        with self.assertRaises(ValueError):
            CatalogSession.configured("0.0.0.0", catalog_factory=Fixture, catalog_token=TOKEN)

    def test_missing_host_key_is_generic_and_only_read_on_unlock(self):
        def open_catalog():
            raise FileNotFoundError(CANARY)

        self.start(catalog_factory=open_catalog, catalog_mode="personal")
        logs = io.StringIO()
        with redirect_stderr(logs):
            self.assertEqual(self.post("unlock", token="other")[0], 401)
            self.assertEqual(self.post("unlock", token=TOKEN)[0], 503)
        self.assertNotIn(CANARY, logs.getvalue())

    def test_personal_backend_closes_when_the_client_closes_its_session(self):
        fixture = Fixture()
        with patch.object(fixture, "close", wraps=fixture.close) as closed:
            self.start(catalog_factory=lambda: fixture, catalog_mode="personal")
            status, data = self.post("unlock", token=TOKEN)
            self.assertEqual((status, data["mode"]), (200, "personal"))
            self.assertEqual(self.post("lock", token=TOKEN, lease=data["lease"])[0], 200)
            closed.assert_called_once()
            self.assertIsNone(self.server.catalog_session._catalog)

    def test_lease_never_expires_on_a_timer(self):
        operator = TOKEN
        lease = self.unlock(operator)
        session = self.server.catalog_session
        self.assertFalse(hasattr(session, "lifetime"))
        self.assertFalse(hasattr(session, "_timer"))
        # Even a much later monotonic clock leaves the lease and its catalog usable.
        with patch("time.monotonic", return_value=time.monotonic() + 86400):
            self.assertEqual(self.post("status", token=operator, lease=lease), (200, {"locked": False}))
            self.assertEqual(self.post("query", {"op": "overview"}, operator, lease)[0], 200)

    def test_stale_replies_replacement_and_mutations_across_lock(self):
        operator = TOKEN
        other = "other"
        lease = self.unlock(operator)
        status, current = self.post("status", token=operator, lease=lease)
        self.assertEqual(status, 200)
        self.assertEqual(current, {"locked": False})
        self.assertEqual(self.post("query", {"label": CANARY}, operator, lease)[0], 200)
        self.assertEqual(self.post("query", {"op": "overview"}, other, lease)[0], 401)
        self.assertEqual(self.post("preview", {"ref_id": HANDLE}, operator, lease)[0], 200)
        self.assertEqual(self.post("lock", token=operator, lease=lease), (200, {"locked": True}))
        for operation, body in (("query", {"label": "stale write"}), ("preview", {"ref_id": HANDLE})):
            self.assertEqual(self.post(operation, body, operator, lease)[0], 423)
        new = self.unlock(operator)
        self.assertEqual(self.post("lock", token=operator, lease=lease)[0], 423)
        self.assertEqual(self.post("query", {"op": "overview"}, operator, new), (200, {"label": CANARY}))
        self.start()
        self.assertEqual(self.post("status", token=operator, lease=new)[0], 423)
        self.assertEqual(self.post("query", {"op": "overview"}, operator, self.unlock(operator)),
                         (200, {"label": "Synthetic"}))

    def test_only_launcher_enables_hybrid_and_it_still_requires_a_lease(self):
        session = self.server.catalog_session
        operator = TOKEN
        with patch.object(session, "_catalog_factory", return_value=Fixture()) as prepare:
            self.assertEqual(self.post("unlock", {"hybrid": True}, operator)[0], 400)
            prepare.assert_not_called()
            session.prepare_hybrid()
            self.assertEqual(self.post("query", {"op": "overview"}, operator)[0], 423)
            lease = self.unlock(operator)
            self.assertEqual(self.post("query", {"op": "overview"}, operator, lease)[0], 200)
            self.assertEqual(self.post("lock", token=operator, lease=lease)[0], 200)
            self.assertEqual(self.post("query", {"op": "overview"}, operator, lease)[0], 423)
            self.unlock(operator)
            with self.assertRaises(ValueError):
                session.prepare_hybrid()
            prepare.assert_called_once_with(hybrid=True)

    def observe_watch(self):
        session = self.server.catalog_session
        entered = threading.Event()
        original = session._watch

        def watch(*args):
            entered.set()
            return original(*args)

        self.enterContext(patch.object(session, "_watch", side_effect=watch))
        return entered

    def test_replacing_the_lease_wakes_the_watcher(self):
        operator = TOKEN
        lease = self.unlock(operator)
        watching = self.observe_watch()
        with ThreadPoolExecutor(max_workers=1) as pool:
            held = pool.submit(self.post, "watch", {}, operator, lease)
            self.assertTrue(watching.wait(2))
            self.assertEqual(self.post("watch", token=operator, lease=lease)[0], 409)
            new = self.unlock(operator)
            self.assertNotEqual(lease, new)
            self.assertEqual(held.result(timeout=2)[0], 423)
        self.assertEqual(self.post("query", {"op": "overview"}, operator, new)[0], 200)
        self.assertEqual(self.post("query", {"op": "overview"}, operator, lease)[0], 423)

    def test_a_busy_catalog_is_a_conflict_and_keeps_the_session(self):
        lease = self.unlock(TOKEN)
        status, result = self.post("query", {"op": "busy"}, TOKEN, lease)
        self.assertEqual((status, result), (409, {"error": "Conflict"}))
        self.assertEqual(self.post("query", {"op": "overview"}, TOKEN, lease)[0], 200)

    def test_malformed_input_and_private_errors_are_generic(self):
        operator = TOKEN
        lease = self.unlock(operator)
        log = io.StringIO()
        with redirect_stderr(log):
            for operation, body in (("query", b"malformed"), ("query", {"unknown": CANARY}),
                                    ("unlock", {"bad": CANARY}), ("query?value=" + CANARY, {}),
                                    ("preview", {"ref_id": "unknown"})):
                status, result = self.post(operation, body, operator, lease)
                self.assertEqual((status, result), (400, {"error": "Bad Request"}))
            self.assertEqual(self.post("query", b" " * 65537, operator, lease)[0], 413)
        self.assertNotIn(CANARY, log.getvalue())


class HostPilotIntegration(ServerCase):
    def test_seed_trace_and_edit_across_relock(self):
        try:
            host = importlib.import_module(MODULE)
        except ModuleNotFoundError as exc:
            if exc.name and (MODULE == exc.name or MODULE.startswith(exc.name + ".")):
                self.skipTest("requires the Rogue Play host with the #405 synthetic pilot")
            raise

        self.enterContext(patch.dict(os.environ, {
            "ROGUE_PLAY_HOT": str(self.home / "hot"),
            "ROGUE_PLAY_DATA": str(self.home / "data"),
        }))
        self.start(catalog_factory=host.SyntheticCatalog, catalog_token=TOKEN)
        operator = TOKEN

        def post(operation, body, lease=None):
            headers = {"X-Catalog-Lease": lease} if lease else None
            return self.call("POST", "/private/provenance/" + operation, body, token=operator,
                             headers=headers)

        def query(lease, op, **args):
            status, response, data = post("query", {"op": op, **args}, lease)
            self.assertEqual(status, 200)
            self.assertEqual(response.headers.get_all("Cache-Control"), ["private, no-store"])
            return data

        lease = post("unlock", {})[2]["lease"]
        overview = query(lease, "overview")
        self.assertEqual(overview["counts"], {"cards": 5, "decisions": 30, "distinctions": 10})
        self.assertEqual(query(lease, "seed-preview")["counts"], {"exact": 1, "ambiguous": 1, "missing": 1})
        rows = query(lease, "trace", asset_id="pilot.lantern")["rows"]
        ref = next(row["ref_id"] for row in rows if row["kind"] == "observed")
        self.assertTrue(any(row["asset_id"] == "pilot.lantern" and row["kind"] == "observed"
                            for row in query(lease, "trace", ref_id=ref)["rows"]))
        query(lease, "edit-ref", ref_id=ref, label=CANARY)
        status, response, _ = post("preview", {"ref_id": ref}, lease)
        self.assertEqual((status, response.getheader("Content-Type")), (200, "image/png"))
        self.assertEqual(response.headers.get_all("Cache-Control"), ["private, no-store"])
        self.assertEqual(post("lock", {}, lease)[0], 200)
        self.assertEqual(post("query", {"op": "show", "ref_id": ref}, lease)[0], 423)
        self.assertEqual(post("preview", {"ref_id": ref}, lease)[0], 423)
        fresh = post("unlock", {})[2]["lease"]
        self.assertEqual(query(fresh, "show", ref_id=ref)["label"], CANARY)


class CastCatalogLibrary(unittest.TestCase):
    """M3 Track B catalog aggregates and the read-only image route. Invented ids only."""

    def test_aggregates_use_opaque_ids_and_do_not_open_the_live_catalog(self):
        from src.dashboard.cast import catalog_library
        from src.dashboard.cast.parser import Record
        from src.dashboard.cast.schema import Field, SchemaInfo

        schema = SchemaInfo("fixture", [
            Field("stats.height_class", "enum", ("short", "tall")),
            Field("stats.build", "enum", ("slim", "athletic")),
            Field("stats.bust", "enum", ("small", "medium")),
        ])
        records = [Record("alder", "alder", "Alder", "Alder", "playable",
                          {"stats": {"height_class": "tall", "build": "slim", "bust": "small"}},
                          "alder.md")]
        payload = catalog_library.aggregates(records, schema)
        self.assertFalse(payload["live_catalog_opened"])
        self.assertEqual(payload["source"], "synthetic_fixture")
        self.assertEqual(payload["counts"]["listings"], 5)
        self.assertFalse(payload["migration"]["applied"])
        self.assertEqual(payload["migration"]["option"], "B")
        self.assertIn("ch-active-d", payload["migration"]["active_to_review"])
        self.assertIn("ch-ref-e", payload["migration"]["reference_without_link"])
        inherited = {row["listing"] for row in payload["inherited"]}
        self.assertIn("ch-testa", inherited)
        no_cell = {row["listing"] for row in payload["no_cell"]}
        self.assertIn("ch-ref-e", no_cell)
        overlay = {(row["x"], row["y"]): row for row in payload["cells"]}
        held = overlay[("tall", "slim")]
        self.assertEqual(held["Reference"], 1)
        self.assertEqual(held["game"], 1)
        self.assertNotIn("ch-ref-e", {row["listing"] for row in payload["inherited"]})
        unused = {row["listing"]: row for row in payload["unused_concepts"]}
        self.assertTrue(unused["ch-concept-c"]["no_cell"])
        coverage = {row["id"]: row for row in payload["coverage"]["characters"]}
        self.assertEqual(coverage["alder"]["group"], "Playable")
        self.assertTrue(coverage["alder"]["refs"])
        exploit = next(row for row in payload["matcher"]["exploit"] if row["id"] == "ch-testa")
        self.assertIn("unknown", exploit)
        self.assertIn("matched", exploit)
        self.assertIn("missed", exploit)
        blob = json.dumps(payload)
        self.assertNotIn("Alder", blob)
        self.assertTrue(payload["matcher"]["explore"])
        self.assertTrue(payload["donors"]["roles"])
        m4 = payload["m4"]
        self.assertFalse(m4["store"]["accepted"])
        self.assertTrue(m4["near_miss"]["empty"])
        self.assertFalse(m4["pairwise"]["persisted"])
        self.assertIsNone(m4["pairwise"]["winner"])
        self.assertEqual(m4["pairwise"]["left"], "ch-testa")
        self.assertFalse(m4["constellation"]["drawn"])
        self.assertFalse(m4["calibration"]["plotted"])
        self.assertTrue(m4["reasons"]["empty"])
        self.assertIn("wrong_for_this_character", m4["reasons"]["kinds"])
        self.assertIn("weak_image", m4["reasons"]["kinds"])
        completion = {row["id"]: row for row in m4["set_completion"]["candidates"]}
        self.assertIn("unknown", completion["ch-ref-e"])
        self.assertTrue(completion["ch-ref-e"]["no_cell"])
        self.assertFalse(m4["scenario"]["saved"])
        self.assertTrue(m4["scenario"]["temporary"])
        self.assertEqual(m4["measured_refs"]["measured"], [])
        self.assertIsNone(m4["measured_refs"]["sidecar"])
        self.assertFalse(m4["stylisation"]["used"])
        self.assertTrue(m4["freshness"]["sources"])
        self.assertTrue(all(item.startswith("sf-") for item in m4["freshness"]["sources"]))

    def test_image_route_serves_fixture_bytes_without_a_tier_filter(self):
        from src.dashboard.cast.catalog_library import image_bytes

        found = image_bytes("img-testa")
        self.assertIsNotNone(found)
        body, content_type = found
        self.assertEqual(content_type, "image/png")
        self.assertTrue(body.startswith(b"\x89PNG"))
        self.assertIsNone(image_bytes("img-missing"))
        self.assertIsNone(image_bytes("../img-testa"))


class CastRefHttp(ServerCase):
    def test_cast_ref_route_is_read_only_and_has_no_tier_query(self):
        self.start()
        status, response, payload = self.call("GET", "/catalog/cast-refs/img-testa")
        self.assertEqual(status, 200)
        self.assertEqual(response.getheader("Content-Type"), "image/png")
        self.assertIsNone(payload)
        status, _, _ = self.call("GET", "/catalog/cast-refs/img-testa?safe=1")
        self.assertEqual(status, 400)
        status, _, missing = self.call("GET", "/catalog/cast-refs/img-missing")
        self.assertEqual(status, 404)


class PreferenceStoreClosed(unittest.TestCase):
    def test_pairwise_pick_is_not_persisted(self):
        from src.dashboard.cast import preference_store

        root = Path(__file__).resolve().parents[1] / "src/dashboard/cast"
        before = {path: path.read_bytes() for path in root.rglob("*") if path.is_file()}
        with self.assertRaises(preference_store.StoreNotAccepted):
            preference_store.persist_pick("ch-testa", "ch-probe-b", "ch-testa")
        with self.assertRaises(preference_store.StoreNotAccepted):
            preference_store.persist_score("ch-testa", "fixture", 0.5)
        with self.assertRaises(preference_store.StoreNotAccepted):
            preference_store.persist_reason("ch-testa", "weak_image", "blur")
        after = {path: path.read_bytes() for path in root.rglob("*") if path.is_file()}
        self.assertEqual(before, after)
        store = preference_store.empty_store()
        self.assertFalse(store["accepted"])
        self.assertEqual(store["pairwise"], [])

    def test_aggregates_do_not_write_a_card(self):
        from src.dashboard.cast import catalog_library
        from src.dashboard.cast.parser import Record
        from src.dashboard.cast.schema import Field, SchemaInfo

        card = Path(__file__).resolve().parent / "fixtures/cast/valid/alder.md"
        before = card.read_bytes() if card.is_file() else b""
        schema = SchemaInfo("fixture", [
            Field("stats.height_class", "enum", ("short", "tall")),
            Field("stats.build", "enum", ("slim", "athletic")),
            Field("stats.bust", "enum", ("small", "medium")),
        ])
        records = [Record("alder", "alder", "Alder", "Alder", "playable",
                          {"stats": {"height_class": "tall", "build": "slim", "bust": "small"}},
                          "alder.md")]
        catalog_library.aggregates(records, schema)
        if card.is_file():
            self.assertEqual(card.read_bytes(), before)
