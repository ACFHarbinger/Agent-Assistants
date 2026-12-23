# Chart interaction

The first implementation lives in [the native run viewer](src/ui/charts/run_curves.hpp). [Bench Lab](web/benchlab/charts.js) uses the same design reference for future chart work.

- Label the series, units and selection. Use the active text and surface palette. Distinguish the focused cursor with a ring and a dashed line as well as color.
- Distinguish an empty series from a load error. Leave missing ranges blank. Preserve extreme values and their step numbers through every zoom level.
- Offer the same samples through a data table. Hover, arrow keys and table selection share one cursor. Home and End reach each limit. Click and Enter perform the same action.
- When there is no corresponding saved artifact, say so. A run shows the format and status that the command line gives it (`host/src/research/runs/projector.py` in Rogue Play): complete, partial, failed or unknown. A trial shows the status of its study. A reply that does not carry the run's own status reads unknown.

A run view also shows the settings saved with the run. One line holds the base model, adapters, sampler, steps, guidance and seeds, each `unknown` when the run saved none. Every other saved value is listed below it, including what a single shot or seed changes. `config.json` is read first and `config_used.json` only without it; the view says when the two disagree.

The training chart uses Qt so the same keyboard focus, file picker and account-scoped client apply with WebEngine disabled. Existing Bench Lab web charts can stay in their web panels. A future alternative could pair two pinned runs in one synchronized, keyboard-driven table for users comparing exact values.
