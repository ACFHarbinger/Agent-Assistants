"""Monthly gzip archiver for the structured JSONL agent bus."""

from __future__ import annotations

import gzip
import json
import os
import re
import sys
import tempfile
from pathlib import Path
from typing import Any

if not __package__:
    sys.path.insert(0, str(Path(__file__).resolve().parents[2]))

from ci.agent import bus_log, bus_log_views


def archive_old_months(
    log_path: Path,
    *,
    keep_month: str | None = None,
    archive_dir: Path | None = None,
) -> dict[str, Any]:
    """Gzip closed events from months earlier than ``keep_month`` (``YYYY-MM``). Never deletes archives."""
    path = Path(log_path)
    bus_log._assert_writable_bus_path(path)
    cutoff = keep_month or bus_log.utc_now().strftime("%Y-%m")
    if not re.fullmatch(r"\d{4}-\d{2}", cutoff):
        raise bus_log.BusLogError(f"keep_month must be YYYY-MM, got {cutoff!r}")
    dest_dir = Path(archive_dir) if archive_dir else path.parent / "archive"

    with bus_log._bus_lock(path):
        if not path.is_file():
            return {"archived": 0, "kept": 0, "months": []}
        events = bus_log.read_events(path)
        state = bus_log_views.project_state(events, bus_path_name=path.name)
        active_ids = {c["id"] for c in state["open_claims"]} | {
            q["id"] for q in state["questions"] if not q["answered"]
        }

        by_month: dict[str, list[dict[str, Any]]] = {}
        kept: list[dict[str, Any]] = []
        for raw in events:
            clean = {k: v for k, v in raw.items() if k != "_line"}
            month = str(clean["ts"])[:7]
            if month < cutoff and clean["id"] not in active_ids:
                by_month.setdefault(month, []).append(clean)
            else:
                kept.append(clean)

        if not by_month:
            return {"archived": 0, "kept": len(kept), "months": []}

        dest_dir.mkdir(parents=True, exist_ok=True)
        for month, rows in sorted(by_month.items()):
            gz_path = dest_dir / f"events-{month}.jsonl.gz"
            existing_lines: list[str] = []
            seen_ids: set[str] = set()
            if gz_path.is_file():
                with gzip.open(gz_path, "rt", encoding="utf-8") as gz_in:
                    for line in gz_in:
                        stripped = line.strip()
                        if stripped:
                            existing_lines.append(stripped)
                            seen_ids.add(str(json.loads(stripped)["id"]))
            for row in rows:
                if row["id"] not in seen_ids:
                    existing_lines.append(json.dumps(row, ensure_ascii=False, separators=(",", ":")))
                    seen_ids.add(row["id"])
            tmp_fd, tmp_name = tempfile.mkstemp(dir=str(dest_dir), prefix=f".{month}-", suffix=".gz")
            os.close(tmp_fd)
            try:
                with gzip.open(tmp_name, "wt", encoding="utf-8") as gz_out:
                    gz_out.write("\n".join(existing_lines) + "\n")
                os.replace(tmp_name, gz_path)
            except Exception:
                if os.path.exists(tmp_name):
                    os.unlink(tmp_name)
                raise

        tmp_fd, tmp_log = tempfile.mkstemp(dir=str(path.parent), prefix=".events-", suffix=".jsonl")
        os.close(tmp_fd)
        try:
            with open(tmp_log, "w", encoding="utf-8") as out_f:
                for row in kept:
                    out_f.write(json.dumps(row, ensure_ascii=False, separators=(",", ":")) + "\n")
                out_f.flush()
                os.fsync(out_f.fileno())
            os.replace(tmp_log, path)
        except Exception:
            if os.path.exists(tmp_log):
                os.unlink(tmp_log)
            raise

        archived_count = sum(len(v) for v in by_month.values())
        return {"archived": archived_count, "kept": len(kept), "months": sorted(by_month)}
