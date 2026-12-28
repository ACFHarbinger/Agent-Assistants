"""SymPy derivation check. Port of Second-Mind ``second_mind.cas.server.verify_derivation``."""

from __future__ import annotations

import keyword
import re

# Caller strings are untrusted. Cap length and node count before any parse.
MAX_EXPR_CHARS = 256
MAX_EXPR_NODES = 64
_NAME = re.compile(r"[A-Za-z][A-Za-z0-9_]*\Z")
_NUMBER = re.compile(r"(?:\d+\.\d*|\.\d+|\d+)(?:[eE][+-]?\d+)?\Z")
_OPS = frozenset({"+", "-", "*", "/", "%", "(", ")", ","})


def health() -> dict[str, str]:
    return {"status": "ok"}


def _refuse(reason: str) -> dict[str, object]:
    return {"verified": False, "difference": reason}


def _scan(text: str) -> str | None:
    """Return a refusal reason, or None when ``text`` is a symbol arithmetic expression."""
    if len(text) > MAX_EXPR_CHARS:
        return "expression is too large"
    i = 0
    n = len(text)
    tokens = 0
    while i < n:
        ch = text[i]
        if ch.isspace():
            i += 1
            continue
        tokens += 1
        if tokens > MAX_EXPR_NODES:
            return "expression is too large"
        if ch.isdigit() or (ch == "." and i + 1 < n and text[i + 1].isdigit()):
            j = i + 1
            while j < n and (text[j].isdigit() or text[j] in ".eE+-"):
                # Keep the scan inside a numeric literal; a trailing operator ends it.
                if text[j] in "+-" and text[j - 1] not in "eE":
                    break
                j += 1
            if _NUMBER.fullmatch(text[i:j]) is None:
                return "expression is not a symbol expression"
            i = j
            continue
        if ch.isalpha():
            j = i + 1
            while j < n and (text[j].isalnum() or text[j] == "_"):
                j += 1
            name = text[i:j]
            if _NAME.fullmatch(name) is None or keyword.iskeyword(name) or "__" in name:
                return "names that are not symbols are refused"
            i = j
            continue
        if text.startswith("**", i):
            i += 2
            continue
        if ch in _OPS:
            i += 1
            continue
        return "expression is not a symbol expression"
    if tokens == 0:
        return "expression is empty"
    return None


def _parse_symbol_expr(sympy, text: str):
    """Parse ``text`` with a restricted transformer set and no Python builtins."""
    from sympy.parsing.sympy_parser import auto_number, auto_symbol, parse_expr

    reason = _scan(text)
    if reason is not None:
        raise ValueError(reason)
    global_dict = {
        "Symbol": sympy.Symbol,
        "Integer": sympy.Integer,
        "Float": sympy.Float,
        "Rational": sympy.Rational,
        "__builtins__": {},
    }
    expr = parse_expr(
        text,
        local_dict={},
        global_dict=global_dict,
        transformations=(auto_symbol, auto_number),
        evaluate=True,
    )
    if not isinstance(expr, sympy.Basic):
        raise ValueError("expression is not a symbol expression")
    nodes = list(sympy.preorder_traversal(expr))
    if len(nodes) > MAX_EXPR_NODES:
        raise ValueError("expression is too large")
    if expr.atoms(sympy.Function, sympy.core.function.AppliedUndef):
        raise ValueError("names that are not symbols are refused")
    for atom in expr.atoms(sympy.Symbol):
        if _NAME.fullmatch(atom.name) is None or keyword.iskeyword(atom.name) or "__" in atom.name:
            raise ValueError("names that are not symbols are refused")
    allowed = (sympy.Symbol, sympy.Number)
    for atom in expr.atoms():
        if not isinstance(atom, allowed):
            raise ValueError("expression is not a symbol expression")
    return expr


def verify_derivation(source: str, target: str) -> dict[str, object]:
    """Check whether ``target`` follows from ``source`` by simplification.

    Returns ``{"verified": bool, "difference": str | None}``. A missing SymPy install
    is reported as not verified, so the worker stays up. Caller strings are parsed as
    symbol arithmetic only: no Python eval, no function names, and a size cap.
    """
    if not isinstance(source, str) or not isinstance(target, str):
        return _refuse("source and target must be strings")
    if len(source) > MAX_EXPR_CHARS or len(target) > MAX_EXPR_CHARS:
        return _refuse("expression is too large")
    try:
        import sympy
    except ImportError:
        return {"verified": False, "difference": "sympy is not installed in the worker Python"}
    try:
        source_expr = _parse_symbol_expr(sympy, source)
        target_expr = _parse_symbol_expr(sympy, target)
        diff = sympy.simplify(target_expr - source_expr)
        verified = diff == 0
        return {"verified": verified, "difference": None if verified else str(diff)}
    except (sympy.SympifyError, TypeError, ValueError, SyntaxError, NameError) as exc:
        return {"verified": False, "difference": str(exc)}
