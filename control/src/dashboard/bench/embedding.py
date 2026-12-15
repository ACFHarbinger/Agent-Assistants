"""Bench Lab image embedding: PCA projection over cheap content features.

``GET /research/bench/embedding?runs=a,b&dims=3`` projects images (generated and their OG
frames) to 2 or 3 dimensions with PCA over cheap content features (a 16x16 grey thumbnail
plus 8-bin RGB histograms, 280 dims), returning the explained variance per axis. PIL and
numpy are imported lazily; without them the route answers 503.
"""

from __future__ import annotations

import functools

from src.dashboard.bench import runs as bench_runs
from src.shared.errors import JobError

MAX_EMBED_IMAGES = 600


@functools.lru_cache(maxsize=4096)
def _features(path: str, mtime_ns: int) -> tuple[float, ...]:  # mtime in the key: re-read when it changes
    from PIL import Image

    with Image.open(path) as im:
        rgb = im.convert("RGB")
        grey = rgb.convert("L").resize((16, 16), Image.BILINEAR)
        thumb = [v / 255.0 for v in grey.tobytes()]
        hist = rgb.resize((64, 64), Image.BILINEAR).histogram()  # 3 x 256
    feats = list(thumb)
    for c in range(3):
        bins = hist[c * 256:(c + 1) * 256]
        total = float(sum(bins)) or 1.0
        feats += [sum(bins[i * 32:(i + 1) * 32]) / total for i in range(8)]
    return tuple(feats)


def pca(rows: list[list[float]], dims: int) -> tuple[list[list[float]], list[float]]:
    """Project rows on their first ``dims`` principal axes: (coordinates, explained ratios)."""
    import numpy as np

    x = np.asarray(rows, dtype=float)
    x = x - x.mean(axis=0, keepdims=True)
    if x.shape[0] < 2:
        return [[0.0] * dims for _ in rows], [0.0] * dims
    _, s, vt = np.linalg.svd(x, full_matrices=False)
    k = min(dims, vt.shape[0])
    coords = x @ vt[:k].T
    var = s ** 2
    ratio = (var[:k] / var.sum()).tolist() if var.sum() > 0 else [0.0] * k
    coords = np.pad(coords, ((0, 0), (0, dims - k)))
    ratio += [0.0] * (dims - k)
    return coords.round(5).tolist(), [round(r, 5) for r in ratio]


def embedding(run_names: list[str], dims: int = 3) -> dict:
    if dims not in (2, 3):
        raise JobError("dims must be 2 or 3", 400)
    deduped = list(dict.fromkeys(r for r in run_names if r))
    if not deduped or len(deduped) > 12:
        raise JobError("pick 1..12 runs", 400)
    try:
        import numpy  # noqa: F401
        import PIL  # noqa: F401
    except ImportError as exc:
        raise JobError(f"embedding needs numpy and Pillow in the control python ({exc.name} missing)", 503) from exc
    points, rows, seen_og = [], [], set()
    for name in deduped:
        data = bench_runs.compare(name)
        for shot in data["shots"]:
            if shot["og"] and shot["og"] not in seen_og:
                try:
                    path = bench_runs.image_path(name, "og", shot=shot["shot"])
                except JobError:
                    path = None
                if path is not None:
                    seen_og.add(shot["og"])
                    points.append({"kind": "og", "run": name, "shot": shot["shot"], "seed": None, "file": None})
                    rows.append(path)
            for v in shot["variants"]:
                if v["exists"] and v["file"]:
                    try:
                        img_path = bench_runs.image_path(name, "gen", file=v["file"])
                    except JobError:
                        continue
                    points.append({"kind": "gen", "run": name, "shot": shot["shot"], "seed": v["seed"], "file": v["file"]})
                    rows.append(img_path)
        if len(points) > MAX_EMBED_IMAGES:
            raise JobError(f"at most {MAX_EMBED_IMAGES} images per embedding", 400)
    valid_points, feats, skipped = [], [], 0
    for point, path in zip(points, rows):
        try:
            st = path.stat()
            feats.append(list(_features(str(path), st.st_mtime_ns)))
            valid_points.append(point)
        except (OSError, ValueError):
            skipped += 1
    coords, ratio = pca(feats, dims) if feats else ([], [0.0] * dims)
    for p, c in zip(valid_points, coords):
        p["xyz"] = c
    return {"method": "pca", "features": "grey16x16+rgb_hist8", "dims": dims, "explained": ratio,
            "points": valid_points, "skipped": skipped}
