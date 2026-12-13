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
import re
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
            if indented or not item or item.startswith(" "):
                if entries and entries[-1].end == start:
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


def lint_claim(raw: str) -> ClaimLint:
    """Lint one claim note against ADR-001 §4."""
    findings: list[Finding] = []
    record, body_start = _read_record(raw, findings)
    _check_formal(record, findings)
    _check_review(record, findings)
    sentence = proved_prose(raw[body_start:])
    if sentence is not None:
        holds = (
            record.formal == Formal.FORMALIZED
            and record.faithfulness == Faithfulness.REVIEWED_STATEMENT
            and record.review == Review.REVIEWED
        )
        if not holds:
            findings.append(
                _error(
                    "proved_prose",
                    f'the prose says the claim is proved ("{sentence}"), which needs '
                    "formal: formalized, faithfulness: reviewed-statement and review: reviewed",
                )
            )
    return ClaimLint.from_record(record, findings)


def _check_formal(record: ClaimRecord, findings: list[Finding]) -> None:
    if record.axioms and record.axioms_source is None:
        findings.append(
            _error(
                "axioms_untagged",
                "an axiom list needs `axioms_source: build` or `axioms_source: per README`",
            )
        )
    if record.formal != Formal.FORMALIZED:
        return
    if record.lean_declaration is None:
        findings.append(
            _error(
                "formalized_without_declaration",
                "formal: formalized must record the Lean declaration (`lean_declaration`)",
            )
        )
    if record.axioms_source == AxiomSource.BUILD and record.axioms:
        pass
    elif record.axioms_source == AxiomSource.PER_README:
        findings.append(
            _error(
                "axioms_per_readme",
                "the axiom list is `per README`; formal: formalized needs "
                "the list from a Lean build",
            )
        )
    else:
        findings.append(
            _error(
                "formalized_without_build_axioms",
                "formal: formalized must record the axiom list from the build "
                "(`axioms`, `axioms_source: build`)",
            )
        )
    if any(axiom == SORRY_AXIOM for axiom in record.axioms):
        findings.append(
            _error("sorry_axiom", "the build's axioms include `sorryAx`: the proof has a `sorry`")
        )
    extra = [
        axiom
        for axiom in record.axioms
        if axiom != SORRY_AXIOM and axiom not in STANDARD_AXIOMS
    ]
    if extra and not record.axiom_extension_reviewed:
        findings.append(
            _error(
                "nonstandard_axioms",
                "axioms beyond the standard three need `axiom_extension_reviewed: true`: "
                + ", ".join(extra),
            )
        )


def _check_review(record: ClaimRecord, findings: list[Finding]) -> None:
    if record.review != Review.REVIEWED:
        return
    if record.empirical == Empirical.REFUTED:
        findings.append(
            _error(
                "review_with_refuted",
                "review: reviewed requires empirical other than refuted",
            )
        )
    if record.faithfulness == Faithfulness.CONCERN:
        findings.append(
            _error(
                "review_with_concern",
                "faithfulness: concern blocks every promotion, review: reviewed included",
            )
        )
    if record.formal == Formal.MISSING and record.reviewed_source is None:
        findings.append(
            _error(
                "review_without_basis",
                "review: reviewed requires formal other than missing, or a `reviewed_source`",
            )
        )


def proved_prose(body: str) -> str | None:
    """The first sentence of ``body`` that says something is proved, outside code.

    "not proved", "never been proven", and "isn't proved" do not count.
    """
    fence: str | None = None
    for line in body.splitlines():
        trimmed = line.lstrip()
        if fence is not None:
            if trimmed.startswith(fence):
                fence = None
            continue
        if trimmed.startswith("```"):
            fence = "```"
            continue
        if trimmed.startswith("~~~"):
            fence = "~~~"
            continue
        prose = _strip_inline_code(line)
        for sentence in _split_sentences(prose):
            if _sentence_says_proved(sentence):
                return sentence.strip()
    return None


def _strip_inline_code(line: str) -> str:
    parts = line.split("`")
    return " ".join(part for index, part in enumerate(parts) if index % 2 == 0)


def _split_sentences(prose: str) -> list[str]:
    """Split on `.`, `!`, `?`, keeping the terminator, matching Rust ``split_inclusive``."""
    out: list[str] = []
    start = 0
    for index, ch in enumerate(prose):
        if ch in ".!?":
            out.append(prose[start : index + 1])
            start = index + 1
    if start < len(prose):
        out.append(prose[start:])
    return out


_WORD = re.compile(r"[A-Za-z0-9]+(?:['’][A-Za-z0-9]+)*")


def _sentence_says_proved(sentence: str) -> bool:
    words = [match.group(0).lower().replace("’", "'") for match in _WORD.finditer(sentence)]
    for index, word in enumerate(words):
        if word not in ("proved", "proven"):
            continue
        window = words[max(0, index - 3) : index]
        negated = any(
            before in ("not", "never", "no", "nor", "without") or before.endswith("n't")
            for before in window
        )
        if not negated:
            return True
    return False


def _valid_run_id(run: str) -> bool:
    return bool(run) and all(not ch.isspace() and ch not in "\"'," "[]" for ch in run)


def apply_run_evidence(raw: str, evidence: Evidence) -> str:
    """Record run evidence in a claim's text and return the new text.

    A run writes ``empirical`` and ``evidence`` only (ADR-001 §4); every other
    byte of the note is kept. ``REFUTES`` sets ``empirical: refuted``.
    ``SUPPORTS`` sets ``empirical: supported`` unless the claim is already
    refuted: a refutation stands until a person changes it. Recording the same
    evidence twice changes nothing.
    """
    if not _valid_run_id(evidence.run):
        raise ValueError(
            f"run id `{evidence.run}` must be non-empty, without spaces, quotes, commas or brackets"
        )
    bounds = _bounds(raw)
    if bounds is None:
        raise ValueError("a claim's fields live in its frontmatter")
    entries = _entries(raw, bounds)
    newline = "\r\n" if "\r\n" in raw else "\n"
    current_entry = _find(entries, "empirical")
    current = None
    if current_entry is not None:
        scalar = current_entry.value.as_scalar()
        current = _parse_enum(scalar, Empirical.VALUES) if scalar is not None else None
    if evidence.kind == EvidenceKind.REFUTES:
        empirical = Empirical.REFUTED
    elif current == Empirical.REFUTED:
        empirical = Empirical.REFUTED
    else:
        empirical = Empirical.SUPPORTED
    items = _find(entries, "evidence").value.as_items() if _find(entries, "evidence") else []
    rendered = evidence.render()
    if rendered not in items:
        items.append(rendered)
    encoded = ", ".join(json.dumps(item) for item in items)
    evidence_line = f"evidence: [{encoded}]{newline}"
    empirical_line = f"empirical: {empirical}{newline}"
    edits: list[tuple[int, int, str]] = []
    appended = ""
    for key, line in (("empirical", empirical_line), ("evidence", evidence_line)):
        entry = _find(entries, key)
        if entry is not None:
            edits.append((entry.start, entry.end, line))
        else:
            appended += line
    if appended:
        edits.append((bounds.head_end, bounds.head_end, appended))
    edits.sort(key=lambda edit: edit[0], reverse=True)
    out = raw
    for start, end, replacement in edits:
        out = out[:start] + replacement + out[end:]
    return out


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
