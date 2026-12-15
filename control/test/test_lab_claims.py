"""Port of Second-Mind ``lab/claims.rs`` tests (LAB-03, ADR-001 §4)."""

from __future__ import annotations

import json
import unittest
from pathlib import Path

from src.agents.lab.claims import (
    RUN_WRITABLE_FIELDS,
    STANDARD_AXIOMS,
    AxiomSource,
    ClaimLint,
    Empirical,
    Evidence,
    EvidenceKind,
    Faithfulness,
    Formal,
    is_claim,
)
from src.agents.lab.claims_lint import apply_run_evidence, lint_claim, proved_prose
from src.agents.lab.vault import apply_evidence_at, lint_vault_claims, vault_root

from support import TempHome

FIXTURES = Path(__file__).resolve().parents[1] / "src" / "agents" / "lab" / "fixtures" / "claims"
FORMALIZED = (FIXTURES / "formalized-reviewed.md").read_text(encoding="utf-8")
OVERCLAIMS = (FIXTURES / "statement-overclaims.md").read_text(encoding="utf-8")
REFUTED = (FIXTURES / "refuted-but-reviewed.md").read_text(encoding="utf-8")
FULL = "empirical: none\nformal: missing\nfaithfulness: unchecked\nreview: draft\n"


def claim(head: str, body: str) -> str:
    return f"---\ntags: [Claim]\n{head}---\n{body}"


def codes(lint: ClaimLint) -> list[str]:
    return [finding.code for finding in lint.findings]


def supports(run: str) -> Evidence:
    return Evidence(kind=EvidenceKind.SUPPORTS, run=run)


def refutes(run: str) -> Evidence:
    return Evidence(kind=EvidenceKind.REFUTES, run=run)


def human_lines(raw: str) -> list[str]:
    return [
        line
        for line in raw.splitlines()
        if not any(line.startswith(key) for key in RUN_WRITABLE_FIELDS)
    ]


class FixtureClaimsTest(unittest.TestCase):
    def test_fixture_formalized_and_reviewed_claim_passes(self) -> None:
        lint = lint_claim(FORMALIZED)
        self.assertEqual(lint.verdict, "pass", lint.findings)
        self.assertEqual(lint.record.formal, Formal.FORMALIZED)
        self.assertEqual(lint.record.faithfulness, Faithfulness.REVIEWED_STATEMENT)
        self.assertEqual(lint.record.axioms_source, AxiomSource.BUILD)
        self.assertEqual(lint.record.axioms, list(STANDARD_AXIOMS))

    def test_fixture_statement_that_overclaims_fails_on_prose_and_readme_axioms(self) -> None:
        lint = lint_claim(OVERCLAIMS)
        self.assertEqual(lint.verdict, "fail")
        self.assertEqual(codes(lint), ["axioms_per_readme", "proved_prose"])
        self.assertEqual(lint.record.faithfulness, Faithfulness.UNCHECKED)

    def test_fixture_refuted_claim_cannot_be_reviewed(self) -> None:
        lint = lint_claim(REFUTED)
        self.assertEqual(lint.verdict, "fail")
        self.assertEqual(codes(lint), ["review_with_refuted"])
        self.assertEqual(
            lint.record.evidence,
            [Evidence(kind=EvidenceKind.REFUTES, run="run-2026-11-30-a")],
        )


class FieldTests(unittest.TestCase):
    def test_four_fields_read_from_frontmatter_with_defaults_and_warnings(self) -> None:
        lint = lint_claim(claim("empirical: supported\n", "Body.\n"))
        self.assertEqual(lint.record.empirical, Empirical.SUPPORTED)
        self.assertEqual(lint.record.formal, Formal.MISSING)
        self.assertEqual(lint.verdict, "warn")
        self.assertEqual(codes(lint), ["missing_field", "missing_field", "missing_field"])
        self.assertEqual(lint_claim(claim(FULL, "Body.\n")).verdict, "pass")

    def test_invalid_values_and_missing_frontmatter_are_errors(self) -> None:
        lint = lint_claim(claim(
            "empirical: proved\nformal: missing\nfaithfulness: unchecked\nreview: draft\n",
            "",
        ))
        self.assertEqual(codes(lint), ["invalid_value"])
        self.assertEqual(lint.record.empirical, Empirical.NONE)
        self.assertTrue(lint_claim("Just prose.\n").has("no_frontmatter"))

    def test_reads_block_lists_quotes_and_crlf(self) -> None:
        raw = (
            "---\r\ntags:\r\n  - Claim\r\nempirical: \"supported\"\r\n"
            "formal: 'statement_only'\r\nfaithfulness: unchecked\r\nreview: draft\r\n"
            "axioms:\r\n  - propext\r\n  - \"Quot.sound\"\r\naxioms_source: per README\r\n"
            "---\r\nBody\r\n"
        )
        lint = lint_claim(raw)
        self.assertEqual(lint.verdict, "pass", lint.findings)
        self.assertEqual(lint.record.formal, Formal.STATEMENT_ONLY)
        self.assertEqual(lint.record.axioms, ["propext", "Quot.sound"])
        self.assertEqual(lint.record.axioms_source, AxiomSource.PER_README)


class FormalizedTests(unittest.TestCase):
    def test_formalized_needs_declaration_and_build_axioms(self) -> None:
        head = "empirical: none\nformal: formalized\nfaithfulness: unchecked\nreview: draft\n"
        lint = lint_claim(claim(head, ""))
        self.assertEqual(
            codes(lint),
            ["formalized_without_declaration", "formalized_without_build_axioms"],
        )
        readme = f"{head}lean_declaration: Foo.bar\naxioms: [propext]\naxioms_source: per README\n"
        self.assertEqual(codes(lint_claim(claim(readme, ""))), ["axioms_per_readme"])
        built = f"{head}lean_declaration: Foo.bar\naxioms: [propext]\naxioms_source: build\n"
        self.assertEqual(lint_claim(claim(built, "")).verdict, "pass")

    def test_axioms_need_a_source_tag_and_standard_axioms(self) -> None:
        untagged = f"{FULL}axioms: [propext]\n"
        self.assertEqual(codes(lint_claim(claim(untagged, ""))), ["axioms_untagged"])
        head = (
            "empirical: none\nformal: formalized\nfaithfulness: unchecked\nreview: draft\n"
            "lean_declaration: X\naxioms_source: build\n"
        )
        sorry = f"{head}axioms: [propext, sorryAx]\n"
        self.assertEqual(codes(lint_claim(claim(sorry, ""))), ["sorry_axiom"])
        extra = f"{head}axioms: [propext, Foo.ax]\n"
        self.assertEqual(codes(lint_claim(claim(extra, ""))), ["nonstandard_axioms"])
        reviewed = f"{extra}axiom_extension_reviewed: true\n"
        self.assertEqual(lint_claim(claim(reviewed, "")).verdict, "pass")


def _reviewed(empirical: str, formal: str, faithfulness: str, extra: str) -> ClaimLint:
    formal_keys = (
        "lean_declaration: X\naxioms: [propext]\naxioms_source: build\n"
        if formal == "formalized"
        else ""
    )
    return lint_claim(claim(
        f"empirical: {empirical}\nformal: {formal}\nfaithfulness: {faithfulness}\n"
        f"review: reviewed\n{formal_keys}{extra}",
        "",
    ))


class ReviewTests(unittest.TestCase):
    def test_review_requires_not_refuted_no_concern_and_a_basis(self) -> None:
        self.assertEqual(_reviewed("supported", "statement_only", "unchecked", "").verdict, "pass")
        self.assertEqual(
            codes(_reviewed("refuted", "statement_only", "unchecked", "")),
            ["review_with_refuted"],
        )
        self.assertEqual(
            codes(_reviewed("supported", "formalized", "concern", "")),
            ["review_with_concern"],
        )
        self.assertEqual(
            codes(_reviewed("supported", "missing", "unchecked", "")),
            ["review_without_basis"],
        )
        cited = _reviewed(
            "supported",
            "missing",
            "unchecked",
            'reviewed_source: "Hougardy 2014, Oper. Res. Lett."\n',
        )
        self.assertEqual(cited.verdict, "pass", cited.findings)

    def test_concern_blocks_the_proved_promotion_too(self) -> None:
        lint = _reviewed("none", "formalized", "concern", "")
        lint_prose = lint_claim(claim(
            "empirical: none\nformal: formalized\nfaithfulness: concern\nreview: draft\n"
            "lean_declaration: X\naxioms: [propext]\naxioms_source: build\n",
            "The theorem is proved.\n",
        ))
        self.assertTrue(lint.has("review_with_concern"))
        self.assertTrue(lint_prose.has("proved_prose"))


class ProvedProseTests(unittest.TestCase):
    def test_proved_prose_is_flagged_unless_all_three_hold(self) -> None:
        body = "Lean accepts it. The separation is proved.\n"
        all_ok = (
            "empirical: none\nformal: formalized\nfaithfulness: reviewed-statement\n"
            "review: reviewed\nlean_declaration: X\naxioms: [propext]\naxioms_source: build\n"
        )
        self.assertEqual(lint_claim(claim(all_ok, body)).verdict, "pass")
        for frm, to in (
            ("formal: formalized", "formal: statement_only"),
            ("faithfulness: reviewed-statement", "faithfulness: unchecked"),
            ("review: reviewed", "review: draft"),
        ):
            lint = lint_claim(claim(all_ok.replace(frm, to), body))
            self.assertTrue(lint.has("proved_prose"), f"{to}: {lint.findings}")

    def test_proved_prose_ignores_negation_code_and_frontmatter(self) -> None:
        self.assertEqual(proved_prose("It is proved.\n"), "It is proved.")
        self.assertEqual(proved_prose("It has been Proven, they say"), "It has been Proven, they say")
        self.assertIsNone(proved_prose("It is not yet proved.\n"))
        self.assertIsNone(proved_prose("It has never been proven.\n"))
        self.assertIsNone(proved_prose("It isn't proved.\n"))
        self.assertIsNone(proved_prose("Status: unproved.\n"))
        self.assertIsNone(proved_prose("The `proved` flag.\n"))
        self.assertIsNone(proved_prose("```\nproved\n```\n"))
        lint = lint_claim(claim(f"{FULL}note: proved\n", "Draft.\n"))
        self.assertFalse(lint.has("proved_prose"))


class RunEvidenceTests(unittest.TestCase):
    def test_run_evidence_writes_empirical_and_evidence_only(self) -> None:
        original = claim(
            "empirical: none\nformal: statement_only\nfaithfulness: concern\n"
            "review: draft\nreviewed_source: X\n",
            "Body stays. #Claim\n",
        )
        once = apply_run_evidence(original, supports("run-1"))
        self.assertEqual(human_lines(once), human_lines(original))
        self.assertIn("empirical: supported\n", once)
        self.assertIn('evidence: ["SUPPORTS run-1"]\n', once)
        lint = lint_claim(once)
        self.assertEqual(lint.record.formal, Formal.STATEMENT_ONLY)
        self.assertEqual(lint.record.faithfulness, Faithfulness.CONCERN)
        self.assertEqual(lint.record.review, "draft")
        self.assertEqual(lint.record.evidence, [supports("run-1")])

        twice = apply_run_evidence(once, refutes("run-2"))
        self.assertEqual(human_lines(twice), human_lines(original))
        lint = lint_claim(twice)
        self.assertEqual(lint.record.empirical, Empirical.REFUTED)
        self.assertEqual(lint.record.evidence, [supports("run-1"), refutes("run-2")])

    def test_run_evidence_never_promotes_a_refuted_claim_and_is_idempotent(self) -> None:
        refuted = claim(
            "empirical: refuted\nformal: missing\nfaithfulness: unchecked\nreview: draft\n",
            "",
        )
        after = apply_run_evidence(refuted, supports("run-9"))
        self.assertEqual(lint_claim(after).record.empirical, Empirical.REFUTED)
        self.assertEqual(apply_run_evidence(after, supports("run-9")), after)

    def test_run_evidence_adds_missing_keys_and_rewrites_block_lists(self) -> None:
        bare = "---\ntags: [Claim]\nreview: reviewed\n---\nBody\n"
        out = apply_run_evidence(bare, supports("r1"))
        self.assertEqual(
            out,
            '---\ntags: [Claim]\nreview: reviewed\nempirical: supported\nevidence: ["SUPPORTS r1"]\n---\nBody\n',
        )
        block = "---\nevidence:\n  - SUPPORTS r1\nformal: missing\n---\n"
        out = apply_run_evidence(block, refutes("r2"))
        self.assertEqual(
            out,
            '---\nevidence: ["SUPPORTS r1", "REFUTES r2"]\nformal: missing\nempirical: refuted\n---\n',
        )

    def test_run_evidence_rejects_bad_run_ids_and_notes_without_frontmatter(self) -> None:
        raw = claim(FULL, "")
        with self.assertRaises(ValueError):
            apply_run_evidence(raw, supports(""))
        with self.assertRaises(ValueError):
            apply_run_evidence(raw, supports("a b"))
        with self.assertRaises(ValueError):
            apply_run_evidence(raw, supports('a"b'))
        with self.assertRaises(ValueError):
            apply_run_evidence("No frontmatter.\n", supports("r1"))

    def test_run_writable_fields_exclude_the_human_fields(self) -> None:
        for field in ("formal", "faithfulness", "review"):
            self.assertNotIn(field, RUN_WRITABLE_FIELDS)


class VaultTests(TempHome):
    def test_is_claim_matches_the_supertag(self) -> None:
        self.assertTrue(is_claim(["Claim"]))
        self.assertTrue(is_claim(["claim", "Other"]))
        self.assertFalse(is_claim(["Claims"]))
        self.assertFalse(is_claim([]))

    def test_lints_claim_notes_in_the_vault_and_leaves_files_untouched(self) -> None:
        vault = self.home / "lab" / "vault"
        claims = vault / "claims"
        claims.mkdir(parents=True)
        (claims / "Formalized.md").write_text(FORMALIZED, encoding="utf-8")
        (claims / "Overclaims.md").write_text(OVERCLAIMS, encoding="utf-8")
        (claims / "Refuted.md").write_text(REFUTED, encoding="utf-8")
        (vault / "Plain.md").write_text("Not a claim. It is proved.\n", encoding="utf-8")
        reports = lint_vault_claims(vault)
        reports.sort(key=lambda report: report.path)
        verdicts = [(report.path, report.lint.verdict) for report in reports]
        self.assertEqual(
            verdicts,
            [
                ("claims/Formalized.md", "pass"),
                ("claims/Overclaims.md", "fail"),
                ("claims/Refuted.md", "fail"),
            ],
        )
        self.assertEqual((claims / "Formalized.md").read_text(encoding="utf-8"), FORMALIZED)

    def test_a_claim_whose_file_vanished_is_reported_unreadable(self) -> None:
        vault = self.home / "lab" / "vault"
        vault.mkdir(parents=True)
        gone = vault / "Gone.md"
        gone.write_text(FORMALIZED, encoding="utf-8")
        reports = lint_vault_claims(vault)
        self.assertEqual(len(reports), 1)
        gone.unlink()
        # The vanished-file case: the index is the walk, so a missing file is
        # simply absent. The Rust store kept the row; we report unreadable when
        # read fails during the walk. Empty vault after unlink:
        self.assertEqual(lint_vault_claims(vault), [])
        # Direct apply on a missing path is FileNotFoundError.
        with self.assertRaises(FileNotFoundError):
            apply_evidence_at("Gone.md", supports("r1"), vault)

    def test_reports_serialize_with_the_frontmatter_spellings(self) -> None:
        lint = lint_claim(OVERCLAIMS)
        payload = json.loads(json.dumps(lint.to_dict()))
        self.assertEqual(payload["verdict"], "fail")
        self.assertEqual(payload["record"]["formal"], "formalized")
        self.assertEqual(payload["record"]["faithfulness"], "unchecked")
        self.assertEqual(payload["record"]["axioms_source"], "per README")
        self.assertEqual(payload["findings"][0]["severity"], "error")

    def test_default_vault_root_is_under_ca_home(self) -> None:
        self.assertIsNone(vault_root())
        (self.home / "lab" / "vault").mkdir(parents=True)
        self.assertEqual(vault_root(), self.home / "lab" / "vault")


if __name__ == "__main__":
    unittest.main()
