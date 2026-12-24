# Native Dashboard Tasks Screen (`dashboard/src/screens/tasks`) — Issue `#222`

Port of `dashboard/src/screens/Tasks.tsx` and `dashboard/src/components/NoteReader.tsx` against `control/src/dashboard/{tasks,notes}.py`.

## Targets
- `tasks_core` (Qt-free C++17): `tasks_model.{hpp,cpp}` — `/tasks` parsing, status grouping/transitions, inline markdown + fenced ```` ```ask ```` block segmentation, all 6 question types (`single`, `multi`, `text`, `short`, `scale`, `yesno`), required validation, plain-text answer summary, and `PATCH /tasks/<id>` / `PUT /tasks/<id>/answers` JSON builders.
- `tasks_qt` (Qt 6 `Widgets` + `Network`): `TasksWidget`, `NoteReaderWidget`, `TasksScreen` (`rp::dashboard::Screen`, id `"tasks"`), and `register.{hpp,cpp}` (`create_tasks_screen`).

## Attachments and images
The list keeps its place through Start, Done, Reject, Reopen, read changes,
note toggles and reloads. If a tall review leaves its group, the next task
takes its place. Expanded rows of images stay open. Changing filters or the
sort order deliberately starts at the top of the new list.

Files added with `task add --attach` arrive as `attachments[].file`. Cards
load the first eight image previews. **Show more images** reveals another
eight at a time. Notes support standalone Markdown images with local paths
and file URLs, including paths with spaces.

Double-click a thumbnail or an image in a note to open a separate resizable
window. Enter or Space opens the focused image. Large images open at one
source pixel per screen pixel, centred near the point you clicked. Small
images initially fit the window. Several windows can stay open for comparison.

| Action | Controls |
| --- | --- |
| Zoom around a detail | Scroll or pinch over it |
| Zoom around the centre | **+** and **−** buttons or keys |
| Move around the image | Drag or use the arrow keys |
| Fit the whole image | **Fit** or **0** |
| Inspect original pixels | **1:1** or **1** |
| Switch between fit and actual pixels | Double-click inside the viewer |
| Toggle full screen | **F11** |
| Close just this window | **Esc** or **Close** |

`TaskImageLoader` decodes previews on two worker threads. Rebuilding the
cards drops their old requests. A separate shared loader handles original
images so changing filters or closing a note leaves open windows intact.
Each window paints just the visible source rectangle at the chosen zoom.
`tasks_attachments_gui_test` checks the UI thread for 100 ms stalls with 4K
images. `tasks_image_window_gui_test` checks one-pixel detail and controls.

## Build & Test
```bash
cd dashboard
cmake --preset debug   # `core-only` without Qt 6
cmake --build --preset debug -j 8
ctest --test-dir build/debug -R '^tasks_' --output-on-failure
```
