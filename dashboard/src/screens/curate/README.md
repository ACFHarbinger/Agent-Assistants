# Native dashboard — Curate screen (`#224`)

The core is a Qt-free C++17 port of `dashboard/src/screens/Curate.tsx` (art sets mode) and
`dashboard/src/components/CatalogCurate.tsx` (catalog curation mode). Talks to
the existing Python control server over the same JSON routes the web dashboard
used; nothing new was needed server-side.

## Layout

- `curate_model.{hpp,cpp}` (`curate_core`): sets listing/detail/warnings/
  diversity parsing, bucket filters and badges, upload-name safety, rating
  validation, catalog image parsing, tier/adult-review rules, role handling,
  all URL and request-body builders.
- `curate_screen.{hpp,cpp}`, `curate_screen_actions.cpp` (`curate_qt`): the widgets, loading,
  and the actions that write to a set or the catalog.
- `curate_screen_drafts.cpp` (`curate_qt`): the place in the image list and unsaved text
  across reloads (below).
- JSON comes from `dashboard/src/core/json/json.hpp`.
- `dashboard/test/screens/curate/curate_core_test.cpp` — hermetic unit tests.
- `dashboard/test/screens/curate/curate_gui_smoke_test.cpp` — the screen offscreen against a
  loopback fake server: reloads, drafts, moves, uploads and late replies.
- `dashboard/test/screens/curate/curate_live_test.cpp` — POSIX loopback HTTP against a real isolated
  control server: create set, PNG upload (raw bytes + `X-Image-Name` header),
  caption/tags/rating, move, warnings, diversity, promote with manifest.

## Reloads and unsaved text

Coming back to the screen, F5, a save, a move and a PNG upload all reload the open set.

- The selected image, the bucket filter and the scroll position stay as they were.
- After a move the moved image stays selected if the filter still shows it. Otherwise the next
  image in the list is selected, or the one before it at the end of the list. The same goes
  for an image that is gone.
- An unsaved caption, tags or rating belongs to one image (set and name) and is only shown on
  and saved to that one. It stays while another image is selected; the list marks such images
  "unsaved". It is held in memory and is lost when the app closes.
- If the image or its set is gone, or its sha256 changed, the screen says so and the text moves
  to the read-only "Unsaved text set aside" box, where it can be copied until discarded. An
  edit made in the Editor counts as a change unless "Back to Curate" is used to return.
- The preview of an unchanged image is not requested again; the last 48 are kept by sha256.

## Build and test

```bash
cd dashboard
cmake --preset debug   # `core-only` without Qt 6
cmake --build --preset debug -j 8
ctest --test-dir build/debug -R '^curate_' --output-on-failure
```

### Live test

```bash
FIX=$(mktemp -d); mkdir -p "$FIX/data" "$FIX"/{concepts,clips,ui,models,art_models,outfits,packs}
ROGUE_PLAY_DATA="$FIX/data" \
ROGUE_PLAY_MEDIA_CONCEPTS="$FIX/concepts" ROGUE_PLAY_MEDIA_CLIPS="$FIX/clips" \
ROGUE_PLAY_MEDIA_UI="$FIX/ui" ROGUE_PLAY_MEDIA_MODELS="$FIX/models" \
ROGUE_PLAY_MEDIA_ART_MODELS="$FIX/art_models" ROGUE_PLAY_MEDIA_OUTFITS="$FIX/outfits" \
ROGUE_PLAY_PACKS="$FIX/packs" \
PYTHONPATH=control python3 -m src.main serve --host 127.0.0.1 --port 18879 &
dashboard/build/debug/screens/curate/curate_live_test --host 127.0.0.1 --port 18879
kill %1
```

ctest also runs it when `RP_CURATE_LIVE_PORT=18879` is exported at configure time.

## Parity notes (honest gaps vs the web screen)

- `/catalog/*` routes are broker-backed: the core parses/validates, but the
  catalog live path only runs where the broker answers (the sets live test
  covers the native routes end to end).
