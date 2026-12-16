# ayumi (vendored)

- Upstream: https://github.com/true-grue/ayumi
- Revision: 07c08b4874c359169e4a028edf73f046d8b763e2 (2021-11-24)
- Author: Peter Sovietov
- License: MIT, see `LICENSE` (kept unchanged from upstream).
- Files taken: `ayumi.c`, `ayumi.h`, `LICENSE`. The renderer, text loaders
  and Python converters from upstream are not used.

## Local changes

Each one is marked `ESP32 change:` in the source.

1. `double` is replaced by `ayumi_real`, a typedef that is `float` when
   `AYUMI_USE_FLOAT` is defined and `double` otherwise. The ESP32 FPU only
   does single precision. The component is compiled with
   `-fsingle-precision-constant`, so literals (FIR coefficients, DAC tables)
   are float too.
2. `ayumi_configure()` keeps `double clock_rate` and computes `step` in
   double before it is stored.
3. With float, the DC filter's running sum is recomputed exactly once every
   1024 samples, so rounding error can't build up into a DC drift.
4. `update_envelope()` is made `static`.
5. Explicit casts in `ayumi_set_pan()`.

ayumi never calls malloc. The `struct ayumi` (about 12 KB in float) is
statically allocated by the caller.
