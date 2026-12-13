"""Port of Second-Mind ``lab/status.rs`` tests (LAB-01), plus CA agent/provider probes."""

from __future__ import annotations

import os
import unittest

from src.agents.lab.status import (
    WSMART_ROUTE_ENV,
    find_provider_bins,
    find_python,
    find_wsmart_route,
    lab_status,
)
from src.agents.lab.vault import vault_detail
from support import TempHome


class StatusTests(TempHome):
    def test_status_reports_what_is_missing_instead_of_failing(self) -> None:
        available, detail = vault_detail()
        self.assertFalse(available)
        self.assertEqual(detail, "no vault is set up yet")
        self.assertIsNone(find_python(""))
        with self.assertRaisesRegex(ValueError, "is not set"):
            find_wsmart_route(None)
        payload = lab_status(path="", wsmart_route="")
        ids = [check["id"] for check in payload["checks"]]
        self.assertEqual(ids, ["vault", "python", "wsmart_route", "agents", "providers"])
        by_id = {check["id"]: check for check in payload["checks"]}
        self.assertFalse(by_id["python"]["available"])
        self.assertEqual(by_id["python"]["detail"], "no python3 or python on PATH")
        self.assertFalse(by_id["wsmart_route"]["available"])
        self.assertEqual(by_id["wsmart_route"]["detail"], f"{WSMART_ROUTE_ENV} is not set")
        self.assertFalse(by_id["providers"]["available"])

    def test_finds_python_on_path_without_running_it(self) -> None:
        empty = self.home / "empty"
        empty.mkdir()
        with_py = self.home / "with"
        with_py.mkdir()
        name = "python.exe" if os.name == "nt" else "python3"
        (with_py / name).write_text("", encoding="utf-8")
        path = os.pathsep.join([str(empty), str(with_py)])
        self.assertEqual(find_python(path), with_py / name)
        self.assertIsNone(find_python(str(empty)))
        payload = lab_status(path=path, wsmart_route="")
        python = next(check for check in payload["checks"] if check["id"] == "python")
        self.assertTrue(python["available"])

    def test_wsmart_route_checkout_must_be_a_folder(self) -> None:
        directory = self.home / "wsr"
        directory.mkdir()
        self.assertEqual(find_wsmart_route(str(directory)), directory)
        file = directory / "file"
        file.write_text("", encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "not a folder"):
            find_wsmart_route(str(file))
        with self.assertRaises(ValueError):
            find_wsmart_route("")
        payload = lab_status(path="", wsmart_route=str(directory))
        route = next(check for check in payload["checks"] if check["id"] == "wsmart_route")
        self.assertTrue(route["available"])

    def test_a_set_vault_is_available(self) -> None:
        vault = self.home / "lab" / "vault"
        vault.mkdir(parents=True)
        available, detail = vault_detail()
        self.assertTrue(available)
        self.assertEqual(detail, str(vault))

    def test_finds_provider_bins_on_path_without_running_them(self) -> None:
        bindir = self.home / "bin"
        bindir.mkdir()
        (bindir / "claude").write_text("", encoding="utf-8")
        (bindir / "codex").write_text("", encoding="utf-8")
        found = find_provider_bins(str(bindir))
        self.assertEqual(found, ["claude", "chat"])
        self.assertEqual(find_provider_bins(""), [])


if __name__ == "__main__":
    unittest.main()
