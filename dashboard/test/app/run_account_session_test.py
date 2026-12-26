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
import signal
import socket
import subprocess
import sys
import tempfile
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
MODES = ("full", "profile", "override", "saved", "open", "unreachable", "handover", "bootstrap", "remote", "late",
         "hang", "owned", "moved", "override-down", "override-remote", "roots", "autostart")
MARK = "AA-TEST-EVENT"
# Modes that start with no accounts, and modes whose server this script does not run itself.
NO_ACCOUNTS = ("open", "bootstrap", "hang", "override-down", "autostart")
NOT_SERVED = ("unreachable", "hang", "owned", "late", "override-down", "autostart")
# Never one of the ports a real install listens on.
LIVE_PORTS = (8877, 8878, 5555, 18931)


def free_port() -> int:
    with socket.socket() as probe:
        probe.bind(("127.0.0.1", 0))
        return probe.getsockname()[1]


class Other(BaseHTTPRequestHandler):
    """Something that is not control, noting every Authorization header it is sent."""

    seen: list[str] = []

    def do_GET(self):
        Other.seen.append(self.headers.get("Authorization") or "")
        self.send_response(200)
        self.send_header("Content-Length", "2")
        self.end_headers()
        self.wfile.write(b"{}")

    do_POST = do_GET

    def log_message(self, *args):
        pass


def listening(port: int) -> bool:
    with socket.socket() as probe:
        probe.settimeout(0.3)
        return probe.connect_ex(("127.0.0.1", port)) == 0


# The dashboard launches this module via its normal ServerLauncher. Both the
# first launch and the returning account must unlock locally before starting it.
FAKE_CONTROL = """
import os
import sys
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

run = Path(os.environ["CA_HOME"]).parent / os.environ["AA_LOGIN_STEP"]
(run / "started").touch(exist_ok=False)
if not (run / "accepted").is_file():
    (run / "early").touch()
    raise SystemExit(1)

class Handler(BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path != "/health":
            self.send_error(404)
            return
        body = b'{"ok":true,"service":"ca-control","session":{"accounts_initialized":false}}'
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)
        (run / "healthy").touch()

    def log_message(self, *args):
        pass

port = int(sys.argv[sys.argv.index("--port") + 1])
if os.environ["CA_CONTROL_URL"] != f"http://127.0.0.1:{port}":
    raise SystemExit(1)
ThreadingHTTPServer(("127.0.0.1", port), Handler).serve_forever()
"""


def auto_start(app: str, data_root: Path, cwd: Path, port: int, env: dict[str, str]) -> list[str]:
    """Create, quit and sign back in through the real local chooser with autostart enabled."""
    saved = data_root / "dashboard" / "native_settings.json"
    saved.parent.mkdir(parents=True)
    saved.write_text(json.dumps({"server.auto_start": "true", "server.port": str(port)}))
    repo = cwd / "repo"
    src = repo / "control" / "src"
    (src / "agents" / "routes").mkdir(parents=True)
    (src / "agents" / "routes" / "__init__.py").touch()  # CA repository marker
    (src / "__init__.py").touch()
    (src / "main.py").write_text(FAKE_CONTROL)
    (cwd / "runtime").mkdir(mode=0o700)
    plugins = Path(app).parent / "account-test-plugins"
    if not (plugins / "generic").is_dir():
        return ["build the local_login_driver target before testing autostart"]
    env = dict(env, CA_REPO=str(repo), ROGUE_PLAY_HOST_ROOT=str(repo),
               CA_CONTROL_URL=f"http://127.0.0.1:{port}", CA_DASHBOARD_TOKEN=f"{MARK}-no-such-token",
               RP_PROVENANCE_HOME=str(cwd / "catalog"), XDG_RUNTIME_DIR=str(cwd / "runtime"),
               QT_PLUGIN_PATH=str(plugins), QT_QPA_GENERIC_PLUGINS="aa-local-login-test")
    for key in ("RP_CATALOG_SESSION_ORIGIN", "RP_CATALOG_SESSION_TOKEN", "RP_CATALOG_SESSION_MODE"):
        env.pop(key, None)

    for step in ("create", "signin"):
        if step == "signin":
            # A local control-store marker forces the wait-for-server path.
            # Control itself still reports no accounts. The first launch only
            # has the invalid override and must start control after window creation.
            store = data_root / "control" / "accounts.json"
            store.parent.mkdir(exist_ok=True)
            store.touch(mode=0o600)
        run = cwd / step
        run.mkdir()
        env["AA_LOGIN_STEP"] = step
        proc = subprocess.Popen([app, "--new-instance", "--screen", "ca-home"],
                                env=env, cwd=cwd, start_new_session=True)
        leaked = False
        try:
            code = proc.wait(timeout=20)
            leaked = listening(port) or (saved.parent / "control_server.pid").exists()
        except subprocess.TimeoutExpired:
            return [f"{step}: timed out waiting for login and control autostart"]
        finally:
            # The dashboard normally stops its own child. Reap the isolated
            # process group on timeout, crash or a leaked server.
            if proc.poll() is None or leaked:
                try:
                    os.killpg(proc.pid, signal.SIGKILL)
                except ProcessLookupError:
                    pass
                proc.wait(timeout=5)
        if code:
            return [f"{step}: dashboard exited {code}"]
        if (run / "early").exists():
            return [f"{step}: control started before local login"]
        for marker in ("accepted", "started", "healthy", "opened"):
            if not (run / marker).is_file():
                return [f"{step}: missing {marker} confirmation"]
        if leaked:
            return [f"{step}: control was not stopped on quit"]
        print(f"OK [autostart] {step}: local login accepted, control healthy, dashboard closed", flush=True)
    return []


def run_mode(binary: str, mode: str, app: str) -> int:
    base = Path(tempfile.mkdtemp(prefix="account_session_")).resolve()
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
    env = dict(os.environ, QT_QPA_PLATFORM="offscreen", CUDA_VISIBLE_DEVICES="")
    tokens: dict[str, str] = {}
    if mode not in NO_ACCOUNTS:
        tokens["lead"] = accounts.bootstrap_overseer("lead")
        tokens["lead2"] = accounts.save_account("lead2", "overseer")["token"]
        tokens["partner1"] = accounts.save_account("partner1", "partner")["token"]
        env.update(AA_LEAD_TOKEN=tokens["lead"], AA_LEAD2_TOKEN=tokens["lead2"],
                   AA_PARTNER_TOKEN=tokens["partner1"])
    if mode in ("override", "late", "override-remote"):
        env["CA_DASHBOARD_TOKEN"] = tokens["lead"]
    if mode == "override-down":
        env["CA_DASHBOARD_TOKEN"] = f"{MARK}-no-such-token"

    seen: list[tuple[str, str, int, str]] = []

    def log_request(handler, code="-", size="-"):
        seen.append((handler.command, handler.path, int(code), handler.headers.get("Authorization") or ""))

    server = None
    helpers = []
    stop = threading.Event()
    data_root = base / "ca"
    if mode in ("remote", "override-remote"):  # the accounts are the server's; no store here
        data_root = base / "client"
        data_root.mkdir()
    if mode == "roots":  # a second data root on this machine; its store is only ever stat'ed
        store = base / "ca2" / "control" / "accounts.json"
        store.parent.mkdir(parents=True)
        store.touch(mode=0o600)
        env["AA_ROOT_B"] = str(base / "ca2")
    if mode in NOT_SERVED:
        port = free_port()  # nothing answers there yet
    else:
        server = serve("127.0.0.1", 0)
        server.RequestHandlerClass.log_request = log_request
        port = server.server_address[1]
    if mode == "hang":
        silent = socket.socket()
        silent.bind(("127.0.0.1", port))
        silent.listen(16)  # connections are accepted by the kernel and never answered
        helpers.append(silent.close)
    if mode == "owned":
        env["AA_APP_ROOT"] = str(REPO)
    if mode == "moved":
        other = ThreadingHTTPServer(("127.0.0.1", 0), Other)
        threading.Thread(target=other.serve_forever, daemon=True).start()
        env["AA_OTHER_URL"] = f"http://127.0.0.1:{other.server_address[1]}"
        helpers += [other.shutdown, other.server_close]
    late: list = []
    if mode == "late":
        flag = base / "serve-now"
        env["AA_SERVE_FLAG"] = str(flag)

        def serve_when_asked():
            while not flag.exists():
                if stop.wait(0.1):
                    return
            time.sleep(0.5)
            started = serve("127.0.0.1", port)
            started.RequestHandlerClass.log_request = log_request
            late.append(started)

        waiter = threading.Thread(target=serve_when_asked, daemon=True)
        waiter.start()
        helpers.append(lambda: waiter.join(5))

    problems: list[str] = []
    try:
        assert port not in LIVE_PORTS
        if mode == "autostart":
            problems += auto_start(app, data_root, base, port, env)
        else:
            proc = subprocess.run(
                [binary, mode, f"http://127.0.0.1:{port}", str(data_root), str(base / "repo")],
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
        if mode == "moved" and (not Other.seen or any(Other.seen)):
            problems.append(f"the other server saw {len(Other.seen)} requests, "
                            f"{sum(map(bool, Other.seen))} with a token")
        if mode == "late" and not any(auth == f"Bearer {tokens['lead']}" for *_, auth in seen):
            problems.append("the override never reached the server")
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
        stop.set()
        for close in helpers:
            close()
        for running in [server, *late]:
            if running is not None:
                running.shutdown()
                running.server_close()
        shutil.rmtree(base, ignore_errors=True)

    for line in problems:
        print(f"FAIL [{mode}] {line}", flush=True)
    if not problems:
        print(f"OK [{mode}] {len(seen)} requests, bus senders {json.dumps(sent)}", flush=True)
    return 1 if problems else 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--bin", required=True, help="the account_session_test binary")
    parser.add_argument("--app", required=True, help="the ca_dashboard binary")
    parser.add_argument("--mode", choices=MODES, help="run one mode only")
    args = parser.parse_args()
    binary = str(Path(args.bin).resolve())
    app = str(Path(args.app).resolve())
    if args.mode:
        return run_mode(binary, args.mode, app)
    # A fresh process per mode: the control modules keep state from their environment.
    codes = [subprocess.run([sys.executable, __file__, "--bin", binary, "--app", app, "--mode", mode],
                            check=False).returncode
             for mode in MODES]
    if all(code == 77 for code in codes):
        return 77
    return 1 if any(codes) else 0


if __name__ == "__main__":
    raise SystemExit(main())
