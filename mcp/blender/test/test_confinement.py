"""Headless Blender caller scripts stay gated and confined."""

from __future__ import annotations

from pathlib import Path

import pytest
from operations import run_blender_script_impl, set_allow_caller_scripts
from runtime import set_allowed_root


@pytest.fixture
def workspace(tmp_path: Path):
    root = tmp_path / "ws"
    root.mkdir()
    set_allowed_root(root)
    set_allow_caller_scripts(False)
    try:
        yield root
    finally:
        set_allow_caller_scripts(False)
        set_allowed_root(None)


def test_caller_scripts_are_refused_without_the_allow_gate(workspace: Path) -> None:
    result = run_blender_script_impl(script="print(1)")
    assert result["ok"] is False
    assert "--allow-run-python" in result["error"]


def test_script_path_cannot_escape_the_workspace(workspace: Path, tmp_path: Path) -> None:
    set_allow_caller_scripts(True)
    outside = tmp_path / "evil.py"
    outside.write_text("print(1)\n", encoding="utf-8")
    result = run_blender_script_impl(script_path=str(outside))
    assert result["ok"] is False
    assert "escapes" in result["error"]
