"""Open the desktop private catalog on a dedicated, local control port."""

from __future__ import annotations

import argparse
import importlib
import json
import os
import secrets
import subprocess
import sys
import tempfile
import threading
from pathlib import Path

APP_ROOT = Path(__file__).resolve().parents[2]
DRIVE_CATALOG = Path(
    "/run/media/pkhunter/3d451180-2fa3-4340-a650-d16d05c4b491/Rogue-Play-Datasets/Provenance"
)


def provenance_home() -> Path:
    """Same order as the dashboard and `just provenance::dashboard`."""
    env = os.environ.get("RP_PROVENANCE_HOME", "").strip()
    if env:
        return Path(env)
    local = Path.home() / "RoguePlay-Data" / "provenance"
    if (local / "catalog.key").is_file():
        return local
    if (DRIVE_CATALOG / "catalog.key").is_file():
        return DRIVE_CATALOG
    return local


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, allow_abbrev=False)
    parser.add_argument("--dashboard", type=Path, default=APP_ROOT / "dashboard/build/debug/ca_dashboard")
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--personal", action="store_true", help="open the personal catalog")
    modes.add_argument("--hybrid", action="store_true",
                       help="enable offline DINOv2 and SigLIP for the synthetic studies")
    parser.add_argument("--directory", type=Path, help="override the personal catalog directory")
    parser.add_argument("--key-file", type=Path, help="override the personal catalog key file")
    parser.add_argument("--skip-without-host", action="store_true", help=argparse.SUPPRESS)
    parser.add_argument("--serve", action="store_true",
                        help="serve the personal catalog and print one origin line, no window")
    parser.add_argument("--disposable", action="store_true",
                        help="keep accounts in a temp directory (tests only)")
    args = parser.parse_args()
    if args.directory is not None or args.key_file is not None:
        if not args.personal or any(not path.is_absolute() for path in
                                   (args.directory, args.key_file) if path is not None):
            parser.error("personal catalog overrides require --personal and absolute paths")
    binary = args.dashboard.resolve()
    if not binary.is_file() or not os.access(binary, os.X_OK):
        parser.error("build the shared dashboard first, or supply its executable with --dashboard")
    sys.path[:0] = [str(APP_ROOT / "control"), str(APP_ROOT)]
    from common.paths import repo_root

    host = repo_root()
    module = "dashboard_catalog" if args.personal else "dashboard_pilot"
    if not (host / f"pipeline/src/assets/provenance/{module}.py").is_file():
        if args.skip_without_host:
            print("Catalog test requires its Project Rogue Play fixture.")
            return 77
        parser.error("set ROGUE_PLAY_HOST_ROOT to the Project Rogue Play checkout with the catalog")
    sys.path.insert(2, str(host))

    def personal_catalog():
        backend = importlib.import_module("pipeline.src.assets.provenance.dashboard_catalog")
        return backend.DashboardCatalog(directory=args.directory, key_file=args.key_file)

    if args.hybrid:
        cache = Path(os.environ.get("XDG_CACHE_HOME") or Path.home() / ".cache")
        os.environ.setdefault("HF_HOME", str(cache / "huggingface"))
    mode = "personal" if args.personal or args.serve else "synthetic"
    if args.serve:
        args.personal = True
    with tempfile.TemporaryDirectory(prefix=f"{mode}-catalog-") as directory:
        root = Path(directory)
        real_ca = Path.home() / "RoguePlay-Data" / "ca"
        isolated = {
            "ROGUE_PLAY_HOST_ROOT": str(host),
            "CA_DASHBOARD_KEYRING": "off",
        }
        if args.disposable or not args.personal:
            isolated["CA_HOME"] = str(root / "settings")
            isolated["XDG_CONFIG_HOME"] = str(root / "config")
            isolated["XDG_CACHE_HOME"] = str(root / "cache")
        else:
            isolated["CA_HOME"] = os.environ.get("CA_HOME", str(real_ca))
        # The host must see the real configured storage roots, while the
        # disposable dashboard must never inherit existing settings or a shared token.
        os.environ.update(isolated)
        child_environment = {**os.environ, "ROGUE_PLAY_DATA": str(root / "data"),
                             "ROGUE_PLAY_HOT": str(root / "hot")}
        child_environment.pop("CA_DASHBOARD_TOKEN", None)
        if not args.personal:
            os.environ["ROGUE_PLAY_DATA"] = child_environment["ROGUE_PLAY_DATA"]
            os.environ["ROGUE_PLAY_HOT"] = child_environment["ROGUE_PLAY_HOT"]
            try:
                host_pilot = importlib.import_module("pipeline.src.assets.provenance.dashboard_pilot")
            except ImportError:
                if args.skip_without_host:
                    print("Catalog test requires its Project Rogue Play fixture.")
                    return 77
                parser.error("synthetic catalog unavailable")
            catalog_factory = host_pilot.SyntheticCatalog
        else:
            catalog_factory = personal_catalog

        from src.server.serving import ControlHTTPServer

        os.environ["RP_PROVENANCE_HOME"] = str(provenance_home())
        launch_token = secrets.token_urlsafe(32)
        with ControlHTTPServer(
            ("127.0.0.1", 0), catalog_factory=catalog_factory,
            catalog_token=launch_token, catalog_mode=mode,
        ) as server:
            if args.hybrid:
                print("Preparing synthetic image search on CPU…", flush=True)
                try:
                    server.catalog_session.prepare_hybrid()
                except (ImportError, TypeError, ValueError):
                    parser.error("synthetic image search unavailable")
            origin = f"http://127.0.0.1:{server.server_port}"
            child_environment["RP_PROVENANCE_HOME"] = str(provenance_home())
            child_environment.update({
                "CA_CONTROL_URL": origin,
                "RP_CATALOG_SESSION_ORIGIN": origin,
                "RP_CATALOG_SESSION_TOKEN": launch_token,
                "RP_CATALOG_SESSION_MODE": mode,
            })
            worker = threading.Thread(target=server.serve_forever, daemon=True)
            worker.start()
            try:
                if args.serve:
                    # One line for the dashboard. The token is a session lease, not the key.
                    print(json.dumps({"origin": origin, "token": launch_token, "mode": mode}),
                          flush=True)
                    sys.stdin.read()
                    return 0
                return subprocess.run([binary, "--screen", "private_catalog"], check=False,
                                      env=child_environment).returncode
            finally:
                server.shutdown()
                worker.join()


if __name__ == "__main__":
    raise SystemExit(main())
