"""Reject Datalog that writes, runs system ops, or reads files.

Port of Second-Mind ``plugins.rs`` ``check_read_only_datalog``. Cozo's immutable
mode is a second guard the knowledge lane should apply when it wires pycozo.
"""

from __future__ import annotations

from src.shared.errors import JobError

FORBIDDEN_OPS = (
    ":put",
    ":rm",
    ":create",
    ":replace",
    ":insert",
    ":update",
    ":delete",
    ":ensure",
    ":ensure_not",
)
FORBIDDEN_RULES = ("CsvReader", "JsonReader")


def code_only(script: str) -> str:
    """The script with string literals and comments blanked out (Cozo grammar)."""
    chars = list(script)
    out: list[str] = []
    i = 0
    while i < len(chars):
        c = chars[i]
        prev_ident = i > 0 and (chars[i - 1].isalnum() or chars[i - 1] == "_")
        if c == "_" and not prev_ident:
            j = i
            while j < len(chars) and chars[j] == "_":
                j += 1
            if j < len(chars) and chars[j] == '"':
                n = j - i
                k = j + 1
                while k < len(chars):
                    if chars[k] == '"' and all(
                        k + d < len(chars) and chars[k + d] == "_" for d in range(1, n + 1)
                    ):
                        break
                    k += 1
                out.append(" ")
                i = k + 1 + n
                continue
        if c in "\"'":
            out.append(" ")
            i += 1
            while i < len(chars):
                if chars[i] == "\\":
                    i += 2
                elif chars[i] == c:
                    i += 1
                    break
                else:
                    i += 1
            out.append(" ")
        elif c == "/" and i + 1 < len(chars) and chars[i + 1] == "*":
            depth = 0
            while i < len(chars):
                if chars[i] == "/" and i + 1 < len(chars) and chars[i + 1] == "*":
                    depth += 1
                    i += 2
                elif chars[i] == "*" and i + 1 < len(chars) and chars[i + 1] == "/":
                    depth -= 1
                    i += 2
                    if depth == 0:
                        break
                else:
                    i += 1
            out.append(" ")
        elif c == "#":
            while i < len(chars) and chars[i] != "\n":
                i += 1
        else:
            out.append(c)
            i += 1
    return "".join(out)


def check_read_only_datalog(script: str) -> None:
    if "::" in script:
        raise JobError("plugins may not run system ops (`::`)")
    for rule in FORBIDDEN_RULES:
        if rule in script:
            raise JobError(f"plugins may not use `{rule}`")
    code = code_only(script)
    for op in FORBIDDEN_OPS:
        from_index = 0
        while True:
            at = code.find(op, from_index)
            if at < 0:
                break
            end = at + len(op)
            whole = end == len(code) or not (code[end].isalnum() or code[end] == "_")
            if whole:
                raise JobError(f"plugins may only read: `{op}` is not allowed")
            from_index = end
