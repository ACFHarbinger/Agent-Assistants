"""Private pilot through the real HTTP gate, with a temporary account store."""

from __future__ import annotations

import importlib
import io
import os
import threading
import time
from concurrent.futures import ThreadPoolExecutor
from contextlib import redirect_stderr
from unittest.mock import patch

from src.server.accounts import accounts_path, audit_log_path, save_account, set_enabled
from src.server.synthetic_catalog import SyntheticCatalogSession

from support import ServerCase

MODULE = "pipeline.src.assets.provenance.dashboard_pilot"
HANDLE = "00000000-0000-4000-8000-000000000001"
CANARY = "fixture-visible-only-with-active-lease"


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
        raise ValueError(CANARY)

    def preview(self, ref_id):
        if ref_id != HANDLE:
            raise ValueError(CANARY)
        return b"\x89PNG\r\n\x1a\n"

    def close(self):
        pass


def receipt(handle):
    if handle != HANDLE:
        raise KeyError(CANARY)
    return {"schema": "receipt-v1", "asset_handle": HANDLE, "evidence": "observed", "private": CANARY}


class PilotTransport(ServerCase):
    def setUp(self):
        super().setUp()
        self.enterContext(patch.dict(os.environ, {
            "RP_SYNTHETIC_CATALOG": "1", "RP_SYNTHETIC_RECEIPT_ACCOUNT": "reader",
            "ROGUE_PLAY_HOT": str(self.home / "hot"), "ROGUE_PLAY_DATA": str(self.home / "data"),
        }))
        self.start()

    def start(self, rows=None, params=None, **options):
        options.setdefault("catalog_factory", Fixture)
        options.setdefault("catalog_receipt", receipt)
        return super().start(rows=rows, params=params, **options)

    def post(self, operation, body=None, token=None, lease=None):
        headers = {} if lease is None else {"X-Catalog-Lease": lease}
        status, response, data = self.call("POST", "/private/provenance/" + operation, body,
                                           token=token, headers=headers)
        self.assertEqual(response.headers.get_all("Cache-Control"), ["private, no-store"])
        return status, data

    def operator(self, name="operator"):
        return save_account(name, "overseer")["token"]

    def unlock(self, operator):
        status, data = self.post("unlock", token=operator)
        self.assertEqual(status, 200)
        self.assertEqual((data["mode"], data["expires_in"]), ("synthetic", 300))
        return data["lease"]

    def test_explicit_mode_named_accounts_and_receipt_projection(self):
        self.assertEqual(self.post("unlock")[0], 401)
        self.assertEqual(self.post("receipt", {"asset_handle": HANDLE})[0], 401)
        operator = self.operator()
        reader = save_account("reader", "partner")["token"]
        other = save_account("other", "partner")["token"]
        self.assertEqual(self.post("unlock", token=reader)[0], 403)
        self.assertEqual(self.post("query", {"op": "overview"}, reader, "planted")[0], 403)
        self.assertEqual(self.post("receipt", {"asset_handle": HANDLE}, other)[0], 403)
        self.assertEqual(self.post("receipt", {"asset_handle": HANDLE}, reader),
                         (200, {"schema": "receipt-v1", "asset_handle": HANDLE, "evidence": "observed"}))
        self.assertIsNone(self.server.synthetic_catalog._catalog)
        self.assertEqual(self.post("receipt", {"asset_handle": HANDLE, "evidence": "gap"}, reader)[0], 400)
        self.assertEqual(self.post("receipt", {"asset_handle": "unknown"}, reader)[0], 404)
        self.assertEqual(self.post("status", token=operator)[0], 423)
        with patch.dict(os.environ, {"RP_SYNTHETIC_CATALOG": "0"}):
            self.start()
            self.assertEqual(self.post("unlock", token=operator)[0], 404)
        self.assertIsNone(SyntheticCatalogSession.configured("0.0.0.0"))

    def test_unlock_without_host_module_is_503(self):
        self.start(catalog_factory=None, catalog_receipt=None)
        operator = self.operator()
        self.assertEqual(self.post("unlock", token=operator)[0], 503)

    def test_stale_replies_replacement_and_mutations_across_lock(self):
        operator = self.operator()
        other = self.operator("other")
        lease = self.unlock(operator)
        status, current = self.post("status", token=operator, lease=lease)
        self.assertEqual(status, 200)
        self.assertFalse(current["locked"])
        self.assertTrue(0 < current["expires_in"] <= 300)
        self.assertEqual(self.post("query", {"label": CANARY}, operator, lease)[0], 200)
        self.assertEqual(self.post("query", {"op": "overview"}, other, lease)[0], 423)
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
        self.assertNotIn(CANARY, audit_log_path().read_text())

    def test_only_launcher_enables_hybrid_and_it_still_requires_a_lease(self):
        session = self.server.synthetic_catalog
        operator = self.operator()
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

    def test_prepare_hybrid_without_host_fixture_is_import_error(self):
        self.start(catalog_factory=None, catalog_receipt=None)
        with self.assertRaises(ImportError):
            self.server.synthetic_catalog.prepare_hybrid()

    def observe_watch(self):
        session = self.server.synthetic_catalog
        entered = threading.Event()
        original = session._watch

        def watch(*args):
            entered.set()
            return original(*args)

        self.enterContext(patch.object(session, "_watch", side_effect=watch))
        return entered

    def test_external_relock_wakes_watcher_and_expiry_is_enforced(self):
        operator = self.operator()
        lease = self.unlock(operator)
        watching = self.observe_watch()
        with ThreadPoolExecutor(max_workers=1) as pool:
            held = pool.submit(self.post, "watch", {}, operator, lease)
            self.assertTrue(watching.wait(2))
            self.assertEqual(self.post("watch", token=operator, lease=lease)[0], 409)
            new = self.unlock(operator)
            self.assertNotEqual(lease, new)
            self.assertEqual(held.result(timeout=2)[0], 423)
        with patch("src.server.synthetic_catalog.time.monotonic", return_value=time.monotonic() + 301):
            self.assertEqual(self.post("watch", token=operator, lease=new)[0], 423)
            self.assertEqual(self.post("query", {"op": "overview"}, operator, new)[0], 423)

    def test_idle_lease_closes_on_rotation_disable_or_corrupt_account_store(self):
        self.operator("backup-operator")
        for change in ("rotate", "disable", "corrupt"):
            with self.subTest(change=change):
                operator = self.operator()
                lease = self.unlock(operator)
                watching = self.observe_watch()
                with ThreadPoolExecutor(max_workers=1) as pool:
                    held = pool.submit(self.post, "watch", {}, operator, lease)
                    self.assertTrue(watching.wait(2))
                    if change == "corrupt":
                        # Syntactically valid JSON, structurally invalid account store.
                        accounts_path().write_text("[]")
                    elif change == "disable":
                        set_enabled("operator", False)
                    else:
                        self.operator()
                    self.assertEqual(held.result(timeout=4)[0], 423)
                    self.assertEqual(self.server.synthetic_catalog._lease, "")

    def test_malformed_input_and_private_errors_are_generic(self):
        operator = self.operator()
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
        self.assertNotIn(CANARY, audit_log_path().read_text())


class HostPilotIntegration(ServerCase):
    def test_seed_trace_and_edit_across_relock(self):
        try:
            host = importlib.import_module(MODULE)
        except ModuleNotFoundError as exc:
            if exc.name and (MODULE == exc.name or MODULE.startswith(exc.name + ".")):
                self.skipTest("requires the Rogue Play host with the #405 synthetic pilot")
            raise

        self.enterContext(patch.dict(os.environ, {
            "RP_SYNTHETIC_CATALOG": "1", "ROGUE_PLAY_HOT": str(self.home / "hot"),
            "ROGUE_PLAY_DATA": str(self.home / "data"),
        }))
        self.start(catalog_factory=host.SyntheticCatalog, catalog_receipt=host.synthetic_receipt)
        operator = save_account("fixture-operator", "overseer")["token"]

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
        self.assertNotIn(CANARY, audit_log_path().read_text())
