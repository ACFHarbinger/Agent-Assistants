"""``common.isolated_run``: the isolation holds, and without it the command does not run."""

from __future__ import annotations

import os
import shutil
import signal
import socket
import stat
import subprocess
import sys
import tempfile
import textwrap
import unittest
from pathlib import Path

from common import isolated_run

REPO = Path(__file__).resolve().parents[2]
RUNNER = REPO / "common" / "isolated_run.py"
TIMEOUT_S = 60


def _namespaces_available() -> bool:
    """Asked of the system directly, so a broken runner fails these tests and does not skip them."""
    unshare = shutil.which("unshare")
    ip = shutil.which("ip", path=os.environ.get("PATH", "") + os.pathsep + "/usr/sbin:/sbin")
    if not sys.platform.startswith("linux") or not unshare or not ip:
        return False
    probe = [unshare, "--map-root-user", "--net", "--", unshare, "--user",
             f"--map-user={os.getuid()}", f"--map-group={os.getgid()}", "--", "true"]
    return subprocess.run(probe, capture_output=True, timeout=TIMEOUT_S).returncode == 0


NAMESPACES = _namespaces_available()


class RunnerCase(unittest.TestCase):
    def setUp(self) -> None:
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.tmp = Path(tmp.name)
        self.base = self.tmp / "base"

    def run_runner(self, *args: str, env: dict[str, str] | None = None) -> subprocess.CompletedProcess:
        return subprocess.run([sys.executable, str(RUNNER), "--base", str(self.base), *args],
                              env=dict(os.environ, **(env or {})), capture_output=True,
                              text=True, timeout=TIMEOUT_S)

    def run_python(self, code: str, *args: str, flags: tuple[str, ...] = (),
                   env: dict[str, str] | None = None) -> subprocess.CompletedProcess:
        return self.run_runner(*flags, "--", sys.executable, "-c", textwrap.dedent(code), *args,
                               env=env)


@unittest.skipUnless(sys.platform.startswith("linux"), "the runner is Linux only")
class FailClosed(RunnerCase):
    """These need no namespaces: each breaks the isolation and expects nothing to run."""

    def setUp(self) -> None:
        super().setUp()
        self.marker = self.tmp / "ran"
        self.bin = self.tmp / "bin"
        self.bin.mkdir()

    def run_touch(self) -> subprocess.CompletedProcess:
        return self.run_runner("--", sys.executable, "-c",
                               f"open({str(self.marker)!r}, 'w').close()",
                               env={"PATH": str(self.bin)})

    def assert_refused(self, done: subprocess.CompletedProcess, reason: str) -> None:
        self.assertEqual(done.returncode, isolated_run.RUNNER_FAILED, done.stderr)
        self.assertIn("the command was not run", done.stderr)
        self.assertIn(reason, done.stderr)
        self.assertFalse(self.marker.exists(), "the command ran unisolated")

    def fake_unshare(self, body: str) -> None:
        fake = self.bin / "unshare"
        fake.write_text(f"#!{sys.executable}\nimport os, sys\n{body}\n")
        fake.chmod(0o755)

    def test_without_unshare(self) -> None:
        self.assert_refused(self.run_touch(), "'unshare' (util-linux) was not found")

    def test_unshare_that_is_refused(self) -> None:
        self.fake_unshare("sys.exit('unshare: Operation not permitted')")
        self.assert_refused(self.run_touch(), "Operation not permitted")

    def test_unshare_that_does_not_isolate(self) -> None:
        # Drops its own options and runs the rest on the machine's network.
        self.fake_unshare("rest = sys.argv[sys.argv.index('--') + 1:]\nos.execv(rest[0], rest)")
        self.assert_refused(self.run_touch(), "no private network namespace")


class Defaults(unittest.TestCase):
    def test_base_is_in_the_user_cache(self) -> None:
        self.assertEqual(isolated_run.default_base({"XDG_CACHE_HOME": "/c"}),
                         Path("/c/agent-assistants/isolated-run"))
        self.assertEqual(isolated_run.default_base({"XDG_CACHE_HOME": " ", "CA_ISOLATED_BASE": ""}),
                         Path.home() / ".cache" / "agent-assistants" / "isolated-run")
        self.assertEqual(isolated_run.default_base({"CA_ISOLATED_BASE": "/b"}), Path("/b"))


@unittest.skipUnless(NAMESPACES, "unprivileged network namespaces (unshare, ip) are not available")
class Isolated(RunnerCase):
    def test_a_server_outside_cannot_be_reached(self) -> None:
        with socket.socket() as server:
            server.bind(("127.0.0.1", 0))
            server.listen()
            server.settimeout(0.2)
            done = self.run_python("""
                import socket, sys
                with socket.socket() as client:
                    sys.exit(0 if client.connect_ex(("127.0.0.1", int(sys.argv[1]))) else 1)
            """, str(server.getsockname()[1]))
            self.assertEqual(done.returncode, 0, done.stderr)
            with self.assertRaises(TimeoutError):
                server.accept()

    def test_only_a_working_private_loopback(self) -> None:
        done = self.run_python("""
            import os, socket
            with socket.create_server(("127.0.0.1", 0)) as server:
                socket.create_connection(server.getsockname(), timeout=5).close()
            print([name for _, name in socket.if_nameindex()], os.readlink("/proc/self/ns/net"))
        """)
        self.assertEqual(done.returncode, 0, done.stderr)
        names, netns = done.stdout.rsplit(" ", 1)
        self.assertEqual(names, "['lo']")
        self.assertNotEqual(netns.strip(), os.readlink("/proc/self/ns/net"))

    def test_environment_is_throwaway(self) -> None:
        leaked = {name: "live" for name in (
            "CA_HOME", "CA_CONTROL_URL", "CA_DASHBOARD_TOKEN", "ROGUE_PLAY_CONTROL_URL",
            "ROGUE_PLAY_HOST_ROOT", "SSH_AUTH_SOCK", "DISPLAY", "EXAMPLE_API_KEY")}
        done = self.run_python("""
            import os, sys
            leaked, base = sys.argv[1].split(","), sys.argv[2] + os.sep
            assert not [n for n in leaked if n in os.environ]
            for name in ("HOME", "ROGUE_PLAY_DATA", "XDG_CONFIG_HOME", "XDG_DATA_HOME",
                         "XDG_CACHE_HOME", "XDG_STATE_HOME", "XDG_RUNTIME_DIR"):
                assert os.environ[name].startswith(base) and os.path.isdir(os.environ[name]), name
            for name in ("ROGUE_PLAY_BUS_LOG", "ROGUE_PLAY_BUS", "ROGUE_PLAY_AGENT_BUS"):
                assert os.environ[name].startswith(base), name
            assert os.environ["DBUS_SESSION_BUS_ADDRESS"] == "unix:path=/nonexistent"
            assert os.environ["CUDA_VISIBLE_DEVICES"] == ""
            print(os.getuid(), os.getgid())
        """, ",".join(leaked), str(self.base.resolve()), env=leaked)
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(done.stdout.split(), [str(os.getuid()), str(os.getgid())])

    def test_exit_code_is_the_commands(self) -> None:
        for code in (0, 1, 7, isolated_run.RUNNER_FAILED):
            with self.subTest(code=code):
                self.assertEqual(self.run_runner("sh", "-c", f"exit {code}").returncode, code)
        killed = self.run_runner("sh", "-c", "kill -TERM $$")
        self.assertEqual(killed.returncode, 128 + signal.SIGTERM)

    def test_throwaway_folder_is_removed_unless_kept(self) -> None:
        leave_behind = """
            import os
            locked = os.path.join(os.environ["HOME"], "locked", "inner")
            os.makedirs(locked)
            os.chmod(os.path.dirname(locked), 0)
        """
        done = self.run_python(leave_behind)
        self.assertEqual((done.returncode, list(self.base.iterdir())), (0, []), done.stderr)

        done = self.run_python("", flags=("--keep",))
        self.assertEqual(done.returncode, 0, done.stderr)
        (kept,) = self.base.iterdir()
        self.assertIn(str(kept), done.stderr)
        self.assertEqual(stat.S_IMODE(kept.stat().st_mode), 0o700)

    def test_removal_does_not_follow_links(self) -> None:
        outside = self.tmp / "outside"
        outside.mkdir(mode=0o500)
        self.addCleanup(outside.chmod, 0o700)
        done = self.run_python(
            "import os, sys; os.symlink(sys.argv[1], os.path.join(os.environ['HOME'], 'link'))",
            str(outside))
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual((stat.S_IMODE(outside.stat().st_mode), list(self.base.iterdir())),
                         (0o500, []))

    def test_termination_reaches_the_command_and_cleans_up(self) -> None:
        with subprocess.Popen([sys.executable, str(RUNNER), "--base", str(self.base), "sh", "-c",
                               "echo up; exec sleep 30"], stdout=subprocess.PIPE, text=True) as proc:
            try:
                self.assertEqual(proc.stdout.readline(), "up\n")
                proc.terminate()
                self.assertEqual(proc.wait(timeout=TIMEOUT_S), 128 + signal.SIGTERM)
            finally:
                proc.kill()
        self.assertEqual(list(self.base.iterdir()), [])


if __name__ == "__main__":
    unittest.main()
