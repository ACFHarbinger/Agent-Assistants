# Figure Lab

VIZ-STUDIO's measurement and proportion studio. It checks a character's concept art and 3D model
against her card and previews other proportions in both. The name keeps it apart from the
Asset Studio screen (`screens/studio/`, routes `/studio/*`).

Status: M1 first slice, M2 Track A, M3 Track A, and an M4 Track A cut, a draft for Overseer Cross.
Nothing here writes a card, the card schema, the catalog or a status.

## Parts

| Folder | Target | What it is |
|---|---|---|
| `core/` | `figure_lab_core` | `FigureProfile`: the one proportion model (height scale plus width and depth at the bust, waist and hip bands, fading smoothly between them). Also `Measurement`, `CardTargets`, `Confidence` and `ScaleBasis`. M2 honest-number rules live in `honest.hpp`. Qt-free. |
| `canvas2d/` | `figure_lab_canvas2d_qt` | Concept art with landmark lines, the warp preview over a ghost of the original, and readings. |
| `view3d/` | `figure_lab_view3d_qt` | A character GLB drawn on the CPU from the front, side or three-quarter view, with the same warp over a ghost, and slice readings. |
| `screen/` | `figure_lab_qt` | The screen: subject picker, sliders, the 2D and 3D views side by side, and the trait map. |

## One model, two views

`FigureProfile` (`core/figure_profile.hpp`) is applied by both views:

- **2D front:** `apply_image(..., side=false)` scales x about the centre line by the band's `width`.
- **2D side:** `apply_image(..., side=true)` uses `depth`.
- **3D:** `apply(...)` scales vertex x by `width` and z by `depth`.

Both views scale y by `height_scale` about the floor. A slider therefore moves the same band by the
same factor in both views. Band heights default to a standing adult (bust 0.72, waist 0.62,
hips 0.52 of height). Landmarks replace these defaults through `with_landmarks`.

## Targets, scale and confidence

Cards give `stats.height_cm`, `height_class`, `build` and the `bust` grade. They give no
centimetres for bust, waist or hips.

**Targets.** The overlay shows a band's grade where the card has one and "no target" where it
has none. It never shows a made-up centimetre target.

**Scale basis.** A length in cm needs one of these:

- `card_height`: the crown-to-floor length matched to the card's `height_cm`.
- `model_metres`: the model is in metres, and its height is plausible (1.2–2.4 m) and within
  10 % of the card's height.

Without either, only ratios are shown: waist to hips, and bust to waist.

**Tripo GLBs** are normalised to 1.0 high and **Kimi GLBs** are about 1.7 m. The Tripo meshes
are 300k triangles; read them with `max_triangles` set to at least 400000. A truncated mesh is
reported as `unreliable`, never measured quietly.

**Confidence** starts at `good`. It drops to `low` or `unreliable`, with a reason in plain words,
in these cases:

- the pose is not a clean front or side;
- the arms are inside the waist or hip slice (the slice has more than one solid span);
- the scale basis is missing;
- the landmark is the default and not one that was placed;
- the mesh was truncated.

**Frozen ruler** (Codex): while a slider is dragged, the scale basis stays the one from before
the edit. The ruler does not re-fit to the edited figure.

## Routes: `/figure-lab/*`

These are served by `control/src/dashboard/figure_lab/` and registered in
`control/src/server/rp_table.py`. Every body is JSON, except `model`, which returns bytes. Errors
are `{"error": "<plain words>"}` with a 4xx status.

### `GET /figure-lab/subjects`

```json
{"subjects": [
  {"id": "hesta", "name": "Hesta Varn", "category": "staff",
   "targets": {"height_cm": 180, "height_class": "tall", "build": "athletic", "bust": "large"},
   "concepts": [{"form": "base", "lock": 0, "art_url": "/cast/art?id=hesta&lock=0"}],
   "models": [{"maker": "tripo", "file": "hesta_tripo.glb",
               "url": "/figure-lab/model?id=hesta&maker=tripo&file=hesta_tripo.glb",
               "bytes": 20123456}]}
]}
```

- `concepts` come from the card's `art.locks`. The images are served by the existing `/cast/art`,
  which keeps its tier rules. Figure Lab adds no image route and no tier filter.
- `models` lists `game/art/models/characters/<id>/<maker>/*.glb`.
- Card values that are null or TBD are JSON `null`.

### `GET /figure-lab/model?id=&maker=&file=`

Returns the GLB bytes (`model/gltf-binary`). The resolved path must stay inside
`game/art/models/characters/<id>/` and end in `.glb`; anything else returns 404.

### `GET /figure-lab/landmarks?id=&asset=` and `POST /figure-lab/landmarks`

`asset` is a key such as `concept:base:0:front` or `model:tripo:hesta_tripo.glb`. The body,
which POST sends and GET returns:

```json
{"id": "hesta", "asset": "concept:base:0:front", "view": "front",
 "frame": {"centre_x": 512, "floor_y": 1790, "crown_y": 140},
 "bands": {"bust": 0.72, "waist": 0.62, "hips": 0.52},
 "placed": ["crown", "floor", "waist"],
 "updated": "2026-12-16T18:30:00Z"}
```

The file is stored at
`~/RoguePlay-Data/studio/landmarks/<id>/<asset with ':' replaced by '__'>.json`, where the root
is `$ROGUE_PLAY_DATA/studio` when that variable is set. Writes are atomic: a temp file, then a
rename. The store is outside the repo, so it holds working data and no card values. GET on a
missing file returns 404.

M2 landmark records may also carry `sha256`, `source` (path relative to a declared `root`),
`image_size`, `form`, `pose`, `yaw`, `heel_offset`, `station_source` (`marked`, `derived`,
`proxy`) and `confidence`. GET may take `sha256`, `width` and `height`; a mismatch adds
`"stale": true` and `"stale_reason"` with the words "stale marks". Stale marks are not reused.

### `GET /figure-lab/proposals?id=` and `POST /figure-lab/proposals`

A proposal records a previewed adjustment for Cross to judge. It is never applied to a card.

```json
{"id": "hesta", "asset": "concept:base:0:front", "note": "softer hips",
 "profile": {"height_scale": 1.0, "falloff": 0.07,
             "band_at": {"bust": 0.72, "waist": 0.62, "hips": 0.52},
             "bands": {"bust": {"width": 1.0, "depth": 1.0},
                       "waist": {"width": 0.97, "depth": 1.0},
                       "hips": {"width": 1.04, "depth": 1.0}}},
 "before": {"waist": {"width_cm": 70.1, "confidence": "good"}},
 "after": {"waist": {"width_cm": 68.0, "confidence": "good"}},
 "state": "draft"}
```

**Storage.** Each proposal is stored at
`~/RoguePlay-Data/studio/proposals/<id>/<UTC stamp>-<n>.json`. The server sets `created`
and `state: "draft"`.

**States.** A proposal is `draft`, `submitted`, `accepted` or `rejected`. Any account may move
`draft` → `submitted`. Overseer Cross may then accept or reject through the same route; the
account role must be `overseer`. Accepting returns a `card_diff` for review and does not
change the card. These states are listed in `docs/planning/lifecycles.json`.

M2 proposals may carry a `shot`: `camera_preset`, `station_fractions`, `excluded_spans`,
`crop`, `image_sha256` and `mesh_sha256`. If the art or mesh hash has changed, the shot
cannot be replayed; the stored picture is still shown.

### `GET /figure-lab/traitmap?x=height_class&y=build&split=bust`

Counts game characters per cell, from the cards only. Catalog and reference counts come later
and need Cross's OK, so they are not included yet.

```json
{"x": {"field": "height_class", "values": ["short", "average", "tall", "statuesque", "non-human"]},
 "y": {"field": "build", "values": ["slim", "petite", "athletic", "..."]},
 "cells": [{"x": "tall", "y": "athletic", "count": 2, "ids": ["hesta", "..."],
            "split": {"large": 1, "medium": 1}}],
 "empty": [{"x": "short", "y": "muscular"}],
 "unknown": {"count": 1, "ids": ["..."]}}
```

**Axis values.** The value lists come from the card schema at run time, in schema order. Nothing
is listed in the code.

**Unknown cards.** A card with null or TBD on either axis counts under `unknown`. It is never
placed in a guessed cell.

## M2 honest numbers (first cut)

The screen prints an "Honest numbers" line under the readings. It is a display rule:

- mixed pose or form groups print "scores are not a ranking";
- dropped spans are named;
- the measurement camera reports locked or off-preset;
- a 2D plate without a mask stays "single outline";
- head units and the heels toggle are ratios, so they need no scale;
- card, model and lineup-table heights are shown as a difference; neither side is edited;
- two makers on one subject are compared with the flip test.

3D stations that were not placed are derived from the mesh (bust = largest depth, waist =
smallest width, hips = largest width below the waist). A truncated mesh stays `unreliable`.
The CPU bench (`run_measure_bench`) compares orthographic silhouettes with slice truth.

## M3 adjust and compare (Track A cut)

The M3 tab reads the same live 2D and 3D measurements. Missing marks stay missing.

- Adjust: caliper pills, drag-pad request vs sampled result, silhouette and adjacent coupling,
  deformation heat from `FigureProfile`, snapshots 1–4, squint silhouettes, turnaround frames
  (a missing angle is a dashed empty frame), snap-to-grade (identity bust, card grade or
  "no grade"; no centimetre target).
- Compare: side-by-side wipe and contour, light table (a mismatched angle is left out),
  crown/eye/floor/bust pegs, crop bookmarks, orthographic vs game/portrait focal length,
  same-height vs real-height.
- Lineup: card heights and grades, empty places, Q7 height differences (neither the card nor
  the lineup table is edited), stand-next-to, one station copied as a height fraction.
- Versions: onion drift inside one form, forms strip, angle strip, gauges, loops, stature
  ruler (missing chain marks are named), clothing allowance (single outline without parts).

## M4 proxy, blend, look and plates (Track A cut)

The M4 tab reads the same live 2D and 3D measurements. Missing marks and unmeasured
references stay missing. No centimetre target is invented.

- A36: a hand-made procedural proxy from measured height and band spans. Unmeasured bands
  are named. Fit residual is shown. Blender Surface Deform is not run; a CPU cage can carry
  the proxy change onto a mesh.
- A17 v2: the CPU bench runs on the proxy in stand, hip-shift and arms-out poses.
- A37: capture up to three live measurements, blend them on a triangle, match this reference.
  An unmeasured reference is named and not filled in.
- A27: match this reference copies measured span ratios onto the sliders.
- A38: handoff card is a proposal (JSON deltas and plain instructions). The card is not written.
- A46: held-out three-quarter stays closed until that span is measured.
- A47: light presets on the 3D view (neutral flat, top-down, rim, cel) and a 2D value posterize.
- A22: pose-corrected ghost draws only from a stored chain; missing marks are named.
- A23: wire versus texture span on the mesh; 2D needs a line layer.
- A50: one yaw drives the loaded model; other models that were not loaded are named.
- A51: uncommitted height edit is injected into the lineup; nothing is written.
- A52: an empty trait-map cell places a mannequin; an empty cell has no card height.
- A57: four-view plates write under `temp/renders/figure-lab/`, not as committed art.
- A35: the height divider waits for a knee mark.
