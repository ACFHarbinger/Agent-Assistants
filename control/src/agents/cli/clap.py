"""The parts of clap 4.6.6 the ``ca`` CLI uses, so help and errors print the same bytes.

Ported from ``clap_builder`` 4.6.6 with the features the Rust ``ca`` was built with
(``std``, ``color``, ``help``, ``usage``, ``error-context``, ``suggestions``, ``derive``,
``env``; not ``wrap_help`` or ``unicode``). That fixes the terminal width at 100 for the
"help on the next line" decision, turns off text wrapping, and counts display width in chars.

| Python | clap_builder source |
| --- | --- |
| ``Arg`` / ``Command`` | ``builder/arg.rs``, ``builder/command.rs`` (the derive defaults) |
| ``_Parser`` | ``parser/parser.rs`` (``parse``, ``react``, ``resolve_pending``) |
| ``_validate`` | ``parser/validator.rs`` |
| ``help_text`` | ``output/help_template.rs`` |
| ``_usage`` / ``_smart_usage`` | ``output/usage.rs`` |
| ``ClapError.render`` | ``error/format.rs`` (``RichFormatter``) |

Only what ``ca`` needs is here: no groups, conflicts, short options other than ``-h``,
``require_equals``, ``last`` or external subcommands.
"""

from __future__ import annotations

import os
import re
from collections.abc import Callable, Mapping
from dataclasses import dataclass, field

from src.agents.cli.output import lossy

SET, APPEND, SET_TRUE, HELP = "set", "append", "set_true", "help"


class ValueError_(Exception):
    """A value parser's refusal; ``str()`` is the Rust ``Display`` of the source error."""


# ---------------------------------------------------------------------------- value parsers


def string(raw: str) -> str:
    return raw


def path(raw: str) -> str:
    """``PathBufValueParser``: an empty value is refused (``empty_value``)."""
    if raw == "":
        raise _EmptyValue()
    return raw


class _EmptyValue(Exception):
    pass


def _utf8(raw: str) -> bool:
    """False for argv bytes that were not UTF-8 (Python keeps them as ``surrogateescape``)."""
    try:
        raw.encode("utf-8")
    except UnicodeEncodeError:
        return False
    return True


def _rust_int(raw: str, low: int, high: int) -> int:
    """``str::parse::<iN/uN>()`` for the bounds of the target type."""
    if raw == "":
        raise ValueError_("cannot parse integer from empty string")
    signed = low < 0
    digits, negative = raw, False
    if raw[0] in "+-":
        if len(raw) == 1 or (raw[0] == "-" and not signed):
            raise ValueError_("invalid digit found in string")
        digits, negative = raw[1:], raw[0] == "-"
    if not all("0" <= c <= "9" for c in digits):
        raise ValueError_("invalid digit found in string")
    value = -int(digits) if negative else int(digits)
    if value > high:
        raise ValueError_("number too large to fit in target type")
    if value < low:
        raise ValueError_("number too small to fit in target type")
    return value


I64 = (-(2**63), 2**63 - 1)


def ranged_i64(low: int, high: int) -> Callable[[str], int]:
    """``RangedI64ValueParser``: parse as i64, then check ``low..=high``."""

    def parse(raw: str) -> int:
        value = _rust_int(raw, *I64)
        if not low <= value <= high:
            raise ValueError_(f"{value} is not in {low}..={high}")
        return value

    return parse


def u64(raw: str) -> int:
    """``RangedU64ValueParser<u64>`` (full range: only parse errors)."""
    return _rust_int(raw, 0, 2**64 - 1)


def usize(raw: str) -> int:
    """``usize: FromStr`` (64-bit)."""
    return _rust_int(raw, 0, 2**64 - 1)


i64 = ranged_i64(*I64)
u32 = ranged_i64(0, 2**32 - 1)
u8 = ranged_i64(0, 255)

_FLOAT = re.compile(r"[+-]?(?:(?:inf|infinity|nan)|(?:\d+\.?\d*|\.\d+)(?:[eE][+-]?\d+)?)", re.IGNORECASE)


def f64(raw: str) -> float:
    """``f64: FromStr``: Rust's float grammar, no whitespace or underscores."""
    if raw == "":
        raise ValueError_("cannot parse float from empty string")
    if not raw.isascii() or not _FLOAT.fullmatch(raw):
        raise ValueError_("invalid float literal")
    return float(raw)


@dataclass(frozen=True)
class Choices:
    """``PossibleValuesParser`` (and ``BoolValueParser``, whose values are true and false)."""

    values: tuple[str, ...]
    convert: Callable[[str], object] = string

    def __call__(self, raw: str) -> object:
        if raw not in self.values:
            raise _BadChoice()
        return self.convert(raw)


class _BadChoice(Exception):
    pass


BOOL = Choices(("true", "false"), lambda raw: raw == "true")


# ---------------------------------------------------------------------------- model


@dataclass
class Arg:
    """One argument as clap derive builds it from a struct field."""

    id: str
    long: str | None = None
    short: str | None = None
    help: str = ""
    action: str = SET
    required: bool = False
    takes_value: bool = True
    value_name: str | None = None
    default: str | None = None
    env: str | None = None
    parser: Callable[[str], object] = string
    delimiter: str | None = None
    requires: tuple[str, ...] = ()
    aliases: tuple[str, ...] = ()
    allow_hyphen: bool = False
    trailing_var_arg: bool = False
    multiple: bool = False  # a positional Vec<T>
    index: int | None = None  # positionals only, from 1

    @property
    def positional(self) -> bool:
        return self.long is None and self.short is None

    def possible_values(self) -> tuple[str, ...]:
        if not self.takes_value or not isinstance(self.parser, Choices):
            return ()
        return self.parser.values

    def _val(self, required: bool) -> str:
        name = self.value_name or self.id.upper()
        rendered = f"[{name}]" if self.positional and not required else f"<{name}>"
        if self.positional and self.action == APPEND:
            rendered += "..."
        return rendered

    def stylized(self, required: bool | None = None) -> str:
        """``Arg::stylized``: ``--long <VAL>``, ``--flag`` or ``<POS>``."""
        out = f"--{self.long}" if self.long else (f"-{self.short}" if self.short else "")
        if self.takes_value and not self.positional:
            out += " "
        if self.takes_value or self.positional:
            out += self._val(self.required if required is None else required)
        return out

    def __str__(self) -> str:
        return self.stylized()


@dataclass
class Command:
    name: str
    about: str = ""
    args: list[Arg] = field(default_factory=list)
    subcommands: list[Command] = field(default_factory=list)
    allow_hyphen_values: bool = False
    path: str = ""  # usage name, e.g. "ca memory write"
    is_help_subcommand: bool = False

    def build(self, parent: str = "") -> Command:
        """Fill in what clap adds at build time: usage names, indices, ``-h`` and ``help``."""
        self.path = f"{parent} {self.name}" if parent else self.name
        index = 0
        for arg in self.args:
            if arg.positional:
                index += 1
                arg.index = index
            if self.allow_hyphen_values:
                arg.allow_hyphen = True
        self.args.append(Arg("help", long="help", short="h", help="Print help", action=HELP,
                             takes_value=False))
        if self.subcommands:
            self.subcommands.append(Command(
                "help", "Print this message or the help of the given subcommand(s)",
                is_help_subcommand=True))
        for sub in self.subcommands:
            if not sub.is_help_subcommand:
                sub.build(self.path)
            else:
                sub.path = f"{self.path} help"
        return self

    def find(self, arg_id: str) -> Arg:
        return next(a for a in self.args if a.id == arg_id)

    def find_long(self, long: str) -> Arg | None:
        for arg in self.args:
            if arg.long == long or long in arg.aliases:
                return arg
        return None

    def find_subcommand(self, name: str) -> Command | None:
        return next((s for s in self.subcommands if s.name == name), None)

    def positionals(self) -> list[Arg]:
        return [a for a in self.args if a.positional]

    def non_positionals(self) -> list[Arg]:
        return [a for a in self.args if not a.positional]

    def required_graph(self) -> list[str]:
        return [a.id for a in self.args if a.required]


@dataclass
class Matches:
    """``ArgMatches``: values by arg id, the explicitly given ids in order, the subcommand."""

    values: dict[str, object] = field(default_factory=dict)
    explicit: list[str] = field(default_factory=list)
    subcommand: tuple[str, Matches] | None = None

    def get(self, arg_id: str, default: object = None) -> object:
        return self.values.get(arg_id, default)


# ---------------------------------------------------------------------------- errors


class ClapError(Exception):
    """A clap error: ``render()`` is what clap prints; ``exit_code`` is 2, or 0 for help."""

    def __init__(self, text: str, *, to_stdout: bool = False) -> None:
        text = lossy(text)  # argv shows through ``OsStr::display`` / ``to_string_lossy``
        super().__init__(text)
        self.text = text
        self.to_stdout = to_stdout

    @property
    def exit_code(self) -> int:
        return 0 if self.to_stdout else 2


def parse(cmd: Command, argv: list[str], env: Mapping[str, str] | None = None) -> Matches:
    """Parse argv (without the program name); raises ClapError.

    env (default os.environ) supplies env = "..." defaults and the help's [env: ..].
    """
    from src.agents.cli.clap_help import set_env
    from src.agents.cli.clap_parser import _Parser

    set_env(os.environ if env is None else env)
    try:
        return _Parser(cmd).parse(list(argv))
    finally:
        set_env(os.environ)
