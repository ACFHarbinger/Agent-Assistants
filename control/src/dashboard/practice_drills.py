"""HITL practice drills: Cross writes the attempt; this module only checks it.

Kinds: Lean proofs, optimization models, and small routing problems. A wrong
answer is stored and returned unchanged. The checker never writes a solution
into the attempt.
"""

from __future__ import annotations

import itertools
import json
import os
import re
import shutil
import subprocess
import tempfile
import threading
from pathlib import Path

from src.shared.errors import JobError
from src.shared.paths import data_root

_LOCK = threading.Lock()
_SORRY = re.compile(r"\b(sorry|admit)\b", re.IGNORECASE)
_IDENT = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*$")

# Hidden intended answers stay in this module. GET handlers never return them.
_DRILLS: tuple[dict, ...] = (
    {
        "id": "lean-zero-add",
        "kind": "lean",
        "title": "Lean: 0 + n = n",
        "prompt": (
            "Prove `theorem zero_add_drill (n : Nat) : 0 + n = n`. "
            "Write the proof yourself (a term, or tactics after `by`). "
            "The checker compiles your text with Lean; it does not fill the proof."
        ),
        "statement": "theorem zero_add_drill (n : Nat) : 0 + n = n",
        "attempt_help": "Write a Lean proof of the statement above.",
    },
    {
        "id": "optim-two-var",
        "kind": "optim",
        "title": "Optimization: two-variable LP",
        "prompt": (
            "Write a linear model for this problem, then claim an optimal assignment.\n"
            "Maximize 3x + 2y.\n"
            "Constraints: x + y ≤ 4, x ≤ 2, x ≥ 0, y ≥ 0.\n"
            "Use lines such as:\n"
            "  maximize 3*x + 2*y\n"
            "  x + y <= 4\n"
            "  x <= 2\n"
            "  x >= 0\n"
            "  y >= 0\n"
            "  claim: x=... y=... obj=...\n"
            "The solver checks your model and claim. It does not rewrite them."
        ),
        "attempt_help": "Write the model and a claimed assignment.",
        "intended": {
            "sense": "maximize",
            "objective": {"x": 3.0, "y": 2.0},
            "constraints": (
                {"coeffs": {"x": 1.0, "y": 1.0}, "sense": "<=", "rhs": 4.0},
                {"coeffs": {"x": 1.0}, "sense": "<=", "rhs": 2.0},
                {"coeffs": {"x": 1.0}, "sense": ">=", "rhs": 0.0},
                {"coeffs": {"y": 1.0}, "sense": ">=", "rhs": 0.0},
            ),
        },
    },
    {
        "id": "routing-a-to-e",
        "kind": "routing",
        "title": "Routing: shortest path A to E",
        "prompt": (
            "Undirected graph, start A, goal E. Write a walk as node names "
            "separated by spaces.\n"
            "Edges (cost): A-B 4, A-C 2, B-C 1, B-D 5, C-D 8, C-E 10, D-E 2.\n"
            "The checker scores your walk against a shortest-path solve. "
            "It does not replace your walk."
        ),
        "attempt_help": "Write a walk from A to E, for example A C ...",
        "graph": {
            "start": "A",
            "goal": "E",
            "edges": (
                ("A", "B", 4),
                ("A", "C", 2),
                ("B", "C", 1),
                ("B", "D", 5),
                ("C", "D", 8),
                ("C", "E", 10),
                ("D", "E", 2),
            ),
        },
    },
)

_BY_ID = {drill["id"]: drill for drill in _DRILLS}


def _public(drill: dict) -> dict:
    return {
        "id": drill["id"],
        "kind": drill["kind"],
        "title": drill["title"],
        "prompt": drill["prompt"],
        "statement": drill.get("statement", ""),
        "attempt_help": drill["attempt_help"],
    }


def _store_path() -> Path:
    folder = data_root() / "dashboard" / "practice_drills"
    folder.mkdir(parents=True, exist_ok=True)
    return folder / "attempts.json"


def _load_attempts() -> dict:
    path = _store_path()
    if not path.is_file():
        return {}
    try:
        value = json.loads(path.read_text(encoding="utf-8"))
    except json.JSONDecodeError:
        return {}
    return value if isinstance(value, dict) else {}


def _save_attempts(attempts: dict) -> None:
    path = _store_path()
    temporary = path.with_suffix(".json.tmp")
    temporary.write_text(json.dumps(attempts, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    temporary.replace(path)


def list_drills() -> dict:
    """GET /practice-drills — prompts only, never a solution."""
    with _LOCK:
        saved = _load_attempts()
    drills = []
    for drill in _DRILLS:
        row = _public(drill)
        last = saved.get(drill["id"])
        if isinstance(last, dict) and "attempt" in last:
            row["last_attempt"] = last.get("attempt", "")
            row["last_verdict"] = last.get("verdict", "")
        drills.append(row)
    return {"drills": drills, "kinds": ["lean", "optim", "routing"]}


def get_drill(slug: str) -> dict:
    drill = _BY_ID.get(slug)
    if drill is None:
        raise JobError(f"unknown drill {slug!r}", 404)
    row = _public(drill)
    with _LOCK:
        last = _load_attempts().get(slug)
    if isinstance(last, dict):
        row["last_attempt"] = last.get("attempt", "")
        row["last_verdict"] = last.get("verdict", "")
        row["last_detail"] = last.get("detail", "")
    return row


def submit(slug: str, body: dict | None) -> dict:
    drill = _BY_ID.get(slug)
    if drill is None:
        raise JobError(f"unknown drill {slug!r}", 404)
    if not isinstance(body, dict):
        raise JobError("submit body must be an object with an attempt", 400)
    attempt = body.get("attempt")
    if not isinstance(attempt, str):
        raise JobError("attempt must be the text Cross wrote", 400)
    result = check_attempt(drill, attempt)
    # Echo the submitted text byte-for-byte. Never substitute a solver answer.
    result["attempt"] = attempt
    result["rewritten"] = False
    result["id"] = slug
    result["kind"] = drill["kind"]
    with _LOCK:
        saved = _load_attempts()
        saved[slug] = {
            "attempt": attempt,
            "verdict": result["verdict"],
            "detail": result["detail"],
            "ok": result["ok"],
        }
        _save_attempts(saved)
    return result


def check_attempt(drill: dict, attempt: str) -> dict:
    kind = drill["kind"]
    if kind == "lean":
        return _check_lean(drill, attempt)
    if kind == "optim":
        return _check_optim(drill, attempt)
    if kind == "routing":
        return _check_routing(drill, attempt)
    raise JobError(f"unknown drill kind {kind!r}", 500)


def lean_available() -> bool:
    return _lean_bin() is not None


def _lean_bin() -> str | None:
    found = shutil.which("lean")
    if found:
        return found
    elan = Path.home() / ".elan" / "bin" / "lean"
    if elan.is_file() and os.access(elan, os.X_OK):
        return str(elan)
    return None


def _check_lean(drill: dict, attempt: str) -> dict:
    if not attempt.strip():
        return _verdict(False, "rejected", "empty attempt; write a proof")
    if _SORRY.search(attempt):
        return _verdict(False, "rejected", "proof uses sorry or admit; write the proof")
    lean = _lean_bin()
    if lean is None:
        return _verdict(False, "skipped", "lean is not installed; Lean execution skipped")
    source = _lean_source(drill, attempt)
    if drill["statement"] not in source and "zero_add_drill" not in source:
        return _verdict(False, "rejected", "attempt does not state the drill theorem; left as written")
    with tempfile.TemporaryDirectory(prefix="practice-drill-lean-") as folder:
        path = Path(folder) / "Drill.lean"
        path.write_text(source, encoding="utf-8")
        try:
            proc = subprocess.run(
                [lean, str(path)],
                check=False,
                capture_output=True,
                text=True,
                timeout=30,
            )
        except subprocess.TimeoutExpired:
            return _verdict(False, "rejected", "Lean timed out after 30s")
        except OSError as exc:
            return _verdict(False, "skipped", f"could not run Lean ({exc})")
    output = (proc.stdout or "") + (proc.stderr or "")
    output = output.strip()
    if proc.returncode == 0:
        return _verdict(True, "accepted", output or "Lean accepted the proof")
    return _verdict(False, "rejected", output or f"Lean exited {proc.returncode}")


def _lean_source(drill: dict, attempt: str) -> str:
    text = attempt.strip()
    statement = drill["statement"]
    if "theorem" in text:
        if statement.split(":")[0].strip() not in text and statement not in text:
            # Keep Cross's text, but still compile it; the statement check is separate.
            return text + "\n"
        return text + "\n"
    if text.startswith("by"):
        body = text[2:].strip()
        return f"{statement} := by\n{_indent_tactics(body)}\n"
    if re.match(r"^(induction|intro|intros|rw|simp|exact|apply|cases|refine)\b", text):
        return f"{statement} := by\n{_indent_tactics(text)}\n"
    return f"{statement} :=\n  {text}\n"


def _indent_tactics(body: str) -> str:
    lines = []
    for line in body.splitlines():
        lines.append(line if line.startswith((" ", "\t")) else f"  {line}")
    return "\n".join(lines)


def _check_optim(drill: dict, attempt: str) -> dict:
    if not attempt.strip():
        return _verdict(False, "rejected", "empty attempt; write the model")
    try:
        model = _parse_optim(attempt)
    except ValueError as exc:
        return _verdict(False, "rejected", str(exc))
    try:
        solved = _solve_lp(model)
    except Exception as exc:  # noqa: BLE001 - solver failure is a check result
        return _verdict(False, "rejected", f"solver could not read the model ({exc})")
    intended = _solve_lp(drill["intended"])
    detail_parts = [
        f"your model status={solved['status']}",
        f"your model objective={solved['objective']}",
    ]
    claim = model.get("claim")
    ok = solved["status"] == "optimal"
    if claim is None:
        ok = False
        detail_parts.append("missing claim: line; write the assignment you found")
    else:
        feasible_own = _point_feasible(model, claim)
        obj_own = _eval_obj(model["objective"], claim)
        detail_parts.append(
            f"claim feasible in your model={feasible_own} claim objective={obj_own}"
        )
        if not feasible_own:
            ok = False
        if solved["status"] == "optimal" and abs(obj_own - solved["objective"]) > 1e-6:
            ok = False
            detail_parts.append("claim is not optimal for the model you wrote")
        if "obj" in claim and abs(float(claim["obj"]) - obj_own) > 1e-6:
            ok = False
            detail_parts.append("claimed objective does not match the assignment")
        feasible_intended = _point_feasible(drill["intended"], claim)
        obj_intended = _eval_obj(drill["intended"]["objective"], claim)
        detail_parts.append(
            f"claim feasible for the drill={feasible_intended} "
            f"drill objective at claim={obj_intended}"
        )
        if not feasible_intended:
            ok = False
        if intended["status"] == "optimal" and abs(obj_intended - intended["objective"]) > 1e-6:
            ok = False
            detail_parts.append("claim is not optimal for the drill")
    if (
        intended["status"] == "optimal"
        and solved["status"] == "optimal"
        and abs(solved["objective"] - intended["objective"]) > 1e-6
    ):
        ok = False
        detail_parts.append("your model's optimum does not match the drill")
    return _verdict(ok, "accepted" if ok else "rejected", "; ".join(detail_parts))


def _parse_optim(attempt: str) -> dict:
    sense = None
    objective: dict[str, float] = {}
    constraints: list[dict] = []
    claim: dict[str, float] | None = None
    for raw in attempt.splitlines():
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        lower = line.lower()
        if lower.startswith(("maximize", "minimize", "max ", "min ")):
            sense = "maximize" if lower.startswith("max") else "minimize"
            expr = line.split(None, 1)[1] if " " in line else ""
            objective = _parse_linear(expr)
            continue
        if lower.startswith("claim"):
            claim = _parse_claim(line)
            continue
        if lower.startswith("subject to") or lower in {"s.t.", "st"}:
            continue
        constraints.append(_parse_constraint(line))
    if sense is None or not objective:
        raise ValueError("model needs a maximize or minimize objective")
    if not constraints:
        raise ValueError("model needs at least one constraint")
    return {
        "sense": sense,
        "objective": objective,
        "constraints": tuple(constraints),
        "claim": claim,
    }


def _parse_linear(expr: str) -> dict[str, float]:
    text = expr.replace(" ", "")
    if not text:
        raise ValueError("empty linear expression")
    if text[0] not in "+-":
        text = "+" + text
    parts = re.findall(r"[+-][^+-]+", text)
    coeffs: dict[str, float] = {}
    for part in parts:
        sign = -1.0 if part[0] == "-" else 1.0
        body = part[1:]
        if "*" in body:
            left, right = body.split("*", 1)
            if _IDENT.match(right) and _is_number(left):
                coeffs[right] = coeffs.get(right, 0.0) + sign * float(left)
                continue
            if _IDENT.match(left) and _is_number(right):
                coeffs[left] = coeffs.get(left, 0.0) + sign * float(right)
                continue
            raise ValueError(f"cannot parse term {part!r}")
        if _IDENT.match(body):
            coeffs[body] = coeffs.get(body, 0.0) + sign
            continue
        if _is_number(body):
            coeffs["_const"] = coeffs.get("_const", 0.0) + sign * float(body)
            continue
        # 3x form
        match = re.fullmatch(r"([0-9]*\.?[0-9]+)([A-Za-z_][A-Za-z0-9_]*)", body)
        if match:
            coeffs[match.group(2)] = coeffs.get(match.group(2), 0.0) + sign * float(match.group(1))
            continue
        raise ValueError(f"cannot parse term {part!r}")
    coeffs.pop("_const", None)
    if not coeffs:
        raise ValueError("linear expression has no variables")
    return coeffs


def _parse_constraint(line: str) -> dict:
    for sense in ("<=", ">=", "="):
        if sense in line:
            left, right = line.split(sense, 1)
            coeffs = _parse_linear(left)
            if not _is_number(right.strip()):
                raise ValueError(f"constraint right-hand side must be a number: {line!r}")
            return {"coeffs": coeffs, "sense": sense, "rhs": float(right.strip())}
    raise ValueError(f"constraint needs <=, >= or =: {line!r}")


def _parse_claim(line: str) -> dict[str, float]:
    body = line.split(":", 1)[1] if ":" in line else line[5:]
    claim: dict[str, float] = {}
    for token in re.split(r"[,\s]+", body.strip()):
        if not token:
            continue
        if "=" not in token:
            raise ValueError(f"claim token needs name=value: {token!r}")
        name, value = token.split("=", 1)
        name = name.strip()
        if name == "objective":
            name = "obj"
        if not _IDENT.match(name) and name != "obj":
            raise ValueError(f"bad claim name {name!r}")
        if not _is_number(value):
            raise ValueError(f"claim value must be a number: {token!r}")
        claim[name] = float(value)
    if not claim:
        raise ValueError("claim line is empty")
    return claim


def _is_number(text: str) -> bool:
    try:
        float(text)
        return True
    except ValueError:
        return False


def _eval_obj(objective: dict[str, float], point: dict[str, float]) -> float:
    return sum(coeff * float(point.get(name, 0.0)) for name, coeff in objective.items())


def _point_feasible(model: dict, point: dict[str, float]) -> bool:
    for row in model["constraints"]:
        value = sum(coeff * float(point.get(name, 0.0)) for name, coeff in row["coeffs"].items())
        rhs = float(row["rhs"])
        if row["sense"] == "<=" and value > rhs + 1e-7:
            return False
        if row["sense"] == ">=" and value < rhs - 1e-7:
            return False
        if row["sense"] == "=" and abs(value - rhs) > 1e-7:
            return False
    return True


def _solve_lp(model: dict) -> dict:
    try:
        return _solve_highs(model)
    except ImportError:
        return _solve_enum(model)


def _solve_highs(model: dict) -> dict:
    import highspy

    names = sorted({name for name in model["objective"]} | {
        name for row in model["constraints"] for name in row["coeffs"]
    })
    index = {name: i for i, name in enumerate(names)}
    highs = highspy.Highs()
    highs.setOptionValue("output_flag", False)
    highs.setOptionValue("log_to_console", False)
    inf = highspy.kHighsInf
    for _ in names:
        highs.addVar(-inf, inf)
    for name, coeff in model["objective"].items():
        highs.changeColCost(index[name], float(coeff))
    for row in model["constraints"]:
        cols = [index[name] for name in row["coeffs"]]
        vals = [float(row["coeffs"][name]) for name in row["coeffs"]]
        rhs = float(row["rhs"])
        if row["sense"] == "<=":
            highs.addRow(-inf, rhs, len(cols), cols, vals)
        elif row["sense"] == ">=":
            highs.addRow(rhs, inf, len(cols), cols, vals)
        else:
            highs.addRow(rhs, rhs, len(cols), cols, vals)
    sense = highspy.ObjSense.kMaximize if model["sense"] == "maximize" else highspy.ObjSense.kMinimize
    highs.changeObjectiveSense(sense)
    highs.run()
    status = str(highs.getModelStatus())
    optimal = "Optimal" in status or status.endswith("kOptimal")
    info = highs.getInfo()
    solution = highs.getSolution()
    point = {name: float(solution.col_value[index[name]]) for name in names}
    return {
        "status": "optimal" if optimal else status,
        "objective": float(info.objective_function_value) if optimal else float("nan"),
        "point": point,
        "engine": "highs",
    }


def _solve_enum(model: dict) -> dict:
    """Tiny fallback when HiGHS is missing: evaluate a coarse grid on ≤2 vars."""
    names = sorted({name for name in model["objective"]} | {
        name for row in model["constraints"] for name in row["coeffs"]
    })
    if len(names) > 2:
        raise RuntimeError("enumeration fallback supports at most two variables")
    best = None
    best_point = None
    steps = [i * 0.5 for i in range(17)]
    candidates = []
    if len(names) == 1:
        candidates = [{names[0]: x} for x in steps]
    else:
        candidates = [{names[0]: x, names[1]: y} for x in steps for y in steps]
    for point in candidates:
        if not _point_feasible(model, point):
            continue
        value = _eval_obj(model["objective"], point)
        better = (
            best is None
            or (model["sense"] == "maximize" and value > best)
            or (model["sense"] == "minimize" and value < best)
        )
        if better:
            best, best_point = value, point
    if best is None:
        return {"status": "infeasible", "objective": float("nan"), "point": {}, "engine": "enum"}
    return {"status": "optimal", "objective": float(best), "point": best_point, "engine": "enum"}


def _check_routing(drill: dict, attempt: str) -> dict:
    if not attempt.strip():
        return _verdict(False, "rejected", "empty attempt; write a walk")
    graph = drill["graph"]
    walk = [token.strip().upper() for token in re.split(r"[\s,>->]+", attempt.strip()) if token.strip()]
    if len(walk) < 2:
        return _verdict(False, "rejected", "walk needs at least a start and a goal")
    adj = _adjacency(graph["edges"])
    if walk[0] != graph["start"] or walk[-1] != graph["goal"]:
        return _verdict(
            False,
            "rejected",
            f"walk must start at {graph['start']} and end at {graph['goal']}; left as written",
        )
    cost = 0
    for left, right in itertools.pairwise(walk):
        edge = adj.get(left, {}).get(right)
        if edge is None:
            return _verdict(False, "rejected", f"no edge {left}-{right}; walk left as written")
        cost += edge
    optimum = _shortest_cost(adj, graph["start"], graph["goal"])
    detail = f"walk cost={cost}; shortest-path cost={optimum}"
    if optimum is None:
        return _verdict(False, "rejected", "goal is unreachable")
    if cost != optimum:
        return _verdict(False, "rejected", detail + "; walk is feasible but not shortest")
    return _verdict(True, "accepted", detail)


def _adjacency(edges) -> dict[str, dict[str, int]]:
    adj: dict[str, dict[str, int]] = {}
    for left, right, cost in edges:
        adj.setdefault(left, {})[right] = int(cost)
        adj.setdefault(right, {})[left] = int(cost)
    return adj


def _shortest_cost(adj: dict[str, dict[str, int]], start: str, goal: str) -> int | None:
    import heapq

    heap = [(0, start)]
    seen: dict[str, int] = {}
    while heap:
        cost, node = heapq.heappop(heap)
        if node in seen:
            continue
        seen[node] = cost
        if node == goal:
            return cost
        for nxt, weight in adj.get(node, {}).items():
            if nxt not in seen:
                heapq.heappush(heap, (cost + weight, nxt))
    return None


def _verdict(ok: bool, verdict: str, detail: str) -> dict:
    return {"ok": ok, "verdict": verdict, "detail": detail, "rewritten": False}
