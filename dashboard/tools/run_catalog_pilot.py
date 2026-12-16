"""Open the desktop private catalog on a dedicated, local control port."""

from __future__ import annotations

import argparse
import importlib
import json
import os
import secrets
import stat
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
        return Path(env).absolute()
    local = Path.home() / "RoguePlay-Data" / "provenance"
    for candidate in (local, DRIVE_CATALOG):
        # Match Qt's readiness check. stat follows links without reading key bytes.
        try:
            info = (candidate / "catalog.key").stat()
        except OSError:
            continue
        if stat.S_ISREG(info.st_mode) and info.st_size == 32:
            return candidate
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
    if args.serve:
        if args.hybrid:
            parser.error("--serve requires the personal catalog")
        args.personal = True
    if args.directory is not None or args.key_file is not None:
        if not args.personal or any(not path.is_absolute() for path in
                                   (args.directory, args.key_file) if path is not None):
            parser.error("personal catalog overrides require --personal and absolute paths")
    binary = args.dashboard.resolve()
    if not args.serve and (not binary.is_file() or not os.access(binary, os.X_OK)):
        parser.error("build the shared dashboard first, or supply its executable with --dashboard")
    sys.path[:0] = [str(APP_ROOT / "control"), str(APP_ROOT)]
    from common.paths import repo_root
    from src.agents.paths import data_root

    host = repo_root()
    module = "dashboard_catalog" if args.personal else "dashboard_pilot"
    if not (host / f"pipeline/src/assets/provenance/{module}.py").is_file():
        if args.skip_without_host:
            print("Catalog test requires its Project Rogue Play fixture.")
            return 77
        parser.error("set ROGUE_PLAY_HOST_ROOT to the Project Rogue Play checkout with the catalog")
    sys.path.insert(2, str(host))

    if args.hybrid:
        cache = Path(os.environ.get("XDG_CACHE_HOME") or Path.home() / ".cache")
        os.environ.setdefault("HF_HOME", str(cache / "huggingface"))
    mode = "personal" if args.personal else "synthetic"
    disposable = args.disposable or not args.personal
    with tempfile.TemporaryDirectory(prefix=f"{mode}-catalog-") as directory:
        root = Path(directory)
        home = provenance_home() if args.personal else root / "provenance"
        # Resolve the account root before isolating any disposable data. Personal
        # launches share the same CA_HOME and project data as the normal dashboard.
        os.environ.update({
            "ROGUE_PLAY_HOST_ROOT": str(host),
            "RP_PROVENANCE_HOME": str(home),
            "CA_HOME": str(root / "settings" if disposable else data_root()),
            "CA_DASHBOARD_KEYRING": "off",
        })
        if disposable:
            os.environ["XDG_CONFIG_HOME"] = str(root / "config")
            os.environ["XDG_CACHE_HOME"] = str(root / "cache")
        os.environ.pop("CA_DASHBOARD_TOKEN", None)
        os.environ.pop("RP_CATALOG_SESSION_KEY_FILE", None)
        child_environment = os.environ.copy()
        if disposable:
            child_environment.update({
                "ROGUE_PLAY_DATA": str(root / "data"),
                "ROGUE_PLAY_HOT": str(root / "hot"),
            })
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
            key_file = args.key_file or home / "catalog.key"
            child_environment["RP_CATALOG_SESSION_KEY_FILE"] = str(key_file)

            def catalog_factory():
                # The host's own defaults do not consult RP_PROVENANCE_HOME.
                # Follow key links on unlock, leaving SQLCipher's target checks intact.
                backend = importlib.import_module("pipeline.src.assets.provenance.dashboard_catalog")
                return backend.DashboardCatalog(
                    directory=args.directory or home.resolve() / "catalog",
                    key_file=key_file.resolve(),
                )

        from src.server.serving import ControlHTTPServer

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
            child_environment.update({
                "CA_CONTROL_URL": origin,
                # The test program uses only the server its runner names (test/support/no_live_control.hpp).
                "CA_TEST_CONTROL_URL": origin,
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
