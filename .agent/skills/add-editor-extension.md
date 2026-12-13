---
description: How to extend the Qt notes editor (Second-Mind vault capability).
---

## Steps

1. **Change** `dashboard/src/screens/editor` (Qt-free `editor_model` / `*_core`
   first, then the widget). Do not add a second editor screen and do not
   add CodeMirror.
2. **Vault IO** goes through control HTTP routes the vault/editor lane
   adds. The dashboard does not read the vault or Cozo directly.
3. **Wikilinks, hashtags, anchors, and LaTeX** are editor capabilities from
   [`docs/moon/roadmaps/editor.md`](../../docs/moon/roadmaps/editor.md). Keep
   Agent-Assistants naming and `/ca/` bodies.
4. **Test** with `editor_core` tests under `dashboard/test` (or the screen's
   `*_core_test.cpp`) plus control tests if you add a route.
5. Tick the matching checkbox in `docs/moon/roadmaps/editor.md`.

Second-Mind's `frontend/src/editor/extensions/` tree does not exist here.
