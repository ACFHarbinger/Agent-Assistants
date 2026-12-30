"""HITL bot arena (#651). Loads Cross's player file and runs a match. Never writes a player."""

from __future__ import annotations

import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

from src.shared.errors import JobError
from src.shared.paths import data_root

_BOTS = (
    "greedy",
    "mcts",
    "random",
    "greedy_blind",
    "greedy_meter",
    "greedy_both",
)
_NOTICE = (
    "Cross codes the player. This screen loads his file, runs a match, and shows the result. "
    "It never writes or fills in a player."
)


def _host_root() -> Path | None:
    try:
        from common.paths import repo_root
        root = repo_root()
    except (ImportError, OSError, RuntimeError):
        return None
    return root if (root / "game" / "data" / "cards").is_dir() else None


def _players_dir() -> Path:
    folder = data_root() / "dashboard" / "bot_arena" / "players"
    folder.mkdir(parents=True, exist_ok=True)
    return folder


def _work_dir() -> Path:
    folder = data_root() / "dashboard" / "bot_arena"
    folder.mkdir(parents=True, exist_ok=True)
    return folder


def _which_game_build(root: Path | None) -> Path | None:
    if root is None:
        return None
    for candidate in (root / "game" / "build" / "linux-debug", root / "game" / "build"):
        if (candidate / "rp_sim").is_file() or (candidate / "src" / "librules_core.a").is_file():
            return candidate
    git_file = root / ".git"
    if git_file.is_file():
        try:
            proc = subprocess.run(
                ["git", "-C", str(root), "rev-parse", "--git-common-dir"],
                capture_output=True, text=True, timeout=2, check=False,
            )
            if proc.returncode == 0:
                common = Path(proc.stdout.strip())
                if not common.is_absolute():
                    common = (root / common).resolve()
                sibling = common.parent
                for candidate in (sibling / "game" / "build" / "linux-debug", sibling / "game" / "build"):
                    if (candidate / "rp_sim").is_file() or (candidate / "src" / "librules_core.a").is_file():
                        return candidate
        except OSError:
            pass
    return None


def find_rp_sim(root: Path | None) -> Path | None:
    override = os.environ.get("RP_SIM")
    if override is not None:
        candidate = Path(override)
        return candidate if override and candidate.is_file() and os.access(candidate, os.X_OK) else None
    build = _which_game_build(root)
    if build is None:
        return None
    binary = build / "rp_sim"
    return binary if binary.is_file() and os.access(binary, os.X_OK) else None


_RULES_SOURCES = (
    "rules/core/json.cpp",
    "rules/core/catalog.cpp",
    "rules/core/catalog_parsers.cpp",
    "rules/combat/encounter.cpp",
    "rules/combat/relics.cpp",
    "rules/combat/rules_eval.cpp",
    "rules/combat/rules_effects.cpp",
    "rules/combat/rules_turns.cpp",
    "rules/combat/rules_state.cpp",
    "rules/combat/run.cpp",
    "rules/combat/shop.cpp",
    "rules/fight_replay.cpp",
    "rules/meta/profile.cpp",
    "rules/meta/hub.cpp",
    "rules/meta/payout.cpp",
    "rules/io/fs_reader.cpp",
    "rules/io/loaders.cpp",
)


def _rules_sources(root: Path | None) -> list[Path] | None:
    if root is None:
        return None
    src = root / "game" / "src"
    paths = [src / rel for rel in _RULES_SOURCES]
    if all(path.is_file() for path in paths):
        return paths
    return None


def _host_source() -> Path:
    return Path(__file__).with_name("bot_arena_host.cpp")


def _runner() -> Path:
    return Path(__file__).with_name("bot_arena_player.py")


def ensure_host(root: Path | None) -> Path | None:
    sources = _rules_sources(root)
    source = _host_source()
    if sources is None or root is None or not source.is_file():
        return None
    compiler = shutil.which("c++") or shutil.which("g++")
    if compiler is None:
        return None
    out = _work_dir() / "bot_arena_host"
    stamp = _work_dir() / "bot_arena_host.stamp"
    marker = ":".join(str(path.stat().st_mtime_ns) for path in [source, *sources])
    if out.is_file() and stamp.is_file() and stamp.read_text(encoding="utf-8") == marker:
        return out
    cmd = [
        compiler, "-std=c++20", "-O2", f"-I{root / 'game' / 'src'}",
        str(source), *[str(path) for path in sources], "-o", str(out),
    ]
    proc = subprocess.run(cmd, capture_output=True, text=True, timeout=120, check=False)
    if proc.returncode != 0 or not out.is_file():
        return None
    out.chmod(0o755)
    stamp.write_text(marker, encoding="utf-8")
    return out


def _safe_player(path_text: str) -> Path:
    if not path_text or not isinstance(path_text, str):
        raise JobError("player path is required")
    path = Path(path_text).expanduser()
    if not path.is_file():
        raise JobError(f"player file not found: {path}")
    if path.suffix != ".py":
        raise JobError("player file must be a .py file Cross wrote")
    return path.resolve()


def list_players() -> list[dict]:
    rows = []
    for path in sorted(_players_dir().glob("*.py")):
        rows.append({"name": path.name, "path": str(path)})
    return rows


def _encounters(root: Path | None) -> list[str]:
    if root is None:
        return ["sample_encounter.json"]
    folder = root / "game" / "data" / "encounters"
    if not folder.is_dir():
        return ["sample_encounter.json"]
    names = []
    sample = folder / "sample_encounter.json"
    if sample.is_file():
        names.append("sample_encounter.json")
    stage = folder / "stage_1"
    if stage.is_dir():
        for path in sorted(stage.glob("*.json"))[:8]:
            names.append(f"stage_1/{path.name}")
    return names or ["sample_encounter.json"]


def catalog() -> dict:
    root = _host_root()
    sim = find_rp_sim(root)
    host = ensure_host(root) if os.environ.get("BOT_ARENA_MOCK") != "1" else None
    mock = host is None
    return {
        "notice": _NOTICE,
        "authors_player": False,
        "players": list_players(),
        "players_dir": str(_players_dir()),
        "bots": list(_BOTS),
        "encounters": _encounters(root),
        "rp_sim_available": sim is not None,
        "rules_host_available": host is not None,
        "engine": "mock" if mock else "rules_core",
        "engine_status": (
            "mock match (rules sources or compiler missing)"
            if mock
            else "rules core host ready; rp_sim runs the built-in bot"
        ),
    }


def _run_rp_sim(sim: Path, root: Path, *, seed: int, bot: str, encounter: Path) -> dict:
    cards = root / "game" / "data" / "cards" / "p_a"
    deck = root / "game" / "data" / "decks" / "p_a_full.json"
    cmd = [
        str(sim), "--seed", str(seed), "--games", "1", "--policy", bot,
        "--encounter", str(encounter), "--cards", str(cards), "--deck", str(deck),
    ]
    proc = subprocess.run(cmd, capture_output=True, text=True, timeout=60, check=False)
    if proc.returncode != 0:
        raise JobError(proc.stderr.strip() or proc.stdout.strip() or f"rp_sim exit {proc.returncode}")
    game = None
    for line in proc.stdout.splitlines():
        line = line.strip()
        if not line:
            continue
        row = json.loads(line)
        if row.get("schema") == "rp-replay-header@1" or "outcome" not in row:
            continue
        game = row
    if game is None:
        raise JobError("rp_sim produced no game row")
    return {
        "engine": "rp_sim",
        "policy": bot,
        "outcome": game.get("outcome"),
        "turns": game.get("turns"),
        "player_hp": game.get("player_hp_end", game.get("player_hp")),
        "seed": game.get("seed", seed),
    }


def _mock_player_match(player: Path, seed: int) -> dict:
    observation = {
        "type": "decide",
        "turn": 1,
        "energy": 3,
        "player_hp": 40,
        "player_hp_max": 40,
        "block": 0,
        "allure": 0,
        "hand": [{"hand_index": 0, "id": "fixture", "cost": 1}],
        "enemies": [{"index": 0, "hp": 20, "hp_max": 20, "block": 0, "intent_amount": 6}],
        "legal_actions": [
            {"kind": "play_card", "hand_index": 0, "target_index": 0},
            {"kind": "end_turn", "hand_index": 0, "target_index": 0},
        ],
        "seed": seed,
    }
    proc = subprocess.run(
        [sys.executable, str(_runner()), str(player)],
        input=json.dumps(observation) + "\n{\"type\":\"end\"}\n",
        capture_output=True, text=True, timeout=10, check=False,
    )
    if proc.returncode != 0:
        raise JobError(proc.stderr.strip() or "player file failed to run")
    reply = proc.stdout.strip().splitlines()
    if not reply:
        raise JobError("player file returned no action")
    action = json.loads(reply[0])
    kind = action.get("kind") if isinstance(action, dict) else None
    if kind not in {"play_card", "end_turn"}:
        raise JobError("player file must return play_card or end_turn")
    return {
        "engine": "mock",
        "outcome": "win" if kind == "play_card" else "loss",
        "turns": 1,
        "player_hp": 40 if kind == "play_card" else 34,
        "actions": 1,
        "seed": seed,
        "note": "mock match: rules host libraries were missing",
    }


def _run_player_host(host: Path, root: Path, player: Path, *, seed: int, encounter: Path) -> dict:
    cmd = [
        str(host),
        "--seed", str(seed),
        "--cards", str(root / "game" / "data" / "cards" / "p_a"),
        "--deck", str(root / "game" / "data" / "decks" / "p_a_full.json"),
        "--encounter", str(encounter),
        "--player", str(player),
        "--python", sys.executable,
        "--runner", str(_runner()),
    ]
    proc = subprocess.run(cmd, capture_output=True, text=True, timeout=60, check=False)
    if proc.returncode != 0 and not proc.stdout.strip():
        raise JobError(proc.stderr.strip() or f"arena host exit {proc.returncode}")
    try:
        result = json.loads(proc.stdout.strip().splitlines()[-1])
    except (json.JSONDecodeError, IndexError) as exc:
        raise JobError(f"arena host produced no result: {exc}") from exc
    if not result.get("ok"):
        raise JobError(str(result.get("error") or "arena host failed"))
    return result


def run_match(payload: dict) -> dict:
    if not isinstance(payload, dict):
        raise JobError("match body must be a JSON object")
    player = _safe_player(str(payload.get("player") or ""))
    bot = str(payload.get("bot") or "greedy")
    if bot not in _BOTS:
        raise JobError("bot must be a built-in rp_sim policy")
    seed = payload.get("seed", 1)
    if isinstance(seed, bool) or not isinstance(seed, int) or seed < 0:
        raise JobError("seed must be a non-negative integer")
    encounter_name = str(payload.get("encounter") or "sample_encounter.json")
    root = _host_root()
    if root is None:
        raise JobError("bot arena needs the Rogue Play host checkout", 503)
    encounter = (root / "game" / "data" / "encounters" / encounter_name).resolve()
    encounters_root = (root / "game" / "data" / "encounters").resolve()
    try:
        encounter.relative_to(encounters_root)
    except ValueError as exc:
        raise JobError("encounter must stay under game/data/encounters") from exc
    if not encounter.is_file():
        raise JobError(f"encounter not found: {encounter_name}")

    force_mock = os.environ.get("BOT_ARENA_MOCK") == "1" or bool(payload.get("mock"))
    host = None if force_mock else ensure_host(root)
    if host is None:
        player_result = _mock_player_match(player, seed)
        engine = "mock"
    else:
        player_result = _run_player_host(host, root, player, seed=seed, encounter=encounter)
        engine = "rules_core"

    sim = None if force_mock else find_rp_sim(root)
    if sim is None:
        bot_result = {
            "engine": "mock",
            "policy": bot,
            "outcome": "unknown",
            "turns": None,
            "player_hp": None,
            "seed": seed,
            "note": "rp_sim binary missing; bot side mocked",
        }
    else:
        bot_result = _run_rp_sim(sim, root, seed=seed, bot=bot, encounter=encounter)

    return {
        "notice": _NOTICE,
        "authors_player": False,
        "player_path": str(player),
        "engine": engine,
        "player": player_result,
        "bot": bot_result,
        "encounter": encounter_name,
        "seed": seed,
    }
