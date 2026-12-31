# Paintover (#656)

Layered canvas over a still. Cross paints every layer. Save and reload keep
those layers. Measure reports coverage only. Inpaint, heal, auto-fix, and
rewrite of the still are refused.

```
ctest --test-dir build/debug -R '^paintover_' --output-on-failure
```
