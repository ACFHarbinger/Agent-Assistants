# Manual stitch repair (`#652`)

Cross places every seam point and mask pixel on this screen. Compare views reuse
the Stitch repair helpers: original, repair, swipe, blink, difference, signed
Sobel residual, and a native-pixel loupe.

Save writes `rp.stitch_repair.v1` JSON with `placed_by: human`. Measure reports
seam length and mask coverage. Nothing on this screen runs a seam solver or
writes a suggested seam.

```bash
cd dashboard
cmake --preset debug
cmake --build --preset debug -j 8
ctest --test-dir build/debug -R '^stitch_repair_' --output-on-failure
```
