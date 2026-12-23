# Files taken from Rogue Play

`common/` is Rogue Play's `common/`, moved here so this repository can be a submodule of it
(plan section 16). History came over with `git subtree split`: eight commits, RP `main` at
`a6d6d6818`. Rogue Play keeps its own copy until the cutover; after it, RP imports this one.

| CA path | RP path | Class | Changes |
| --- | --- | --- | --- |
| `fsio.py`, `gpu_exec.py`, `gpu_lock.py`, `__init__.py` | same | verbatim | none |
| `paths.py` | `common/paths.py` | adapted | `repo_root()` is the host repository: `ROGUE_PLAY_HOST_ROOT`, else the superproject when this repository is a submodule, else its own root. New `app_root()` is where this code lives. `main_checkout()` starts from `repo_root()`. New `in_test_run()` and `real_bus_logs()` back the bus guard. |
| `test/test_common_paths.py` | same | adapted | Four tests for the host root; the env scrub list names `ROGUE_PLAY_HOST_ROOT`. |
| `test/test_common_fsio.py`, `test/test_common_gpu_lock.py` | same | verbatim | none |
| `gpu_env.py`, `test/test_common_gpu_env.py` | `harness/src/agent/gpu_env.py` (generic part), new test | derived | The test-isolation helper without the style-lab `_main_runs` patch, so `control/` tests need nothing from `harness`. Added on RP branch `agent/claude-harness-tests`; identical bytes in both trees. RP's harness copy wraps it. |
| `data_backup.py`, `test/test_common_data_backup.py` | none | CA-only | Local backups of the data Git does not hold (`just helper::backup`). Cloud sync copies `hub.db` with its `copy_database`. |
| `test/test_common_bus_guard.py` | none | CA-only | What counts as a test run; a real job keeps its GPU bus claims. |
| `isolated_run.py`, `test/test_common_isolated_run.py` | none | CA-only | Runs a command cut off from the live machine (`just test::isolated`). |

`gpu_lock` still reads `paths.repo_root()` for the bus log, so under a submodule it finds the host's
`.agent/bus/events.jsonl`, not this repository's.
The shared test fixture disables machine-wide GPU claims unless a test supplies its own bus.
