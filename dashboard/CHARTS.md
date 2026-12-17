# Chart interaction

The first implementation lives in [the native run viewer](src/ui/charts/run_curves.hpp). [Bench Lab](web/benchlab/charts.js) uses the same design reference for future chart work.

- Label the series, units and selection. Use the active text and surface palette. Distinguish the focused cursor with a ring and a dashed line as well as color.
- Distinguish an empty series from a load error. Leave missing ranges blank. Preserve extreme values and their step numbers through every zoom level.
- Offer the same samples through a data table. Hover, arrow keys and table selection share one cursor. Home and End reach each limit. Click and Enter perform the same action.
- When there is no corresponding saved artifact, say so. A record with no confirmed successful finish stays partial.

The training chart uses Qt so the same keyboard focus, file picker and account-scoped client apply with WebEngine disabled. Existing Bench Lab web charts can stay in their web panels. A future alternative could pair two pinned runs in one synchronized, keyboard-driven table for users comparing exact values.
