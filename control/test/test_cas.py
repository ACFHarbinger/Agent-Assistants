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

    def test_python_eval_payloads_are_not_executed(self) -> None:
        for source in (
            "__import__('os').getcwd()",
            "eval('1')",
            "open('/etc/passwd').read()",
            "x.__class__",
            "lambda x: x",
        ):
            with self.subTest(source=source):
                result = verify_derivation(source, "1")
                self.assertFalse(result["verified"])
                self.assertIsNotNone(result["difference"])
                self.assertNotIn("/home/", str(result["difference"]))

    def test_function_names_are_not_symbols(self) -> None:
        result = verify_derivation("sin(x)", "sin(x)")
        self.assertFalse(result["verified"])

    def test_oversized_expression_is_refused(self) -> None:
        huge = "x+" * 200 + "x"
        result = verify_derivation(huge, huge)
        self.assertFalse(result["verified"])
        self.assertEqual(result["difference"], "expression is too large")


class CasSizeWithoutSympyTest(unittest.TestCase):
    def test_size_cap_runs_before_sympy(self) -> None:
        huge = "1+" * 200 + "1"
        result = verify_derivation(huge, "1")
        self.assertEqual(result, {"verified": False, "difference": "expression is too large"})
