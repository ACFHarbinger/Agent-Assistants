# Chart interaction

The first implementation lives in [the native run viewer](src/ui/charts/run_curves.hpp). [Bench Lab](web/benchlab/charts.js) uses the same design reference for future chart work.

- Label the series, units and selection. Use the active text and surface palette. Distinguish the focused cursor with a ring and a dashed line as well as color.
- Distinguish an empty series from a load error. Leave missing ranges blank. Preserve extreme values and their step numbers through every zoom level. The server thins a curve of more than 2,000 points to one or two points in each of 999 even runs and does not say so. A gap shorter than two to five of those runs therefore cannot be seen and is drawn as a line. A curve of 1,001 to 2,000 points in a run with more rows may be whole, but is read the same way. Files opened from a folder are read whole.
- Offer the same samples through a data table. Hover, arrow keys and table selection share one cursor. Home and End reach each limit. Click and Enter perform the same action.
- When there is no corresponding saved artifact, say so. No checkpoint list, an empty one, and no checkpoint at or before the selected step are three different answers. The Training reply carries no list; for a run started by the app's launcher the view asks the launcher for one. Sample images are not matched to checkpoints. A run shows the format and status that the command line gives it (`host/src/research/runs/projector.py` in Rogue Play): complete, partial, failed or unknown. A trial shows the status of its study. A reply that does not carry the run's own status reads unknown.

A run view also shows the settings saved with the run. One line holds the base model, adapters, sampler, steps, guidance and seeds, each `unknown` when the run saved none. Every other saved value is listed below it, including what a single shot or seed changes. `config.json` is read first and `config_used.json` only without it; the view says when the two disagree.

The training chart uses Qt so the same keyboard focus, file picker and account-scoped client apply with WebEngine disabled. Existing Bench Lab web charts can stay in their web panels. A future alternative could pair two pinned runs in one synchronized, keyboard-driven table for users comparing exact values.
