"""Both control routes keep dry previews local and require literal JSON booleans."""

from __future__ import annotations

import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from rp_host import HOST, needs_host, needs_package
from src.dashboard import credit_calls
from src.shared.errors import JobError
from src.shared.request import Request


@needs_host("generation/src/api/client.py")
@needs_package("yaml", "PyYAML")  # the client imports pipeline's config
class CritiqueTests(unittest.TestCase):
    def test_false_string_never_selects_live(self) -> None:
        with (
            patch("generation.src.api.client.critique") as run,
            self.assertRaisesRegex(JobError, "JSON boolean"),
        ):
            credit_calls.critique(Request((), {}, {"live": "false"}))
        run.assert_not_called()

    def test_reference_refused_maps_to_registered_tier_message(self) -> None:
        """The route keeps the tier message without importing pipeline."""
        from pipeline.src.assets.jobs.ref_guard import ReferenceRefused

        refused = ReferenceRefused("unregistered still", reason="missing")
        payload = {"image": "art.png", "brief": "palette"}
        with (
            patch("generation.src.api.client.critique", side_effect=refused),
            self.assertRaises(JobError) as caught,
        ):
            credit_calls.critique(Request((), {}, payload))
        self.assertEqual(str(caught.exception), "image requires a registered T0 or T1 reference")
        self.assertIsNone(caught.exception.__cause__)

    def test_other_value_error_keeps_its_message(self) -> None:
        payload = {"image": "art.png", "brief": "palette"}
        with (
            patch("generation.src.api.client.critique", side_effect=ValueError("brief is empty")),
            self.assertRaises(JobError) as caught,
        ):
            credit_calls.critique(Request((), {}, payload))
        self.assertEqual(str(caught.exception), "brief is empty")

    def test_default_dry_and_typed_generation_controls(self) -> None:
        with patch("generation.src.api.client.critique", return_value={"live": False}) as run:
            payload = {"image": "art.png", "brief": "palette", "max_tokens": 40, "effort": "low"}
            self.assertEqual(credit_calls.critique(Request((), {}, payload)), {"live": False})
        options = run.call_args.kwargs
        self.assertEqual((options["live"], options["max_tokens"], options["effort"]),
                         (False, 40, "low"))
        self.assertEqual(options["root"], HOST)


class OtherHostTests(unittest.TestCase):
    def test_a_host_without_generation_answers_503(self) -> None:
        with tempfile.TemporaryDirectory() as root:
            with patch.object(credit_calls, "repo_root", return_value=Path(root)):
                for call in (credit_calls.balance, credit_calls.critique):
                    with self.assertRaises(JobError) as caught:
                        call(Request((), {}, {}))
                    self.assertEqual(caught.exception.status, 503)


if __name__ == "__main__":
    unittest.main()
