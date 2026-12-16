#!/usr/bin/env python3
"""Run a command cut off from the live machine, for test runs.

    python3 common/isolated_run.py [--keep] [--base DIR] [--] COMMAND [ARG...]
    just test::isolated [--keep] [--base DIR] [--] COMMAND [ARG...]

The command gets:

- its own network namespace with only a private loopback, so no server running on this
  machine (or anywhere else) can be reached;
- no session bus, desktop, SSH agent or runtime sockets, and no GPU;
- a throwaway HOME, XDG folders, ``ROGUE_PLAY_DATA`` and bus log;
- no control URL, token or API key from the caller's environment.

It runs as the calling user, not as root. The throwaway folder is made under ``--base``, else
``CA_ISOLATED_BASE``, else ``$XDG_CACHE_HOME/agent-assistants/isolated-run`` (``~/.cache/...``),
and is removed afterwards unless ``--keep`` is given. The exit code is the command's (128+N
when signal N ended it); 125 means this runner could not isolate, and the command did not run.
There is no fallback to an unisolated run.

This is not a sandbox: the file system is the real one. Needs Linux ``unshare`` with
unprivileged user namespaces, and ``ip``.
"""

from __future__ import annotations

import argparse
import os
import shutil
import signal
import socket
import subprocess
import sys
import tempfile
from collections.abc import Mapping, Sequence
from pathlib import Path

BASE_ENV = "CA_ISOLATED_BASE"
RUNNER_FAILED = 125
_INNER = "--inner"
# Pointers at the live machine: its control server, host checkout, desktop and agents.
_DROPPED = ("CA_HOME", "CA_CONTROL_URL", "CA_DASHBOARD_TOKEN", "ROGUE_PLAY_CONTROL_URL",
            "ROGUE_PLAY_DASHBOARD_TOKEN", "ROGUE_PLAY_HOST_ROOT", "ROGUE_PLAY_HOT",
            "DISPLAY", "WAYLAND_DISPLAY", "XAUTHORITY", "SSH_AUTH_SOCK")
_SECRET_SUFFIXES = ("_API_KEY", "_TOKEN", "_SECRET")
# Installed toolchains and package caches live under HOME; keep them findable.
_TOOL_HOMES = {"RUSTUP_HOME": ".rustup", "CARGO_HOME": ".cargo", "UV_CACHE_DIR": ".cache/uv",
               "UV_PYTHON_INSTALL_DIR": ".local/share/uv/python"}


class IsolationError(RuntimeError):
    """The command cannot be isolated, so it must not run."""


def default_base(env: Mapping[str, str]) -> Path:
    """``CA_ISOLATED_BASE``, else a folder in the user's cache (on disk, never ``/tmp``)."""
    chosen = env.get(BASE_ENV, "").strip()
    if chosen:
        return Path(chosen).expanduser()
    cache = env.get("XDG_CACHE_HOME", "").strip()
    return (Path(cache) if cache else Path.home() / ".cache") / "agent-assistants" / "isolated-run"


def child_env(root: Path, caller: Mapping[str, str]) -> dict[str, str]:
    """The command's environment: the caller's, with everything live replaced or removed."""
    env = {k: v for k, v in caller.items()
           if k not in _DROPPED and not k.upper().endswith(_SECRET_SUFFIXES)}
    real_home = Path(caller.get("HOME") or Path.home())
    for name, relative in _TOOL_HOMES.items():
        if name not in env and (real_home / relative).is_dir():
            env[name] = str(real_home / relative)
    folders = {"HOME": "home", "XDG_CONFIG_HOME": "home/config", "XDG_DATA_HOME": "home/share",
               "XDG_CACHE_HOME": "home/cache", "XDG_STATE_HOME": "home/state",
               "XDG_RUNTIME_DIR": "run", "ROGUE_PLAY_DATA": "data"}
    for name, relative in folders.items():
        path = root / relative
        path.mkdir(mode=0o700, parents=True, exist_ok=True)
        env[name] = str(path)
    env["ROGUE_PLAY_BUS_LOG"] = env["ROGUE_PLAY_BUS"] = str(root / "events.jsonl")
    env["ROGUE_PLAY_AGENT_BUS"] = str(root / "AGENT_BUS.md")
    env["DBUS_SESSION_BUS_ADDRESS"] = "unix:path=/nonexistent"
    env["QT_QPA_PLATFORM"] = "offscreen"
    env["CUDA_VISIBLE_DEVICES"] = ""
    return env


def _netns() -> str:
    return os.readlink("/proc/self/ns/net")


def _inner(argv: Sequence[str]) -> int:
    """Runs as mapped root in the new namespace: loopback up, back to the caller's uid, exec."""
    outer_netns, uid, gid, unshare, *command = argv
    # A wrong or stand-in ``unshare`` must not let the command reach the machine's network.
    if _netns() == outer_netns or [name for _, name in socket.if_nameindex()] != ["lo"]:
        raise IsolationError("no private network namespace was created")
    ip = shutil.which("ip", path=os.pathsep.join((os.environ.get("PATH", ""), "/usr/sbin", "/sbin")))
    if not ip:
        raise IsolationError("'ip' (iproute2) was not found, so loopback cannot be brought up")
    subprocess.run([ip, "link", "set", "lo", "up"], check=True)
    for ignored in (signal.SIGPIPE, signal.SIGXFSZ):  # Python ignores these; exec would keep that
        signal.signal(ignored, signal.SIG_DFL)
    os.execv(unshare, [unshare, "--user", f"--map-user={uid}", f"--map-group={gid}", "--", *command])


def isolated_argv(command: Sequence[str]) -> list[str]:
    """``command`` wrapped so that it runs in its own network namespace."""
    unshare = shutil.which("unshare")
    if not unshare:
        raise IsolationError("'unshare' (util-linux) was not found on PATH")
    return [unshare, "--map-root-user", "--net", "--", sys.executable, "-I",
            str(Path(__file__).resolve()), _INNER, _netns(), str(os.getuid()), str(os.getgid()),
            unshare, *command]


def _probe() -> None:
    """Prove the whole chain works, so a later non-zero exit is the command's own."""
    done = subprocess.run(isolated_argv([sys.executable, "-I", "-c", ""]),
                          capture_output=True, text=True, timeout=60)
    if done.returncode:
        raise IsolationError(done.stderr.strip() or f"the probe exited {done.returncode}; "
                             "are unprivileged user namespaces allowed here?")


def _remove(root: Path) -> None:
    # A test may leave folders without permissions behind. Symlinks are left alone.
    for folder, names, _ in os.walk(root):
        for name in names:
            path = os.path.join(folder, name)
            if not os.path.islink(path):
                os.chmod(path, 0o700)
    shutil.rmtree(root)


def run(command: Sequence[str], *, base: Path, keep: bool = False) -> int:
    """Run ``command`` isolated and return its exit code."""
    child: subprocess.Popen | None = None

    def forward(signum: int, _frame: object) -> None:
        if child is None:
            raise SystemExit(128 + signum)  # still unwinds, so the folder is removed
        child.send_signal(signum)

    for signum in (signal.SIGINT, signal.SIGTERM, signal.SIGHUP):
        signal.signal(signum, forward)
    _probe()
    base.mkdir(parents=True, exist_ok=True)
    root = Path(tempfile.mkdtemp(prefix="run-", dir=base.resolve()))
    try:
        # Every stage execs the next, so this process becomes the command itself.
        child = subprocess.Popen(isolated_argv(command), env=child_env(root, os.environ))
        code = child.wait()
        return 128 - code if code < 0 else code
    finally:
        if keep:
            print(f"isolated_run: kept {root}", file=sys.stderr)
        else:
            try:
                _remove(root)
            except OSError as error:
                print(f"isolated_run: could not remove {root}: {error}", file=sys.stderr)


def main(argv: Sequence[str] | None = None) -> int:
    argv = list(sys.argv[1:] if argv is None else argv)
    try:
        if argv[:1] == [_INNER]:
            return _inner(argv[1:])
        parser = argparse.ArgumentParser(
            prog="isolated_run", description="Run a command cut off from the live machine.")
        parser.add_argument("--keep", action="store_true", help="keep the throwaway folder")
        parser.add_argument("--base", type=Path, help=f"where to make it (else ${BASE_ENV}, "
                            "else the user's cache)")
        parser.add_argument("command", nargs=argparse.REMAINDER)
        args = parser.parse_args(argv)
        command = args.command[1:] if args.command[:1] == ["--"] else args.command
        if not command:
            parser.error("no command given")
        return run(command, base=args.base or default_base(os.environ), keep=args.keep)
    except (IsolationError, OSError, subprocess.SubprocessError) as error:
        print(f"isolated_run: cannot isolate, the command was not run: {error}", file=sys.stderr)
        return RUNNER_FAILED


if __name__ == "__main__":
    sys.exit(main())
