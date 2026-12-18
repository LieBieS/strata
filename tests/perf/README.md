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

The benchmark has no fixed performance pass threshold. CI runs report
measurements without applying one machine's timing to Windows or another Mac.
`--profile-callbacks` adds p50, p95, p99, maximum callback time
and over-budget block count for 5,000 active 32-band blocks. This is a
diagnostic measurement with clock-call overhead, not a host real-time guarantee.

## Performance matrix

The current short benchmark captures the following configurations:

| Scenario | Bands | Processing |
|---|---:|---|
| `zero_bands` | 0 | Minimum Phase, stereo |
| `flat_32_bands` | 32 | Flat point bands |
| `active_32_bands` | 32 | Non-flat point bands |
| `active_8_region_bands` | 8 | Full dynamics regions |
| `linear_1_region_medium` | 1 | Linear Phase, medium resolution |
| `linear_8_regions_medium` | 8 | Linear Phase, medium resolution |
| `linear_8_regions_high` | 8 | Linear Phase, high resolution |
| callback profile | 32 | Active point bands, callback duration distribution |

The full profiling campaign should additionally record 44.1, 48, 96 and 192
kHz; block sizes 16, 32, 64, 128, 512 and 1024; 1, 2, 8, 16 and 32 bands;
region dynamics; saturation at each oversampling factor; Linear Phase tap
counts; mono, stereo and M/S layouts; and dense parameter automation. Do not
interpret the current smoke benchmark as covering those dimensions.

## Platform budgets

Record budgets independently for each release compiler, architecture and
runner class. Do not compare absolute timings across Apple Silicon and x64.
Promote a budget to a CI failure only after repeated clean-run measurements
establish a stable baseline and a deliberate regression margin.

| Platform | Architecture | Compiler | Scenario | Budget | Status |
|---|---|---|---|---:|---|
| macOS reference | arm64 | Apple Clang | flat 32 incremental | 0.124 ns/frame | Legacy, remeasure |
| Windows CI | x64 | MSVC | all smoke scenarios | TBD | Report only |
| macOS CI | runner-dependent | Apple Clang | all smoke scenarios | TBD | Report only |

## Baselines

| Date | Commit | Configuration | ns/sample frame |
|---|---|---|---:|
| 2026-12-15 | T003 | passthrough, 2 channels, 48 kHz, 512 samples | 0.062 |
| 2026-12-16 | T014 | zero active bands, total | 0.124 |
| 2026-12-16 | T014 | 32 active flat bands, total | 0.198 |
| 2026-12-16 | T014 | 32 active flat bands, incremental cost | 0.074 |
| 2026-12-16 | T014 | 32 active non-flat bell bands, total | 263.019 |
