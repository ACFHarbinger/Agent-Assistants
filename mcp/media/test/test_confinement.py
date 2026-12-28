"""Path, prefix, colour, and input confinement for the media tools."""

from __future__ import annotations

from pathlib import Path

import pytest
from runtime import set_allowed_root
from video_ops import convert_to_ogv_impl, extract_frames_impl, make_contact_sheet_impl


@pytest.fixture
def workspace(tmp_path: Path):
    root = tmp_path / "ws"
    root.mkdir()
    set_allowed_root(root)
    try:
        yield root
    finally:
        set_allowed_root(None)


def test_extract_frames_prefix_cannot_leave_the_output_dir(workspace: Path) -> None:
    video = workspace / "clip.mp4"
    video.write_bytes(b"not-a-video")
    out = workspace / "frames"
    result = extract_frames_impl(str(video), str(out), prefix="../escape_")
    assert result["ok"] is False
    assert "prefix" in result["error"]


def test_contact_sheet_rejects_an_unsafe_background(workspace: Path) -> None:
    src = workspace / "clip.mp4"
    src.write_bytes(b"not-a-video")
    result = make_contact_sheet_impl(
        str(src), str(workspace / "sheet.png"), background="black:x=1"
    )
    assert result["ok"] is False
    assert "background" in result["error"]


def test_convert_to_ogv_confines_the_input(workspace: Path, tmp_path: Path) -> None:
    outside = tmp_path / "outside.mp4"
    outside.write_bytes(b"nope")
    result = convert_to_ogv_impl(str(outside), str(workspace / "out.ogv"))
    assert result["ok"] is False
    assert "escapes" in result["error"]
