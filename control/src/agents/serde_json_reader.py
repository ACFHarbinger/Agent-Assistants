"""Byte-cursor JSON deserializer matching serde_json's Deserializer<StrRead>."""

from __future__ import annotations

from src.agents.serde_json import (
    _I32_DIV,
    _I32_MOD,
    _U64_DIV,
    _U64_MOD,
    I32,
    MAX_DEPTH,
    SerdeError,
    _f64_from_parts,
    _overflows,
    invalid_type,
)
from src.agents.serde_json_strings import read_string, skip_string

_EOF_VALUE = "EOF while parsing a value"
_EOF_LIST = "EOF while parsing a list"
_EOF_OBJECT = "EOF while parsing an object"
_KEY_STRING = "key must be a string"
_EXPECTED_VALUE = "expected value"
_TRAILING_COMMA = "trailing comma"
_TRAILING_CHARACTERS = "trailing characters"
_INVALID_NUMBER = "invalid number"


class _Reader:
    """serde_json's ``Deserializer<StrRead>``: the byte cursor, positions and token readers."""

    def __init__(self, text: str) -> None:
        self.data = text.encode("utf-8", "surrogatepass")
        self.i = 0
        self.depth = MAX_DEPTH + 1  # remaining_depth

    # -- positions --------------------------------------------------------------------------

    def _at(self, message: str, index: int) -> SerdeError:
        start_of_line = self.data.rfind(b"\n", 0, index) + 1
        line = 1 + self.data.count(b"\n", 0, start_of_line)
        return SerdeError(message, line, index - start_of_line)

    def error(self, message: str) -> SerdeError:
        """Caused by a byte already read."""
        return self._at(message, self.i)

    def peek_error(self, message: str) -> SerdeError:
        """Caused by the byte peeked at."""
        return self._at(message, min(len(self.data), self.i + 1))

    def fix(self, err: SerdeError) -> SerdeError:
        """``fix_position``: a visitor's error takes the current position."""
        return err if err.line else self.error(err.message)

    # -- bytes ------------------------------------------------------------------------------

    def peek(self) -> int | None:
        return self.data[self.i] if self.i < len(self.data) else None

    def eat(self) -> None:
        self.i += 1

    def next(self) -> int | None:
        byte = self.peek()
        if byte is not None:
            self.i += 1
        return byte

    def ws(self) -> int | None:
        """``parse_whitespace``: skip JSON whitespace, return the next byte (not consumed)."""
        data, i = self.data, self.i
        while i < len(data) and data[i] in b" \n\t\r":
            i += 1
        self.i = i
        return data[i] if i < len(data) else None

    def _digit(self) -> int | None:
        byte = self.peek()
        return byte - 0x30 if byte is not None and 0x30 <= byte <= 0x39 else None

    def ident(self, rest: bytes) -> None:
        for expected in rest:
            byte = self.next()
            if byte is None:
                raise self.error(_EOF_VALUE)
            if byte != expected:
                raise self.error("expected ident")

    def end(self) -> None:
        """``Deserializer::end``: only whitespace may follow the value."""
        if self.ws() is not None:
            raise self.peek_error(_TRAILING_CHARACTERS)

    # -- numbers ----------------------------------------------------------------------------

    def integer(self, positive: bool) -> tuple[str, int | float]:
        """``parse_integer`` (after any ``-``): ``("u64" | "i64" | "f64", value)``."""
        byte = self.next()
        if byte is None:
            raise self.error(_EOF_VALUE)
        if byte == 0x30:
            if self._digit() is not None:
                raise self.peek_error(_INVALID_NUMBER)
            return self._number(positive, 0)
        if not 0x31 <= byte <= 0x39:
            raise self.error(_INVALID_NUMBER)
        significand = byte - 0x30
        while (digit := self._digit()) is not None:
            if _overflows(significand, digit, _U64_DIV, _U64_MOD):
                return "f64", self._long_integer(positive, significand)
            self.eat()
            significand = significand * 10 + digit
        return self._number(positive, significand)

    def _number(self, positive: bool, significand: int) -> tuple[str, int | float]:
        byte = self.peek()
        if byte == 0x2E:
            return "f64", self._decimal(positive, significand, 0)
        if byte in (0x65, 0x45):
            return "f64", self._exponent(positive, significand, 0)
        if positive:
            return "u64", significand
        if significand == 0 or significand > 2**63:  # "-0" or below i64::MIN
            return "f64", -float(significand)
        return "i64", -significand

    def _long_integer(self, positive: bool, significand: int) -> float:
        exponent = 0
        while True:
            byte = self.peek()
            if byte is not None and 0x30 <= byte <= 0x39:
                self.eat()
                exponent += 1
            elif byte == 0x2E:
                return self._decimal(positive, significand, exponent)
            elif byte in (0x65, 0x45):
                return self._exponent(positive, significand, exponent)
            else:
                return self._from_parts(positive, significand, exponent)

    def _decimal(self, positive: bool, significand: int, before: int) -> float:
        self.eat()
        after = 0
        while (digit := self._digit()) is not None:
            if _overflows(significand, digit, _U64_DIV, _U64_MOD):
                while self._digit() is not None:  # parse_decimal_overflow drops the rest
                    self.eat()
                if self.peek() in (0x65, 0x45):
                    return self._exponent(positive, significand, before + after)
                return self._from_parts(positive, significand, before + after)
            self.eat()
            significand = significand * 10 + digit
            after -= 1
        if after == 0:
            raise self.peek_error(_INVALID_NUMBER if self.peek() is not None else _EOF_VALUE)
        if self.peek() in (0x65, 0x45):
            return self._exponent(positive, significand, before + after)
        return self._from_parts(positive, significand, before + after)

    def _exponent(self, positive: bool, significand: int, starting: int) -> float:
        self.eat()
        positive_exp = True
        if self.peek() == 0x2B:
            self.eat()
        elif self.peek() == 0x2D:
            self.eat()
            positive_exp = False
        byte = self.next()
        if byte is None:
            raise self.error(_EOF_VALUE)
        if not 0x30 <= byte <= 0x39:
            raise self.error(_INVALID_NUMBER)
        exp = byte - 0x30
        while (digit := self._digit()) is not None:
            self.eat()
            if _overflows(exp, digit, _I32_DIV, _I32_MOD):  # parse_exponent_overflow
                if significand != 0 and positive_exp:
                    raise self.error("number out of range")
                while self._digit() is not None:
                    self.eat()
                return 0.0 if positive else -0.0
            exp = exp * 10 + digit
        final = starting + exp if positive_exp else starting - exp
        return self._from_parts(positive, significand, max(I32[0], min(I32[1], final)))

    def _from_parts(self, positive: bool, significand: int, exponent: int) -> float:
        try:
            return _f64_from_parts(positive, significand, exponent)
        except ValueError:
            raise self.error("number out of range") from None

    def ignore_integer(self) -> None:
        byte = self.next() or 0
        if byte == 0x30:
            if self._digit() is not None:
                raise self.peek_error(_INVALID_NUMBER)
        elif 0x31 <= byte <= 0x39:
            while self._digit() is not None:
                self.eat()
        else:
            raise self.error(_INVALID_NUMBER)
        if self.peek() == 0x2E:
            self.eat()
            if self._digit() is None:
                raise self.peek_error(_INVALID_NUMBER)
            while self._digit() is not None:
                self.eat()
        if self.peek() in (0x65, 0x45):
            self.eat()
            if self.peek() in (0x2B, 0x2D):
                self.eat()
            byte = self.next() or 0
            if not 0x30 <= byte <= 0x39:
                raise self.error(_INVALID_NUMBER)
            while self._digit() is not None:
                self.eat()


    # -- strings ----------------------------------------------------------------------------

    def string(self) -> str:
        return read_string(self)

    def ignore_str(self) -> None:
        skip_string(self)

    # -- whole values -----------------------------------------------------------------------

    def ignore_value(self) -> None:
        """``ignore_value`` (an unknown field): iterative, so no depth limit."""
        stack: list[int] = []
        enclosing: int | None = None
        while True:
            peek = self.ws()
            if peek is None:
                raise self.peek_error(_EOF_VALUE)
            frame = None
            if peek == 0x6E:
                self.eat()
                self.ident(b"ull")
            elif peek == 0x74:
                self.eat()
                self.ident(b"rue")
            elif peek == 0x66:
                self.eat()
                self.ident(b"alse")
            elif peek == 0x2D:
                self.eat()
                self.ignore_integer()
            elif 0x30 <= peek <= 0x39:
                self.ignore_integer()
            elif peek == 0x22:
                self.eat()
                self.ignore_str()
            elif peek in (0x5B, 0x7B):
                if enclosing is not None:
                    stack.append(enclosing)
                    enclosing = None
                self.eat()
                frame = peek
            else:
                raise self.peek_error(_EXPECTED_VALUE)
            if frame is not None:
                accept_comma = False
            elif enclosing is not None:
                accept_comma, frame, enclosing = True, enclosing, None
            elif stack:
                accept_comma, frame = True, stack.pop()
            else:
                return
            while True:
                byte = self.ws()
                if byte == 0x2C and accept_comma:
                    self.eat()
                    break
                if not ((byte == 0x5D and frame == 0x5B) or (byte == 0x7D and frame == 0x7B)):
                    if byte is None:
                        raise self.peek_error(_EOF_LIST if frame == 0x5B else _EOF_OBJECT)
                    if accept_comma:
                        raise self.peek_error("expected `,` or `]`" if frame == 0x5B else "expected `,` or `}`")
                    break
                self.eat()
                if not stack:
                    return
                frame = stack.pop()
                accept_comma = True
            if frame == 0x7B:
                byte = self.ws()
                if byte is None:
                    raise self.peek_error(_EOF_OBJECT)
                if byte != 0x22:
                    raise self.peek_error(_KEY_STRING)
                self.eat()
                self.ignore_str()
                self.colon()
            enclosing = frame

    def scalar(self, peek: int) -> tuple[str, object]:
        """One scalar token as serde content: ``("unit" | "bool" | "u64" | "i64" | "f64" | "str", v)``."""
        if peek == 0x6E:
            self.eat()
            self.ident(b"ull")
            return "unit", None
        if peek in (0x74, 0x66):
            self.eat()
            self.ident(b"rue" if peek == 0x74 else b"alse")
            return "bool", peek == 0x74
        if peek == 0x2D:
            self.eat()
            return self.integer(False)
        if 0x30 <= peek <= 0x39:
            return self.integer(True)
        self.eat()
        return "str", self.string()

    def peek_invalid_type(self, expecting: str) -> SerdeError:
        """``peek_invalid_type``: read the token, then ``invalid type: <it>, expected <x>``."""
        peek = self.peek() or 0
        if peek == 0x5B:
            kind = "seq"
        elif peek == 0x7B:
            kind = "map"
        elif peek in b'ntf-0123456789"':
            try:
                kind, value = self.scalar(peek)
            except SerdeError as err:
                return err
            return self.fix(invalid_type(kind, value, expecting))
        else:
            return self.peek_error(_EXPECTED_VALUE)
        return self.fix(invalid_type(kind, None, expecting))

    def container(self, visit) -> object:
        """``[`` or ``{`` at the cursor: depth check, ``visit()``, then ``end_seq``/``end_map``
        whatever happened, then ``fix_position`` on the first error."""
        opener = self.peek()
        self.depth -= 1
        if self.depth == 0:
            raise self.peek_error("recursion limit exceeded")
        self.eat()
        err = None
        try:
            ret = visit()
        except SerdeError as caught:
            err, ret = caught, None
        self.depth += 1
        try:
            self.end_seq() if opener == 0x5B else self.end_map()
        except SerdeError as caught:
            err = err or caught
        if err is not None:
            raise self.fix(err)
        return ret

    def end_seq(self) -> None:
        byte = self.ws()
        if byte == 0x5D:
            self.eat()
            return
        if byte == 0x2C:
            self.eat()
            raise self.peek_error(_TRAILING_COMMA if self.ws() == 0x5D else _TRAILING_CHARACTERS)
        raise self.peek_error(_EOF_LIST if byte is None else _TRAILING_CHARACTERS)

    def end_map(self) -> None:
        byte = self.ws()
        if byte == 0x7D:
            self.eat()
            return
        if byte == 0x2C:
            raise self.peek_error(_TRAILING_COMMA)
        raise self.peek_error(_EOF_OBJECT if byte is None else _TRAILING_CHARACTERS)

    def colon(self) -> None:
        """``parse_object_colon``."""
        byte = self.ws()
        if byte == 0x3A:
            self.eat()
            return
        raise self.peek_error(_EOF_OBJECT if byte is None else "expected `:`")

    def has_next_element(self, state: list[bool]) -> bool:
        """``SeqAccess::next_element``'s check; ``state[0]`` is ``first``."""
        byte = self.ws()
        if byte is None:
            raise self.peek_error(_EOF_LIST)
        if byte == 0x5D:
            return False
        if state[0]:
            state[0] = False
            return True
        if byte != 0x2C:
            raise self.peek_error("expected `,` or `]`")
        self.eat()
        byte = self.ws()
        if byte == 0x5D:
            raise self.peek_error(_TRAILING_COMMA)
        if byte is None:
            raise self.peek_error(_EOF_VALUE)
        return True

    def next_key(self, state: list[bool]) -> str | None:
        """``MapAccess::next_key`` for a string key; ``state[0]`` is ``first``."""
        byte = self.ws()
        if byte is None:
            raise self.peek_error(_EOF_OBJECT)
        if byte == 0x7D:
            return None
        if state[0]:
            state[0] = False
            if byte != 0x22:
                raise self.peek_error(_KEY_STRING)
        elif byte == 0x2C:
            self.eat()
            byte = self.ws()
            if byte == 0x7D:
                raise self.peek_error(_TRAILING_COMMA)
            if byte is None:
                raise self.peek_error(_EOF_VALUE)
            if byte != 0x22:
                raise self.peek_error(_KEY_STRING)
        else:
            raise self.peek_error("expected `,` or `}`")
        self.eat()
        return self.string()

    def content(self) -> tuple[str, object]:
        """``deserialize_any`` into serde's buffered ``Content``; seq items and map pairs are lists."""
        peek = self.ws()
        if peek is None:
            raise self.peek_error(_EOF_VALUE)
        if peek == 0x5B:
            def items() -> list:
                out, state = [], [True]
                while self.has_next_element(state):
                    out.append(self.content())
                return out
            return "seq", self.container(items)
        if peek == 0x7B:
            def pairs() -> list:
                out, state = [], [True]
                while (key := self.next_key(state)) is not None:
                    self.colon()
                    out.append((("str", key), self.content()))
                return out
            return "map", self.container(pairs)
        if peek in b'ntf-0123456789"':
            return self.scalar(peek)
        raise self.peek_error(_EXPECTED_VALUE)
