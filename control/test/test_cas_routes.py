"""HTTP for ``/ca/cas``. Partners may verify; no store writes."""

from __future__ import annotations

from unittest import mock

from src.server import accounts
from support import ServerCase


class CasRoutesTest(ServerCase):
    def setUp(self) -> None:
        super().setUp()
        accounts.bootstrap_overseer("cross")
        self.partner = accounts.save_account("pat", "partner")["token"]
        self.start()

    def test_health_and_verify_through_the_worker_mock(self) -> None:
        with mock.patch("src.agents.workers.call", side_effect=self._call) as _patched:
            status, _, payload = self.call("GET", "/ca/cas/health", token=self.partner)
            self.assertEqual((status, payload), (200, {"status": "ok"}))
            status, _, payload = self.call(
                "POST",
                "/ca/cas/verify-derivation",
                {"source": "x + 1", "target": "1 + x"},
                token=self.partner,
            )
            self.assertEqual(status, 200)
            self.assertEqual(payload["verified"], True)
            status, _, payload = self.call(
                "POST",
                "/ca/cas/verify-derivation",
                {"source": "x", "target": "x + 1"},
                token=self.partner,
            )
            self.assertEqual(payload["verified"], False)
            status, _, error = self.call(
                "POST", "/ca/cas/verify-derivation", {"source": 1, "target": "x"}, token=self.partner
            )
            self.assertEqual(status, 400)
            status, _, payload = self.call(
                "POST",
                "/ca/cas/verify-derivation",
                {"source": "__import__('os').getcwd()", "target": "1"},
                token=self.partner,
            )
            self.assertEqual(status, 200)
            self.assertEqual(payload["verified"], False)

    def _call(self, name, method, params=None, timeout=None):
        self.assertEqual(name, "cas")
        if method == "health":
            return {"status": "ok"}
        if method == "verify_derivation":
            source, target = params["source"], params["target"]
            if source == "x + 1" and target == "1 + x":
                return {"verified": True, "difference": None}
            if source == "__import__('os').getcwd()":
                return {"verified": False, "difference": "expression is not a symbol expression"}
            return {"verified": False, "difference": "1"}
        raise AssertionError(method)
