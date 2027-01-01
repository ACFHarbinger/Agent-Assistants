"""WSmart-Route run-bundle and reproduction-manifest importer (LAB-05, LAB-06).

Standard-library only. Validates archived run bundles against the ADR-001
``run_manifest`` contract (schema version 1) as well as WSmart-Route campaign
``reproduction_manifest.json`` / ``PROVENANCE.txt`` / ``*.launch.json`` records,
and parses ``LAB1 `` stdout progress lines.

Writes imported run summaries under ``<CA_HOME>/lab/runs/<run_id>.json`` and
optionally records an ``#Experiment`` note or ``SUPPORTS``/``REFUTES`` empirical
claim evidence (never touching ``formal``, ``faithfulness``, or ``review``).
This module never launches WSmart-Route or any subprocess.
"""

from __future__ import annotations

import csv
import gzip
import hashlib
import json
import math
import os
import re
from collections.abc import Iterable, Mapping
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

from src.agents.lab import cozo as lab_cozo
from src.agents.lab.claims import Evidence, EvidenceKind
from src.agents.lab.goals import lab_root
from src.agents.lab.status import WSMART_ROUTE_ENV, find_wsmart_route
from src.agents.lab.vault import apply_evidence_at, vault_root
from src.agents.store.clock import now_rfc3339
from src.agents.store.jsontext import to_compact

LAB1_PREFIX = "LAB1 "
_SHA256_RE = re.compile(r"^[0-9a-f]{64}$")
_SAFE_ID_RE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9._-]{0,127}$")
_ON_MAIN = re.compile(r"\bon main\s+([0-9a-fA-F]{7,40})\b")
_PAPER_REV = re.compile(r"\bpaper\s+([0-9a-fA-F]{7,40})\b")
_MAIN_LINE = re.compile(r"^[ \t]*main[ \t]+([0-9a-fA-F]{7,40})[ \t]*$", re.MULTILINE)
_LAUNCHED_LINE = re.compile(
    r"^[ \t]*launched[ \t]+(\d{4}-\d{2}-\d{2}[ T]\d{2}:\d{2}(?::\d{2})?\S*)[ \t]*$",
    re.MULTILINE,
)
_REVISION_KEYS = ("producing_revision", "simulator_commit", "simulator")
_DIRTY_WORDS = {"true": True, "yes": True, "1": True, "false": False, "no": False, "0": False}
_LAB1_EVENTS = frozenset({"progress", "metric", "artifact", "done"})


def runs_dir() -> Path:
    return lab_root() / "runs"


def _valid_run_id(value: str) -> bool:
    return bool(value) and ".." not in value and bool(_SAFE_ID_RE.match(value))


def _sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _sha256_file(path: Path, chunk: int = 1 << 20) -> str:
    h = hashlib.sha256()
    with path.open("rb") as fh:
        for block in iter(lambda: fh.read(chunk), b""):
            h.update(block)
    return h.hexdigest()


def compute_metrics_sha256(
    metrics: Mapping[str, float],
    objective: Mapping[str, Any] | None = None,
    feasible: bool | None = None,
) -> str:
    """Canonical SHA-256 hash of a run's summary metrics, objective, and feasibility."""
    payload = {
        "feasible": feasible,
        "metrics": {str(k): float(v) for k, v in sorted(metrics.items())},
        "objective": objective,
    }
    raw = json.dumps(payload, sort_keys=True, separators=(",", ":"), allow_nan=False).encode("utf-8")
    return _sha256_bytes(raw)


def _is_sha256(value: object) -> bool:
    return isinstance(value, str) and bool(_SHA256_RE.match(value))


def _is_finite_number(value: object) -> bool:
    return isinstance(value, (int, float)) and not isinstance(value, bool) and math.isfinite(float(value))


def _safe_bundle_child(bundle_dir: Path, rel_path: str) -> Path:
    if not rel_path or rel_path.startswith(("/", "\\")) or "\x00" in rel_path:
        raise ValueError(f"artifact path `{rel_path}` must be relative to the bundle")
    parts = Path(rel_path).parts
    if ".." in parts:
        raise ValueError(f"artifact path `{rel_path}` escapes the bundle")
    root = bundle_dir.resolve()
    candidate = (bundle_dir / rel_path).resolve()
    try:
        candidate.relative_to(root)
    except ValueError as exc:
        raise ValueError(f"artifact path `{rel_path}` escapes the bundle") from exc
    return candidate


@dataclass
class ImportedArtifact:
    role: str
    path: str
    sha256: str
    media_type: str = ""
    verified: bool = False

    def to_dict(self) -> dict[str, Any]:
        return {
            "role": self.role,
            "path": self.path,
            "sha256": self.sha256,
            "media_type": self.media_type,
            "verified": self.verified,
        }


@dataclass
class ImportedRun:
    run_id: str
    kind: str  # "run_manifest" | "reproduction_manifest" | "launch_record"
    problem: str
    graph_id: str
    seed: int | None
    feasible: bool | None
    metrics: dict[str, float]
    objective: dict[str, Any] | None
    artifacts: list[ImportedArtifact] = field(default_factory=list)
    streams: dict[str, int | str] = field(default_factory=dict)
    manifest_path: str = ""
    manifest_sha256: str = ""
    metrics_sha256: str = ""
    instance_sha256: str = ""
    graph_sha256: str = ""
    budget: str = ""
    tier: str = ""
    exploration_mode: bool = False
    golden_eligible: bool = True
    platform: str = ""
    producing_revision: str | None = None
    experiment_note: str | None = None
    imported_at: str = ""
    extra: dict[str, Any] = field(default_factory=dict)

    def to_dict(self) -> dict[str, Any]:
        return {
            "run_id": self.run_id,
            "kind": self.kind,
            "problem": self.problem,
            "graph_id": self.graph_id,
            "seed": self.seed,
            "feasible": self.feasible,
            "metrics": dict(self.metrics),
            "objective": self.objective,
            "artifacts": [a.to_dict() for a in self.artifacts],
            "streams": dict(self.streams),
            "manifest_path": self.manifest_path,
            "manifest_sha256": self.manifest_sha256,
            "metrics_sha256": self.metrics_sha256,
            "instance_sha256": self.instance_sha256,
            "graph_sha256": self.graph_sha256,
            "budget": self.budget,
            "tier": self.tier,
            "exploration_mode": self.exploration_mode,
            "golden_eligible": self.golden_eligible,
            "platform": self.platform,
            "producing_revision": self.producing_revision,
            "experiment_note": self.experiment_note,
            "imported_at": self.imported_at,
            "extra": dict(self.extra),
        }

    @classmethod
    def from_dict(cls, data: Mapping[str, Any]) -> ImportedRun:
        artifacts = [
            ImportedArtifact(
                role=str(item.get("role") or ""),
                path=str(item.get("path") or ""),
                sha256=str(item.get("sha256") or ""),
                media_type=str(item.get("media_type") or ""),
                verified=bool(item.get("verified", False)),
            )
            for item in data.get("artifacts") or []
            if isinstance(item, Mapping)
        ]
        metrics: dict[str, float] = {}
        for k, v in (data.get("metrics") or {}).items():
            if _is_finite_number(v):
                metrics[str(k)] = float(v)
        streams: dict[str, int | str] = {}
        for k, v in (data.get("streams") or {}).items():
            if isinstance(v, (int, str)) and not isinstance(v, bool):
                streams[str(k)] = v
        seed_raw = data.get("seed")
        seed = int(seed_raw) if isinstance(seed_raw, int) and not isinstance(seed_raw, bool) else None
        feasible_raw = data.get("feasible")
        feasible = bool(feasible_raw) if isinstance(feasible_raw, bool) else None
        objective = data.get("objective") if isinstance(data.get("objective"), dict) else None
        return cls(
            run_id=str(data.get("run_id") or ""),
            kind=str(data.get("kind") or "run_manifest"),
            problem=str(data.get("problem") or ""),
            graph_id=str(data.get("graph_id") or ""),
            seed=seed,
            feasible=feasible,
            metrics=metrics,
            objective=objective,
            artifacts=artifacts,
            streams=streams,
            manifest_path=str(data.get("manifest_path") or ""),
            manifest_sha256=str(data.get("manifest_sha256") or ""),
            metrics_sha256=str(data.get("metrics_sha256") or ""),
            instance_sha256=str(data.get("instance_sha256") or ""),
            graph_sha256=str(data.get("graph_sha256") or ""),
            budget=str(data.get("budget") or ""),
            tier=str(data.get("tier") or ""),
            exploration_mode=bool(data.get("exploration_mode", False)),
            golden_eligible=bool(data.get("golden_eligible", True)),
            platform=str(data.get("platform") or ""),
            producing_revision=(
                str(data["producing_revision"]) if data.get("producing_revision") is not None else None
            ),
            experiment_note=(
                str(data["experiment_note"]) if data.get("experiment_note") is not None else None
            ),
            imported_at=str(data.get("imported_at") or ""),
            extra=dict(data.get("extra") or {}),
        )


def parse_lab1_lines(lines: Iterable[str]) -> list[dict[str, Any]]:
    """Parse ``LAB1 `` JSON stdout events, ignoring ``POLICY_VIZ_START`` and other noise."""
    events: list[dict[str, Any]] = []
    for raw in lines:
        line = raw.rstrip("\r\n")
        if not line.startswith(LAB1_PREFIX):
            continue
        payload = line[len(LAB1_PREFIX) :].strip()
        if not payload:
            continue
        try:
            obj = json.loads(payload)
        except ValueError as exc:
            raise ValueError(f"invalid LAB1 JSON event: {exc}") from exc
        if not isinstance(obj, dict):
            raise ValueError("LAB1 event must be a JSON object")
        kind = obj.get("event")
        if kind not in _LAB1_EVENTS:
            raise ValueError(f"unknown LAB1 event `{kind}`")
        events.append(obj)
    return events


def read_file_manifest_csv_gz(path: Path) -> list[dict[str, Any]]:
    """Read a WSmart-Route ``Evidence/*.csv.gz`` file manifest."""
    rows: list[dict[str, Any]] = []
    with gzip.open(path, "rt", encoding="utf-8", newline="") as fh:
        reader = csv.DictReader(fh)
        for row in reader:
            rows.append(
                {
                    "path": str(row.get("path") or ""),
                    "bytes": int(row["bytes"]) if str(row.get("bytes") or "").isdigit() else 0,
                    "sha256": str(row.get("sha256") or ""),
                    "mtime_utc": str(row.get("mtime_utc") or ""),
                }
            )
    return rows


def _optional_text(value: Any) -> str | None:
    if not isinstance(value, str):
        return None
    text = value.strip()
    return text or None


def _parse_launch_record_text(text: str, default_id: str) -> dict[str, Any]:
    lines = [ln.strip() for ln in text.splitlines() if ln.strip() and not ln.strip().startswith("#")]
    if lines and all(":" in ln and " " not in ln.partition(":")[0].strip() for ln in lines):
        rec: dict[str, Any] = {"id": default_id}
        for ln in lines:
            key, _, val = ln.partition(":")
            rec[key.strip().lower().replace(" ", "_")] = val.strip()
        return rec
    rec = {"id": default_id}
    found = _MAIN_LINE.search(text) or _ON_MAIN.search(text)
    if found:
        rec["producing_revision"] = found.group(1)
    paper = _PAPER_REV.search(text)
    if paper:
        rec["paper_revision"] = paper.group(1)
    launched = _LAUNCHED_LINE.search(text)
    if launched:
        rec["launched"] = launched.group(1)
    return rec


def _producing_revision_from(record: Mapping[str, Any]) -> str | None:
    for key in _REVISION_KEYS:
        text = _optional_text(record.get(key))
        if text and text.lower() != "unknown":
            return text
    return None


def _producing_dirty_from(record: Mapping[str, Any]) -> bool | None:
    for key in ("producing_dirty", "dirty", "code_dirty"):
        value = record.get(key)
        if isinstance(value, str):
            return _DIRTY_WORDS.get(value.strip().lower())
        if value is not None:
            return bool(value)
    return None


def _resolve_source_path(raw: str | Path) -> Path:
    candidate = Path(raw)
    if candidate.is_absolute():
        return candidate
    env_dir = os.environ.get(WSMART_ROUTE_ENV)
    if env_dir:
        wsr = find_wsmart_route(env_dir)
        joined = wsr / candidate
        if joined.exists():
            return joined
    return candidate


def _validate_run_manifest(
    data: Mapping[str, Any],
    *,
    bundle_dir: Path | None,
    expected_metrics_sha256: str | None = None,
    verify_artifacts: bool = True,
) -> ImportedRun:
    if data.get("schema_version") != 1:
        raise ValueError(f"unsupported run_manifest schema_version: {data.get('schema_version')!r}")
    run_id = _optional_text(data.get("run_id"))
    if not run_id or not _valid_run_id(run_id):
        raise ValueError(f"run_id `{data.get('run_id')}` is missing or not a safe id")
    problem = _optional_text(data.get("problem"))
    if not problem:
        raise ValueError("problem is required")
    graph_id = _optional_text(data.get("graph_id"))
    if not graph_id:
        raise ValueError("graph_id is required")
    seed_raw = data.get("seed")
    if not isinstance(seed_raw, int) or isinstance(seed_raw, bool):
        raise ValueError("seed must be an integer")
    raw_metrics = data.get("metrics")
    if not isinstance(raw_metrics, Mapping):
        raise ValueError("metrics must be an object")
    metrics: dict[str, float] = {}
    for key, value in raw_metrics.items():
        if not _is_finite_number(value):
            raise ValueError(f"metric `{key}` must be a finite number")
        metrics[str(key)] = float(value)
    feasible_raw = data.get("feasible")
    feasible = feasible_raw if isinstance(feasible_raw, bool) else None
    objective = data.get("objective")
    if objective is not None:
        if not isinstance(objective, Mapping):
            raise ValueError("objective must be an object")
        values = objective.get("values")
        sense = objective.get("sense")
        if not isinstance(values, list) or not all(_is_finite_number(v) for v in values):
            raise ValueError("objective.values must be an array of finite numbers")
        if not isinstance(sense, list) or not all(s in {"min", "max"} for s in sense):
            raise ValueError("objective.sense must contain 'min' or 'max'")
        objective = {"values": [float(v) for v in values], "sense": list(sense)}

    raw_artifacts = data.get("artifacts")
    if not isinstance(raw_artifacts, list):
        raise ValueError("artifacts must be an array")
    artifacts: list[ImportedArtifact] = []
    for entry in raw_artifacts:
        if not isinstance(entry, Mapping):
            raise ValueError("each artifact must be an object")
        role = _optional_text(entry.get("role")) or ""
        rel = _optional_text(entry.get("path")) or ""
        digest = _optional_text(entry.get("sha256")) or ""
        media_type = _optional_text(entry.get("media_type")) or ""
        if not role or not rel or not _is_sha256(digest):
            raise ValueError(f"artifact `{rel or role}` needs role, path, and 64-hex sha256")
        verified = False
        if bundle_dir is not None and verify_artifacts:
            target = _safe_bundle_child(bundle_dir, rel)
            if not target.is_file():
                raise ValueError(f"missing artifact file `{rel}`")
            actual = _sha256_file(target)
            if actual != digest:
                raise ValueError(
                    f"artifact hash mismatch for `{rel}`: expected {digest}, got {actual}"
                )
            verified = True
        artifacts.append(
            ImportedArtifact(
                role=role,
                path=rel,
                sha256=digest,
                media_type=media_type,
                verified=verified,
            )
        )

    instance_sha = _optional_text(data.get("instance_sha256")) or ""
    if instance_sha and not _is_sha256(instance_sha):
        raise ValueError("instance_sha256 must be a 64-hex string")
    graph_sha = _optional_text(data.get("graph_sha256")) or ""
    if graph_sha and not _is_sha256(graph_sha):
        raise ValueError("graph_sha256 must be a 64-hex string")

    streams: dict[str, int | str] = {}
    raw_streams = data.get("streams")
    if isinstance(raw_streams, Mapping):
        for k, v in raw_streams.items():
            if isinstance(v, (int, str)) and not isinstance(v, bool):
                streams[str(k)] = v

    metrics_sha = compute_metrics_sha256(metrics, objective, feasible)
    declared_metrics_sha = _optional_text(data.get("metrics_sha256"))
    if declared_metrics_sha:
        if not _is_sha256(declared_metrics_sha):
            raise ValueError("metrics_sha256 must be a 64-hex string")
        if declared_metrics_sha != metrics_sha:
            raise ValueError(
                f"metrics hash mismatch: manifest declared {declared_metrics_sha}, computed {metrics_sha}"
            )
    if expected_metrics_sha256:
        if not _is_sha256(expected_metrics_sha256):
            raise ValueError("expected_metrics_sha256 must be a 64-hex string")
        if expected_metrics_sha256 != metrics_sha:
            raise ValueError(
                f"metrics hash mismatch: expected {expected_metrics_sha256}, computed {metrics_sha}"
            )

    budget = _optional_text(data.get("budget")) or ""
    tier = _optional_text(data.get("tier")) or ""
    exploration_mode = bool(data.get("exploration_mode", False)) or tier == "exploration"
    golden_eligible = not exploration_mode and budget != "wall_clock" and tier != "non_golden"
    if not tier:
        tier = "exploration" if exploration_mode else ("golden" if golden_eligible else "non_golden")

    return ImportedRun(
        run_id=run_id,
        kind="run_manifest",
        problem=problem,
        graph_id=graph_id,
        seed=seed_raw,
        feasible=feasible,
        metrics=metrics,
        objective=objective,
        artifacts=artifacts,
        streams=streams,
        metrics_sha256=metrics_sha,
        instance_sha256=instance_sha,
        graph_sha256=graph_sha,
        budget=budget,
        tier=tier,
        exploration_mode=exploration_mode,
        golden_eligible=golden_eligible,
        platform=_optional_text(data.get("platform")) or "",
        producing_revision=_optional_text(data.get("producing_revision")),
        experiment_note=_optional_text(data.get("experiment_note")),
        imported_at=now_rfc3339(),
    )


def _import_reproduction_manifest(path: Path, data: Mapping[str, Any]) -> ImportedRun:
    networks = data.get("networks")
    if not isinstance(networks, Mapping):
        raise ValueError("reproduction manifest must contain a networks object")
    raw_bytes = path.read_bytes()
    manifest_sha = _sha256_bytes(raw_bytes)
    run_id = _optional_text(data.get("run_id")) or f"repro-{manifest_sha[:12]}"
    if not _valid_run_id(run_id):
        run_id = f"repro-{manifest_sha[:12]}"
    code_commit = _optional_text(data.get("code_commit"))
    code_dirty = data.get("code_dirty") if isinstance(data.get("code_dirty"), bool) else None
    metrics = {"network_count": float(len(networks)), "run_count": float(len(data.get("runs") or []))}
    metrics_sha = compute_metrics_sha256(metrics, None, None)
    return ImportedRun(
        run_id=run_id,
        kind="reproduction_manifest",
        problem="wsmart_route",
        graph_id="campaign",
        seed=None,
        feasible=None,
        metrics=metrics,
        objective=None,
        manifest_path=str(path),
        manifest_sha256=manifest_sha,
        metrics_sha256=metrics_sha,
        exploration_mode=False,
        golden_eligible=code_commit is not None and code_dirty is False,
        tier="golden" if (code_commit is not None and code_dirty is False) else "non_golden",
        platform=str(data.get("python") or ""),
        producing_revision=code_commit,
        imported_at=now_rfc3339(),
        extra={
            "extraction_revision": data.get("extraction_revision"),
            "extraction_dirty": data.get("extraction_dirty"),
            "dependency_lock_sha256": data.get("dependency_lock_sha256"),
            "solvers": data.get("solvers") or {},
            "networks": list(networks.keys()),
        },
    )


def _import_launch_record(path: Path) -> ImportedRun:
    raw_bytes = path.read_bytes()
    manifest_sha = _sha256_bytes(raw_bytes)
    text = raw_bytes.decode("utf-8")
    if text.lstrip().startswith("{"):
        parsed = json.loads(text)
        if not isinstance(parsed, dict):
            raise ValueError("launch record JSON must be an object")
        rec = parsed
    else:
        rec = _parse_launch_record_text(text, path.parent.name or path.stem)
    run_id = _optional_text(rec.get("id") or rec.get("run_id")) or f"launch-{manifest_sha[:12]}"
    if not _valid_run_id(run_id):
        run_id = f"launch-{manifest_sha[:12]}"
    producing_rev = _producing_revision_from(rec)
    producing_dirty = _producing_dirty_from(rec)
    metrics: dict[str, float] = {}
    metrics_sha = compute_metrics_sha256(metrics, None, None)
    return ImportedRun(
        run_id=run_id,
        kind="launch_record",
        problem="wsmart_route",
        graph_id="campaign",
        seed=None,
        feasible=None,
        metrics=metrics,
        objective=None,
        manifest_path=str(path),
        manifest_sha256=manifest_sha,
        metrics_sha256=metrics_sha,
        exploration_mode=False,
        golden_eligible=producing_rev is not None and producing_dirty is False,
        tier="golden" if (producing_rev is not None and producing_dirty is False) else "non_golden",
        producing_revision=producing_rev,
        imported_at=now_rfc3339(),
        extra={
            "producing_dirty": producing_dirty,
            "paper_revision": _optional_text(rec.get("paper_revision") or rec.get("paper")),
            "launched": _optional_text(rec.get("launched")),
        },
    )


def _write_experiment_note(run: ImportedRun) -> str | None:
    vault = vault_root()
    if vault is None:
        return None
    exp_dir = vault / "experiments"
    exp_dir.mkdir(parents=True, exist_ok=True)
    rel = f"experiments/{run.run_id}.md"
    path = exp_dir / f"{run.run_id}.md"
    lines = [
        "---",
        f"run_id: {run.run_id}",
        f"problem: {json.dumps(run.problem)}",
        f"graph_id: {json.dumps(run.graph_id)}",
        f"seed: {run.seed if run.seed is not None else 'null'}",
        f"manifest_sha256: {run.manifest_sha256}",
        f"metrics_sha256: {run.metrics_sha256}",
        f"exploration_mode: {str(run.exploration_mode).lower()}",
        f"golden_eligible: {str(run.golden_eligible).lower()}",
        "tags: [Experiment, Run]",
        "---",
        f"# Experiment Run `{run.run_id}`",
        "",
        f"- Problem: `{run.problem}`",
        f"- Graph: `{run.graph_id}`",
        f"- Tier: `{run.tier}`",
        f"- Metrics SHA-256: `{run.metrics_sha256}`",
        "",
    ]
    path.write_text("\n".join(lines), encoding="utf-8")
    return rel


def _save_run(run: ImportedRun) -> Path:
    directory = runs_dir()
    directory.mkdir(parents=True, exist_ok=True)
    target = directory / f"{run.run_id}.json"
    tmp = target.with_suffix(".json.tmp")
    tmp.write_text(to_compact(run.to_dict()) + "\n", encoding="utf-8")
    os.replace(tmp, target)
    upsert = getattr(lab_cozo.index(), "upsert_run", None)
    if callable(upsert):
        upsert(run.to_dict())
    return target


def import_run(
    source_path: str | Path | None = None,
    *,
    manifest: Mapping[str, Any] | None = None,
    bundle_dir: str | Path | None = None,
    expected_metrics_sha256: str | None = None,
    experiment_note: str | None = None,
    create_experiment_note: bool = False,
    claim_evidence: Mapping[str, str] | None = None,
) -> ImportedRun:
    """Validate and import a WSmart-Route run bundle or manifest into ``<CA_HOME>/lab/runs/``."""
    if manifest is not None:
        bdir = _resolve_source_path(bundle_dir) if bundle_dir is not None else None
        raw_bytes = json.dumps(dict(manifest), sort_keys=True, separators=(",", ":")).encode("utf-8")
        run = _validate_run_manifest(
            manifest,
            bundle_dir=bdir,
            expected_metrics_sha256=expected_metrics_sha256,
            verify_artifacts=bdir is not None,
        )
        run.manifest_sha256 = _sha256_bytes(raw_bytes)
        if bdir is not None:
            run.manifest_path = str(bdir)
    else:
        if source_path is None:
            raise ValueError("path or manifest is required")
        resolved = _resolve_source_path(source_path)
        if not resolved.exists():
            raise FileNotFoundError(f"run source `{source_path}` does not exist")
        if resolved.is_dir():
            if (resolved / "run_manifest.json").is_file():
                manifest_file = resolved / "run_manifest.json"
                raw_bytes = manifest_file.read_bytes()
                data = json.loads(raw_bytes.decode("utf-8"))
                if not isinstance(data, Mapping):
                    raise ValueError("run_manifest.json must be a JSON object")
                run = _validate_run_manifest(
                    data,
                    bundle_dir=resolved,
                    expected_metrics_sha256=expected_metrics_sha256,
                )
                run.manifest_path = str(manifest_file)
                run.manifest_sha256 = _sha256_bytes(raw_bytes)
            elif (resolved / "reproduction_manifest.json").is_file():
                manifest_file = resolved / "reproduction_manifest.json"
                data = json.loads(manifest_file.read_text(encoding="utf-8"))
                if not isinstance(data, Mapping):
                    raise ValueError("reproduction_manifest.json must be a JSON object")
                run = _import_reproduction_manifest(manifest_file, data)
            elif (resolved / "PROVENANCE.txt").is_file():
                run = _import_launch_record(resolved / "PROVENANCE.txt")
            else:
                launch_files = sorted(resolved.glob("*.launch.json"))
                if not launch_files:
                    raise ValueError(
                        f"directory `{source_path}` has no run_manifest.json, "
                        "reproduction_manifest.json, PROVENANCE.txt, or *.launch.json"
                    )
                run = _import_launch_record(launch_files[0])
        elif resolved.name.lower().endswith(".txt") or resolved.name.endswith(".launch.json"):
            run = _import_launch_record(resolved)
        else:
            raw_bytes = resolved.read_bytes()
            data = json.loads(raw_bytes.decode("utf-8"))
            if not isinstance(data, Mapping):
                raise ValueError(f"manifest `{source_path}` must be a JSON object")
            if "schema_version" in data:
                run = _validate_run_manifest(
                    data,
                    bundle_dir=resolved.parent,
                    expected_metrics_sha256=expected_metrics_sha256,
                )
                run.manifest_path = str(resolved)
                run.manifest_sha256 = _sha256_bytes(raw_bytes)
            elif "networks" in data:
                run = _import_reproduction_manifest(resolved, data)
            else:
                raise ValueError(f"unrecognized manifest format in `{source_path}`")

    if experiment_note:
        run.experiment_note = experiment_note
    elif create_experiment_note:
        note_rel = _write_experiment_note(run)
        if note_rel:
            run.experiment_note = note_rel

    if claim_evidence is not None:
        rel_claim = _optional_text(claim_evidence.get("path"))
        kind = _optional_text(claim_evidence.get("kind"))
        if not rel_claim or kind not in EvidenceKind.VALUES:
            raise ValueError(f"claim_evidence requires path and kind in {' | '.join(EvidenceKind.VALUES)}")
        # ADR-001 §4: a run may only append empirical SUPPORTS/REFUTES evidence.
        apply_evidence_at(rel_claim, Evidence(kind=kind, run=run.run_id))

    _save_run(run)
    return run


def list_runs() -> list[ImportedRun]:
    directory = runs_dir()
    if not directory.is_dir():
        return []
    out: list[ImportedRun] = []
    for path in sorted(directory.glob("*.json")):
        try:
            data = json.loads(path.read_text(encoding="utf-8"))
        except (OSError, ValueError):
            continue
        if isinstance(data, Mapping):
            out.append(ImportedRun.from_dict(data))
    return out


def get_run(run_id: str) -> ImportedRun:
    if not _valid_run_id(run_id):
        raise ValueError(f"run id `{run_id}` is not a safe id")
    path = runs_dir() / f"{run_id}.json"
    if not path.is_file():
        raise FileNotFoundError(f"run `{run_id}` is not imported")
    data = json.loads(path.read_text(encoding="utf-8"))
    if not isinstance(data, Mapping):
        raise ValueError(f"run record `{run_id}` is not a JSON object")
    return ImportedRun.from_dict(data)
