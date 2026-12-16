"""data-viz: charts CSV/JSON files attached to an #Experiment note.

Port of Second-Mind ``plugins/data-viz/index.js``. Renders static SVG plus a
preview table into the ``experiment-panel:data-viz`` slot.
"""

from __future__ import annotations

import json
import math
import re

SLOT = "experiment-panel:data-viz"
MAX_POINTS = 400
PREVIEW_ROWS = 20
MAX_SERIES = 6
MAX_HTML = 240 * 1024
WIDTH = 640
HEIGHT = 260
PAD = {"top": 12, "right": 16, "bottom": 28, "left": 56}


def escape(text) -> str:
    return (
        str(text)
        .replace("&", "&#38;")
        .replace("<", "&#60;")
        .replace(">", "&#62;")
        .replace('"', "&#34;")
        .replace("'", "&#39;")
    )


def is_experiment(supertags) -> bool:
    """True for an ``Experiment`` supertag, written with or without its ``#``, in any case."""
    return any(str(tag).lstrip("#").casefold() == "experiment" for tag in (supertags or []))


def parse_csv(text: str) -> dict | None:
    rows: list[list[str]] = []
    row: list[str] = []
    field = ""
    quoted = False
    source = text[1:] if text[:1] == "\ufeff" else text
    i = 0
    while i < len(source):
        c = source[i]
        if quoted:
            if c == '"':
                if i + 1 < len(source) and source[i + 1] == '"':
                    field += '"'
                    i += 1
                else:
                    quoted = False
            else:
                field += c
        elif c == '"':
            quoted = True
        elif c == ",":
            row.append(field)
            field = ""
        elif c in "\n\r":
            if c == "\r" and i + 1 < len(source) and source[i + 1] == "\n":
                i += 1
            row.append(field)
            rows.append(row)
            row = []
            field = ""
        else:
            field += c
        i += 1
    if field != "" or row:
        row.append(field)
        rows.append(row)
    filled = [r for r in rows if any(cell.strip() != "" for cell in r)]
    if not filled:
        return None
    header, body = filled[0], filled[1:]
    return {
        "header": [h.strip() or f"column {i + 1}" for i, h in enumerate(header)],
        "rows": body,
    }


def cell_text(value) -> str:
    if value is None:
        return ""
    if isinstance(value, (dict, list)):
        return json.dumps(value)
    return str(value)


def table_from_json(value) -> dict | None:
    if isinstance(value, list):
        if not value:
            return None
        if all(isinstance(item, dict) for item in value):
            header: list[str] = []
            for item in value:
                for key in item:
                    if key not in header:
                        header.append(key)
            return {
                "header": header,
                "rows": [[cell_text(item.get(key)) for key in header] for item in value],
            }
        if all(isinstance(item, list) for item in value):
            width = max(len(item) for item in value)
            first = value[0]
            named = len(first) == width and all(isinstance(cell, str) for cell in first)
            header = list(first) if named else [f"column {i + 1}" for i in range(width)]
            body = value[1:] if named else value
            return {
                "header": header,
                "rows": [[cell_text(item[i] if i < len(item) else "") for i in range(len(header))]
                         for item in body],
            }
        if all(isinstance(item, (int, float)) and not isinstance(item, bool) for item in value):
            return {"header": ["index", "value"], "rows": [[str(i), str(item)] for i, item in enumerate(value)]}
        return None
    if isinstance(value, dict):
        keys = [key for key, val in value.items() if isinstance(val, list)]
        if not keys:
            return None
        length = max(len(value[key]) for key in keys)
        rows = []
        for i in range(length):
            rows.append([cell_text(value[key][i] if i < len(value[key]) else "") for key in keys])
        return {"header": keys, "rows": rows}
    return None


def number_of(cell):
    text = str(cell).strip()
    if text == "":
        return None
    try:
        value = float(text)
    except ValueError:
        return None
    return value if math.isfinite(value) else None


def numeric_columns(table: dict) -> list[int]:
    out = []
    for column, _name in enumerate(table["header"]):
        filled = 0
        numbers = 0
        for row in table["rows"]:
            cell = row[column] if column < len(row) else ""
            if cell is None or str(cell).strip() == "":
                continue
            filled += 1
            if number_of(cell) is not None:
                numbers += 1
        if numbers >= 2 and numbers >= filled * 0.8:
            out.append(column)
    return out


def chart_of(table: dict) -> dict | None:
    numeric = numeric_columns(table)
    if not numeric:
        return None
    use_x = len(numeric) >= 2 and numeric[0] == 0
    x_column = 0 if use_x else None
    columns = [c for c in numeric if c != x_column]
    xs = [number_of(row[0]) if use_x else i + 1 for i, row in enumerate(table["rows"])]
    series = [
        {
            "name": table["header"][column],
            "values": [number_of(row[column] if column < len(row) else "") for row in table["rows"]],
        }
        for column in columns[:MAX_SERIES]
    ]
    return {
        "xName": table["header"][0] if use_x else "row",
        "x": xs,
        "series": series,
        "hidden": [table["header"][c] for c in columns[MAX_SERIES:]],
    }


def thin(length: int, limit: int) -> list[int]:
    if length <= limit:
        return list(range(length))
    step = (length - 1) / (limit - 1)
    return [round(i * step) for i in range(limit)]


def label(value: float) -> str:
    if not math.isfinite(value):
        return ""
    size = abs(value)
    if size != 0 and (size >= 1e6 or size < 1e-3):
        return f"{value:.2e}"
    return str(float(f"{value:.4g}"))


def extent(values) -> tuple[float, float] | None:
    nums = [v for v in values if v is not None and math.isfinite(v)]
    if not nums:
        return None
    lo, hi = min(nums), max(nums)
    if lo == hi:
        return lo - 1, hi + 1
    return lo, hi


def svg_chart(chart: dict, title: str) -> str:
    keep = thin(len(chart["x"]), MAX_POINTS)
    xs = extent(chart["x"][i] for i in keep)
    ys = extent(v for s in chart["series"] for v in (s["values"][i] for i in keep))
    if not xs or not ys:
        return ""
    plot_w = WIDTH - PAD["left"] - PAD["right"]
    plot_h = HEIGHT - PAD["top"] - PAD["bottom"]

    def sx(v):
        return PAD["left"] + ((v - xs[0]) / (xs[1] - xs[0])) * plot_w

    def sy(v):
        return PAD["top"] + plot_h - ((v - ys[0]) / (ys[1] - ys[0])) * plot_h

    lines = []
    for index, series in enumerate(chart["series"]):
        runs = []
        run = []
        for i in keep:
            x, y = chart["x"][i], series["values"][i]
            if x is None or y is None:
                if run:
                    runs.append(run)
                    run = []
            else:
                run.append(f"{sx(x):.1f},{sy(y):.1f}")
        if run:
            runs.append(run)
        lines.append("".join(
            f'<polyline class="s{index + 1}" points="{" ".join(points)}">'
            f'<title>{escape(series["name"])}</title></polyline>'
            for points in runs
        ))
    grid = []
    for t in (0, 0.5, 1):
        value = ys[0] + t * (ys[1] - ys[0])
        y = f"{sy(value):.1f}"
        grid.append(
            f'<line class="grid" x1="{PAD["left"]}" x2="{WIDTH - PAD["right"]}" y1="{y}" y2="{y}"/>'
            f'<text class="tick" x="{PAD["left"] - 6}" y="{y}" text-anchor="end" '
            f'dominant-baseline="middle">{escape(label(value))}</text>'
        )
    x_ticks = []
    for t in (0, 1):
        value = xs[0] + t * (xs[1] - xs[0])
        x_ticks.append(
            f'<text class="tick" x="{sx(value):.1f}" y="{HEIGHT - 8}" '
            f'text-anchor="{"start" if t == 0 else "end"}">{escape(label(value))}</text>'
        )
    x_name = (
        f'<text class="tick" x="{PAD["left"] + plot_w / 2}" y="{HEIGHT - 8}" '
        f'text-anchor="middle">{escape(chart["xName"])}</text>'
    )
    return (
        f'<svg viewBox="0 0 {WIDTH} {HEIGHT}" role="img" aria-label="{escape(title)}">'
        f'{"".join(grid)}{"".join(x_ticks)}{x_name}{"".join(lines)}</svg>'
    )


def legend(chart: dict) -> str:
    if len(chart["series"]) < 2:
        return ""
    items = "".join(
        f'<li><span class="key k{i + 1}"></span>{escape(s["name"])}</li>'
        for i, s in enumerate(chart["series"])
    )
    return f'<ul class="legend">{items}</ul>'


def preview(table: dict) -> str:
    head = "".join(f'<th scope="col">{escape(h)}</th>' for h in table["header"])
    body = "".join(
        "<tr>"
        + "".join(f"<td>{escape(row[i] if i < len(row) else '')}</td>" for i in range(len(table["header"])))
        + "</tr>"
        for row in table["rows"][:PREVIEW_ROWS]
    )
    more = (
        f'<p class="note">First {PREVIEW_ROWS} of {len(table["rows"])} rows.</p>'
        if len(table["rows"]) > PREVIEW_ROWS
        else ""
    )
    return (
        f"<details><summary>Table</summary><table><thead><tr>{head}</tr></thead>"
        f"<tbody>{body}</tbody></table>{more}</details>"
    )


def render_file(file: dict, text: str) -> str:
    try:
        table = table_from_json(json.loads(text)) if file.get("kind") == "json" else parse_csv(text)
    except Exception as exc:  # noqa: BLE001
        return f'<section><h3>{escape(file.get("name"))}</h3><p class="note">Could not read: {escape(exc)}</p></section>'
    if not table:
        return f'<section><h3>{escape(file.get("name"))}</h3><p class="note">No table found in this file.</p></section>'
    chart = chart_of(table)
    drawn = svg_chart(chart, file.get("name") or "") if chart else ""
    hidden = (
        f'<p class="note">Not drawn: {", ".join(escape(n) for n in chart["hidden"])}.</p>'
        if chart and chart["hidden"]
        else ""
    )
    missing = "" if drawn else '<p class="note">No numeric columns to chart.</p>'
    legend_html = legend(chart) if chart else ""
    return (
        f'<section><h3>{escape(file.get("name"))}</h3>{drawn}{legend_html}'
        f"{hidden}{missing}{preview(table)}</section>"
    )


STYLE = """<style>
.viz-root{color-scheme:light;--surface-1:#ffffff;--text-primary:#191919;--text-secondary:#666666;--grid:#e4e4e4;
--series-1:#257de0;--series-2:#f47230;--series-3:#00b894;--series-4:#f2a600;--series-5:#ee7fac;--series-6:#008a17;
background:var(--surface-1);color:var(--text-primary);padding:4px 8px;font-size:13px}
h3{font-size:13px;margin:8px 0 4px}svg{width:100%;height:auto;display:block}
polyline{fill:none;stroke-width:2;stroke-linejoin:round;stroke-linecap:round}
.grid{stroke:var(--grid);stroke-width:1}.tick{fill:var(--text-secondary);font-size:11px}
.s1,.k1{stroke:var(--series-1);background:var(--series-1)}.s2,.k2{stroke:var(--series-2);background:var(--series-2)}
.s3,.k3{stroke:var(--series-3);background:var(--series-3)}.s4,.k4{stroke:var(--series-4);background:var(--series-4)}
.s5,.k5{stroke:var(--series-5);background:var(--series-5)}.s6,.k6{stroke:var(--series-6);background:var(--series-6)}
.legend{list-style:none;display:flex;flex-wrap:wrap;gap:12px;padding:0;margin:4px 0}
.key{display:inline-block;width:12px;height:2px;margin-right:6px;vertical-align:middle}
.note{color:var(--text-secondary);margin:4px 0}table{border-collapse:collapse;font-size:12px}
th,td{padding:2px 8px;text-align:left;border-bottom:1px solid var(--grid)}
</style>"""


def render_note(sections: list[str]) -> str:
    html = f'{STYLE}<div class="viz-root">{"".join(sections)}</div>'
    if len(html) > MAX_HTML:
        stripped = [re.sub(r"<details>[\s\S]*?</details>", "", s) for s in sections]
        html = f'{STYLE}<div class="viz-root">{"".join(stripped)}</div>'
    if len(html) > MAX_HTML:
        html = f'{STYLE}<div class="viz-root"><p class="note">These data files are too large to show here.</p></div>'
    return html


def render(host, note_id: str) -> str:
    note = host.call("getNode", {"id": note_id})
    files = note.get("data_files") or [] if is_experiment(note.get("supertags")) else []
    sections = []
    for file in files:
        try:
            text = host.call("readDataFile", {"note": note["id"], "stored": file["stored"]})
            sections.append(render_file(file, text))
        except Exception as exc:  # noqa: BLE001
            sections.append(
                f'<section><h3>{escape(file.get("name"))}</h3><p class="note">{escape(exc)}</p></section>'
            )
    html = render_note(sections) if sections else ""
    host.call("registerUISlot", {"slot": SLOT, "html": html})
    return html


def invoke(host, method: str, params: dict):
    if method in ("onNodeOpen", "render"):
        node = params.get("node")
        note_id = params.get("id") or params.get("note")
        if node and not is_experiment(node.get("supertags")):
            host.call("registerUISlot", {"slot": SLOT, "html": ""})
            return {"html": "", "slot": SLOT}
        if node:
            note_id = node.get("id")
        if not note_id:
            raise RuntimeError("id must be a non-empty string")
        html = render(host, note_id)
        return {"html": html, "slot": SLOT}
    raise RuntimeError(f"unknown method {method}")
