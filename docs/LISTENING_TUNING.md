# Listening-led tuning

This plan keeps subjective decisions repeatable and separates them from DSP correctness. Automated measurements remain the gate for correctness; listening decides whether measured behaviour is musically useful.

## Comparison protocol

1. State one listening question before opening the session.
2. Use the same source, region, transport range, processing mode and monitoring path for every comparison.
3. Capture processed and reference renders at identical sample rate and bit depth.
4. Loudness-match with output trim after processing. Do not change input gain, because it changes detector and saturation drive.
5. Use loudness metering as a starting point, then confirm by ear over a complete musical phrase.
6. Hide preset names and randomise A/B order where practical.
7. Switch quickly and use the same monitors, headphones and listening level.
8. Record the audible difference, preference, confidence and any artefact. A preference without a stated task is not a tuning decision.
9. Repeat with at least two listeners before changing a factory default where practical.
10. Keep the original and candidate settings or renders so the decision can be repeated.

## Corpus plan

Use properly licensed, locally stored recordings. Keep source audio out of the repository unless its licence explicitly permits redistribution. Record the source identity and licence in the project-local corpus manifest.

| Material | Listening task | Main risks |
|---|---|---|
| Full mix | Reduce harshness without dulling the mix | Tonal shift, loudness bias |
| Drum bus | Control transients and add density | Pumping, pre-ringing, harsh saturation |
| Vocal | Add presence or reduce harshness | Sibilance, unnatural detector movement |
| Bass and kick | Control overlapping low end | Crossover artefacts, loss of punch |
| Acoustic guitar | Evaluate crossover and phase behaviour | Comb filtering, transient smearing |
| Bright synth | Evaluate saturation texture | Aliasing, brittle upper harmonics |
| Sparse transient source | Evaluate linear-phase response | Pre-ringing, latency alignment |

For each item, note the exact source file, licence, sample rate, selected start and end, and any gain changes. Use non-identifying aliases in blind trials.

## Evaluation questions

- Does region processing create audible crossover artefacts?
- Is linear-phase pre-ringing audible on sparse transients, and is its trade-off useful?
- Does DynEQ recover naturally after a transient, without audible pumping?
- Does upward expansion raise noise or room tone objectionably?
- Does saturation become harsh before it reaches the desired density?
- Does measured alias energy correspond to an audible roughness on bright sources?
- Does output-trim level matching change the preferred bypass comparison?
- Does M/S processing change image width or mono compatibility unexpectedly?

Record one question per trial. Do not combine unrelated impressions into a single pass/fail.

## Decision record

Keep a record for every tuning change:

| Field | Required value |
|---|---|
| Date and build | ISO date and commit |
| Setting | Parameter, old value and proposed value |
| Task | The listening question being answered |
| Material | Corpus alias and excerpt range |
| Objective evidence | Measurement or regression result |
| Level match | Metering method and final trim |
| Trial | A/B order, listener and playback chain |
| Observation | Audible difference and artefacts |
| Decision | Keep, reject or gather more evidence |
| Follow-up | Regression coverage or unresolved risk |

Factory-preset changes must also pass `factory-preset-regression` and the relevant DSP measurement. The regression pins the current factory preset intent; it does not assert that subjective quality is universally preferred.

## Current limitation

No listening result is claimed by this document. Physical host playback, suitable licensed material and human listening are required to complete the evaluation. The host evidence matrix is tracked separately in [HOST_MATRIX.md](HOST_MATRIX.md).
