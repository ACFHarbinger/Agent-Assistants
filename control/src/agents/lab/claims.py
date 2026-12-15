"""Claim records and their promotion rules (ADR-001 §4, LAB-03).

Port of ``Second-Mind/frontend/src-tauri/src/lab/claims.rs``. A claim is a vault
note tagged ``#Claim`` with four independent fields in its frontmatter:

```yaml
empirical:     none | supported | refuted
formal:        missing | statement_only | formalized
faithfulness:  unchecked | reviewed-statement | concern
review:        draft | reviewed
```

The vault file is the write authority. This module reads the frontmatter, lints
it against the promotion rules, and offers the one write a run may make:
:func:`apply_run_evidence`, which touches ``empirical`` and ``evidence`` and
nothing else.
"""

from __future__ import annotations

import json
from dataclasses import dataclass, field

CLAIM_SUPERTAG = "Claim"
STANDARD_AXIOMS = ("propext", "Classical.choice", "Quot.sound")
SORRY_AXIOM = "sorryAx"
RUN_WRITABLE_FIELDS = ("empirical", "evidence")


# --- Field enums --------------------------------------------------------------


class Empirical:
    VALUES = ("none", "supported", "refuted")
    NONE, SUPPORTED, REFUTED = VALUES


class Formal:
    VALUES = ("missing", "statement_only", "formalized")
    MISSING, STATEMENT_ONLY, FORMALIZED = VALUES


class Faithfulness:
    VALUES = ("unchecked", "reviewed-statement", "concern")
    UNCHECKED, REVIEWED_STATEMENT, CONCERN = VALUES


class Review:
    VALUES = ("draft", "reviewed")
    DRAFT, REVIEWED = VALUES


class AxiomSource:
    VALUES = ("build", "per README")
    BUILD, PER_README = VALUES


class EvidenceKind:
    VALUES = ("SUPPORTS", "REFUTES")
    SUPPORTS, REFUTES = VALUES


def _valid_run_id(run: str) -> bool:
    return bool(run) and all(not ch.isspace() and ch not in "\"'," "[]" for ch in run)


def _parse_enum(text: str, values: tuple[str, ...]) -> str | None:
    return text if text in values else None


@dataclass(frozen=True)
class Evidence:
    kind: str
    run: str

    def render(self) -> str:
        return f"{self.kind} {self.run}"

    @classmethod
    def parse(cls, text: str) -> Evidence | None:
        stripped = text.strip()
        parts = stripped.split(None, 1)
        if len(parts) != 2:
            return None
        kind, run = parts[0], parts[1].strip()
        if _parse_enum(kind, EvidenceKind.VALUES) is None:
            return None
        if not _valid_run_id(run):
            return None
        return cls(kind=kind, run=run)

    def to_dict(self) -> dict:
        return {"kind": self.kind, "run": self.run}


@dataclass
class ClaimRecord:
    empirical: str = Empirical.NONE
    formal: str = Formal.MISSING
    faithfulness: str = Faithfulness.UNCHECKED
    review: str = Review.DRAFT
    lean_declaration: str | None = None
    axioms: list[str] = field(default_factory=list)
    axioms_source: str | None = None
    axiom_extension_reviewed: bool = False
    reviewed_source: str | None = None
    evidence: list[Evidence] = field(default_factory=list)

    def to_dict(self) -> dict:
        return {
            "empirical": self.empirical,
            "formal": self.formal,
            "faithfulness": self.faithfulness,
            "review": self.review,
            "lean_declaration": self.lean_declaration,
            "axioms": list(self.axioms),
            "axioms_source": self.axioms_source,
            "axiom_extension_reviewed": self.axiom_extension_reviewed,
            "reviewed_source": self.reviewed_source,
            "evidence": [item.to_dict() for item in self.evidence],
        }


SEVERITY_WARNING = "warning"
SEVERITY_ERROR = "error"
VERDICT_PASS = "pass"
VERDICT_WARN = "warn"
VERDICT_FAIL = "fail"


@dataclass(frozen=True)
class Finding:
    code: str
    severity: str
    message: str

    def to_dict(self) -> dict:
        return {"code": self.code, "severity": self.severity, "message": self.message}


@dataclass
class ClaimLint:
    verdict: str
    record: ClaimRecord
    findings: list[Finding]

    @classmethod
    def from_record(cls, record: ClaimRecord, findings: list[Finding]) -> ClaimLint:
        if any(f.severity == SEVERITY_ERROR for f in findings):
            verdict = VERDICT_FAIL
        elif not findings:
            verdict = VERDICT_PASS
        else:
            verdict = VERDICT_WARN
        return cls(verdict=verdict, record=record, findings=findings)

    def has(self, code: str) -> bool:
        return any(finding.code == code for finding in self.findings)

    def to_dict(self) -> dict:
        return {
            "verdict": self.verdict,
            "record": self.record.to_dict(),
            "findings": [finding.to_dict() for finding in self.findings],
        }


@dataclass
class ClaimReport:
    id: str
    title: str
    path: str
    lint: ClaimLint

    def to_dict(self) -> dict:
        out = {"id": self.id, "title": self.title, "path": self.path}
        out.update(self.lint.to_dict())
        return out


def _error(code: str, message: str) -> Finding:
    return Finding(code=code, severity=SEVERITY_ERROR, message=message)


def _warning(code: str, message: str) -> Finding:
    return Finding(code=code, severity=SEVERITY_WARNING, message=message)


# --- Frontmatter --------------------------------------------------------------


@dataclass
class Bounds:
    head_start: int
    head_end: int
    body_start: int


def _bounds(raw: str) -> Bounds | None:
    lines = raw.splitlines(keepends=True)
    if not lines:
        return None
    first = lines[0]
    if first.rstrip("\r\n") != "---":
        return None
    head_start = len(first)
    offset = head_start
    for line in lines[1:]:
        if line.rstrip("\r\n") == "---":
            return Bounds(head_start=head_start, head_end=offset, body_start=offset + len(line))
        offset += len(line)
    return None


@dataclass
class Value:
    scalar: str | None = None
    items: list[str] | None = None

    def as_scalar(self) -> str | None:
        return None if self.items is not None else self.scalar

    def as_items(self) -> list[str]:
        if self.items is not None:
            return list(self.items)
        if not self.scalar:
            return []
        return [self.scalar]


@dataclass
class Entry:
    key: str
    value: Value
    start: int
    end: int


def _unquote(text: str) -> str:
    text = text.strip()
    if len(text) >= 2 and text.startswith('"') and text.endswith('"'):
        try:
            value = json.loads(text)
        except json.JSONDecodeError:
            return text
        if isinstance(value, str):
            return value
    if len(text) >= 2 and text.startswith("'") and text.endswith("'"):
        return text[1:-1].replace("''", "'")
    return text


def _split_flow(inner: str) -> list[str]:
    items: list[str] = []
    start = 0
    quote: str | None = None
    escaped = False
    for index, ch in enumerate(inner):
        if quote == '"' and escaped:
            escaped = False
        elif quote == '"' and ch == "\\":
            escaped = True
        elif quote is not None and ch == quote:
            quote = None
        elif quote is not None:
            pass
        elif ch in "\"'":
            quote = ch
        elif ch == ",":
            items.append(inner[start:index])
            start = index + 1
    items.append(inner[start:])
    return items


def _parse_value(text: str) -> Value:
    if text.startswith("[") and text.endswith("]"):
        inner = text[1:-1]
        items = [_unquote(item.strip()) for item in _split_flow(inner)]
        return Value(items=[item for item in items if item])
    return Value(scalar=_unquote(text))


def _entries(raw: str, bounds: Bounds) -> list[Entry]:
    entries: list[Entry] = []
    offset = bounds.head_start
    for line in raw[bounds.head_start : bounds.head_end].splitlines(keepends=True):
        start = offset
        offset += len(line)
        text = line.rstrip("\r\n")
        trimmed = text.lstrip()
        if not trimmed or trimmed.startswith("#"):
            continue
        indented = len(text) != len(trimmed)
        if trimmed.startswith("-"):
            item = trimmed[1:]
            if (indented or not item or item.startswith(" ")) and entries and entries[-1].end == start:
                last = entries[-1]
                if last.value.items is None and not last.value.scalar:
                    last.value = Value(items=[])
                if last.value.items is not None:
                    parsed = _unquote(item.strip())
                    if parsed:
                        last.value.items.append(parsed)
                    last.end = offset
                    continue
        if indented:
            continue
        if ":" not in trimmed:
            continue
        key, rest = trimmed.split(":", 1)
        entries.append(
            Entry(key=key.strip(), value=_parse_value(rest.strip()), start=start, end=offset)
        )
    return entries


def _find(entries: list[Entry], key: str) -> Entry | None:
    for entry in entries:
        if entry.key == key:
            return entry
    return None


def _enum_field(
    entries: list[Entry],
    key: str,
    values: tuple[str, ...],
    default: str,
    findings: list[Finding],
) -> str:
    entry = _find(entries, key)
    if entry is None:
        findings.append(
            _warning("missing_field", f"`{key}` is not in the frontmatter; read as `{values[0]}`")
        )
        return default
    scalar = entry.value.as_scalar()
    parsed = _parse_enum(scalar, values) if scalar is not None else None
    if parsed is None:
        findings.append(
            _error("invalid_value", f"`{key}` must be one of {' | '.join(values)}")
        )
        return default
    return parsed


def _optional_text(entries: list[Entry], key: str) -> str | None:
    entry = _find(entries, key)
    if entry is None:
        return None
    scalar = entry.value.as_scalar()
    if scalar is None:
        return None
    text = scalar.strip()
    return text or None


def _read_record(raw: str, findings: list[Finding]) -> tuple[ClaimRecord, int]:
    bounds = _bounds(raw)
    if bounds is None:
        findings.append(
            _error(
                "no_frontmatter",
                "a claim's fields live in its frontmatter, and this note has none",
            )
        )
        return ClaimRecord(), 0
    entries = _entries(raw, bounds)
    empirical = _enum_field(entries, "empirical", Empirical.VALUES, Empirical.NONE, findings)
    formal = _enum_field(entries, "formal", Formal.VALUES, Formal.MISSING, findings)
    faithfulness = _enum_field(
        entries, "faithfulness", Faithfulness.VALUES, Faithfulness.UNCHECKED, findings
    )
    review = _enum_field(entries, "review", Review.VALUES, Review.DRAFT, findings)
    axioms_source: str | None = None
    source_entry = _find(entries, "axioms_source")
    if source_entry is not None:
        scalar = source_entry.value.as_scalar()
        parsed = _parse_enum(scalar, AxiomSource.VALUES) if scalar is not None else None
        if parsed is None:
            findings.append(
                _error(
                    "invalid_value",
                    f"`axioms_source` must be one of {' | '.join(AxiomSource.VALUES)}",
                )
            )
        else:
            axioms_source = parsed
    evidence: list[Evidence] = []
    evidence_entry = _find(entries, "evidence")
    if evidence_entry is not None:
        for item in evidence_entry.value.as_items():
            parsed = Evidence.parse(item)
            if parsed is None:
                findings.append(
                    _error(
                        "invalid_evidence",
                        f"evidence `{item}` is not `SUPPORTS <run>` or `REFUTES <run>`",
                    )
                )
            else:
                evidence.append(parsed)
    record = ClaimRecord(
        empirical=empirical,
        formal=formal,
        faithfulness=faithfulness,
        review=review,
        lean_declaration=_optional_text(entries, "lean_declaration"),
        axioms=_find(entries, "axioms").value.as_items() if _find(entries, "axioms") else [],
        axioms_source=axioms_source,
        axiom_extension_reviewed=_optional_text(entries, "axiom_extension_reviewed") == "true",
        reviewed_source=_optional_text(entries, "reviewed_source"),
        evidence=evidence,
    )
    return record, bounds.body_start



def is_claim(supertags: list[str]) -> bool:
    """True when a note's supertags mark it as a claim record."""
    return any(tag.lstrip("#").casefold() == CLAIM_SUPERTAG.casefold() for tag in supertags)


def frontmatter_tags(raw: str) -> list[str]:
    """``tags`` from a note's frontmatter, if present."""
    bounds = _bounds(raw)
    if bounds is None:
        return []
    entry = _find(_entries(raw, bounds), "tags")
    if entry is None:
        return []
    return entry.value.as_items()


def note_title(raw: str, fallback: str) -> str:
    """First ATX heading in the body, else ``fallback``."""
    bounds = _bounds(raw)
    body = raw[bounds.body_start :] if bounds is not None else raw
    for line in body.splitlines():
        stripped = line.strip()
        if stripped.startswith("#"):
            return stripped.lstrip("#").strip() or fallback
    return fallback
