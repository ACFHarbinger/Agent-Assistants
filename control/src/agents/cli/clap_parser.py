"""Argument parser matching clap_builder 4.6.6 for src.agents.cli.clap."""

from __future__ import annotations

from dataclasses import dataclass

from src.agents.cli.clap import (
    APPEND,
    BOOL,
    HELP,
    SET,
    SET_TRUE,
    Arg,
    ClapError,
    Command,
    Matches,
    ValueError_,
    _BadChoice,
    _EmptyValue,
    _utf8,
    path,
)
from src.agents.cli.clap_help import (
    TAB,
    _did_you_mean,
    _finish,
    _help_usage,
    _invalid_value,
    _requires_of,
    _unrolled,
    _usage,
    get_env,
    help_text,
)


@dataclass
class _Pending:
    arg: Arg
    values: list[str]


class _Parser:
    def __init__(self, cmd: Command) -> None:
        self.cmd = cmd
        self.m = Matches()
        self.pending: _Pending | None = None

    # -- helpers -------------------------------------------------------------

    def _present(self, arg_id: str) -> bool:
        return arg_id in self.m.explicit

    def _push(self, arg: Arg, raws: list[str], explicit: bool) -> None:
        if arg.delimiter:
            split: list[str] = []
            for raw in raws:
                split.extend(raw.split(arg.delimiter) if arg.delimiter in raw else [raw])
            raws = split
        if explicit and arg.id not in self.m.explicit:
            self.m.explicit.append(arg.id)  # ``start_custom_arg`` runs before the values parse
        parsed: list[object] = []
        for raw in raws:
            if arg.parser is not path and arg.parser is not BOOL and not _utf8(raw):
                # Every value parser but ``PathBuf``'s and ``bool``'s takes ``&str`` first
                # (``Error::invalid_utf8``); ``bool`` compares the ``OsStr`` (``invalid_value``).
                raise _finish("invalid UTF-8 was detected in one or more arguments", usage=_usage(self.cmd))
            try:
                parsed.append(arg.parser(raw))
            except _EmptyValue:
                raise _invalid_value(self.cmd, "", (), arg) from None
            except _BadChoice:
                raise _invalid_value(self.cmd, raw, arg.possible_values(), arg) from None
            except ValueError_ as exc:
                raise _finish(f"invalid value '{raw}' for '{arg}': {exc}") from None
        if arg.action == APPEND or arg.multiple:
            current = self.m.values.get(arg.id)
            self.m.values[arg.id] = (current if isinstance(current, list) else []) + parsed
        else:
            self.m.values[arg.id] = parsed[-1] if parsed else None

    def _react(self, arg: Arg, raws: list[str]) -> None:
        self._resolve_pending()
        if arg.action == HELP:
            raise ClapError(help_text(self.cmd), to_stdout=True)
        if arg.takes_value and not raws:
            raise _invalid_value(self.cmd, "", arg.possible_values(), arg)
        if arg.action in (SET, SET_TRUE) and not arg.multiple and self._present(arg.id):
            raise _finish(f"the argument '{arg}' cannot be used multiple times", usage=_usage(self.cmd))
        if arg.action == SET_TRUE:
            raws = ["true"]
            self.m.values[arg.id] = True
            if arg.id not in self.m.explicit:
                self.m.explicit.append(arg.id)
            return
        self._push(arg, raws, explicit=True)

    def _resolve_pending(self) -> None:
        pending, self.pending = self.pending, None
        if pending is not None:
            self._react(pending.arg, pending.values)

    def _unknown(self, arg: str, suggested_trailing: bool) -> ClapError:
        tips = (f"to pass '{arg}' as a value, use '-- {arg}'",) if suggested_trailing else ()
        return _finish(f"unexpected argument '{arg}' found", usage=_usage(self.cmd), tips=tips)

    def _did_you_mean_error(self, long: str, remaining: list[str], trailing: bool) -> ClapError:
        longs = [a.long for a in self.cmd.args if a.long] + [x for a in self.cmd.args for x in a.aliases]
        candidates = _did_you_mean(long, longs)
        found: tuple[str, str | None] | None = (candidates[-1], None) if candidates else None
        if found is None:
            for sub in self.cmd.subcommands:
                sub_longs = [a.long for a in sub.args if a.long] + ["help"]
                cand = _did_you_mean(long, sub_longs)
                if cand and sub.name in remaining:
                    found = (cand[-1], sub.name)
                    break
        if found is not None and found[1] is None:
            known = self.cmd.find_long(found[0])
            if known is not None and known.id not in self.m.explicit:
                self.m.explicit.append(known.id)
        used = list(self.m.explicit)
        has_capture = any(a.trailing_var_arg for a in self.cmd.positionals())
        suggest_trailing = ((found is None or has_capture) and not trailing
                            and bool(self.cmd.positionals()))
        tips: list[str] = []
        if suggest_trailing:
            tips.append(f"to pass '--{long}' as a value, use '-- --{long}'")
        suggested = None
        if found is not None:
            if found[1] is None:
                suggested = f"{TAB}tip: a similar argument exists: '--{found[0]}'"
            else:
                tips.append(f"'{found[1]} --{found[0]}' exists")
        return _finish(f"unexpected argument '--{long}' found", usage=_usage(self.cmd, None, used),
                       tips=tuple(tips), suggested=suggested)

    # -- main loop -----------------------------------------------------------

    def parse(self, raws: list[str]) -> Matches:
        cmd = self.cmd
        state: tuple[str, Arg] | None = None  # ("opt" | "pos", arg)
        pos_counter = 1
        trailing = False
        sub: Command | None = None
        i = 0
        while i < len(raws):
            raw = raws[i]
            i += 1
            if not trailing:
                if state is None or state[0] not in ("opt", "pos"):
                    found = cmd.find_subcommand(raw)
                    if found is not None:
                        if found.is_help_subcommand:
                            raise self._help_subcommand(raws[i:])
                        sub = found
                        break
                hyphen_state = state is not None and state[1].allow_hyphen
                if raw == "--":
                    if not hyphen_state:
                        trailing = True
                        continue
                elif raw.startswith("--"):
                    if not hyphen_state:
                        name, eq, value = raw[2:].partition("=")
                        arg = cmd.find_long(name)
                        if arg is not None:
                            if arg.takes_value:
                                if eq:
                                    self._react(arg, [value])
                                    state = None
                                else:
                                    self._resolve_pending()
                                    self.pending = _Pending(arg, [])
                                    state = ("opt", arg)
                                continue
                            if eq:
                                self._resolve_pending()
                                used = [x for x in self.m.explicit if x not in cmd.required_graph()]
                                used.append(arg.id)
                                raise _finish(
                                    f"unexpected value '{value}' for '{arg}' found; no more were expected",
                                    usage=_usage(cmd, None, used))
                            self._react(arg, [])
                            state = None
                            continue
                        pos_arg = self._positional_at(pos_counter)
                        if not (pos_arg is not None and pos_arg.allow_hyphen):
                            try:
                                self._resolve_pending()
                            except ClapError:
                                pass
                            raise self._did_you_mean_error(name, raws[i:], trailing)
                elif raw.startswith("-") and len(raw) > 1:
                    # A hyphen-accepting positional takes the token only when some character is
                    # not a known short flag (`parse_short_arg`); `echo -h` still asks for help.
                    pos_arg = self._positional_at(pos_counter)
                    hyphen_pos = pos_arg is not None and pos_arg.allow_hyphen and any(
                        all(a.short != c for a in cmd.args) for c in raw[1:])
                    if not hyphen_state and not hyphen_pos:
                        flags = raw[1:]
                        handled = False
                        for n, c in enumerate(flags):
                            arg = next((a for a in cmd.args if a.short == c), None)
                            if arg is None:
                                try:
                                    self._resolve_pending()
                                except ClapError:
                                    pass
                                raise self._unknown(f"-{c}", not trailing and bool(cmd.positionals()))
                            if not arg.takes_value:
                                self._react(arg, [])
                                handled = True
                                continue
                            rest = flags[n + 1:]
                            if rest:
                                self._react(arg, [rest.removeprefix("=")])
                                state = None
                            else:
                                self._resolve_pending()
                                self.pending = _Pending(arg, [])
                                state = ("opt", arg)
                            handled = True
                            break
                        if handled:
                            if state is None or state[0] != "opt" or state[1].takes_value is False:
                                pass
                            continue
                if state is not None and state[0] == "opt":
                    assert self.pending is not None
                    self.pending.values.append(raw)
                    state = None  # every option takes exactly one value
                    continue
            arg = self._positional_at(pos_counter)
            if arg is None:
                try:
                    self._resolve_pending()
                except ClapError:
                    pass
                raise self._match_arg_error(raw, trailing)
            if arg.trailing_var_arg:
                trailing = True
            if self.pending is None or self.pending.arg is not arg or not arg.multiple:
                self._resolve_pending()
            if self.pending is None:
                self.pending = _Pending(arg, [])
            self.pending.values.append(raw)
            if not arg.multiple:
                pos_counter += 1
                state = None
            else:
                state = ("pos", arg)
        if sub is not None:
            self.m.subcommand = (sub.name, _Parser(sub).parse(raws[i:]))
        self._resolve_pending()
        self._add_env_and_defaults()
        self._validate()
        return self.m

    def _positional_at(self, index: int) -> Arg | None:
        return next((a for a in self.cmd.positionals() if a.index == index), None)

    def _help_subcommand(self, names: list[str]) -> ClapError:
        """``Parser::parse_help_subcommand``: walk the names, then print the last one's help.

        ``help`` is itself a subcommand on the walk (``ca help help``); it has no subcommands and
        no ``--help`` flag, so a name after it is refused with its usage and no try-help line.
        """
        target = self.cmd
        for name in names:
            found = None if target.is_help_subcommand else target.find_subcommand(name)
            if found is None:
                if target.is_help_subcommand:
                    return ClapError(f"error: unrecognized subcommand '{name}'\n\n{_help_usage(target)}\n")
                return _finish(f"unrecognized subcommand '{name}'", usage=_usage(target))
            target = found
        if target.is_help_subcommand:
            return ClapError(f"{target.about}\n\n{_help_usage(target)}\n\nArguments:\n"
                             f"  [COMMAND]...  Print help for the subcommand(s)\n", to_stdout=True)
        return ClapError(help_text(target), to_stdout=True)

    def _match_arg_error(self, raw: str, trailing: bool) -> ClapError:
        cmd = self.cmd
        if trailing and cmd.find_subcommand(raw) is not None:
            # ``Error::unnecessary_double_dash``: a subcommand name after ``--``.
            return _finish(f"unexpected argument '{raw}' found", usage=_usage(cmd),
                           suggested=f"{TAB}tip: subcommand '{raw}' exists; to use it, remove the '--' before it")
        is_flag = raw.startswith("-") and raw != "-"
        suggested_trailing = not trailing and bool(cmd.positionals()) and is_flag
        if cmd.subcommands:
            names = [s.name for s in cmd.subcommands]
            candidates = _did_you_mean(raw, names)
            if candidates:
                tips = (f"to pass '{raw}' as a value, use '{cmd.path} -- {raw}'",) if suggested_trailing else ()
                if len(candidates) == 1:
                    sugg = f"{TAB}tip: a similar subcommand exists: '{candidates[0]}'"
                else:
                    sugg = f"{TAB}tip: some similar subcommands exist: " + ", ".join(f"'{c}'" for c in candidates)
                return _finish(f"unrecognized subcommand '{raw}'", usage=_usage(cmd), tips=tips,
                               suggested=sugg)
            if not cmd.positionals():
                return _finish(f"unrecognized subcommand '{raw}'", usage=_usage(cmd))
        return self._unknown(raw, suggested_trailing)

    def _add_env_and_defaults(self) -> None:
        for arg in self.cmd.args:
            if arg.id in self.m.values or arg.env is None:
                continue
            value = get_env().get(arg.env)
            if value is not None:
                self._push(arg, [value], explicit=True)
        for arg in self.cmd.args:
            if arg.id in self.m.values:
                continue
            if arg.default is not None:
                if arg.action == SET_TRUE:
                    self.m.values[arg.id] = arg.default == "true"
                else:
                    self._push(arg, [arg.default], explicit=False)
            elif arg.action == SET_TRUE:
                self.m.values[arg.id] = False

    def _validate(self) -> None:
        cmd = self.cmd
        if self.m.subcommand is None and cmd.subcommands:
            if not self.m.explicit:
                # Derive sets ``arg_required_else_help`` with a required subcommand: nothing given
                # (an env value counts as given) prints the short help to stderr, exit 2.
                raise ClapError(help_text(cmd))
            names = ", ".join(s.name for s in cmd.subcommands)
            raise _finish(f"'{cmd.path}' requires a subcommand but one was not provided"
                          f"\n{TAB}[subcommands: {names}]", usage=_usage(cmd))
        if self.m.subcommand is not None:
            return  # derive sets subcommand_negates_reqs? no: but ca has no required root args
        required = list(cmd.required_graph())
        for arg_id in self.m.explicit:
            for req in _requires_of(cmd, arg_id):
                if req not in required:
                    required.append(req)
        missing: list[str] = []
        highest = 0
        for arg_id in required:
            if not self._present(arg_id):
                missing.append(arg_id)
                highest = max(highest, cmd.find(arg_id).index or 0)
        for pos in cmd.positionals():
            if not self._present(pos.id) and (pos.index or 0) < highest and pos.id not in missing:
                missing.append(pos.id)
        if not missing:
            return
        # get_required_usage_from(missing, matcher, incl_last=true)
        opts: list[str] = []
        positionals: dict[int, str] = {}
        for arg_id in _unrolled(cmd, required) + missing:
            if self._present(arg_id):
                continue
            arg = cmd.find(arg_id)
            text = arg.stylized(True)
            if arg.positional:
                positionals[arg.index] = text
            elif text not in opts:
                opts.append(text)
        listed = opts + [positionals[k] for k in sorted(positionals)]
        used = list(self.m.explicit) + missing
        message = "the following required arguments were not provided:" + "".join(
            f"\n{TAB}{v}" for v in listed)
        raise _finish(message, usage=_usage(cmd, required, used))
