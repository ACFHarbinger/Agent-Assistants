"""Open the synthetic catalog with a disposable account, data directory and control port."""

from __future__ import annotations

import argparse
import importlib
import os
import subprocess
import sys
import tempfile
import threading
from pathlib import Path
from urllib.parse import urlsplit

APP_ROOT = Path(__file__).resolve().parents[2]


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, allow_abbrev=False)
    parser.add_argument("--dashboard", type=Path, default=APP_ROOT / "dashboard/build/debug/ca_dashboard")
    parser.add_argument("--hybrid", action="store_true",
                        help="enable offline DINOv2 and SigLIP for the synthetic studies")
    parser.add_argument("--skip-without-host", action="store_true", help=argparse.SUPPRESS)
    args = parser.parse_args()
    binary = args.dashboard.resolve()
    if not binary.is_file() or not os.access(binary, os.X_OK):
        parser.error("build the shared dashboard first, or supply its executable with --dashboard")
    sys.path[:0] = [str(APP_ROOT / "control"), str(APP_ROOT)]
    from common.paths import repo_root

    host = repo_root()
    if not (host / "pipeline/src/assets/provenance/dashboard_pilot.py").is_file():
        if args.skip_without_host:
            print("Synthetic catalog test requires its Project Rogue Play fixture.")
            return 77
        parser.error("set ROGUE_PLAY_HOST_ROOT to the Project Rogue Play checkout with the synthetic pilot")

    if args.hybrid:
        # Resolve the original model cache before isolating the dashboard cache.
        cache = Path(os.environ.get("XDG_CACHE_HOME") or Path.home() / ".cache")
        os.environ.setdefault("HF_HOME", str(cache / "huggingface"))
    with tempfile.TemporaryDirectory(prefix="synthetic-catalog-") as directory:
        root = Path(directory)
        os.environ.update({
            "CA_HOME": str(root / "accounts-and-settings"),
            "ROGUE_PLAY_DATA": str(root / "data"),
            "ROGUE_PLAY_HOT": str(root / "hot"),
            "ROGUE_PLAY_HOST_ROOT": str(host),
            "XDG_CONFIG_HOME": str(root / "config"),
            "XDG_CACHE_HOME": str(root / "cache"),
            "RP_SYNTHETIC_CATALOG": "1",
        })
        from src.server.accounts import save_account
        from src.server.handler import ControlHandler
        from src.server.serving import ControlHTTPServer

        class PilotHandler(ControlHandler):
            def _dispatch(self, method: str) -> None:
                path = urlsplit(self.path).path
                if path == "/health" or path.startswith("/private/provenance/"):
                    super()._dispatch(method)
                else:
                    self.send_error(404)

        # The dashboard never reads accounts.json; hand it the new account's token.
        os.environ["CA_DASHBOARD_TOKEN"] = save_account("pilot-curator", "overseer")["token"]
        try:
            host_pilot = importlib.import_module("pipeline.src.assets.provenance.dashboard_pilot")
        except ModuleNotFoundError as exc:
            if args.skip_without_host:
                print("Synthetic catalog test requires its Project Rogue Play fixture.")
                return 77
            raise SystemExit(f"synthetic host unavailable: {exc}") from exc
        with ControlHTTPServer(
            ("127.0.0.1", 0),
            catalog_factory=host_pilot.SyntheticCatalog,
            catalog_receipt=host_pilot.synthetic_receipt,
        ) as server:
            server.RequestHandlerClass = PilotHandler
            if args.hybrid:
                print("Preparing synthetic image search on CPU…", flush=True)
                try:
                    server.synthetic_catalog.prepare_hybrid()
                except (ImportError, TypeError):
                    parser.error("the host does not support synthetic image search")
                except ValueError as exc:
                    parser.error(str(exc))
            os.environ["CA_CONTROL_URL"] = f"http://127.0.0.1:{server.server_port}"
            # The test program uses only the server its runner names (test/support/no_live_control.hpp).
            os.environ["CA_TEST_CONTROL_URL"] = os.environ["CA_CONTROL_URL"]
            worker = threading.Thread(target=server.serve_forever, daemon=True)
            worker.start()
            try:
                return subprocess.run([binary, "--screen", "private_catalog"], check=False).returncode
            finally:
                server.shutdown()
                worker.join()


if __name__ == "__main__":
    raise SystemExit(main())
