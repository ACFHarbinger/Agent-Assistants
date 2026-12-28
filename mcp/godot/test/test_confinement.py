"""Godot res:// joins, sprite prefixes, and glob confinement."""

from __future__ import annotations

from pathlib import Path

import pytest
from PIL import Image
from godot_project import godot_inspect_project_impl
from runtime import resolve_res_path, set_allowed_root
from spritesheet import pack_spritesheet_impl, slice_spritesheet_impl


@pytest.fixture
def workspace(tmp_path: Path):
    root = tmp_path / "ws"
    root.mkdir()
    set_allowed_root(root)
    try:
        yield root
    finally:
        set_allowed_root(None)


def test_res_join_cannot_become_an_absolute_escape(workspace: Path) -> None:
    with pytest.raises(ValueError, match="project root"):
        resolve_res_path(workspace, "res:///etc/passwd")
    with pytest.raises(ValueError, match=r"\.\."):
        resolve_res_path(workspace, "res://../secret.tscn")


def test_inspect_does_not_treat_res_absolute_as_host_path(workspace: Path) -> None:
    (workspace / "project.godot").write_text(
        '[application]\nconfig/name="x"\nrun/main_scene="res:///etc/passwd"\n',
        encoding="utf-8",
    )
    result = godot_inspect_project_impl(str(workspace))
    assert result["ok"] is True
    assert result["broken_reference_count"] >= 1
    assert all(item["expected_file"] != "/etc/passwd" for item in result["broken_references"])


def test_sprite_prefix_and_glob_stay_inside(workspace: Path, tmp_path: Path) -> None:
    sheet = workspace / "sheet.png"
    Image.new("RGBA", (2, 2), (255, 0, 0, 255)).save(sheet)
    sliced = slice_spritesheet_impl(
        str(sheet), str(workspace / "out"), columns=1, rows=1, prefix="../x"
    )
    assert sliced["ok"] is False
    outside = tmp_path / "leak.png"
    outside.write_bytes(sheet.read_bytes())
    frames = workspace / "frames"
    frames.mkdir()
    (frames / "a.png").symlink_to(outside)
    packed = pack_spritesheet_impl(
        str(workspace / "packed.png"), input_dir=str(frames), pattern="*.png"
    )
    assert packed["ok"] is False
