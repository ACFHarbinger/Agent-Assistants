"""A persistent JSON-lines subprocess bridge to the pipeline's LeasePool."""

from __future__ import annotations

import json
import os
import selectors
import subprocess
from pathlib import Path

from common.paths import repo_root

from src.shared.pipeline_python import resolve_pipeline_python


class BrokerError(RuntimeError):
    """GPU allocation or broker communication failed; no unsafe fallback."""


# Third-party packages a job kind imports that a partial pipeline venv may lack. The
# crawler decrypts its site credentials; without ``cryptography`` it cannot start.
_KIND_PACKAGES = {"crawl": ("cryptography",)}


def _venv_has(venv: Path, packages: tuple[str, ...]) -> bool:
    return (venv / "bin/python").exists() and all(
        any(venv.glob(f"lib/python*/site-packages/{name}/__init__.py")) for name in packages)


def pipeline_command(kind: str | None = None) -> list[str]:
    """The pipeline package is ``pipeline.src``, run from the repository root.

    ``ROGUE_PLAY_PIPELINE_PYTHON`` wins. A kind listed in ``_KIND_PACKAGES`` then takes the
    first of the pipeline's and the host's venv that has its packages. Everything else
    goes through ``resolve_pipeline_python``.
    """
    python = os.environ.get("ROGUE_PLAY_PIPELINE_PYTHON", "").strip()
    if not python:
        needed = _KIND_PACKAGES.get(kind or "")
        root = repo_root()
        venvs = [root / "pipeline/.venv", root / ".venv"] if needed else []
        capable = [v for v in venvs if _venv_has(v, needed)]
        python = str(capable[0] / "bin/python") if capable else resolve_pipeline_python()
    return [python, "-m", "pipeline.src"]


def worker_environment(database: Path, *, job_token: str | None = None,
                       control_url: str | None = None) -> dict[str, str]:
    env = dict(os.environ)
    env["ROGUE_PLAY_JOB_DB"] = str(database)
    env["PYTHONPATH"] = str(repo_root()) + os.pathsep + env.get("PYTHONPATH", "")
    if job_token:
        env["ROGUE_PLAY_JOB_TOKEN"] = job_token
    else:
        env.pop("ROGUE_PLAY_JOB_TOKEN", None)
    if control_url:
        env["ROGUE_PLAY_CONTROL_URL"] = control_url
    return env


class GpuBroker:
    """Start lazily. A broken broker never restarts over possibly live GPU workers."""

    def __init__(self, database: Path, *, command=None, timeout: float = 5):
        self.command = command or [*pipeline_command(), "gpu-broker"]
        self.env = worker_environment(database)
        self.timeout = timeout
        self.process = None
        self.broken = False

    def call(self, operation: str, **args) -> dict:
        if self.broken:
            raise BrokerError("GPU broker unavailable; restart the supervisor after workers exit")
        try:
            if self.process is None:
                self.process = subprocess.Popen(
                    self.command, env=self.env, cwd=repo_root() / "pipeline",
                    stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                    text=True, bufsize=1, start_new_session=True,
                )
            self.process.stdin.write(json.dumps({"op": operation, **args}) + "\n")
            self.process.stdin.flush()
            with selectors.DefaultSelector() as selector:
                selector.register(self.process.stdout, selectors.EVENT_READ)
                if not selector.select(self.timeout):
                    raise TimeoutError("GPU broker timeout")
            line = self.process.stdout.readline()
            result = json.loads(line)
            if not isinstance(result, dict) or "ok" not in result:
                raise ValueError("invalid broker response")
        except (OSError, ValueError, TimeoutError) as exc:
            self.broken = True
            raise BrokerError("GPU broker communication failed") from exc
        if not result.get("ok"):
            raise BrokerError(result.get("error", "GPU request refused"))
        return result["result"]

    def close(self) -> None:
        if self.process is not None:
            if self.process.poll() is None:
                self.process.terminate()
                try:
                    self.process.wait(timeout=2)
                except subprocess.TimeoutExpired:
                    self.process.kill()
                    self.process.wait()
            self.process.stdin.close()
            self.process.stdout.close()
