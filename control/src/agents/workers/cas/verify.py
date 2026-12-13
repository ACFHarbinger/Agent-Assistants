"""SymPy derivation check. Port of Second-Mind ``second_mind.cas.server.verify_derivation``."""

from __future__ import annotations


def health() -> dict[str, str]:
    return {"status": "ok"}


def verify_derivation(source: str, target: str) -> dict[str, object]:
    """Check whether ``target`` follows from ``source`` by simplification.

    Returns ``{"verified": bool, "difference": str | None}``. A missing SymPy install
    is reported as not verified, so the worker stays up.
    """
    try:
        import sympy
    except ImportError:
        return {"verified": False, "difference": "sympy is not installed in the worker Python"}
    try:
        source_expr = sympy.sympify(source)
        target_expr = sympy.sympify(target)
        diff = sympy.simplify(target_expr - source_expr)
        verified = diff == 0
        return {"verified": verified, "difference": None if verified else str(diff)}
    except (sympy.SympifyError, TypeError, ValueError) as exc:
        return {"verified": False, "difference": str(exc)}
