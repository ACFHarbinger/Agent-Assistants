"""Typed serde_json::from_str::<T> deserialization with exact serde error positions.

from_str(text, ty) makes one pass over the bytes, as serde_json's Deserializer<StrRead>
drives a derived Deserialize. Errors read like serde's Display, <message> at line L column C.
"""

from __future__ import annotations

import copy

from src.agents.serde_json import (
    SerdeError,
    _in_seq,
    custom,
    invalid_type,
    invalid_value,
    unknown_variant,
)
from src.agents.serde_json_reader import (
    _EOF_OBJECT,
    _EOF_VALUE,
    _EXPECTED_VALUE,
    _KEY_STRING,
    _Reader,
)


def content_value(content: tuple[str, object]) -> object:
    """Buffered content as a JSON value (``serde_json::Value``): a later duplicate key wins."""
    kind, value = content
    if kind == "seq":
        return [content_value(item) for item in value]  # type: ignore[union-attr]
    if kind == "map":
        return {key[1]: content_value(item) for key, item in value}  # type: ignore[union-attr]
    return value


class Type:
    """One Rust type a ``from_str`` reads: ``json`` from the reader, ``content`` from buffered content."""

    expecting = ""

    def json(self, d: _Reader) -> object:
        raise NotImplementedError

    def content(self, c: tuple[str, object]) -> object:
        raise NotImplementedError

    def missing(self, name: str) -> object:
        """``__private::de::missing_field``: an error, except for an ``Option``."""
        raise custom(f"missing field `{name}`")


class _Value(Type):
    """``serde_json::Value``."""

    expecting = "any valid JSON value"

    def json(self, d: _Reader) -> object:
        return content_value(d.content())

    def content(self, c: tuple[str, object]) -> object:
        return content_value(c)


class _Str(Type):
    expecting = "a string"

    def json(self, d: _Reader) -> object:
        peek = d.ws()
        if peek is None:
            raise d.peek_error(_EOF_VALUE)
        if peek != 0x22:
            raise d.peek_invalid_type(self.expecting)
        d.eat()
        return d.string()

    def content(self, c: tuple[str, object]) -> object:
        if c[0] != "str":
            raise invalid_type(c[0], c[1], self.expecting)
        return c[1]


class _Bool(Type):
    expecting = "a boolean"

    def json(self, d: _Reader) -> object:
        peek = d.ws()
        if peek is None:
            raise d.peek_error(_EOF_VALUE)
        if peek not in (0x74, 0x66):
            raise d.peek_invalid_type(self.expecting)
        return d.scalar(peek)[1]

    def content(self, c: tuple[str, object]) -> object:
        if c[0] != "bool":
            raise invalid_type(c[0], c[1], self.expecting)
        return c[1]


class UInt(Type):
    """``u32`` / ``u64`` / ``usize``: serde's primitive visitors."""

    def __init__(self, name: str, maximum: int) -> None:
        self.expecting, self.maximum = name, maximum

    def visit(self, kind: str, value: object) -> int:
        if kind == "u64" and value <= self.maximum:  # type: ignore[operator]
            return value  # type: ignore[return-value]
        if kind in ("u64", "i64"):
            raise invalid_value(kind, value, self.expecting)
        raise invalid_type(kind, value, self.expecting)

    def json(self, d: _Reader) -> object:
        peek = d.ws()
        if peek is None:
            raise d.peek_error(_EOF_VALUE)
        if peek == 0x2D:
            d.eat()
            number = d.integer(False)
        elif 0x30 <= peek <= 0x39:
            number = d.integer(True)
        else:
            raise d.peek_invalid_type(self.expecting)
        try:
            return self.visit(*number)
        except SerdeError as err:
            raise d.fix(err) from None

    def content(self, c: tuple[str, object]) -> object:
        if c[0] not in ("u64", "i64"):
            raise invalid_type(c[0], c[1], self.expecting)
        return self.visit(*c)


class Opt(Type):
    """``Option<T>``: ``null`` is None."""

    def __init__(self, inner: Type) -> None:
        self.inner = inner
        self.expecting = "option"

    def json(self, d: _Reader) -> object:
        if d.ws() == 0x6E:
            d.eat()
            d.ident(b"ull")
            return None
        return self.inner.json(d)

    def content(self, c: tuple[str, object]) -> object:
        return None if c[0] == "unit" else self.inner.content(c)

    def missing(self, name: str) -> object:
        return None


class Seq(Type):
    """``Vec<T>``."""

    expecting = "a sequence"

    def __init__(self, inner: Type) -> None:
        self.inner = inner

    def json(self, d: _Reader) -> object:
        peek = d.ws()
        if peek is None:
            raise d.peek_error(_EOF_VALUE)
        if peek != 0x5B:
            raise d.peek_invalid_type(self.expecting)

        def items() -> list:
            out, state = [], [True]
            while d.has_next_element(state):
                out.append(self.inner.json(d))
            return out
        return d.container(items)

    def content(self, c: tuple[str, object]) -> object:
        if c[0] != "seq":
            raise invalid_type(c[0], c[1], self.expecting)
        return [self.inner.content(item) for item in c[1]]  # type: ignore[union-attr]


REQUIRED = object()


class Field:
    """One struct field; ``default`` is the value ``#[serde(default)]`` gives when it is absent."""

    def __init__(self, name: str, ty: Type, default: object = REQUIRED) -> None:
        self.name, self.ty, self.default = name, ty, default

    def absent(self) -> object:
        if self.default is REQUIRED:
            return self.ty.missing(self.name)
        return copy.deepcopy(self.default)


class Struct(Type):
    """A derived struct (``struct X``) or struct variant (``struct variant E::V``); unknown fields are
    ignored. Reads from a JSON object or, by position, from a JSON array."""

    def __init__(self, name: str, fields: list[Field], variant: bool = False) -> None:
        self.expecting = f"{'struct variant' if variant else 'struct'} {name}"
        self.fields = fields
        self.by_name = {f.name: f for f in fields}

    def _finish(self, seen: dict) -> dict:
        return {f.name: seen[f.name] if f.name in seen else f.absent() for f in self.fields}

    def _too_short(self, index: int) -> SerdeError:
        count = len(self.fields)
        plural = "" if count == 1 else "s"
        return custom(f"invalid length {index}, expected {self.expecting} with {count} element{plural}")

    def json(self, d: _Reader) -> object:
        peek = d.ws()
        if peek is None:
            raise d.peek_error(_EOF_VALUE)
        if peek == 0x7B:
            def visit_map() -> dict:
                seen: dict = {}
                state = [True]
                while (key := d.next_key(state)) is not None:
                    f = self.by_name.get(key)
                    if f is None:
                        d.colon()
                        d.ignore_value()
                        continue
                    if f.name in seen:
                        raise custom(f"duplicate field `{f.name}`")
                    d.colon()
                    seen[f.name] = f.ty.json(d)
                return self._finish(seen)
            return d.container(visit_map)
        if peek == 0x5B:
            def visit_seq() -> dict:
                seen: dict = {}
                state = [True]
                for index, f in enumerate(self.fields):
                    if d.has_next_element(state):
                        seen[f.name] = f.ty.json(d)
                    elif f.default is REQUIRED:
                        raise self._too_short(index)
                return self._finish(seen)
            return d.container(visit_seq)
        raise d.peek_invalid_type(self.expecting)

    def content(self, c: tuple[str, object]) -> object:
        kind, value = c
        seen: dict = {}
        if kind == "map":
            for key, item in value:  # type: ignore[union-attr]
                f = self.by_name.get(key[1]) if key[0] == "str" else None
                if f is None:
                    continue
                if f.name in seen:
                    raise custom(f"duplicate field `{f.name}`")
                seen[f.name] = f.ty.content(item)
            return self._finish(seen)
        if kind == "seq":
            items = list(value)  # type: ignore[arg-type]
            used = 0
            for index, f in enumerate(self.fields):
                if used < len(items):
                    seen[f.name] = f.ty.content(items[used])
                    used += 1
                elif f.default is REQUIRED:
                    raise self._too_short(index)
            if used < len(items):  # SeqDeserializer::end
                raise custom(f"invalid length {len(items)}, expected {_in_seq(used)}")
            return self._finish(seen)
        raise invalid_type(kind, value, self.expecting)


def _identifier(d: _Reader, names: list[str]) -> str:
    """A variant name read from JSON (``deserialize_identifier`` = ``deserialize_str``)."""
    peek = d.ws()
    if peek is None:
        raise d.peek_error(_EOF_VALUE)
    if peek != 0x22:
        raise d.peek_invalid_type("variant identifier")
    d.eat()
    name = d.string()
    if name not in names:
        raise d.fix(unknown_variant(name, names))
    return name


def _content_identifier(c: tuple[str, object], names: list[str]) -> str:
    """A variant name read from buffered content."""
    kind, value = c
    if kind == "str":
        if value not in names:
            raise unknown_variant(value, names)  # type: ignore[arg-type]
        return value  # type: ignore[return-value]
    if kind == "u64":
        if value < len(names):  # type: ignore[operator]
            return names[value]  # type: ignore[index]
        raise invalid_value("u64", value, f"variant index 0 <= i < {len(names)}")
    raise invalid_type(kind, value, "variant identifier")


class Tagged(Type):
    """``#[serde(tag = "kind")]``: the object is buffered, then the variant reads its fields from it.
    ``variants`` maps each name to its ``Struct`` (struct variant) or None (unit variant)."""

    def __init__(self, name: str, variants: dict[str, Struct | None], tag: str = "kind") -> None:
        self.name, self.variants, self.tag = name, variants, tag
        self.names = list(variants)
        self.expecting = f"internally tagged enum {name}"

    def _variant(self, tag: str, content: tuple[str, object]) -> dict:
        fields = self.variants[tag]
        if fields is None:  # InternallyTaggedUnitVisitor: any map, any seq (then nothing may be left)
            kind, value = content
            if kind == "seq" and value:
                raise custom(f"invalid length {len(value)}, expected {_in_seq(0)}")  # type: ignore[arg-type]
            if kind not in ("seq", "map"):
                raise invalid_type(kind, value, f"unit variant {self.name}::{tag}")
            return {self.tag: tag}
        return {self.tag: tag, **fields.content(content)}  # type: ignore[dict-item]

    def json(self, d: _Reader) -> object:
        peek = d.ws()
        if peek is None:
            raise d.peek_error(_EOF_VALUE)
        if peek == 0x7B:
            def visit_map() -> tuple[str, tuple]:
                tag, pairs, state = None, [], [True]
                while (key := d.next_key(state)) is not None:
                    if key == self.tag:
                        if tag is not None:
                            raise custom(f"duplicate field `{self.tag}`")
                        d.colon()
                        tag = _identifier(d, self.names)
                    else:
                        d.colon()
                        pairs.append((("str", key), d.content()))
                if tag is None:
                    raise custom(f"missing field `{self.tag}`")
                return tag, ("map", pairs)
            tag, content = d.container(visit_map)
        elif peek == 0x5B:
            def visit_seq() -> tuple[str, tuple]:
                state = [True]
                if not d.has_next_element(state):
                    raise custom(f"missing field `{self.tag}`")
                tag = _identifier(d, self.names)
                rest = []
                while d.has_next_element(state):
                    rest.append(d.content())
                return tag, ("seq", rest)
            tag, content = d.container(visit_seq)
        elif peek in b'ntf-0123456789"':
            kind, value = d.scalar(peek)
            raise d.fix(invalid_type(kind, value, self.expecting))
        else:
            raise d.peek_error(_EXPECTED_VALUE)
        return self._variant(tag, content)

    def content(self, c: tuple[str, object]) -> object:
        kind, value = c
        if kind == "map":
            tag, pairs = None, []
            for key, item in value:  # type: ignore[union-attr]
                if key == ("str", self.tag):
                    if tag is not None:
                        raise custom(f"duplicate field `{self.tag}`")
                    tag = _content_identifier(item, self.names)
                else:
                    pairs.append((key, item))
            if tag is None:
                raise custom(f"missing field `{self.tag}`")
            return self._variant(tag, ("map", pairs))
        if kind == "seq":
            if not value:
                raise custom(f"missing field `{self.tag}`")
            tag = _content_identifier(value[0], self.names)  # type: ignore[index]
            return self._variant(tag, ("seq", list(value[1:])))  # type: ignore[index]
        raise invalid_type(kind, value, self.expecting)


class ExtEnum(Type):
    """An externally tagged enum: ``"unit_variant"`` or ``{"struct_variant": {..}}``."""

    def __init__(self, name: str, variants: dict[str, Struct | None]) -> None:
        self.variants = variants
        self.names = list(variants)
        self.expecting = f"enum {name}"

    def json(self, d: _Reader) -> object:
        peek = d.ws()
        if peek == 0x22:  # UnitVariantAccess
            name = _identifier(d, self.names)
            if self.variants[name] is not None:
                raise invalid_type("unit_variant", None, "struct variant")
            return name
        if peek is None:
            raise d.peek_error(_EOF_VALUE)
        if peek != 0x7B:
            raise d.peek_error(_EXPECTED_VALUE)
        d.depth -= 1
        if d.depth == 0:
            raise d.peek_error("recursion limit exceeded")
        d.eat()
        try:
            key = d.ws()  # VariantAccess::variant_seed reads a map key
            if key == 0x7D:
                raise d.peek_error(_EXPECTED_VALUE)
            if key is None:
                raise d.peek_error(_EOF_OBJECT)
            if key != 0x22:
                raise d.peek_error(_KEY_STRING)
            name = _identifier(d, self.names)
            d.colon()
            fields = self.variants[name]
            if fields is None:  # unit_variant: `()` from the value
                if d.ws() is None:
                    raise d.peek_error(_EOF_VALUE)
                if d.peek() != 0x6E:
                    raise d.peek_invalid_type("unit")
                d.eat()
                d.ident(b"ull")
                value: object = name
            else:
                value = {name: fields.json(d)}
        finally:
            d.depth += 1
        byte = d.ws()
        if byte == 0x7D:
            d.eat()
            return value
        raise d.error(_EOF_OBJECT if byte is None else _EXPECTED_VALUE)

    def content(self, c: tuple[str, object]) -> object:
        kind, value = c
        if kind == "map":
            if len(value) != 1:  # type: ignore[arg-type]
                raise invalid_value("map", None, "map with a single key")
            variant, inner = value[0]  # type: ignore[index]
        elif kind == "str":
            variant, inner = c, None
        else:
            raise invalid_type(kind, value, "string or map")
        name = _content_identifier(variant, self.names)
        fields = self.variants[name]
        if fields is None:
            if inner is not None and inner[0] != "unit" and inner != ("map", []):
                raise invalid_type(inner[0], inner[1], "unit")
            return name
        if inner is None:
            raise invalid_type("unit_variant", None, "struct variant")
        if inner[0] not in ("map", "seq"):
            raise invalid_type(inner[0], inner[1], "struct variant")
        return {name: fields.content(inner)}


VALUE: Type = _Value()
STRING: Type = _Str()
BOOL: Type = _Bool()
U32: Type = UInt("u32", 2**32 - 1)
U64: Type = UInt("u64", 2**64 - 1)
USIZE: Type = UInt("usize", 2**64 - 1)


def from_str(text: str, ty: Type = VALUE) -> object:
    """``serde_json::from_str::<T>(text)``; raises ``SerdeError`` with serde's text and position."""
    d = _Reader(text)
    value = ty.json(d)
    d.end()
    return value
