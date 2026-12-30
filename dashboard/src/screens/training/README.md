# Native dashboard — Training screen (`#229`)

Native C++/Qt 6 port of `dashboard/src/screens/Training.tsx` (frozen web dashboard,
read as the spec). Talks to the existing Python control server on
`127.0.0.1:8878` over the same JSON routes the web screen used. The dashboard does
not launch training; these are pinned module plans only.

## Layout

- `training_model.{hpp,cpp}` — Qt-free C++17 core (`training_core`): parses the
  pinned plan (`GET /training`), network plans (`GET /training/networks`) and
  the one-level dataset browser (`GET /browse?path=`). Also pairs saved
  checkpoint samples for the first, median and last epochs, a shared step
  slider, and a sweep grid. Unit-tested without Qt in
  `dashboard/test/screens/training/training_core_test.cpp`.
- `training_screen.{hpp,cpp}` — Qt 6 Widgets layer (`training_qt`):
  `TrainingWidget` (network plan cards with available badges + copy-command
  buttons, pinned plan card, dataset directory browser, saved-sample compare)
  and `TrainingScreen`, an `rp::dashboard::Screen` adapter.
- `dashboard/test/screens/training/checkpoint_compare_fixture.json` — two runs
  with 17 matched prompt/seed cells, one unmatched empty cell, a step that
  only the base run saved, and a three-value sweep.
- `dashboard/test/screens/training/training_live_test.cpp` — POSIX loopback HTTP against a real isolated
  control server.
- `dashboard/test/screens/training/training_gui_smoke_test.cpp` — offscreen widget smoke.

## Build and test

Built with the rest of the dashboard:

```bash
cd dashboard
cmake --preset debug   # `core-only` without Qt 6
cmake --build --preset debug -j 8
ctest --test-dir build/debug -R '^training_' --output-on-failure
```

Live test against a real local control server (see the dashboard README for the
full fixture recipe):

```bash
dashboard/build/debug/screens/training/training_live_test --host 127.0.0.1 --port 18886
```
