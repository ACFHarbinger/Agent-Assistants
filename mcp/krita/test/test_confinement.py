"""Krita batch suffix and glob confinement."""

from __future__ import annotations

from pathlib import Path

import pytest
from export import batch_export_impl
from runtime import set_allowed_root


@pytest.fixture
def workspace(tmp_path: Path):
    root = tmp_path / "ws"
    root.mkdir()
    set_allowed_root(root)
    try:
        yield root
    finally:
        set_allowed_root(None)


def _unused(**_kwargs):
    raise AssertionError("exporter should not run")


def test_batch_suffix_cannot_escape(workspace: Path) -> None:
    src = workspace / "in"
    src.mkdir()
    (src / "shot.kra").write_bytes(b"kra")
    result = batch_export_impl(
        str(src),
        str(workspace / "out"),
        suffix="/../../escape",
        merged_extractor=_unused,
        cli_exporter=_unused,
    )
    assert result["ok"] is False
    assert "suffix" in result["error"]


def test_batch_glob_stays_inside_the_input_dir(workspace: Path, tmp_path: Path) -> None:
    src = workspace / "in"
    src.mkdir()
    outside = tmp_path / "secret.kra"
    outside.write_bytes(b"secret")
    (src / "leak.kra").symlink_to(outside)
    result = batch_export_impl(
        str(src),
        str(workspace / "out"),
        glob_pattern="*.kra",
        merged_extractor=_unused,
        cli_exporter=_unused,
    )
    assert result["total"] == 0
    escaped = batch_export_impl(
        str(src),
        str(workspace / "out"),
        glob_pattern="../secret.kra",
        merged_extractor=_unused,
        cli_exporter=_unused,
    )
    assert escaped["ok"] is False
