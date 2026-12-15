"""Byte-level JSON string decoding and skipping for ``serde_json_reader._Reader``."""

from __future__ import annotations

import re

_EOF_STRING = "EOF while parsing a string"
_INVALID_ESCAPE = "invalid escape"
_LONE_SURROGATE = "lone leading surrogate in hex escape"
_CONTROL = "control character (\\u0000-\\u001F) found while parsing a string"
_STRING_STOP = re.compile(rb'["\\\x00-\x1f]')
_SIMPLE_ESCAPES = {0x22: b'"', 0x5C: b"\\", 0x2F: b"/", 0x62: b"\b", 0x66: b"\f", 0x6E: b"\n",
                   0x72: b"\r", 0x74: b"\t"}
_HEX = frozenset(b"0123456789abcdefABCDEF")


def read_string(r) -> str:
    """``parse_str`` after the opening quote: escapes decoded, surrogate pairs joined."""
    data, scratch, start = r.data, bytearray(), r.i
    while True:
        found = _STRING_STOP.search(data, r.i)
        if found is None:
            r.i = len(data)
            raise r.error(_EOF_STRING)
        r.i = found.start()
        byte = data[r.i]
        scratch += data[start:r.i]
        r.i += 1
        if byte == 0x22:
            try:
                return bytes(scratch).decode("utf-8")
            except UnicodeDecodeError:
                # A raw surrogate (text decoded with surrogateescape): no Rust &str holds one;
                # serde_json's from_slice refuses the bytes after the closing quote.
                raise r.error("invalid unicode code point") from None
        if byte != 0x5C:
            raise r.error(_CONTROL)
        _escape(r, scratch)
        start = r.i


def _escape(r, scratch: bytearray) -> None:
    byte = r.next()
    if byte is None:
        raise r.error(_EOF_STRING)
    if byte in _SIMPLE_ESCAPES:
        scratch += _SIMPLE_ESCAPES[byte]
    elif byte == 0x75:
        scratch += chr(_unicode_escape(r)).encode("utf-8")
    else:
        raise r.error(_INVALID_ESCAPE)


def _hex4(r) -> int:
    """``SliceRead::decode_hex_escape``."""
    if len(r.data) - r.i < 4:
        r.i = len(r.data)
        raise r.error(_EOF_STRING)
    digits = r.data[r.i:r.i + 4]
    r.i += 4
    if not all(b in _HEX for b in digits):
        raise r.error(_INVALID_ESCAPE)
    return int(digits, 16)


def _unicode_escape(r) -> int:
    """``parse_unicode_escape`` with ``validate``: a lone surrogate is an error."""
    n = _hex4(r)
    if 0xDC00 <= n <= 0xDFFF:
        raise r.error(_LONE_SURROGATE)
    if not 0xD800 <= n <= 0xDBFF:
        return n
    for expected in (0x5C, 0x75):  # the trailing half must follow as \uXXXX
        byte = r.peek()
        if byte is None:
            raise r.error(_EOF_STRING)
        r.eat()
        if byte != expected:
            raise r.error("unexpected end of hex escape")
    n2 = _hex4(r)
    if not 0xDC00 <= n2 <= 0xDFFF:
        raise r.error(_LONE_SURROGATE)
    return (((n - 0xD800) << 10) | (n2 - 0xDC00)) + 0x10000


def skip_string(r) -> None:
    """``SliceRead::ignore_str``: escapes checked, not decoded (a lone surrogate passes)."""
    while True:
        found = _STRING_STOP.search(r.data, r.i)
        if found is None:
            r.i = len(r.data)
            raise r.error(_EOF_STRING)
        r.i = found.start()
        byte = r.data[r.i]
        if byte == 0x22:
            r.i += 1
            return
        if byte != 0x5C:
            raise r.error(_CONTROL)  # SliceRead does not step past it here
        r.i += 1
        escape = r.next()
        if escape is None:
            raise r.error(_EOF_STRING)
        if escape == 0x75:
            _hex4(r)
        elif escape not in _SIMPLE_ESCAPES:
            raise r.error(_INVALID_ESCAPE)
