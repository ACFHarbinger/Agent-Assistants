"""HITL bot arena (#651): load a fixture player, run a match, never author the player."""

from __future__ import annotations

import os
from pathlib import Path

import pytest
from src.dashboard import bot_arena
from src.shared.errors import JobError

_FIXTURE = '''\
def choose(observation):
    for action in observation.get("legal_actions") or []:
        if action.get("kind") == "play_card":
            return action
    return {"kind": "end_turn", "hand_index": 0, "target_index": 0}
'''


@pytest.fixture
def arena_env(tmp_path, monkeypatch):
    data = tmp_path / "data"
    data.mkdir()
    monkeypatch.setenv("ROGUE_PLAY_DATA", str(data))
    monkeypatch.setenv("CA_HOME", str(data / "ca"))
    players = data / "dashboard" / "bot_arena" / "players"
    players.mkdir(parents=True)
    fixture = players / "fixture_player.py"
    fixture.write_text(_FIXTURE, encoding="utf-8")
    return fixture


def test_catalog_lists_fixture_and_does_not_author_player(arena_env):
    catalog = bot_arena.catalog()
    assert catalog["authors_player"] is False
    assert "never writes" in catalog["notice"].lower() or "never writes" in catalog["notice"]
    names = [row["name"] for row in catalog["players"]]
    assert "fixture_player.py" in names
    assert "greedy" in catalog["bots"]


def test_match_runs_fixture_player(arena_env, monkeypatch):
    if bot_arena.find_rp_sim(bot_arena._host_root()) is None:
        monkeypatch.setenv("BOT_ARENA_MOCK", "1")
    result = bot_arena.run_match({
        "player": str(arena_env),
        "bot": "greedy",
        "encounter": "sample_encounter.json",
        "seed": 1,
    })
    assert result["authors_player"] is False
    assert result["player"]["outcome"] in {"win", "loss", "timeout"}
    assert result["player_path"].endswith("fixture_player.py")
    if os.environ.get("BOT_ARENA_MOCK") == "1" or result["engine"] == "mock":
        assert result["engine"] == "mock"
        assert "mock" in (result["player"].get("note") or result["player"].get("engine") or "mock")


def test_match_refuses_missing_player(arena_env):
    with pytest.raises(JobError):
        bot_arena.run_match({"player": str(arena_env) + ".missing", "bot": "greedy", "seed": 1})


def test_match_refuses_non_python_player(arena_env, tmp_path):
    other = tmp_path / "notes.txt"
    other.write_text("not a player\n", encoding="utf-8")
    with pytest.raises(JobError):
        bot_arena.run_match({"player": str(other), "bot": "greedy", "seed": 1})


def test_catalog_has_no_generated_player_source(arena_env):
    catalog = bot_arena.catalog()
    blob = str(catalog)
    assert "def choose" not in blob
    source = Path(bot_arena.__file__).read_text(encoding="utf-8")
    assert "def choose" not in source


def test_wilson_interval_bounds():
    empty = bot_arena.wilson_interval(0, 0)
    assert empty["total"] == 0 and empty["low"] == 0.0 and empty["high"] == 0.0
    zero = bot_arena.wilson_interval(0, 10)
    assert zero["rate"] == 0.0 and 0.0 <= zero["low"] <= zero["high"] < 0.35
    full = bot_arena.wilson_interval(10, 10)
    assert full["rate"] == 1.0 and 0.65 < full["low"] <= full["high"] <= 1.0
    half = bot_arena.wilson_interval(5, 10)
    assert half["rate"] == 0.5 and 0.2 < half["low"] < 0.5 < half["high"] < 0.8


def test_multi_seed_series_and_replay_determinism(arena_env, monkeypatch):
    monkeypatch.setenv("BOT_ARENA_MOCK", "1")
    first = bot_arena.run_match({
        "player": str(arena_env),
        "bot": "greedy",
        "encounter": "sample_encounter.json",
        "seed": 10,
        "games": 4,
    })
    assert first["games"] == 4
    assert first["seeds"] == [10, 11, 12, 13]
    assert len(first["matches"]) == 4
    assert first["player_summary"]["total"] == 4
    assert first["player_summary"]["wins"] == 4
    assert first["player_summary"]["confidence"] == 0.95
    assert first["player_summary"]["low"] < first["player_summary"]["high"]

    replay = bot_arena.run_match({
        "player": str(arena_env),
        "bot": "greedy",
        "encounter": "sample_encounter.json",
        "seeds": first["seeds"],
    })
    assert replay["seeds"] == first["seeds"]
    assert replay["player_summary"] == first["player_summary"]
    assert [m["player"]["outcome"] for m in replay["matches"]] == [
        m["player"]["outcome"] for m in first["matches"]
    ]


def test_invalid_seeds_and_games_rejected(arena_env):
    for bad in ({"games": 0}, {"games": 201}, {"seeds": []}, {"seeds": [-1]}, {"seeds": ["a"]}):
        with pytest.raises(JobError):
            bot_arena.run_match({"player": str(arena_env), "bot": "greedy", **bad})


def test_example_stub_is_trivial_and_runnable(arena_env, tmp_path, monkeypatch):
    monkeypatch.setenv("BOT_ARENA_MOCK", "1")
    stub = Path(bot_arena.__file__).with_name("bot_arena_stub.py.example")
    assert stub.is_file()
    text = stub.read_text(encoding="utf-8")
    assert "play_card" in text and "end_turn" in text
    assert "def choose" in text
    # Copy to a .py player file and confirm it runs cleanly through the harness.
    copied = tmp_path / "copied_stub.py"
    copied.write_text(text, encoding="utf-8")
    result = bot_arena.run_match({
        "player": str(copied),
        "bot": "greedy",
        "encounter": "sample_encounter.json",
        "seed": 1,
    })
    assert result["player"]["outcome"] in {"win", "loss", "timeout"}
    assert bot_arena.catalog()["stub_path"].endswith("bot_arena_stub.py.example")
