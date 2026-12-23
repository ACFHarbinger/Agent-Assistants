# Native dashboard — Inspect screen (`#224`)

The core is a Qt-free C++17 port of the pure logic in `dashboard/src/inspect/helpers.ts` and
`dashboard/src/inspect/metrics.ts`: `#/inspect` hash parsing/building, the
eight compare modes, view transform math, pixel probes and the DOM-free image
metrics (MAE, PSNR, 8x8-uniform SSIM, GMSD, CIE76 deltaE, changedPct, Sobel
edge maps, cyan/coral edge overlay, diff heatmap, nearest-neighbour fit).

## Layout

- `inspect_model.{hpp,cpp}` (`inspect_core`): everything above, operating on
  raw RGBA8 buffers exactly like the web `Uint8ClampedArray` pipelines.
- `inspect_screen.{hpp,cpp}`, `inspect_screen_refs.cpp`, `inspect_screen_canvas.cpp`
  (`inspect_qt`): the screen, its loading and keys, and the canvas.
- `dashboard/test/screens/inspect/inspect_core_test.cpp` — hermetic unit tests; metric assertions were
  cross-checked against the web implementations (node), with tolerance where
  float32 vs double rounding differs.
- `dashboard/test/screens/inspect/inspect_gui_smoke_test.cpp` — the screen offscreen: loading,
  modes and keys. It puts an image plugin (`png_spy.json`) in front of Qt's PNG reader to see
  which thread decodes, and prints the longest event-loop gap for a 3840x2160 pair in each mode.

## Threads

Images are decoded on `InspectWidget::decode_pool_`, whether they come from `/media/file`, the
fields, Browse or `load_local_pair`. Edges, differences and metrics are computed on the canvas's
own one-worker pool. Each side has a `Load` token: asking for another image, or closing the
screen, turns it off, and its reply and decode are then dropped. The canvas gets the pair when
neither side is still loading, or one side alone when the other takes over half a second longer.
A verdict is refused while the canvas does not show the image B that the field names. Closing
waits for work that has already started.

## Build and test

```bash
cd dashboard
cmake --preset debug   # `core-only` without Qt 6
cmake --build --preset debug -j 8
ctest --test-dir build/debug -R '^inspect_' --output-on-failure
```
