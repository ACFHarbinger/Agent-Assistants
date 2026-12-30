"""Load Cross's player file and answer fight observations. Does not choose for him."""

from __future__ import annotations

import importlib.util
import json
import sys
from pathlib import Path


def _load(path: Path):
    spec = importlib.util.spec_from_file_location("cross_bot_arena_player", path)
    if spec is None or spec.loader is None:
        raise RuntimeError(f"cannot load player file {path}")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    choose = getattr(module, "choose", None)
    if not callable(choose):
        raise TypeError("player file must define choose(observation)")
    return choose


def main(argv: list[str]) -> int:
    if len(argv) != 2:
        print("usage: bot_arena_player.py PLAYER.py", file=sys.stderr)
        return 2
    choose = _load(Path(argv[1]))
    for raw in sys.stdin:
        line = raw.strip()
        if not line:
            continue
        observation = json.loads(line)
        if observation.get("type") == "end":
            return 0
        action = choose(observation)
        sys.stdout.write(json.dumps(action, separators=(",", ":")) + "\n")
        sys.stdout.flush()
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
