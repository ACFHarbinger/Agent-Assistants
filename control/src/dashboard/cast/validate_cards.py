"""Validate character cards against _card.schema.json and check the rules a schema cannot.

Usage, from the repo root (or `just validation::character-cards` for every card):
    python3 control/src/dashboard/cast/validate_cards.py SCHEMA PATH [PATH ...]
PATH is a .yaml/.yml file, a .md card with YAML front matter, or a folder (scanned recursively).
In a folder, a file whose name starts with an underscore is a side file, not a card, and is
never loaded as one: _relations_extra.yaml (the relationship map's non-card nodes and the edges
that start at them) and _relation_map_layout.yaml (visual choices only). The extra file is found
at the top of each folder given, or passed as a PATH itself, and is checked here (see check_extra).
Cross-file checks: unique ids, pair targets exist, pairs are mirrored with the same gate and the
same note, form ids are unique per card, art.locks[].form names a form of that card, and every
relations[].with names a card or an extra node (not itself, no label twice for one target).
A card the tools cannot pass on as JSON is not loaded: see plain().
Exit code 1 when anything fails. Needs PyYAML and jsonschema.

This module imports nothing from its package, so it also runs as a plain script. PyYAML and
jsonschema are imported where they are used: importing the module needs neither.
"""
import json
import math
import re
import sys
from pathlib import Path

MAX_DEPTH, MAX_VALUES = 100, 100_000  # far above any real card

EXTRA_NAME = "_relations_extra.yaml"
# Groups of the relationship map, in the order the layout file may reorder. A card's group follows
# from its category (and squad); an extra node names one or none.
GROUPS = ("playable", "squad2", "bosses", "elites", "staff", "enemies")
STATUSES = ("decided", "open")
DIRECTIONS = ("out", "both", "none")
ID_RE = re.compile(r"^[a-z][a-z0-9_]*$")  # the schema's id pattern


def load(path):
    import yaml

    text = path.read_text(encoding="utf-8")
    if path.suffix == ".md":
        if not text.startswith("---"):
            return None
        # The front matter ends at the next delimiter line: a value may hold "---" itself.
        text = re.split(r"(?m)^---[ \t]*$", text[3:], maxsplit=1)[0]
    return yaml.safe_load(text)


def _why(err):
    """One line for a file that cannot be loaded, without the local path an OSError carries."""
    mark = getattr(err, "problem_mark", None)
    if mark is not None:
        return f"line {mark.line + 1}, column {mark.column + 1}: {err.problem}"
    return f"{type(err).__name__}: {getattr(err, 'strerror', None) or err}"


def plain(card):
    """A copy of the card as JSON can carry it: dates and other YAML types, also as keys, become text.

    Raises ValueError, naming the top-level key, for what has no such form: a value that refers
    to itself or expands without end, half a surrogate pair, a number that is infinite, not a
    number or too long to print. x- keys take any YAML, so the schema does not stop these.
    """
    seen = 0

    def convert(value, depth):
        nonlocal seen
        seen += 1
        if depth > MAX_DEPTH or seen > MAX_VALUES:
            raise ValueError("refers to itself, or is too deep or too large")
        if isinstance(value, dict):
            out = {}
            for key, item in value.items():
                try:
                    name = convert(key, depth + 1)
                    out[name if isinstance(name, str) else json.dumps(name)] = convert(item, depth + 1)
                except ValueError as err:
                    if depth:
                        raise
                    shown = str(key).encode("ascii", "backslashreplace").decode()
                    raise ValueError(f"{shown}: {err}") from None
            return out
        if isinstance(value, set):
            value = sorted(value, key=repr)
        if isinstance(value, (list, tuple)):
            return [convert(item, depth + 1) for item in value]
        if value is None or isinstance(value, (int, float)):
            if isinstance(value, float) and not math.isfinite(value):
                raise ValueError(f"{value} is not a finite number")
            str(value)  # raises for a whole number too long to print
            return value
        text = str(value)
        text.encode("utf-8")  # raises for half a surrogate pair
        return text

    return convert(card, 0)


def collect(paths, problems):
    """Yield (file, card) for every mapping; a file that cannot be loaded is added to problems."""
    for p in map(Path, paths):
        if p.name == EXTRA_NAME and not p.is_dir():
            continue  # the extra file is read by load_extra, never as a card
        # An underscore marks a side file in a folder; a file named on the command line is loaded as given.
        files = sorted(f for f in p.rglob("*") if f.suffix in (".md", ".yaml", ".yml")
                       and not f.name.startswith("_")) if p.is_dir() else [p]
        for f in files:
            try:
                card = load(f)
                if isinstance(card, dict):  # before any check: those print and walk the values
                    plain({"file name": f.name})  # the answers carry it
                    plain(card)
            except ModuleNotFoundError:
                raise  # PyYAML is absent: not the card's fault
            except Exception as err:  # noqa: BLE001 - isolate each card, including parser and conversion errors
                shown = f.name.encode("utf-8", "backslashreplace").decode()
                problems.append(f"{shown}: cannot be loaded: {_why(err)}")
                continue
            if isinstance(card, dict):
                yield f, card


# The checks across files also run over cards the schema has rejected, so they assume no types.
def _mapping(value):
    return value if isinstance(value, dict) else {}


def _mappings(value):
    return [x for x in value if isinstance(x, dict)] if isinstance(value, list) else []


def extra_files(paths, extra=None):
    """The extra files for these PATHs: `extra` when given, else _relations_extra.yaml at the top of each folder."""
    if extra is not None:
        return [Path(extra)]
    found = []
    for p in map(Path, paths):
        f = p / EXTRA_NAME if p.is_dir() else p
        if f.name == EXTRA_NAME and f.is_file() and f not in found:
            found.append(f)
    return found


def load_extra(path, problems):
    """Load one extra file as plain data: {'nodes': [...], 'edges': [...]}. Problems go to the list."""
    path = Path(path)
    try:
        data = load(path)
        if data is None:
            data = {}
        if isinstance(data, dict):
            data = plain(data)
    except ModuleNotFoundError:
        raise
    except Exception as err:  # noqa: BLE001 - same isolation as for a card
        problems.append(f"{path.name}: cannot be loaded: {_why(err)}")
        return {"nodes": [], "edges": []}
    if not isinstance(data, dict):
        problems.append(f"{path.name}: (file): must be a mapping with nodes and edges")
        return {"nodes": [], "edges": []}
    for key in sorted(set(data) - {"nodes", "edges"}):
        problems.append(f"{path.name}: {key}: unknown key (the file holds nodes and edges)")
    return {"nodes": data.get("nodes") or [], "edges": data.get("edges") or []}


def _text(value):
    return isinstance(value, str) and bool(value)


def check_extra(name, extra, card_ids, problems):
    """Check the nodes and edges of one extra file; return the set of its node ids.

    Nodes: unique ids in the card id pattern that no card uses, a label, a known group or null.
    Edges: start at an extra node, end at a card or an extra node (not the same one), a label,
    a status and direction from the lists, and no (from, with, label) twice.
    """
    nodes, edges = extra.get("nodes"), extra.get("edges")
    if not isinstance(nodes, list):
        problems.append(f"{name}: nodes: must be a list")
        nodes = []
    if not isinstance(edges, list):
        problems.append(f"{name}: edges: must be a list")
        edges = []
    ids: set = set()
    for i, node in enumerate(nodes):
        where = f"{name}: nodes[{i}]"
        if not isinstance(node, dict):
            problems.append(f"{where}: must be a mapping with id, label and group")
            continue
        for key in sorted(set(node) - {"id", "label", "group"}):
            problems.append(f"{where}: unknown key {key!r}")
        nid = node.get("id")
        if not isinstance(nid, str) or not ID_RE.match(nid):
            problems.append(f"{where}: id {nid!r} must be lowercase letters, digits and underscores, starting with a letter")
            continue
        where = f"{name}: node {nid!r}"
        if nid in ids:
            problems.append(f"{where}: id is used twice")
        if nid in card_ids:
            problems.append(f"{where}: id is already a card id")
        ids.add(nid)
        if not _text(node.get("label")):
            problems.append(f"{where}: label must be non-empty text")
        group = node.get("group")
        if group is not None and group not in GROUPS:
            problems.append(f"{where}: unknown group {group!r} (known: {', '.join(GROUPS)})")
    seen: set = set()
    for i, edge in enumerate(edges):
        where = f"{name}: edges[{i}]"
        if not isinstance(edge, dict):
            problems.append(f"{where}: must be a mapping with from, with, label, status and direction")
            continue
        for key in sorted(set(edge) - {"from", "with", "label", "status", "direction"}):
            problems.append(f"{where}: unknown key {key!r}")
        src, dst = edge.get("from"), edge.get("with")
        src_ok = isinstance(src, str) and src in ids
        if not src_ok:
            problems.append(f"{where}: from {src!r} is not a node of this file (an edge from a card goes on the card)")
        if not isinstance(dst, str) or (dst not in ids and dst not in card_ids):
            problems.append(f"{where}: with {dst!r} is neither a card id nor a node of this file")
        elif src_ok and dst == src:
            problems.append(f"{where}: {src!r} cannot relate to itself")
        if not _text(edge.get("label")):
            problems.append(f"{where}: label must be non-empty text")
        if edge.get("status") not in STATUSES:
            problems.append(f"{where}: status {edge.get('status')!r} must be one of {', '.join(STATUSES)}")
        if "direction" in edge and edge["direction"] not in DIRECTIONS:
            problems.append(f"{where}: direction {edge['direction']!r} must be one of {', '.join(DIRECTIONS)}")
        key = (src, dst, edge.get("label"))
        if all(isinstance(x, str) for x in key):
            if key in seen:
                problems.append(f"{where}: {src!r} to {dst!r} already has the label {edge.get('label')!r}")
            seen.add(key)
    return ids


def check(schema_path, paths, extra=None):
    """Return (cards, problems): cards maps id to (file, plain card); problems is a list of messages.

    The extra file (nodes outside the cards for the relationship map) is read from `extra`, else
    from the top of each folder in paths, and checked too; without one only cards can be targets.
    """
    from jsonschema import Draft202012Validator

    validator = Draft202012Validator(json.loads(Path(schema_path).read_text(encoding="utf-8")))
    cards, problems = {}, []
    for f, card in collect(paths, problems):
        try:
            errors = sorted(validator.iter_errors(card),
                            key=lambda e: [(isinstance(x, str), x) for x in e.absolute_path])
        except (TypeError, RecursionError) as err:  # jsonschema fails on a key such as `on:` or `1:`
            problems.append(f"{f.name}: (card): cannot be checked, is every key text? ({err})")
            errors = []
        for e in errors:
            where = ".".join(str(x) for x in e.absolute_path) or "(card)"
            problems.append(f"{f.name}: {where}: {e.message}")
        cid = card.get("id")
        if not isinstance(cid, str) or not cid:
            cid = f.stem
        if cid in cards:
            problems.append(f"{f.name}: id {cid!r} is already used by {cards[cid][0].name}")
        cards[cid] = (f, card)

    extra_ids: set = set()
    for ef in extra_files(paths, extra):
        if not ef.is_file():
            problems.append(f"{ef.name}: cannot be loaded: no such file")
            continue
        extra_ids |= check_extra(ef.name, load_extra(ef, problems), set(cards), problems)

    for cid, (f, card) in cards.items():
        forms = [x["id"] for x in _mappings(card.get("forms")) if isinstance(x.get("id"), str)]
        for dup in {x for x in forms if forms.count(x) > 1}:
            problems.append(f"{f.name}: form id {dup!r} is used twice")
        for lock in _mappings(_mapping(card.get("art")).get("locks")):
            if lock.get("form") and lock["form"] not in forms:
                problems.append(f"{f.name}: art lock names unknown form {lock['form']!r}")
        for pair in _mappings(_mapping(card.get("romance")).get("pairs")):
            other = pair.get("with")
            if not isinstance(other, str) or other not in cards:
                problems.append(f"{f.name}: pair target {other!r} has no card")
                continue
            theirs = _mappings(_mapping(cards[other][1].get("romance")).get("pairs"))
            back = [p for p in theirs if p.get("with") == cid]
            if not back:
                problems.append(f"{f.name}: pair with {other!r} is not mirrored on {cards[other][0].name}")
            else:
                if back[0].get("gate") != pair.get("gate"):
                    problems.append(f"{f.name}: gate {pair.get('gate')!r} differs from {back[0].get('gate')!r} on {cards[other][0].name}")
                if back[0].get("note") != pair.get("note"):
                    problems.append(f"{f.name}: note {pair.get('note')!r} differs from {back[0].get('note')!r} on {cards[other][0].name}")
        seen = set()
        for rel in _mappings(card.get("relations")):
            other, label = rel.get("with"), rel.get("label")
            if not isinstance(other, str) or (other not in cards and other not in extra_ids):
                problems.append(f"{f.name}: relation target {other!r} is neither a card id nor an extra node")
            elif other == cid:
                problems.append(f"{f.name}: relation with {other!r} points at the card itself")
            elif isinstance(label, str) and (other, label) in seen:
                problems.append(f"{f.name}: relation with {other!r} already has the label {label!r}")
            if isinstance(other, str) and isinstance(label, str):
                seen.add((other, label))

    # Converted only now: the schema has to see a date where the author wrote one.
    return {cid: (f, plain(card)) for cid, (f, card) in cards.items()}, problems


def main(argv=None):
    args = list(sys.argv[1:] if argv is None else argv)
    if args[:1] in (["-h"], ["--help"]):
        print(__doc__)
        return 0
    if len(args) < 2:
        print(__doc__, file=sys.stderr)
        return 1
    schema_path, paths = args[0], args[1:]
    cards, problems = check(schema_path, paths)
    print(f"{len(cards)} cards checked, {len(problems)} problems")
    for line in problems:
        print("-", line)
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
