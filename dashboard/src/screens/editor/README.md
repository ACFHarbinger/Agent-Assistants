# Editor screen (`dashboard/src/screens/editor/`) — #230

Native port of `dashboard/src/screens/Editor.tsx`: Qt-free `editor_core`
(route payloads/parsing/formatting) with ctest coverage, plus a Qt 6
`EditorWidget` + `EditorScreen` registration and an offscreen GUI smoke.

The **Notes** tab is the Second-Mind vault editor: Markdown with `[[WikiLinks]]`,
KaTeX math spans, and a backlinks panel over `/ca/vault`. Image crop/rotate stays
on the Images tab.

Built with the rest of the dashboard
(`just dashboard-build` / `just dashboard-test`).
