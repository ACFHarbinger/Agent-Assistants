"""Routes for the provenance evidence join. Uses a disposable host fixture."""

from __future__ import annotations

import json
from pathlib import Path

import pytest
from PIL import Image
from PIL.PngImagePlugin import PngInfo
from src.dashboard import provenance_join
from src.shared.errors import JobError
from src.shared.request import Request

from rp_host import needs_host

CHECKPOINT = "Illustrious-XL-v2.0.safetensors"
PROMPT = {
    "1": {"class_type": "CheckpointLoaderSimple", "inputs": {"ckpt_name": CHECKPOINT}},
    "6": {"class_type": "PrimitiveStringMultiline", "inputs": {"value": "duelist, ink wash"}},
    "8": {"class_type": "CLIPTextEncode", "inputs": {"text": ["6", 0], "clip": ["1", 1]}},
    "9": {"class_type": "CLIPTextEncode", "inputs": {"text": "blurry", "clip": ["1", 1]}},
    "10": {"class_type": "EmptyLatentImage", "inputs": {"width": 832, "height": 1216}},
    "12": {
        "class_type": "KSampler",
        "inputs": {
            "seed": 11,
            "steps": 30,
            "cfg": 5.5,
            "sampler_name": "euler_ancestral",
            "scheduler": "normal",
            "denoise": 1.0,
            "model": ["1", 0],
            "positive": ["8", 0],
            "negative": ["9", 0],
            "latent_image": ["10", 0],
        },
    },
}


def _png(path: Path) -> Path:
    info = PngInfo()
    info.add_text("prompt", json.dumps(PROMPT))
    Image.new("RGB", (8, 6), color=(10, 20, 30)).save(path, pnginfo=info)
    return path


def _request(image: str) -> Request:
    return Request(args=(), query={"image": [image]})


@needs_host("host/src/provenance/evidence_join.py")
def test_join_and_preview_queue_nothing(tmp_path, monkeypatch):
    image = _png(tmp_path / "sample_seed_47.png")
    monkeypatch.setattr(provenance_join, "repo_root", lambda: tmp_path)
    (tmp_path / "game" / "art").mkdir(parents=True)
    (tmp_path / "pipeline" / "data" / "comfyui").mkdir(parents=True)
    (tmp_path / "game" / "art" / "ai-register.csv").write_text(
        "file,model,version,licence,licence_url,seed,prompt_file,date,use,notes\n",
        encoding="utf-8",
    )
    (tmp_path / "pipeline" / "data" / "comfyui" / "provenance.jsonl").write_text("", encoding="utf-8")
    joined = provenance_join.join_image(_request(str(image)))
    assert joined["queued"] is False
    guessed = [link for link in joined["links"] if link["strength"] == "guessed"]
    assert any(link["value"] == 47 and link["as_fact"] is False for link in guessed)
    assert joined["facts"]["seed"]["value"] == 11
    preview = provenance_join.preview_rerun(_request(str(image)))
    assert preview["queued"] is False
    assert preview["matches_original"] is True
    assert preview["submission"]["seed"] == 11


@needs_host("host/src/provenance/evidence_join.py")
def test_missing_image_is_404(tmp_path, monkeypatch):
    monkeypatch.setattr(provenance_join, "repo_root", lambda: tmp_path)
    with pytest.raises(JobError) as caught:
        provenance_join.join_image(_request(str(tmp_path / "missing.png")))
    assert caught.value.status == 404
