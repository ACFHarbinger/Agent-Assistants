"""CAS worker. Ports Second-Mind ``middleware/tests/test_cas.py`` (no FastAPI)."""

from __future__ import annotations

import unittest

from src.agents.workers.cas.verify import health, verify_derivation


def _has_sympy() -> bool:
    try:
        import sympy  # noqa: F401
    except ImportError:
        return False
    return True


class CasHealthTest(unittest.TestCase):
    def test_health(self) -> None:
        self.assertEqual(health(), {"status": "ok"})


@unittest.skipUnless(_has_sympy(), "sympy is not installed")
class CasVerifyTest(unittest.TestCase):
    def test_verify_derivation_success(self) -> None:
        result = verify_derivation("x + 1", "1 + x")
        self.assertTrue(result["verified"])

    def test_verify_derivation_failure(self) -> None:
        result = verify_derivation("x", "x + 1")
        self.assertFalse(result["verified"])
