"""ControlHTTPServer bind checks, including direct construction."""

from __future__ import annotations

import os
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from src.server import serving
from src.server.accounts import bootstrap_overseer


class ServingBindTests(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory(prefix="ca-control-serve-")
        self.addCleanup(self._tmp.cleanup)
        self.home = Path(self._tmp.name)
        env = patch.dict(os.environ, {"CA_HOME": str(self.home)})
        env.start()
        self.addCleanup(env.stop)

    def test_loopback_construction_still_binds(self):
        server = serving.ControlHTTPServer(("127.0.0.1", 0))
        self.addCleanup(server.server_close)
        host, port = server.server_address[:2]
        self.assertEqual(host, "127.0.0.1")
        self.assertGreater(port, 0)
        self.assertNotIn(port, {8877, 8878})

    def test_direct_non_loopback_construction_refuses_without_accounts(self):
        server = None
        try:
            with self.assertRaises(SystemExit) as refused:
                server = serving.ControlHTTPServer(("0.0.0.0", 0))
            self.assertIn("accounts bootstrap", str(refused.exception.code))
        finally:
            if server is not None:
                server.server_close()

    def test_direct_non_loopback_construction_binds_once_an_account_exists(self):
        bootstrap_overseer("test-overseer")
        server = serving.ControlHTTPServer(("0.0.0.0", 0))
        self.addCleanup(server.server_close)
        host, port = server.server_address[:2]
        self.assertEqual(host, "0.0.0.0")
        self.assertGreater(port, 0)
        self.assertNotIn(port, {8877, 8878})


if __name__ == "__main__":
    unittest.main()
