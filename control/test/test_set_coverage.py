"""Coverage of a curation set, counted apart for kept, rejected and unreviewed work (M-CA-09)."""

from __future__ import annotations

import json

from controllers import tools_dispatch
from rp_host import package

pytest = package("pytest")
from src.artlab.png_edit import encode_png
from src.dashboard.review import set_coverage, sets
from src.shared.errors import JobError


def _png(value: int, side: int = 4) -> bytes:
    return encode_png(side, side, 3, [bytearray([value] * (3 * side)) for _ in range(side)])


def _four_files() -> str:
    """Kept A and a documented crop B of A, an exact copy of A in inbox, a different C in rejected."""
    set_id = sets.create_set("four files")["id"]
    sets.add_image(set_id, _png(10, 8), "a.png")
    sets.add_image(set_id, _png(10, 4), "b.png")
    sets.add_image(set_id, _png(10, 8), "a-copy.png")
    sets.add_image(set_id, _png(200, 8), "c.png")
    sets.move_image(set_id, "a.png", "kept")
    sets.move_image(set_id, "b.png", "kept")
    sets.move_image(set_id, "c.png", "rejected")
    sets.set_crop_of(set_id, "b.png", "a.png")
    return set_id


def test_four_file_case() -> None:
    report = sets.diversity(_four_files())
    assert report["images"] == 4
    assert report["unique_sha"] == 3
    kept = report["areas"]["kept"]
    assert kept["files"] == 2
    assert kept["unique_sha"] == 2
    assert kept["families"] == {"documented": 1, "unresolved": 0}
    assert report["known_comparisons"] == 0


def test_without_the_crop_evidence_family_membership_is_unresolved() -> None:
    set_id = _four_files()
    sets.set_crop_of(set_id, "b.png", None)
    kept = sets.diversity(set_id)["areas"]["kept"]
    assert kept["unique_sha"] == 2
    assert kept["families"] == {"documented": 0, "unresolved": 2}


def test_hashes_and_files_are_not_pooled_between_areas() -> None:
    areas = sets.diversity(_four_files())["areas"]
    assert {name: area["files"] for name, area in areas.items()} == {
        "kept": 2, "rejected": 1, "inbox": 1}
    assert {name: area["unique_sha"] for name, area in areas.items()} == {
        "kept": 2, "rejected": 1, "inbox": 1}
    assert areas["rejected"]["families"] == {"documented": 0, "unresolved": 1}


def test_a_tag_on_a_rejected_attempt_never_covers_that_pose() -> None:
    set_id = _four_files()
    sets.set_tags(set_id, "c.png", ["sitting"])
    sets.set_tags(set_id, "a-copy.png", ["kneeling"])
    report = sets.diversity(set_id)
    assert report["tags"] == {}
    assert report["areas"]["kept"]["tags"] == {}
    assert report["areas"]["rejected"]["tags"] == {"sitting": 1}
    assert report["areas"]["inbox"]["tags"] == {"kneeling": 1}
    sets.move_image(set_id, "c.png", "kept")
    assert sets.diversity(set_id)["tags"] == {"sitting": 1}


def test_drafts_have_their_own_column_and_add_no_coverage() -> None:
    set_id = _four_files()
    folder = sets._folder(set_id)
    meta = sets._load_meta(folder, "a.png")
    meta["draft_tags"] = ["running", "front view"]
    sets._save_meta(folder, "a.png", meta)
    report = sets.diversity(set_id)
    assert report["tags"] == {}
    assert report["areas"]["kept"]["draft_tags"] == {"front view": 1, "running": 1}
    sets.set_tags(set_id, "a.png", ["front view"])
    report = sets.diversity(set_id)
    assert report["tags"] == {"front view": 1}
    assert report["areas"]["kept"]["draft_tags"] == {"front view": 1, "running": 1}


def test_editing_text_changes_the_summary_without_creating_an_image() -> None:
    set_id = _four_files()
    sets.set_caption(set_id, "a.png", "a new caption")
    sets.set_tags(set_id, "a.png", ["front view"])
    report = sets.diversity(set_id)
    assert report["tags"] == {"front view": 1}
    assert (report["images"], report["unique_sha"]) == (4, 3)


def test_an_exact_copy_inside_kept_adds_a_file_and_no_view() -> None:
    set_id = _four_files()
    sets.set_tags(set_id, "a.png", ["front view"])
    sets.set_tags(set_id, "a-copy.png", ["front view"])
    sets.move_image(set_id, "a-copy.png", "kept")
    kept = sets.diversity(set_id)["areas"]["kept"]
    assert (kept["files"], kept["unique_sha"]) == (3, 2)
    assert kept["tags"] == {"front view": 1}


def test_an_exact_copy_cannot_be_recorded_as_a_crop() -> None:
    set_id = _four_files()
    with pytest.raises(JobError, match="same bytes"):
        sets.set_crop_of(set_id, "a-copy.png", "a.png")
    with pytest.raises(JobError, match="itself"):
        sets.set_crop_of(set_id, "a.png", "a.png")
    with pytest.raises(JobError, match="unknown image"):
        sets.set_crop_of(set_id, "a.png", "missing.png")


def test_comparisons_come_only_from_logged_reviews() -> None:
    set_id = _four_files()
    images = {image["name"]: image["sha256"] for image in sets.get_set(set_id)["images"]}
    a, c = images["a.png"], images["c.png"]
    log = sets.data_root() / "dashboard" / "best_of_four" / "picks.jsonl"
    log.parent.mkdir(parents=True, exist_ok=True)
    together = {"candidates": [{"image_sha256": value} for value in (a, c, "e" * 64, "f" * 64)]}
    alone = {"candidates": [{"image_sha256": value} for value in (a, a, "e" * 64, "f" * 64)]}
    log.write_text("\n".join([json.dumps(together), json.dumps(alone), "not json", "[]",
                              json.dumps({"candidates": "no"})]) + "\n", encoding="utf-8")
    assert sets.diversity(set_id)["known_comparisons"] == 1


def test_report_refuses_a_bucket_it_does_not_know() -> None:
    with pytest.raises(ValueError, match="bucket"):
        set_coverage.report([{"bucket": "maybe", "sha256": "a" * 64}])


def test_cli_coverage_reads_a_records_file(tmp_path, capsys) -> None:
    records = tmp_path / "records.json"
    records.write_text(json.dumps([
        {"bucket": "kept", "sha256": "a" * 64, "tags": ["front view"]},
        {"bucket": "inbox", "sha256": "b" * 64, "tags": ["sitting"]},
    ]), encoding="utf-8")
    code = tools_dispatch.main(["datasets", "--json", "coverage", str(records)])
    report = json.loads(capsys.readouterr().out)
    assert code == 0
    assert report["tags"] == {"front view": 1}
    assert report["areas"]["inbox"]["tags"] == {"sitting": 1}


def test_cli_coverage_refuses_a_malformed_records_file(tmp_path, capsys) -> None:
    records = tmp_path / "records.json"
    records.write_text("{}", encoding="utf-8")
    code = tools_dispatch.main(["datasets", "coverage", str(records)])
    assert code == 2
    assert "list" in capsys.readouterr().err


def test_cli_crop_of_records_and_clears_the_link(capsys) -> None:
    set_id = _four_files()
    assert tools_dispatch.main(["datasets", "crop-of", set_id, "b.png", "--clear"]) == 0
    assert sets.diversity(set_id)["areas"]["kept"]["families"]["unresolved"] == 2
    assert tools_dispatch.main(["datasets", "crop-of", set_id, "b.png", "a.png"]) == 0
    assert sets.diversity(set_id)["areas"]["kept"]["families"]["documented"] == 1
    assert tools_dispatch.main(["datasets", "crop-of", set_id, "b.png"]) == 2
    capsys.readouterr()
