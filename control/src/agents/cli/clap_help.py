"""Help formatting, usage rendering, and error formatting for src.agents.cli.clap."""

from __future__ import annotations

import os
from collections.abc import Mapping

from src.agents.cli.clap import HELP, Arg, ClapError, Command

TERM_W = 100
TAB = "  "
TAB_WIDTH = 2
NEXT_LINE_INDENT = "        "
SHORT_SIZE = 4


def set_env(env: Mapping[str, str]) -> None:
    global _ENV
    _ENV = env


def get_env() -> Mapping[str, str]:
    return _ENV


def _finish(message: str, *, usage: str | None = None, tips: tuple[str, ...] = (),
            suggested: str | None = None) -> ClapError:
    """``RichFormatter::format_error``: message, did-you-mean, tips, usage, try-help."""
    out = "error: " + message
    seen = False
    if suggested is not None:
        out += "\n\n" + suggested
        seen = True
    if tips:
        if not seen:
            out += "\n"
        for tip in tips:
            out += f"\n{TAB}tip: {tip}"
    if usage is not None:
        out += "\n\n" + usage
    out += "\n\nFor more information, try '--help'.\n"
    return ClapError(out)


def _did_you_mean(value: str, candidates: list[str]) -> list[str]:
    """``suggestions::did_you_mean``: jaro > 0.7, least similar first."""
    scored: list[tuple[float, str]] = []
    for cand in candidates:
        confidence = jaro(value, cand)
        if confidence > 0.7:
            pos = 0
            while pos < len(scored) and not scored[pos][0] > confidence:
                pos += 1
            scored.insert(pos, (confidence, cand))
    return [c for _, c in scored]


def jaro(a: str, b: str) -> float:
    """``strsim::jaro`` 0.11 (over chars)."""
    a_len, b_len = len(a), len(b)
    if a_len == 0 and b_len == 0:
        return 1.0
    if a_len == 0 or b_len == 0:
        return 0.0
    search = max(0, max(a_len, b_len) // 2 - 1)
    b_flags = [False] * b_len
    a_flags = [False] * a_len
    matches = 0
    for i, ch in enumerate(a):
        lo = max(0, i - search)
        hi = min(b_len, i + search + 1)
        for j in range(lo, hi):
            if not b_flags[j] and b[j] == ch:
                a_flags[i] = b_flags[j] = True
                matches += 1
                break
    if matches == 0:
        return 0.0
    transpositions = 0
    j = 0
    for i in range(a_len):
        if a_flags[i]:
            while not b_flags[j]:
                j += 1
            if a[i] != b[j]:
                transpositions += 1
            j += 1
    t = transpositions // 2
    m = float(matches)
    return (m / a_len + m / b_len + (m - t) / m) / 3.0


def _quoted(value: str) -> str:
    """``util::Escape``: a value with whitespace is shown in double quotes."""
    if any(c.isspace() for c in value):
        return '"' + value.replace("\\", "\\\\").replace('"', '\\"') + '"'
    return value


def _invalid_value(cmd: Command, bad: str, good: tuple[str, ...], arg: Arg) -> ClapError:
    if bad == "":
        message = f"a value is required for '{arg}' but none was supplied"
    else:
        message = f"invalid value '{bad}' for '{arg}'"
    if good:
        message += f"\n{TAB}[possible values: " + ", ".join(_quoted(v) for v in good) + "]"
    suggestion = _did_you_mean(bad, list(good))
    suggested = f"{TAB}tip: a similar value exists: '{suggestion[-1]}'" if suggestion else None
    return _finish(message, suggested=suggested)


# ---------------------------------------------------------------------------- usage


def _render_args(cmd: Command, required: list[str], incls: list[str], force_optional: bool) -> str:
    """``Usage::write_args``: required options, then every positional."""
    unrolled = _unrolled(cmd, required)
    opts: list[str] = []
    positionals: dict[int, str] = {}
    for arg_id in unrolled + incls:
        arg = cmd.find(arg_id)
        text = arg.stylized(not force_optional)
        if arg.positional:
            positionals[arg.index] = text
        elif text not in opts:
            opts.append(text)
    for pos in cmd.positionals():
        if pos.index not in positionals:
            positionals[pos.index] = pos.stylized(False)
    out = ""
    if not force_optional:
        out += "".join(f"{o} " for o in opts)
    out += "".join(f"{positionals[i]} " for i in sorted(positionals))
    return out


def _unrolled(cmd: Command, required: list[str]) -> list[str]:
    """Each required arg preceded by what it requires (``unroll_arg_requires``)."""
    out: list[str] = []
    for arg_id in required:
        out.extend(_requires_of(cmd, arg_id))
        out.append(arg_id)
    return out


def _requires_of(cmd: Command, arg_id: str) -> list[str]:
    processed: list[str] = []
    stack = [arg_id]
    out: list[str] = []
    while stack:
        current = stack.pop()
        if current in processed:
            continue
        processed.append(current)
        for req in cmd.find(current).requires:
            if cmd.find(req).requires:
                stack.append(req)
            out.append(req)
    return out


def _needs_options_tag(cmd: Command) -> bool:
    return any(a.action != HELP and not a.required for a in cmd.non_positionals())


def _usage(cmd: Command, required: list[str] | None = None, used: list[str] | None = None) -> str:
    """``create_usage_with_title``: help usage when nothing was used, else smart usage."""
    required = cmd.required_graph() if required is None else required
    out = f"{cmd.path} "
    if not used:
        if _needs_options_tag(cmd):
            out += "[OPTIONS] "
        out += _render_args(cmd, required, [], False)
        if cmd.subcommands:
            out += "<COMMAND>"
    else:
        out += _render_args(cmd, required, used, False)
        if cmd.subcommands:
            out += "<COMMAND>"
    return "Usage: " + out.rstrip()


def _help_usage(help_cmd: Command) -> str:
    """The usage line of clap's built-in ``help`` subcommand."""
    return f"Usage: {help_cmd.path} [COMMAND]..."


# ---------------------------------------------------------------------------- help

_ENV: Mapping[str, str] = os.environ


def _spec_vals(arg: Arg) -> str:
    vals: list[str] = []
    if arg.env is not None:
        vals.append(f"[env: {arg.env}={_ENV.get(arg.env, '')}]")
    if arg.takes_value and arg.default is not None:
        vals.append(f"[default: {_quoted(arg.default)}]")
    if arg.aliases:
        plural = "" if len(arg.aliases) == 1 else "es"
        vals.append(f"[alias{plural}: " + ", ".join(f"--{a}" for a in arg.aliases) + "]")
    possible = arg.possible_values()
    if possible:
        vals.append("[possible values: " + ", ".join(_quoted(v) for v in possible) + "]")
    return " ".join(vals)


def _next_line(help_text: str, spec: str, longest: int) -> bool:
    h_w = len(help_text) + len(spec)
    taken = longest + TAB_WIDTH * 2
    return TERM_W >= taken and taken / TERM_W > 0.40 and h_w > TERM_W - taken


def _help_body(help_text: str, spec: str, next_line: bool) -> str:
    out = ""
    if next_line:
        out += "\n" + TAB + NEXT_LINE_INDENT
    text = help_text
    if spec:
        text = f"{text} {spec}" if text else spec
    return out + text


def _write_args(args: list[Arg], positional: bool) -> str:
    longest = 2
    for arg in args:
        width = len(str(arg))
        longest = max(longest, width + SHORT_SIZE if arg.long else width)
    ordered = sorted(args, key=lambda a: a.index) if positional else args
    next_line = any(_next_line(a.help, _spec_vals(a), longest) for a in ordered)
    lines: list[str] = []
    for arg in ordered:
        line = TAB
        if arg.short:
            line += f"-{arg.short}"
        elif arg.long:
            line += "    "
        if arg.long:
            line += (", " if arg.short else "") + f"--{arg.long}"
        suffix = arg.stylized()
        if arg.long:
            suffix = suffix[len(arg.long) + 2:]
        line += suffix
        if not next_line:
            if arg.positional:
                line += " " * (longest + TAB_WIDTH - len(str(arg)))
            else:
                line += " " * (longest + TAB_WIDTH - (len(str(arg)) + SHORT_SIZE))
        line += _help_body(arg.help, _spec_vals(arg), next_line)
        lines.append(line)
    return "\n".join(lines)


def _write_subcommands(cmd: Command) -> str:
    longest = max([2] + [len(s.name) for s in cmd.subcommands])
    next_line = any(_next_line(s.about, "", longest) for s in cmd.subcommands)
    lines = []
    for sub in cmd.subcommands:
        line = TAB + sub.name
        if not next_line:
            line += " " * (longest + TAB_WIDTH - len(sub.name))
        lines.append(line + _help_body(sub.about, "", next_line))
    return "\n".join(lines)


def help_text(cmd: Command) -> str:
    """The ``--help`` page (no arg has a long help, so ``-h`` prints the same)."""
    out = f"{cmd.about}\n" if cmd.about else ""
    out += f"\n{_usage(cmd)}\n\n"
    sections: list[str] = []
    if cmd.subcommands:
        sections.append("Commands:\n" + _write_subcommands(cmd))
    if cmd.positionals():
        sections.append("Arguments:\n" + _write_args(cmd.positionals(), True))
    if cmd.non_positionals():
        sections.append("Options:\n" + _write_args(cmd.non_positionals(), False))
    out += "\n\n".join(sections)
    first, sep, rest = out.partition("\n")
    if sep and not first.strip():
        out = rest
    return out.rstrip() + "\n"
