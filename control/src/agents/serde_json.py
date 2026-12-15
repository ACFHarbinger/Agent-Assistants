"""serde_json's reader for every JSON that comes from outside: request bodies, provider responses,
transcripts and CLI input. Python's ``json`` accepts more than serde_json does, so read with this.

* ``loads`` / ``loads_bytes``: ``serde_json::from_str`` / ``from_slice`` into a ``Value``. No NaN or
  Infinity literals, numbers read as serde_json 1.0.151 reads them without ``float_roundtrip``
  (an f64 that overflows is an error), no lone surrogates, at most 127 levels of nesting, and bytes
  must be UTF-8. Raises ``ValueError`` (never ``RecursionError``).
* ``serde_number``: one number token as serde_json's ``Value`` (int for U64/I64, else float).
* ``serde_value``: the same rules on a value that is already parsed (a direct route call).
"""

from __future__ import annotations

import json
import math
import re

I32 = (-(2**31), 2**31 - 1)


def _reject_constant(name: str) -> object:
    raise ValueError(f"{name} is not JSON")


# serde_json de.rs without ``float_roundtrip`` (the CA build does not enable it): a number is a
# u64 significand and a decimal exponent, and the f64 is ``significand as f64`` multiplied or
# divided once by a power of ten. That is not always the correctly rounded value ``float()`` gives.
_POW10 = tuple(float(f"1e{i}") for i in range(309))
_U64_DIV, _U64_MOD = divmod(2**64 - 1, 10)
_I32_DIV, _I32_MOD = divmod(2**31 - 1, 10)
_NUMBER = re.compile(r"(-?)([0-9]+)(?:\.([0-9]+))?(?:[eE]([+-]?)([0-9]+))?")


def _overflows(acc: int, digit: int, div: int, mod: int) -> bool:
    """serde_json's ``overflow!(acc * 10 + digit, MAX)``."""
    return acc >= div and (acc > div or digit > mod)


def _f64_from_parts(positive: bool, significand: int, exponent: int) -> float:
    f = float(significand)
    while True:
        if abs(exponent) < len(_POW10):
            power = _POW10[abs(exponent)]
            if exponent >= 0:
                f *= power
                if math.isinf(f):
                    raise ValueError("number out of range")
            else:
                f /= power
            break
        if f == 0.0:
            break
        if exponent >= 0:
            raise ValueError("number out of range")
        f /= 1e308
        exponent += 308
    return f if positive else -f


def serde_number(token: str) -> int | float:
    """One JSON number token as serde_json's ``Value``: an int for ``U64``/``I64``, else a float.
    ``-0`` and integers outside i64/u64 are floats; ``ValueError`` when the f64 overflows."""
    match = _NUMBER.fullmatch(token)
    if match is None:
        raise ValueError(f"invalid number {token!r}")
    sign, whole, frac, exp_sign, exp_digits = match.groups()
    positive = not sign
    significand = 0
    exponent = 0
    long = False
    for index, char in enumerate(whole):  # parse_integer
        digit = ord(char) - 48
        if _overflows(significand, digit, _U64_DIV, _U64_MOD):
            exponent = len(whole) - index  # parse_long_integer counts the rest
            long = True
            break
        significand = significand * 10 + digit
    if frac is None and exp_digits is None:
        if long:
            return _f64_from_parts(positive, significand, exponent)
        if positive:
            return significand
        if significand == 0 or significand > 2**63:  # "-0" or below i64::MIN
            return -float(significand)
        return -significand
    if frac is not None:  # parse_decimal, then parse_decimal_overflow drops the rest
        for char in frac:
            digit = ord(char) - 48
            if _overflows(significand, digit, _U64_DIV, _U64_MOD):
                break
            significand = significand * 10 + digit
            exponent -= 1
    if exp_digits is None:
        return _f64_from_parts(positive, significand, exponent)
    exp = 0
    for index, char in enumerate(exp_digits):  # parse_exponent
        digit = ord(char) - 48
        if index and _overflows(exp, digit, _I32_DIV, _I32_MOD):
            if significand != 0 and exp_sign != "-":  # parse_exponent_overflow
                raise ValueError("number out of range")
            return 0.0 if positive else -0.0
        exp = exp * 10 + digit
    final = exponent - exp if exp_sign == "-" else exponent + exp
    return _f64_from_parts(positive, significand, max(I32[0], min(I32[1], final)))


def _parse_int(token: str) -> int | float:
    if len(token) < 19 and token != "-0":
        return int(token)
    return serde_number(token)


_SURROGATE = re.compile("[\ud800-\udfff]")


def has_surrogate(text: str) -> bool:
    return _SURROGATE.search(text) is not None


def _check_no_surrogates(value: object) -> None:
    """serde_json refuses a ``\\uXXXX`` escape that leaves a lone UTF-16 surrogate; Python's
    decoder keeps it in the ``str``."""
    stack = [value]
    while stack:
        item = stack.pop()
        if isinstance(item, str):
            if _SURROGATE.search(item):
                raise ValueError("lone leading surrogate in hex escape")
        elif isinstance(item, dict):
            for key, child in item.items():
                if _SURROGATE.search(key):
                    raise ValueError("lone leading surrogate in hex escape")
                stack.append(child)
        elif isinstance(item, list):
            stack.extend(item)


# serde_json's recursion limit: 127 nested arrays/objects parse, 128 fail (de.rs remaining_depth).
MAX_DEPTH = 127


_STRING = re.compile(r'"(?:[^"\\]|\\.)*"', re.DOTALL)
_BRACKET = re.compile(r"[\[\]{}]")


def check_depth(text: str) -> None:
    """Refuse nesting deeper than serde_json allows, before ``json.loads`` can recurse."""
    if text.count("[") + text.count("{") <= MAX_DEPTH:  # exact: depth never exceeds the openers
        return
    depth = 0
    for match in _BRACKET.finditer(_STRING.sub("", text)):
        if match.group() in "[{":
            depth += 1
            if depth > MAX_DEPTH:
                raise ValueError("recursion limit exceeded")
        else:
            depth -= 1


def loads(text: str) -> object:
    """``serde_json::from_str::<Value>``; raises ``ValueError``."""
    check_depth(text)
    value = json.loads(text, parse_constant=_reject_constant, parse_float=serde_number,
                       parse_int=_parse_int)
    if "\\u" in text or _SURROGATE.search(text):
        _check_no_surrogates(value)
    return value


def loads_bytes(raw: bytes) -> object:
    """``serde_json::from_slice::<Value>``; invalid UTF-8 is an error."""
    return loads(raw.decode("utf-8"))


def serde_value(value: object) -> object:
    """A copy of a parsed JSON value as serde_json would hold it; raises ``ValueError``.

    Integers are re-read as ``serde_number`` reads them (past u64 / i64 they are f64); non-finite
    floats, integers no f64 holds and strings with lone surrogates are refused. Iterative, so a
    deeply nested value cannot exhaust the stack.
    """
    root = [value]
    stack: list[tuple[list | dict, object]] = [(root, 0)]
    while stack:
        holder, key = stack.pop()
        item = holder[key]  # type: ignore[index]
        if item is None or isinstance(item, bool):
            continue
        if isinstance(item, int):
            try:
                digits = str(item)
            except ValueError:  # past Python's int-to-str digit limit, far past f64
                raise ValueError("number out of range") from None
            holder[key] = serde_number(digits)  # type: ignore[index]
        elif isinstance(item, float):
            if not math.isfinite(item):
                raise ValueError("number out of range")
        elif isinstance(item, str):
            if has_surrogate(item):
                raise ValueError("lone surrogate in a string")
        elif isinstance(item, list):
            copy = list(item)
            holder[key] = copy  # type: ignore[index]
            stack.extend((copy, i) for i in range(len(copy)))
        elif isinstance(item, dict):
            copied: dict = {}
            for name, inner in item.items():
                if has_surrogate(name):
                    raise ValueError("lone surrogate in a string")
                copied[name] = inner
            holder[key] = copied  # type: ignore[index]
            stack.extend((copied, name) for name in copied)
        else:
            raise ValueError(f"not a JSON value: {type(item).__name__}")  # noqa: TRY004
    return root[0]


class SerdeError(ValueError):
    """A ``serde_json::Error``; ``str()`` is its Display. ``line`` 0 means no position yet."""

    def __init__(self, message: str, line: int = 0, column: int = 0) -> None:
        super().__init__(message)
        self.message, self.line, self.column = message, line, column

    def __str__(self) -> str:
        if self.line == 0:
            return self.message
        return f"{self.message} at line {self.line} column {self.column}"


def custom(message: str) -> SerdeError:
    """``de::Error::custom`` (``make_error``): a message that ends in `` at line L column C`` takes
    that position, as serde_json reads it back."""
    start = message.rfind(" at line ")
    if start < 0:
        return SerdeError(message)
    line_start = start + len(" at line ")
    line_end = line_start
    while line_end < len(message) and "0" <= message[line_end] <= "9":
        line_end += 1
    if not message.startswith(" column ", line_end):
        return SerdeError(message)
    column_start = line_end + len(" column ")
    column_end = column_start
    while column_end < len(message) and "0" <= message[column_end] <= "9":
        column_end += 1
    if column_end < len(message) or line_end == line_start or column_end == column_start:
        return SerdeError(message)
    line, column = int(message[line_start:line_end]), int(message[column_start:column_end])
    if line >= 2**64 or column >= 2**64:  # usize::from_str fails
        return SerdeError(message)
    return SerdeError(message[:start], line, column)


def unexpected(kind: str, value: object = None) -> str:
    """serde_json's ``JsonUnexpected`` Display for a value of the wrong type."""
    if kind == "unit":
        return "null"
    if kind == "bool":
        return f"boolean `{'true' if value else 'false'}`"
    if kind in ("u64", "i64"):
        return f"integer `{value}`"
    if kind == "f64":
        from src.agents.store.jsontext import _float_text

        return f"floating point `{_float_text(value)}`"
    if kind == "str":
        from src.agents.settings.text import rust_debug

        return f"string {rust_debug(value)}"
    return {"seq": "sequence", "map": "map", "unit_variant": "unit variant"}[kind]


def invalid_type(kind: str, value: object, expecting: str) -> SerdeError:
    return custom(f"invalid type: {unexpected(kind, value)}, expected {expecting}")


def invalid_value(kind: str, value: object, expecting: str) -> SerdeError:
    return custom(f"invalid value: {unexpected(kind, value)}, expected {expecting}")


def _one_of(names: list[str]) -> str:
    """serde's ``OneOf``."""
    if len(names) == 1:
        return f"`{names[0]}`"
    if len(names) == 2:
        return f"`{names[0]}` or `{names[1]}`"
    return "one of " + ", ".join(f"`{n}`" for n in names)


def unknown_variant(variant: str, names: list[str]) -> SerdeError:
    if not names:
        return custom(f"unknown variant `{variant}`, there are no variants")
    return custom(f"unknown variant `{variant}`, expected {_one_of(names)}")


def _in_seq(count: int, what: str = "sequence") -> str:
    """``ExpectedInSeq`` / ``ExpectedInMap``."""
    return f"1 element in {what}" if count == 1 else f"{count} elements in {what}"
