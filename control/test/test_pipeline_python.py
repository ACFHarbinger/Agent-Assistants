"""Tests for :mod:`src.shared.pipeline_python` and its callers' interpreter choice."""

from __future__ import annotations

import os
import subprocess
import sys
import unittest
from pathlib import Path
from unittest.mock import patch

from src.dashboard.research.runs.paths import style_python
from src.shared import pipeline_python
from src.shared.pipeline_python import resolve_pipeline_python
from src.supervise.broker import pipeline_command

CONTROL = Path(__file__).resolve().parents[1]
_OVERRIDES = ("ROGUE_PLAY_PIPELINE_PYTHON", "ROGUE_PLAY_STYLE_PYTHON")


class ResolvePipelinePythonTests(unittest.TestCase):
    def setUp(self) -> None:
        env = patch.dict(os.environ)
        env.start()
        self.addCleanup(env.stop)
        for key in _OVERRIDES:
            os.environ.pop(key, None)

    def test_env_override_wins(self) -> None:
        try:
            import numpy  # noqa: F401
            import PIL  # noqa: F401
        except ImportError:
            self.skipTest("Pillow or NumPy not installed in this interpreter")
        os.environ["ROGUE_PLAY_PIPELINE_PYTHON"] = sys.executable
        self.assertEqual(resolve_pipeline_python(), sys.executable)

    def test_resolved_interpreter_runs_the_probe(self) -> None:
        resolved = resolve_pipeline_python(probe="import json")
        probe = subprocess.run([resolved, "-c", "import json"], check=False)
        self.assertEqual(probe.returncode, 0, resolved)

    def test_a_candidate_that_fails_the_probe_is_skipped(self) -> None:
        os.environ["ROGUE_PLAY_PIPELINE_PYTHON"] = "/first/python"
        os.environ["ROGUE_PLAY_STYLE_PYTHON"] = "/second/python"
        with patch.object(
            pipeline_python, "_imports", lambda _probe, python: python == "/second/python"
        ):
            self.assertEqual(resolve_pipeline_python(), "/second/python")

    def test_falls_back_to_this_interpreter_when_nothing_passes(self) -> None:
        with patch.object(pipeline_python, "_imports", return_value=False):
            self.assertEqual(resolve_pipeline_python(), sys.executable)

    def test_style_python_prefers_its_override_without_probing(self) -> None:
        os.environ["ROGUE_PLAY_STYLE_PYTHON"] = "/style/python"
        with patch.object(pipeline_python, "_imports") as probe:
            self.assertEqual(style_python(), "/style/python")
        probe.assert_not_called()

    def test_style_python_resolves_when_unset(self) -> None:
        with patch.object(pipeline_python, "_imports", return_value=False):
            self.assertEqual(style_python(), sys.executable)

    def test_pipeline_command_prefers_its_override_without_probing(self) -> None:
        os.environ["ROGUE_PLAY_PIPELINE_PYTHON"] = "/pipeline/python"
        with patch.object(pipeline_python, "_imports") as probe:
            self.assertEqual(pipeline_command(), ["/pipeline/python", "-m", "pipeline.src"])
        probe.assert_not_called()

    def test_bench_job_run_by_path_finds_this_checkouts_resolver(self) -> None:
        # -I -S: no PYTHONPATH and no site-packages, so no installed ``src`` can answer.
        code = (
            "import runpy, sys\n"
            "runpy.run_path(sys.argv[1], run_name='bench_job')\n"
            "print(sys.modules['src.shared.pipeline_python'].__file__)\n"
        )
        job = CONTROL / "src" / "dashboard" / "bench" / "job.py"
        run = subprocess.run(
            [sys.executable, "-I", "-S", "-B", "-c", code, str(job)],
            capture_output=True,
            text=True,
            timeout=60,
            check=False,
        )
        self.assertEqual(run.returncode, 0, run.stderr)
        self.assertEqual(
            Path(run.stdout.strip()).resolve(), CONTROL / "src" / "shared" / "pipeline_python.py"
        )


if __name__ == "__main__":
    unittest.main()
