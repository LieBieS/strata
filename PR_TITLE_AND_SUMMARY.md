## What Changed

- Decomposed `SpectrumDisplayComponent` into `SpectrumDisplayGeometry` and `SpectrumDisplayRenderer` modules, and extracted `FrequencyEntryController`, `RubberBandSelectionController`, and `MultiBandAdjustmentController` for frequency entry, rubber-band selection, and per-band gain/q adjustment.
- Migrated `ProcessorParameterLayout` to use `NormalizedBooleanParameter` for boolean controls and added `migrateStateTree` with `currentStateVersion` for backward-compatible preset state handling.
- Added DSP measurement test foundation and automated macOS/Windows packaging scripts, validation checks, and CI workflows for production distribution readiness.