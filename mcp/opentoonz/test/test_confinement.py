"""OpenToonz scene reads and render argv stay inside the workspace."""

from __future__ import annotations

from pathlib import Path

import pytest
from app_link import LinkError
from link import MAX_SCENE_BYTES, OpenToonzLink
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


def test_scene_info_rejects_a_path_outside_the_workspace(workspace: Path, tmp_path: Path) -> None:
    outside = tmp_path / "secret.tnz"
    outside.write_text("<scene frameCount='1'/>", encoding="utf-8")
    link = OpenToonzLink("opentoonz", False)
    with pytest.raises(LinkError, match="escapes"):
        link.request("scene_info", {"path": str(outside)})


def test_scene_info_caps_the_read(workspace: Path) -> None:
    scene = workspace / "huge.tnz"
    scene.write_bytes(b"x" * (MAX_SCENE_BYTES + 1))
    link = OpenToonzLink("opentoonz", False)
    with pytest.raises(LinkError, match="larger than"):
        link.request("scene_info", {"path": str(scene)})


def test_render_confines_scene_and_output_paths(workspace: Path, tmp_path: Path) -> None:
    outside = tmp_path / "outside.tnz"
    outside.write_text("x", encoding="utf-8")
    link = OpenToonzLink("/bin/true", True)
    with pytest.raises(LinkError, match="escapes"):
        link.request("render", {"args": ["-render", str(outside)]})
