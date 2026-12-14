#!/usr/bin/env python3
"""Sign-in, switch, log out and rejected tokens against a throwaway control server.

``account_session_test`` runs once per mode, each with its own temporary data root, home, bus
log and server on a spare loopback port. The keyring is off and the session bus unreachable,
so the real keyring is never touched. Afterwards the server's side is checked: who each bus
event is from, and that no request carried an account's token after the dashboard had
switched away from it. Tokens are never printed.
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
MODES = ("full", "override", "saved", "open", "unreachable")
MARK = "AA-TEST-EVENT"


def run_mode(binary: str, mode: str) -> int:
    base = Path(tempfile.mkdtemp(prefix="account_session_"))
    for key, sub in (
        ("ROGUE_PLAY_DATA", "data"), ("ROGUE_PLAY_HOT", "hot"), ("HOME", "home"),
        ("XDG_CONFIG_HOME", "config"), ("XDG_CACHE_HOME", "cache"), ("XDG_DATA_HOME", "share"),
        ("CA_HOME", "ca"),
    ):
        (base / sub).mkdir()
        os.environ[key] = str(base / sub)
    bus = base / "bus" / "events.jsonl"
    bus.parent.mkdir()
    os.environ["ROGUE_PLAY_BUS_LOG"] = os.environ["ROGUE_PLAY_BUS"] = str(bus)
    os.environ["ROGUE_PLAY_AGENT_BUS"] = str(base / "bus.md")
    os.environ["DBUS_SESSION_BUS_ADDRESS"] = "unix:path=/nonexistent"
    os.environ["CA_DASHBOARD_KEYRING"] = "off"
    (base / "repo").mkdir()  # the dashboard's repo root: screens read no real checkout
    for key in ("CA_DASHBOARD_TOKEN", "CA_CONTROL_URL", "ROGUE_PLAY_CONTROL_URL", "ROGUE_PLAY_DASHBOARD_TOKEN"):
        os.environ.pop(key, None)

    sys.path.insert(0, str(REPO / "dashboard" / "test" / "support"))
    sys.path.insert(0, str(REPO / "ci" / "agent"))
    from control_gate import import_or_skip
    try:  # imported after the environment above: control reads its paths at import time
        serve = import_or_skip("src.server", REPO / "control").serve
        accounts = import_or_skip("src.server.accounts", REPO / "control")
    except SystemExit:
        shutil.rmtree(base, ignore_errors=True)
        raise
    import bus_log

    bus_log.append_event(bus, bus_log.make_event(
        sender="tester", ev_type="question", title=f"{MARK} which one?",
        options=["a:first", "b:second"], body=f"{MARK} pick one"))
    server = serve("127.0.0.1", 0)
    port = server.server_address[1]
    env = dict(os.environ, QT_QPA_PLATFORM="offscreen", CUDA_VISIBLE_DEVICES="")
    tokens: dict[str, str] = {}
    if mode != "open":
        tokens["lead"] = accounts.bootstrap_overseer("lead")
        tokens["lead2"] = accounts.save_account("lead2", "overseer")["token"]
        tokens["partner1"] = accounts.save_account("partner1", "partner")["token"]
        env.update(AA_LEAD_TOKEN=tokens["lead"], AA_LEAD2_TOKEN=tokens["lead2"],
                   AA_PARTNER_TOKEN=tokens["partner1"])
    if mode == "override":
        env["CA_DASHBOARD_TOKEN"] = tokens["lead"]

    seen: list[tuple[str, str, int, str]] = []

    def log_request(handler, code="-", size="-"):
        seen.append((handler.command, handler.path, int(code), handler.headers.get("Authorization") or ""))

    server.RequestHandlerClass.log_request = log_request
    problems: list[str] = []
    try:
        assert port not in (8877, 8878)
        if mode == "unreachable":
            server.shutdown()
            server.server_close()  # nothing answers on this port now
        proc = subprocess.run(
            [binary, mode, f"http://127.0.0.1:{port}", str(base / "ca"), str(base / "repo")],
            env=env, timeout=200, check=False)
        if proc.returncode != 0:
            problems.append(f"driver exited {proc.returncode}")
        events = bus_log.read_events(bus)[1:]
        sent = [(e["type"], e["from"]) for e in events]
        expected = {"full": [("answer", "lead"), ("task", "lead")], "open": [("task", "overseer")]}.get(mode, [])
        if not problems and sent != expected:
            problems.append(f"bus events were {sent}, expected {expected}")
        if mode == "open" and any(auth for *_, auth in seen):
            problems.append("a token was sent although no accounts exist")
        if mode == "full" and not problems:
            paths = [p for _, p, _, _ in seen]
            start, end = paths.index("/health?mark=after-switch"), paths.index("/health?mark=end-partner")
            partner = f"Bearer {tokens['partner1']}"
            stray = sorted({f"{m} {p}" for m, p, _, auth in seen[start:end] if auth not in ("", partner)})
            if stray:
                problems.append(f"another account's token after switching: {stray}")
            if not any(auth == partner for *_, auth in seen[start:end]):
                problems.append("the partner window sent nothing")
            refused = [code for m, p, code, _ in seen if (m, p) == ("POST", "/bus/task") and code == 403]
            if refused != [403]:
                problems.append(f"partner task post answers: {refused}")
    finally:
        if mode != "unreachable":
            server.shutdown()
            server.server_close()
        shutil.rmtree(base, ignore_errors=True)

    for line in problems:
        print(f"FAIL [{mode}] {line}", flush=True)
    if not problems:
        print(f"OK [{mode}] {len(seen)} requests, bus senders {json.dumps(sent)}", flush=True)
    return 1 if problems else 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--bin", required=True, help="the account_session_test binary")
    parser.add_argument("--mode", choices=MODES, help="run one mode only")
    args = parser.parse_args()
    binary = str(Path(args.bin).resolve())
    if args.mode:
        return run_mode(binary, args.mode)
    # A fresh process per mode: the control modules keep state from their environment.
    codes = [subprocess.run([sys.executable, __file__, "--bin", binary, "--mode", mode], check=False).returncode
             for mode in MODES]
    if all(code == 77 for code in codes):
        return 77
    return 1 if any(codes) else 0


if __name__ == "__main__":
    raise SystemExit(main())
