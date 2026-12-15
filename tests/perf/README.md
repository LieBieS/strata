# Strata performance reference

Reference machine for all benchmark numbers in this repository:

- CPU: Apple M2 Max
- Architecture: arm64
- Memory: 32 GB
- OS: macOS 27.2.1 (26B131)
- Compiler: Apple Clang 21.0.0
- Build: Release

## Measurement convention

`strata-bench` renders stereo noise at 48 kHz in 512-sample blocks for 10
seconds after a 0.5 second warm-up. `ns_per_sample` means nanoseconds per
sample frame, not per channel sample. Band skip-work cost is reported as the
incremental difference between the zero-band and 32-flat-band scenarios.

## Baselines

| Date | Commit | Configuration | ns/sample frame |
|---|---|---|---:|
| 2026-12-15 | T003 | passthrough, 2 channels, 48 kHz, 512 samples | 0.062 |
| 2026-12-16 | T014 | zero active bands, total | 0.124 |
| 2026-12-16 | T014 | 32 active flat bands, total | 0.198 |
| 2026-12-16 | T014 | 32 active flat bands, incremental cost | 0.074 |
| 2026-12-16 | T014 | 32 active non-flat bell bands, total | 263.019 |
