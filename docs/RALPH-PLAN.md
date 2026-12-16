# Strata - Ralph Loop Task Decomposition

Machine-checkable task list for autonomous iteration. Covers phases 1-3 of
SPEC.md (foundation, static EQ, min-phase dynamics). Phases 4+ get decomposed
when reached, because their design depends on earlier measurements.

## How to use this file

- Tasks are ordered. Do not skip ahead; dependencies are real.
- Do not stop after a single task or iteration. Continue executing tasks
  until a phase boundary, explicit human checkpoint, blocker or user
  interruption.
- A task is DONE only when its **verify** command passes with the stated
  **pass criterion**. Not when the code looks right.
- Never weaken a test to make it pass. If a criterion is genuinely wrong,
  stop and surface it - do not edit thresholds silently.
- After each task: commit with the task id (e.g. `T012: add TPT bell filter`).
- If a verify command fails 3 times with genuinely different fix attempts,
  stop and surface the blocker rather than thrashing.

## Global verify commands

```sh
# configure once:
cmake -B build -DCMAKE_BUILD_TYPE=Release
# build (every task):
cmake --build build -j
# unit + audio tests (task-dependent):
./build/tests/strata-tests
# pluginval (when plugin builds):
pluginval --strictness-level 10 --validate-in-process ./build/Strata_artefacts/Release/VST3/Strata.vst3
# benchmark:
./build/tests/strata-bench
```

Reference machine for all perf numbers: THIS machine, documented in
tests/perf/README.md on first bench run. Perf thresholds are relative to
baseline measurements established in T003 and tightened as implementation
lands - never loosened.

---

## PHASE 1 - FOUNDATION

### T001 - Project skeleton
**Status: COMPLETE**

- Deliverable: CMake project fetching JUCE 8 (pinned tag), VST3 + Standalone
  targets, passthrough plugin (input copied to output), warnings-as-errors
  (-Wall -Wextra -Werror).
- Files: `CMakeLists.txt`, `cmake/`, `source/PluginProcessor.{h,cpp}`,
  `source/PluginEditor.{h,cpp}`
- Verify: `cmake --build build -j`
- Pass: exit 0, no warnings, VST3 artefact exists.

### T002 - pluginval clean
**Status: COMPLETE**

- Deliverable: pluginval run against the built VST3, script
  `scripts/validate.sh` wrapping it.
- Verify: `scripts/validate.sh`
- Pass: exit 0 at strictness 10, no failures in log.

### T003 - Benchmark harness
**Status: COMPLETE**

- Deliverable: `tests/perf/strata-bench` executable rendering N seconds of
  stereo noise through the processor at 48k/512 samples, printing ns per
  sample. Machine spec written to `tests/perf/README.md`.
- Verify: `./build/tests/strata-bench`
- Pass: runs, prints a number, passthrough cost documented as baseline.

### T004 - Audio test harness
**Status: COMPLETE**

- Deliverable: offline render harness `tests/audio` that can instantiate the
  processor headlessly, push a buffer through, and compare output vs
  reference. First test: passthrough is bit-identical.
- Verify: `./build/tests/strata-tests --testcase=passthrough`
- Pass: bit-identical output.

### T005 - Parameter infrastructure
**Status: COMPLETE**

- Deliverable: APVTS with global params (input gain, output gain, dry/wet,
  mode, msencode). Atomic cached pointers read in processBlock.
  Test: input gain +6 dB measured in output within 0.01 dB.
- Verify: `./build/tests/strata-tests --testcase=global-params`
- Pass: gain test numeric match.

### T006 - Band model skeleton
**Status: COMPLETE**

- Deliverable: fixed array of 32 band slots preallocated in prepareToPlay;
  band struct with type (point/region), shape, static gain, freq/range, active
  flag. Adding a band = message-thread build + atomic publish (RCU). No
  audio-thread allocation, verified by a test that toggles bands during a
  render with a malloc-interposition or manual audit checklist.
- Verify: `./build/tests/strata-tests --testcase=band-lifecycle`
- Pass: band add/remove during render produces no crash, no glitch in output
  continuity beyond -60 dBFS click measurement.

**Phase 1 exit: COMPLETE - T001-T006 all green in one run of
scripts/validate.sh + strata-tests + strata-bench.**

---

## PHASE 2 - STATIC EQ

### T010 - TPT bell filter
**Status: COMPLETE**

- Deliverable: TPT/Zavalishin bell filter class, double coefficients, float
  samples, allocation-free coefficient update. Unit test vs analytic
  magnitude response.
- Files: `source/dsp/filters/TPTFilter.h`
- Verify: `./build/tests/strata-tests --testcase=tpt-bell`
- Pass: magnitude error < 0.1 dB at test frequencies 20Hz-20kHz.

### T011 - Full shape set
**Status: COMPLETE**

- Deliverable: shelf low/high, low/high cut (6-48 dB/oct cascading), notch,
  tilt, band pass. Same test methodology as T010.
- Verify: `./build/tests/strata-tests --testcase=tpt-shapes`
- Pass: magnitude error < 0.1 dB per shape.

### T012 - One static band end to end
**Status: COMPLETE**

- Deliverable: band 0 wired: TPT filter in processBlock, gain/freq/Q params,
  automation-safe smoothed updates.
- Verify: `./build/tests/strata-tests --testcase=one-band-eq`
- Pass: +6 dB bell at 1kHz measured +6.0 +/- 0.1 dB at 1 kHz, 0.0 +/- 0.05 dB
  at 20 Hz.

### T013 - Zipper noise gate
**Status: COMPLETE**

- Deliverable: parameter smoothing test - sine input, step gain automation
  every block, measure discontinuities.
- Verify: `./build/tests/strata-tests --testcase=zipper`
- Pass: no sample-to-sample discontinuity above -60 dBFS equivalent.

### T014 - 32 bands + skip-work
**Status: COMPLETE**

- Deliverable: all 32 slots processing; inactive/unity bands skipped.
  Bench comparison: 0 vs 32 active flat bands.
- Verify: `./build/tests/strata-bench`
- Pass: 32 flat inactive bands cost < 2x passthrough baseline. 32 active
  non-flat bands measured and recorded (no hard threshold yet).

### T015 - FFT analyser path
**Status: COMPLETE**

- Deliverable: lock-free FIFO (AbstractFifo) from audio thread, analyser
  producing spectrum frames at 30-60 Hz on a timer thread. Windowing +
  smoothing. Test: feed 1 kHz sine headlessly, peak bin at 1 kHz +/- half bin.
- Verify: `./build/tests/strata-tests --testcase=analyser`
- Pass: peak frequency correct, no allocation in audio path (audit).

### T016 - Display: spectrum + grid
**Status: COMPLETE**

- Deliverable: procedural render of log-freq grid, dB scale, spectrum behind.
  Match mockups/concept-f.png layout proportions.
- Verify: manual + `cmake --build` clean; structural test: component paints
  without assertion in headless Component smoke test.
- Pass: builds, smoke test green, visual match by eye (human checkpoint ok).

### T017 - Display: point band curves + blobs
**Status: COMPLETE**

- Deliverable: render static curve per band, composite white curve, numbered
  blobs, band colours.
- Verify: smoke test + human visual check vs mockup.
- Pass: renders; curve shape numerically validated already in T010/T011.

### T018 - Interaction: create/drag bands
**Status: COMPLETE**

- Deliverable: double-click create, drag freq/gain, wheel Q, shift fine,
  right-click shape menu, delete. Hit-testing on blobs.
- Verify: structural tests where possible; human check in DAW/standalone.
- Pass: all gestures in UI-DESIGN.md section 4 rows 1-7 functional.

### T019 - Adaptive control strip: static section
**Status: COMPLETE**

- Deliverable: strip with freq/gain/Q (+shape, slope) knobs bound to selected
  band, multi-select relative adjust.
- Verify: human check + parameter automation still exact (test re-run T012).
- Pass: strip edits match display edits exactly (bidirectional).

**Phase 2 exit: static EQ usable in a DAW session, all numeric tests green,
perf recorded. Human checkpoint: does it feel Pro-Q class for static work.**

---

## PHASE 3 - MIN-PHASE DYNAMICS

### T020 - LR crossover extraction
**Status: COMPLETE**

- Deliverable: cascaded Butterworth SOS Linkwitz-Riley region extraction
  filters, 6-48 dB/oct per edge. Test: contiguous snapped regions at unity
  reconstruct magnitude-flat.
- Verify: `./build/tests/strata-tests --testcase=lr-reconstruction`
- Pass: reconstruction error < 0.1 dB 20 Hz - 20 kHz.

### T021 - Envelope detector
**Status: COMPLETE**

- Deliverable: peak/RMS detector, attack/release ballistics in dB domain,
  double precision state. Test vs analytic step response.
- Verify: `./build/tests/strata-tests --testcase=detector`
- Pass: attack/release times within 5% of nominal at 63% settling.

### T022 - Gain computer
**Status: COMPLETE**

- Deliverable: soft-knee compression curve, ratio 1:1-20:1+inf, expansion
  below 1:1, range cap. Test vs analytic curve points.
- Verify: `./build/tests/strata-tests --testcase=gain-computer`
- Pass: gain error < 0.1 dB at reference points incl. knee region.

### T023 - One region band end to end
**Status: COMPLETE**

- Deliverable: region band compressing in min-phase mode: extraction ->
  detector -> gain computer -> band gain. Feed sine burst, measure gain
  reduction.
- Verify: `./build/tests/strata-tests --testcase=region-comp`
- Pass: steady-state GR within 0.2 dB of gain computer prediction.

### T024 - Untouched spectrum passthrough
**Status: COMPLETE**

- Deliverable: proof that spectrum outside all regions is bit-clean.
- Verify: `./build/tests/strata-tests --testcase=untouched-passthrough`
- Pass: with one region 100-1k active at unity, out-of-band content matches
  input within -100 dB.

### T025 - Program-dependent release + auto mode
**Status: COMPLETE**

- Deliverable: adaptive release blend. Test: program material releases
  faster on transients, slower on sustained - qualitative numeric bounds.
- Verify: `./build/tests/strata-tests --testcase=auto-release`
- Pass: release time varies in expected direction on synthetic material.

### T026 - Lookahead
**Status: COMPLETE**

- Deliverable: detector lookahead 0/1/5/10/20 ms, audio delay line,
  latency constant-compensated. Test: reported latency exact.
- Verify: `./build/tests/strata-tests --testcase=latency`
- Pass: impulse measurement matches reported latency exactly, constant
  across lookahead/oversampling switches.

### T027 - M/S matrix + routing
**Status: COMPLETE**

- Deliverable: L/R or M/S processing domain, per-band mid/side/stereo
  routing. Test: mid-only band leaves side channel bit-identical.
- Verify: `./build/tests/strata-tests --testcase=ms-routing`
- Pass: side bit-identical when band routed mid-only.

### T028 - Display: region strata rendering
- Deliverable: strata layers, dashed edges, live white line, compression
  shadow, edge dragging, snap-together behaviour. Density fallback at >10 bands.
- Verify: human visual vs concept-f mockup + smoke test.
- Pass: visual match; GR readable without selection (human checkpoint).

### T029 - Strip: dynamics section
- Deliverable: full dynamics controls + GR meter fed via FIFO, DynEQ/Full
  mode pills, adaptive visibility.
- Verify: human check + T023 numeric re-run.
- Pass: strip and display stay in sync; metering smooth at 30-60 Hz.

**Phase 3 exit: multiband compression genuinely usable. All tests green.
Perf checkpoint: 8 active region bands compressing, cost measured and
recorded vs budget.**

---

## Standing rules for the loop

1. Tests before implementation where practical (write failing test, then implement).
2. No new dependencies without surfacing first.
3. No allocations/locks on audio thread - grep-audit for `new`, `malloc`,
   `lock`, `Mutex` in `source/dsp` + `source/engine` processBlock paths
   before every commit touching them.
4. Perf numbers never get edited in a more permissive direction.
5. Human checkpoints (visual/feel) are explicit pause points - the loop
    asks for review instead of self-certifying them.
