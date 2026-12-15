"""Claim promotion-rule linting, prose checks, and run evidence writes (ADR-001 §4)."""

from __future__ import annotations

import json
import re

from src.agents.lab.claims import (
    SORRY_AXIOM,
    STANDARD_AXIOMS,
    AxiomSource,
    ClaimLint,
    ClaimRecord,
    Empirical,
    Evidence,
    EvidenceKind,
    Faithfulness,
    Finding,
    Formal,
    Review,
    _bounds,
    _entries,
    _error,
    _find,
    _parse_enum,
    _read_record,
    _valid_run_id,
)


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
    if evidence.kind == EvidenceKind.REFUTES or current == Empirical.REFUTED:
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
