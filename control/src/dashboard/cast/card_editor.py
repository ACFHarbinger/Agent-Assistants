"""Read, list, diff, validate, and format-preserving save for character cards.

All top-level imports are stdlib only so the server can import ``service`` even when
PyYAML or jsonschema is absent; those libraries are imported lazily where used.
"""
from __future__ import annotations

import difflib
import hashlib
import json
import os
import re
import shutil
import tempfile
from collections import Counter
from pathlib import Path
from typing import Any

from . import validate_cards

CARDS_REL = "docs/design/characters"
SCHEMA_NAME = "_card.schema.json"
CARD_FOLDERS = ("playable", "elites", "bosses", "figures", "annex_staff")
_ALLOWED_FOLDERS = frozenset(CARD_FOLDERS)

_PLAIN_KEY_RE = re.compile(r"^([A-Za-z0-9_./@-]+)\s*:(.*)$")
_DQUOTE_KEY_RE = re.compile(r'^("(?:[^"\\]|\\.)*")\s*:(.*)$')
_SQUOTE_KEY_RE = re.compile(r"^('(?:[^']|'')*')\s*:(.*)$")
_SIMPLE_SCALAR_RE = re.compile(r"^[A-Za-z][A-Za-z0-9_./-]*$")


class CardBadRequest(ValueError):
    """Invalid request parameters or card path."""


class CardNotFound(CardBadRequest):
    """Valid card path that does not exist on disk."""


class CardConflict(Exception):
    """Expected SHA-256 did not match the file on disk."""

    def __init__(self, message: str, current_sha256: str):
        super().__init__(message)
        self.current_sha256 = current_sha256


class CardInvalid(Exception):
    """Proposed card failed schema or cross-file validation."""

    def __init__(self, problems: list[str]):
        super().__init__(f"{len(problems)} problem(s) in the cards")
        self.problems = list(problems)


def _sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _deep_equal(a: Any, b: Any) -> bool:
    """Strict deep equality that distinguishes bool from int and int from float."""
    if type(a) is not type(b):
        return False
    if isinstance(a, dict):
        if len(a) != len(b):
            return False
        return all(k in b and _deep_equal(v, b[k]) for k, v in a.items())
    if isinstance(a, list):
        if len(a) != len(b):
            return False
        return all(_deep_equal(x, y) for x, y in zip(a, b))
    return a == b


def _load_schema(repo: Path) -> dict[str, Any]:
    schema_path = repo / CARDS_REL / SCHEMA_NAME
    if not schema_path.is_file():
        raise CardBadRequest(f"card schema not found: {CARDS_REL}/{SCHEMA_NAME}")
    return json.loads(schema_path.read_text(encoding="utf-8"))


def resolve_card_path(repo: Path, rel_path: Any) -> tuple[str, Path]:
    """Validate and resolve a relative card path under the allowed character folders."""
    if not isinstance(rel_path, str) or not rel_path.strip():
        raise CardBadRequest("path must be a non-empty string")
    if "\\" in rel_path or "\x00" in rel_path or rel_path.startswith("/"):
        raise CardBadRequest(f"invalid card path: {rel_path!r}")
    parts = rel_path.split("/")
    if len(parts) != 5 or parts[:3] != ["docs", "design", "characters"]:
        raise CardBadRequest(
            f"card path must be under {CARDS_REL}/<folder>/<name>.md: {rel_path!r}"
        )
    folder, filename = parts[3], parts[4]
    if folder not in _ALLOWED_FOLDERS:
        raise CardBadRequest(
            f"folder {folder!r} is not one of: {', '.join(CARD_FOLDERS)}"
        )
    if (
        not filename
        or filename in (".", "..")
        or filename.startswith("_")
        or not filename.endswith(".md")
    ):
        raise CardBadRequest(f"invalid card filename: {filename!r}")
    if any(p in ("", ".", "..") for p in parts):
        raise CardBadRequest(f"path traversal is not allowed: {rel_path!r}")

    folder_root = (repo / CARDS_REL / folder).resolve()
    target = (repo / rel_path).resolve()
    if not target.is_relative_to(folder_root) or target.parent != folder_root:
        raise CardBadRequest(f"card path escapes {CARDS_REL}/{folder}: {rel_path!r}")
    if not target.is_file():
        raise CardNotFound(f"card not found: {rel_path}")
    canonical = f"{CARDS_REL}/{folder}/{filename}"
    return canonical, target


def split_front_matter(text: str) -> tuple[str, list[str], str, str]:
    """Split markdown card text into (opening_delim, fm_lines, closing_and_body, newline)."""
    lines = text.splitlines(keepends=True)
    if not lines or lines[0].rstrip("\r\n") != "---":
        raise CardBadRequest("card is missing opening YAML front-matter delimiter")
    newline = "\r\n" if lines[0].endswith("\r\n") else "\n"
    for idx in range(1, len(lines)):
        if lines[idx].rstrip("\r\n") == "---":
            return lines[0], lines[1:idx], "".join(lines[idx:]), newline
    raise CardBadRequest("card is missing closing YAML front-matter delimiter")


def parse_front_matter(raw_bytes: bytes) -> dict[str, Any]:
    """Parse YAML front matter from raw UTF-8 card bytes into a JSON-plain dict."""
    import yaml

    try:
        text = raw_bytes.decode("utf-8")
    except UnicodeDecodeError as err:
        raise CardBadRequest(f"card is not valid UTF-8: {err}") from None
    _, fm_lines, _, _ = split_front_matter(text)
    try:
        loaded = yaml.safe_load("".join(fm_lines))
    except yaml.YAMLError as err:
        raise CardBadRequest(f"invalid YAML front matter: {err}") from None
    if loaded is None:
        return {}
    if not isinstance(loaded, dict):
        raise CardBadRequest("YAML front matter must be a mapping")
    try:
        return validate_cards.plain(loaded)
    except ValueError as err:
        raise CardBadRequest(f"front matter is not JSON-compatible: {err}") from None


# --- Format-preserving YAML front-matter patcher --------------------------------------------


def _leading_spaces(line: str) -> int:
    return len(line) - len(line.lstrip(" "))


def _is_blank_or_comment(line: str) -> bool:
    stripped = line.strip()
    return not stripped or stripped.startswith("#")


def _split_inline_comment(rest: str) -> tuple[str, str]:
    """Split a single-line YAML value remainder into (value_part, trailing_comment_with_ws)."""
    in_single = False
    in_double = False
    escape = False
    for idx, ch in enumerate(rest):
        if escape:
            escape = False
            continue
        if in_double:
            if ch == "\\":
                escape = True
            elif ch == '"':
                in_double = False
            continue
        if in_single:
            if ch == "'":
                in_single = False
            continue
        if ch == '"':
            in_double = True
        elif ch == "'":
            in_single = True
        elif ch == "#" and (idx == 0 or rest[idx - 1] in (" ", "\t")):
            ws_start = idx
            while ws_start > 0 and rest[ws_start - 1] in (" ", "\t"):
                ws_start -= 1
            return rest[:ws_start], rest[ws_start:]
    return rest, ""


def _parse_key_line(line: str, indent: int) -> tuple[str, str, str] | None:
    """If ``line`` is a mapping key at ``indent``, return (decoded_key, raw_key_text, rest_no_nl)."""
    if _is_blank_or_comment(line):
        return None
    if _leading_spaces(line) != indent:
        return None
    body = line[indent:].rstrip("\r\n")
    if body.startswith("- ") or body == "-":
        return None

    for pattern, is_quoted in (
        (_DQUOTE_KEY_RE, True),
        (_SQUOTE_KEY_RE, True),
        (_PLAIN_KEY_RE, False),
    ):
        match = pattern.match(body)
        if not match:
            continue
        raw_key, rest = match.group(1), match.group(2)
        if rest and rest[0] not in (" ", "\t"):
            continue
        if is_quoted:
            import yaml

            decoded = yaml.safe_load(raw_key)
        else:
            decoded = raw_key
        if isinstance(decoded, str):
            return decoded, raw_key, rest
        return str(decoded), raw_key, rest
    return None


def _can_be_plain_scalar(value: str) -> bool:
    import yaml

    if not _SIMPLE_SCALAR_RE.fullmatch(value):
        return False
    loaded = yaml.safe_load(value)
    return type(loaded) is str and loaded == value


def _format_scalar(value: Any, *, prefer_double_quote: bool = False) -> str:
    if value is None:
        return "null"
    if isinstance(value, bool):
        return "true" if value else "false"
    if isinstance(value, (int, float)):
        return str(value)
    if isinstance(value, str):
        if "\n" not in value and not prefer_double_quote and _can_be_plain_scalar(value):
            return value
        return json.dumps(value, ensure_ascii=False)
    return json.dumps(value, ensure_ascii=False)


def _is_simple_scalar(value: Any) -> bool:
    if value is None or isinstance(value, (bool, int, float)):
        return True
    return isinstance(value, str) and "\n" not in value


def _format_key_name(key: str) -> str:
    if _can_be_plain_scalar(key):
        return key
    return json.dumps(key, ensure_ascii=False)


def _dump_yaml_block(value: Any, indent: int, newline: str) -> list[str]:
    import yaml

    dumped = yaml.safe_dump(
        value,
        sort_keys=False,
        allow_unicode=True,
        default_flow_style=False,
        width=10_000,
    )
    prefix = " " * indent
    return [f"{prefix}{line}{newline}" for line in dumped.splitlines()]


def _format_entry(
    raw_key: str,
    value: Any,
    indent: int,
    newline: str,
    old_entry_lines: list[str] | None = None,
    old_value: Any = None,
) -> list[str]:
    prefix = " " * indent
    inline_comment = ""
    if old_entry_lines:
        parsed = _parse_key_line(old_entry_lines[0], indent)
        if parsed:
            _, inline_comment = _split_inline_comment(parsed[2])

    if _is_simple_scalar(value):
        rendered = _format_scalar(value)
        return [f"{prefix}{raw_key}: {rendered}{inline_comment}{newline}"]

    if isinstance(value, list):
        if not value:
            return [f"{prefix}{raw_key}: []{inline_comment}{newline}"]
        if all(_is_simple_scalar(item) for item in value):
            rendered_items = [_format_scalar(item) for item in value]
            flow = f"[{', '.join(rendered_items)}]"
            if old_entry_lines is None and len(flow) <= 80:
                return [f"{prefix}{raw_key}: {flow}{inline_comment}{newline}"]
            out = [f"{prefix}{raw_key}:{inline_comment}{newline}"]
            item_prefix = " " * (indent + 2)
            for rendered in rendered_items:
                out.append(f"{item_prefix}- {rendered}{newline}")
            return out
        out = [f"{prefix}{raw_key}:{inline_comment}{newline}"]
        out.extend(_dump_yaml_block(value, indent + 2, newline))
        return out

    if isinstance(value, dict):
        if not value:
            return [f"{prefix}{raw_key}: {{}}{inline_comment}{newline}"]
        if isinstance(old_value, dict):
            ordered_keys = [k for k in old_value if k in value] + [
                k for k in value if k not in old_value
            ]
        else:
            ordered_keys = list(value)
        out = [f"{prefix}{raw_key}:{inline_comment}{newline}"]
        for k in ordered_keys:
            out.extend(_format_entry(_format_key_name(k), value[k], indent + 2, newline))
        return out

    # Multiline string or other fallback
    out = [f"{prefix}{raw_key}:{inline_comment}{newline}"]
    out.extend(_dump_yaml_block(value, indent + 2, newline))
    return out


def _is_block_mapping_entry(entry_lines: list[str], indent: int) -> int | None:
    """If ``entry_lines`` holds a block mapping value, return its child indent, else None."""
    if len(entry_lines) < 2:
        return None
    parsed = _parse_key_line(entry_lines[0], indent)
    if not parsed:
        return None
    val_part, _ = _split_inline_comment(parsed[2])
    if val_part.strip() != "":
        return None
    for line in entry_lines[1:]:
        if _is_blank_or_comment(line):
            continue
        child_indent = _leading_spaces(line)
        if child_indent <= indent:
            return None
        if _parse_key_line(line, child_indent) is not None:
            return child_indent
        return None
    return None


# --- Values patched inside their own source text ---------------------------------------------


def _canon(value: Any) -> str:
    """A list item's identity for matching: equal text means equal value and type."""
    return json.dumps(value, sort_keys=True)


def _render_inline(value: Any, like: Any = None) -> str:
    """``value`` as a one-line YAML node, quoted as the node ``like`` was."""
    import yaml

    if isinstance(value, list):
        first = like.value[0] if isinstance(like, yaml.SequenceNode) and like.value else None
        return "[" + ", ".join(_render_inline(item, first) for item in value) + "]"
    if isinstance(value, dict):
        pairs = (f"{_format_key_name(k)}: {_render_inline(v)}" for k, v in value.items())
        return "{" + ", ".join(pairs) + "}"
    style = like.style if isinstance(like, yaml.ScalarNode) else None
    if style == "'" and isinstance(value, str) and value.isprintable():
        return "'" + value.replace("'", "''") + "'"
    return _format_scalar(value, prefer_double_quote=style == '"')


def _splice(text: str, node: Any, old: Any, new: Any) -> str | None:
    """The new source of ``node`` (holding ``old``) so that it holds ``new``, or None.

    Only for scalars and flow collections. What did not change keeps its own characters:
    quoting, spacing and key order.
    """
    import yaml

    start, end = node.start_mark.index, node.end_mark.index
    source = text[start:end]
    if _deep_equal(old, new):
        return source
    if isinstance(node, yaml.ScalarNode):
        if not source or node.style in ("|", ">") or isinstance(new, (list, dict)):
            return None
        return _render_inline(new, node)
    if not node.flow_style:
        return None

    edits: list[tuple[Any, str | None]] = []
    if isinstance(node, yaml.SequenceNode) and isinstance(new, list) and isinstance(old, list):
        if len(new) == len(old):
            edits = [(n, _splice(text, n, o, v)) for n, o, v in zip(node.value, old, new)]
        else:
            kept = {
                _canon(o): text[n.start_mark.index : n.end_mark.index]
                for n, o in zip(node.value, old)
            }
            like = node.value[-1] if node.value else None
            parts = [kept.get(_canon(v)) or _render_inline(v, like) for v in new]
            return "[" + ", ".join(parts) + "]"
    elif isinstance(node, yaml.MappingNode) and isinstance(new, dict) and isinstance(old, dict):
        pairs = {str(key.value): (key, value) for key, value in node.value}
        if set(pairs) != set(old):
            return None
        if set(new) == set(old):
            edits = [(n, _splice(text, n, old[k], new[k])) for k, (_, n) in pairs.items()]
        else:
            parts = []
            for k, (key, value) in pairs.items():
                if k not in new:
                    continue
                spliced = _splice(text, value, old[k], new[k])
                if spliced is None:
                    return None
                parts.append(text[key.start_mark.index : value.start_mark.index] + spliced)
            parts.extend(
                f"{_format_key_name(k)}: {_render_inline(v)}"
                for k, v in new.items()
                if k not in pairs
            )
            return "{" + ", ".join(parts) + "}"
    else:
        return None

    out, at = [], start
    for child, replacement in edits:
        if replacement is None:
            return None
        out.append(text[at : child.start_mark.index])
        out.append(replacement)
        at = child.end_mark.index
    out.append(text[at:end])
    return "".join(out)


def _compose(text: str) -> Any:
    import yaml

    try:
        return yaml.compose(text, Loader=yaml.SafeLoader)
    except yaml.YAMLError:
        return None


def _patch_sequence_item(
    lines: list[str], old: Any, new: Any, dash: int, newline: str
) -> list[str] | None:
    """Patch one ``- item`` of a block sequence whose dash is in column ``dash``."""
    first = lines[0]
    column = len(first) - len(first[dash + 1 :].lstrip(" "))
    if column == dash + 1 or first[column:].strip() in ("", "-"):
        return None
    blanked = [first[:dash] + " " * (column - dash) + first[column:], *lines[1:]]

    if (
        isinstance(old, dict)
        and isinstance(new, dict)
        and _parse_key_line(blanked[0], column) is not None
    ):
        head = _parse_key_line(blanked[0], column)
        if head[0] not in new:  # the dash would have to move to another line
            return None
        patched = _patch_mapping_lines(blanked, old, new, column, newline)
    else:
        text = "".join(blanked)
        node = _compose(text)
        replacement = None if node is None else _splice(text, node, old, new)
        if replacement is None:
            return None
        text = text[: node.start_mark.index] + replacement + text[node.end_mark.index :]
        patched = text.splitlines(keepends=True)

    patched[0] = first[:column] + patched[0][column:]
    return patched


def _new_sequence_item(
    like_lines: list[str], like: Any, value: Any, dash: int, newline: str
) -> list[str]:
    """A block sequence item for ``value``, written the way the item ``like`` is."""
    prefix = " " * dash
    first = like_lines[0]
    body = first[dash + 1 :].strip()
    node = _compose(body)
    if node is not None and getattr(node, "flow_style", None) is not False:
        spliced = _splice(body, node, like, value)  # a comment after the node is left behind
        return [f"{prefix}- {spliced or _render_inline(value, node)}{newline}"]
    if isinstance(value, dict) and value:
        order = [k for k in like if k in value] if isinstance(like, dict) else []
        order += [k for k in value if k not in order]
        lines: list[str] = []
        for k in order:
            lines.extend(_format_entry(_format_key_name(k), value[k], dash + 2, newline))
        lines[0] = f"{prefix}- {lines[0][dash + 2:]}"
        return lines
    return _dump_yaml_block([value], dash, newline)


def _patch_sequence_lines(
    lines: list[str], old: list[Any], new: list[Any], newline: str
) -> list[str] | None:
    """Patch a block sequence item by item; None when it cannot be done in place.

    Items that did not change keep their lines, and comments between items stay where they are.
    """
    content = [line for line in lines if not _is_blank_or_comment(line)]
    if not content:
        return None
    dash = _leading_spaces(content[0])
    starts = [
        i
        for i, line in enumerate(lines)
        if _leading_spaces(line) == dash and line[dash:].rstrip("\r\n").split(" ")[0] == "-"
    ]
    if len(starts) != len(old):
        return None

    items: list[list[str]] = []
    trivia: list[list[str]] = []
    for start, stop in zip(starts, [*starts[1:], len(lines)]):
        end = stop
        while end > start + 1 and _is_blank_or_comment(lines[end - 1]):
            end -= 1
        items.append(lines[start:end])
        trivia.append(lines[end:stop])

    old_keys = [_canon(v) for v in old]
    new_keys = [_canon(v) for v in new]
    unchanged = dict(zip(old_keys, items))  # an item that only moved keeps its lines
    out = lines[: starts[0]]
    matcher = difflib.SequenceMatcher(a=old_keys, b=new_keys, autojunk=False)
    for tag, i1, i2, j1, j2 in matcher.get_opcodes():
        for step in range(max(i2 - i1, j2 - j1)):
            i, j = i1 + step, j1 + step
            if tag == "equal":
                out.extend(items[i])
            elif j < j2:
                patched = unchanged.get(new_keys[j])
                if patched is None and i < i2:
                    patched = _patch_sequence_item(items[i], old[i], new[j], dash, newline)
                    if patched is None:
                        return None
                if patched is None:
                    like = min(i1, len(items) - 1)
                    patched = _new_sequence_item(items[like], old[like], new[j], dash, newline)
                out.extend(patched)
            if i < i2:
                out.extend(trivia[i])
    return out


def _patch_entry_value(
    entry_lines: list[str], old: Any, new: Any, newline: str
) -> list[str] | None:
    """Change the value of one ``key: value`` entry inside its own source, or return None."""
    import yaml

    text = "".join(entry_lines)
    root = _compose(text)
    if not isinstance(root, yaml.MappingNode) or len(root.value) != 1:
        return None
    value = root.value[0][1]
    if isinstance(value, yaml.SequenceNode) and not value.flow_style:
        if not (isinstance(old, list) and isinstance(new, list) and new):
            return None
        body = _patch_sequence_lines(entry_lines[1:], old, new, newline)
        return None if body is None else [entry_lines[0], *body]
    replacement = _splice(text, value, old, new)
    if replacement is None:
        return None
    text = text[: value.start_mark.index] + replacement + text[value.end_mark.index :]
    return text.splitlines(keepends=True)


# --- What a patch may touch -------------------------------------------------------------------
# Worked out from the parsed nodes, not from the patcher's own reading of the lines.


def _last_line(node: Any) -> int:
    """The last line a node is written on (a block collection's end mark runs past it)."""
    import yaml

    if isinstance(node, yaml.CollectionNode) and not node.flow_style and node.value:
        last = node.value[-1]
        return _last_line(last[1] if isinstance(node, yaml.MappingNode) else last)
    end = node.end_mark
    if end.column == 0 and end.line > node.start_mark.line:
        return end.line - 1
    return end.line


def _last_value_line(key: Any, value: Any) -> int:
    empty = value.start_mark.index == value.end_mark.index  # its mark is the next token's
    return key.start_mark.line if empty else max(key.start_mark.line, _last_line(value))


def _mark_lines(
    node: Any, old: Any, new: Any, first: int, last: int, changed: set[int], removed: set[int]
) -> None:
    """Add the lines that may differ, or go, when ``node`` changes from ``old`` to ``new``.

    ``first`` and ``last`` are the lines of the entry or item that holds the node.
    """
    import yaml

    if _deep_equal(old, new):
        return
    block = isinstance(node, yaml.CollectionNode) and not node.flow_style
    if block and isinstance(node, yaml.MappingNode) and isinstance(new, dict) and new:
        for key, value in node.value:
            name, end = str(key.value), _last_value_line(key, value)
            if name not in new:
                removed.update(range(key.start_mark.line, end + 1))
            elif name in old:
                _mark_lines(value, old[name], new[name], key.start_mark.line, end, changed, removed)
    elif block and isinstance(node, yaml.SequenceNode) and isinstance(new, list) and new:
        matcher = difflib.SequenceMatcher(
            a=[_canon(v) for v in old], b=[_canon(v) for v in new], autojunk=False
        )
        for tag, i1, i2, j1, j2 in matcher.get_opcodes():
            if tag == "equal":
                continue
            for i in range(i1, i2):
                item = node.value[i]
                start, end, j = item.start_mark.line, _last_line(item), j1 + i - i1
                if j < j2:
                    _mark_lines(item, old[i], new[j], start, end, changed, removed)
                else:
                    removed.update(range(start, end + 1))
    else:
        emptied = isinstance(node, yaml.CollectionNode) and new in (None, [], {})
        (removed if emptied else changed).update(range(first, last + 1))


def _comments(text: str, skip: set[int] | frozenset[int] = frozenset()) -> Counter[str]:
    """The YAML comments of ``text``, but for those on the lines in ``skip``."""
    import yaml

    scalars: list[tuple[int, int]] = []
    stack = [_compose(text)]
    while stack:
        node = stack.pop()
        if isinstance(node, yaml.ScalarNode):
            scalars.append((node.start_mark.index, node.end_mark.index))
        elif isinstance(node, yaml.MappingNode):
            stack.extend(part for pair in node.value for part in pair)
        elif isinstance(node, yaml.SequenceNode):
            stack.extend(node.value)
    found: Counter[str] = Counter()
    offset = 0
    for number, line in enumerate(text.splitlines(keepends=True)):
        for column, char in enumerate(line):
            at = offset + column
            if (
                char == "#"
                and (column == 0 or line[column - 1] in " \t")
                and not any(a <= at < b for a, b in scalars)
            ):
                if number not in skip:
                    found[line[column:].rstrip()] += 1
                break
        offset += len(line)
    return found


def _reflow_problem(old_fm: str, new_fm: str, old: dict, new: dict) -> str | None:
    """Why ``new_fm`` touches more of ``old_fm`` than the changed values, or None."""
    root = _compose(old_fm)
    changed: set[int] = set()
    removed: set[int] = set()
    if root is not None:
        _mark_lines(root, old, new, 0, _last_line(root), changed, removed)
    rest = iter(new_fm.splitlines(keepends=True))
    for number, line in enumerate(old_fm.splitlines(keepends=True)):
        # ``in`` consumes the iterator: the untouched lines must all be there, in order.
        if number not in changed and number not in removed and line not in rest:
            return f"line {number + 2} of the card would change although its value did not"
    if _comments(old_fm, removed) - _comments(new_fm):
        return "a comment on a changed line would be lost"
    return None


# --- Block mappings ---------------------------------------------------------------------------


def _patch_mapping_lines(
    lines: list[str],
    old_map: dict[str, Any],
    new_map: dict[str, Any],
    indent: int,
    newline: str,
) -> list[str]:
    """Patch a block mapping's lines in-place, preserving untouched keys, order, and comments."""
    # Partition lines into leading trivia + (key_info, entry_lines, trailing_trivia) segments.
    key_starts: list[tuple[int, str, str]] = []
    for idx, line in enumerate(lines):
        parsed = _parse_key_line(line, indent)
        if parsed is not None:
            key_starts.append((idx, parsed[0], parsed[1]))

    if not key_starts:
        out: list[str] = list(lines)
        for k, v in new_map.items():
            out.extend(_format_entry(_format_key_name(k), v, indent, newline))
        return out

    leading_trivia = lines[: key_starts[0][0]]
    segments: list[tuple[str, str, list[str], list[str]]] = []
    for pos, (start, key, raw_key) in enumerate(key_starts):
        raw_end = key_starts[pos + 1][0] if pos + 1 < len(key_starts) else len(lines)
        content_end = raw_end
        while content_end > start + 1:
            candidate = lines[content_end - 1]
            if _is_blank_or_comment(candidate) and (
                not candidate.strip() or _leading_spaces(candidate) <= indent
            ):
                content_end -= 1
            else:
                break
        segments.append((key, raw_key, lines[start:content_end], lines[content_end:raw_end]))

    out = list(leading_trivia)
    seen_keys: set[str] = set()
    trailing_tail: list[str] = []

    for idx, (key, raw_key, entry_lines, trivia) in enumerate(segments):
        is_last = idx == len(segments) - 1
        if is_last:
            trailing_tail = trivia
            seg_trivia: list[str] = []
        else:
            seg_trivia = trivia

        if key not in new_map:
            # Key deleted: keep inter-key comments/trivia that belong to following keys.
            out.extend(seg_trivia)
            continue

        seen_keys.add(key)
        old_val = old_map.get(key)
        new_val = new_map[key]

        if key in old_map and _deep_equal(old_val, new_val):
            out.extend(entry_lines)
            out.extend(seg_trivia)
            continue

        if isinstance(old_val, dict) and isinstance(new_val, dict) and new_val:
            child_indent = _is_block_mapping_entry(entry_lines, indent)
            if child_indent is not None:
                patched_children = _patch_mapping_lines(
                    entry_lines[1:], old_val, new_val, child_indent, newline
                )
                out.append(entry_lines[0])
                out.extend(patched_children)
                out.extend(seg_trivia)
                continue

        patched = _patch_entry_value(entry_lines, old_val, new_val, newline)
        if patched is None:
            patched = _format_entry(
                raw_key, new_val, indent, newline, old_entry_lines=entry_lines, old_value=old_val
            )
        out.extend(patched)
        out.extend(seg_trivia)

    # Append brand-new keys at the end of this mapping block, before trailing trivia.
    for k, v in new_map.items():
        if k not in seen_keys:
            out.extend(_format_entry(_format_key_name(k), v, indent, newline))

    out.extend(trailing_tail)
    return out


def patch_card_bytes(original_bytes: bytes, new_front_matter: dict[str, Any]) -> bytes:
    """Return updated card bytes with format-preserving YAML front-matter edits.

    Guarantees byte-for-byte identity with ``original_bytes`` when no values changed, and
    raises CardInvalid when an edit cannot be written without touching other lines.
    """
    import yaml

    if not isinstance(new_front_matter, dict):
        raise CardBadRequest("front_matter must be an object")

    try:
        plain_new = validate_cards.plain(new_front_matter)
    except ValueError as err:
        raise CardBadRequest(f"front_matter is not valid: {err}") from None

    old_plain = parse_front_matter(original_bytes)
    if _deep_equal(old_plain, plain_new):
        return original_bytes

    text = original_bytes.decode("utf-8")
    opening, fm_lines, closing_and_body, newline = split_front_matter(text)
    patched_lines = _patch_mapping_lines(fm_lines, old_plain, plain_new, 0, newline)
    patched_fm = "".join(patched_lines)

    # The patch must re-parse as plain_new and leave every other line alone, else nothing is
    # written: rewriting the whole front matter would lose its layout and comments.
    try:
        reparsed = yaml.safe_load(patched_fm)
        reparsed_plain = validate_cards.plain({} if reparsed is None else reparsed)
        verified = isinstance(reparsed_plain, dict) and _deep_equal(reparsed_plain, plain_new)
    except Exception:  # noqa: BLE001 - a patch that cannot be parsed is not verified
        verified = False
    if verified:
        problem = _reflow_problem("".join(fm_lines), patched_fm, old_plain, plain_new)
    else:
        problem = "this edit cannot be written into the existing layout"
    if problem:
        raise CardInvalid([f"(card): {problem}; edit the file by hand"])

    return (opening + patched_fm + closing_and_body).encode("utf-8")


# --- Validation & API operations ------------------------------------------------------------


def _validate_proposed(
    repo: Path, canonical_rel: str, proposed_bytes: bytes, front_matter: dict[str, Any]
) -> list[str]:
    """Validate ``proposed_bytes`` alongside the rest of the cast in an isolated temp dir.

    ``front_matter`` is the mapping those bytes are meant to hold.
    """
    proposed = validate_cards.plain(front_matter)
    if not proposed:
        return ["(card): the front matter is empty: a save may not remove every field"]
    cards_root = repo / CARDS_REL
    schema_path = cards_root / SCHEMA_NAME
    if not schema_path.is_file():
        raise CardBadRequest(f"card schema not found: {CARDS_REL}/{SCHEMA_NAME}")

    rel_inside_cards = Path(canonical_rel).relative_to(CARDS_REL)
    with tempfile.TemporaryDirectory(prefix="rp-card-validate-") as tmpdir:
        tmp_cards = Path(tmpdir) / "characters"
        tmp_cards.mkdir(parents=True, exist_ok=True)

        # Copy sidecar YAML files (e.g. _relations_extra.yaml) and all cast cards.
        for src in cards_root.rglob("*"):
            if not src.is_file():
                continue
            if src.suffix not in (".md", ".yaml", ".yml"):
                continue
            rel = src.relative_to(cards_root)
            dst = tmp_cards / rel
            dst.parent.mkdir(parents=True, exist_ok=True)
            if rel == rel_inside_cards:
                dst.write_bytes(proposed_bytes)
            else:
                shutil.copy2(src, dst)

        target_in_tmp = tmp_cards / rel_inside_cards
        if not target_in_tmp.exists():
            target_in_tmp.parent.mkdir(parents=True, exist_ok=True)
            target_in_tmp.write_bytes(proposed_bytes)

        _, problems = validate_cards.check(schema_path, [tmp_cards])
        # check() passes over a file that holds no mapping, so no problem is not enough: it and
        # the editor have to read the proposed front matter back from the file.
        if not problems and not _reads_back(target_in_tmp, proposed_bytes, proposed):
            problems.append(
                "(card): the saved file would not read back as the proposed front matter"
            )
        return problems


def _reads_back(path: Path, raw: bytes, proposed: dict[str, Any]) -> bool:
    seen = validate_cards.load(path)
    if not isinstance(seen, dict) or not _deep_equal(validate_cards.plain(seen), proposed):
        return False
    try:
        return _deep_equal(parse_front_matter(raw), proposed)
    except CardBadRequest:
        return False


def _unified_diff(rel_path: str, old_bytes: bytes, new_bytes: bytes) -> str:
    if old_bytes == new_bytes:
        return ""
    old_lines = old_bytes.decode("utf-8").splitlines()
    new_lines = new_bytes.decode("utf-8").splitlines()
    return "\n".join(
        difflib.unified_diff(
            old_lines,
            new_lines,
            fromfile=f"a/{rel_path}",
            tofile=f"b/{rel_path}",
            lineterm="",
        )
    )


def list_cards(repo: Path) -> dict[str, Any]:
    """List every character card under the allowed folders plus the parsed card schema."""
    cards_root = repo / CARDS_REL
    schema = _load_schema(repo)
    cards: list[dict[str, str]] = []
    for folder in CARD_FOLDERS:
        folder_dir = cards_root / folder
        if not folder_dir.is_dir():
            continue
        for path in sorted(folder_dir.iterdir()):
            if not path.is_file() or path.suffix != ".md" or path.name.startswith("_"):
                continue
            raw = path.read_bytes()
            if not raw.startswith((b"---\n", b"---\r\n")):
                continue  # non-card markdown (e.g. folder README/guide)
            rel = f"{CARDS_REL}/{folder}/{path.name}"
            cid = path.stem
            name = cid
            category = folder
            try:
                fm = parse_front_matter(raw)
                if isinstance(fm.get("id"), str) and fm["id"]:
                    cid = fm["id"]
                if isinstance(fm.get("name"), str) and fm["name"]:
                    name = fm["name"]
                if isinstance(fm.get("category"), str) and fm["category"]:
                    category = fm["category"]
            except CardBadRequest:
                pass
            cards.append({
                "id": cid,
                "name": name,
                "category": category,
                "path": rel,
                "folder": folder,
            })
    return {"cards": cards, "schema": schema}


def read_card(repo: Path, rel_path: Any) -> dict[str, Any]:
    """Read one character card's front matter, SHA-256, and schema."""
    canonical, target = resolve_card_path(repo, rel_path)
    raw = target.read_bytes()
    fm = parse_front_matter(raw)
    cid = fm.get("id") if isinstance(fm.get("id"), str) and fm["id"] else target.stem
    return {
        "path": canonical,
        "id": cid,
        "sha256": _sha256(raw),
        "front_matter": fm,
        "schema": _load_schema(repo),
    }


def diff_card(repo: Path, rel_path: Any, front_matter: Any) -> dict[str, Any]:
    """Compute format-preserving diff and schema validation without touching disk."""
    canonical, target = resolve_card_path(repo, rel_path)
    original_bytes = target.read_bytes()
    try:
        proposed_bytes = patch_card_bytes(original_bytes, front_matter)
    except CardInvalid as err:
        return {
            "path": canonical,
            "valid": False,
            "errors": err.problems,
            "unchanged": False,
            "diff": "",
            "current_sha256": _sha256(original_bytes),
            "proposed_sha256": "",
        }
    problems = _validate_proposed(repo, canonical, proposed_bytes, front_matter)
    unchanged = proposed_bytes == original_bytes
    return {
        "path": canonical,
        "valid": len(problems) == 0,
        "errors": problems,
        "unchanged": unchanged,
        "diff": _unified_diff(canonical, original_bytes, proposed_bytes),
        "current_sha256": _sha256(original_bytes),
        "proposed_sha256": _sha256(proposed_bytes),
    }


def save_card(
    repo: Path,
    rel_path: Any,
    front_matter: Any,
    expected_sha256: Any = None,
) -> dict[str, Any]:
    """Validate and atomically save format-preserving front-matter changes.

    ``expected_sha256`` is required: a missing hash is refused, and a mismatch is a conflict.
    """
    canonical, target = resolve_card_path(repo, rel_path)
    if not isinstance(expected_sha256, str) or not expected_sha256.strip():
        raise CardBadRequest("expected_sha256 is required")

    original_bytes = target.read_bytes()
    current_sha = _sha256(original_bytes)
    if expected_sha256 != current_sha:
        raise CardConflict(
            f"card changed on disk (expected {expected_sha256[:12]}, current {current_sha[:12]})",
            current_sha256=current_sha,
        )

    proposed_bytes = patch_card_bytes(original_bytes, front_matter)
    problems = _validate_proposed(repo, canonical, proposed_bytes, front_matter)
    if problems:
        raise CardInvalid(problems)

    unchanged = proposed_bytes == original_bytes
    if not unchanged:
        partial = target.with_name(f".{target.name}.{os.getpid()}.tmp")
        try:
            partial.write_bytes(proposed_bytes)
            os.replace(partial, target)
        finally:
            partial.unlink(missing_ok=True)

    return {
        "path": canonical,
        "valid": True,
        "errors": [],
        "written": True,
        "unchanged": unchanged,
        "sha256": _sha256(proposed_bytes),
        "diff": _unified_diff(canonical, original_bytes, proposed_bytes),
    }
