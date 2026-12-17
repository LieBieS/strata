# Strata - Combined EQ + Multiband Dynamics Plugin

Working title: **Strata** (rename freely, personal use only).

Version 0.1 spec, 2026-12-15. Based on the research plan agreed in chat:
FabFilter Pro-Q / Pro-MB as reference, JUCE framework, Windows-only, personal use.

---

## 1. Product definition

A single plugin that unifies parametric EQ and multiband dynamics in one band
model and one interactive display. A band is a frequency region that can carry,
in any combination:

- Static EQ gain (bell, shelf, cut, notch, tilt shapes)
- Dynamic EQ (envelope-driven band gain, Pro-Q 3 style)
- Full dynamics processing (threshold/ratio/knee/attack/release/range,
  downward compression, upward compression, expansion/gating, Pro-MB style)
- Per-band saturation (post-dynamics)

Key design principle, borrowed from Pro-MB: **think bands, not crossovers**.
Bands are placed only where processing is needed; spectrum outside all bands
passes through untouched. Bands may optionally snap together into a traditional
contiguous crossover network.

### What this is not

- Not a mastering suite (no imager, exciter, limiter-maximiser, dither)
- Not a clone: single filter graph, single display, single latency budget is
  the differentiator over chaining Pro-Q + Pro-MB
- Not commercial: no licensing, copy protection, installers, or notarisation

## 2. Platform and formats

| Decision | Value |
|---|---|
| OS | Windows deployment target. macOS is the development host: develop, test and verify on Mac, recompile for Windows occasionally. Same VST3 both sides, no Mac distribution |
| Framework | JUCE 8 (latest stable 8.x), CMake, C++20 |
| Compiler | Clang/Xcode locally (dev), MSVC (Visual Studio 2022+) for Windows builds. Warnings-as-errors on both (-Wall -Wextra / /W4) |
| Formats | VST3 + Standalone (v1); CLAP via clap-juce-extensions if cheap |
| Sample rates | 44.1 kHz - 192 kHz |
| Channels | Stereo in/out, channel-agnostic engine internally (surround-ready v2) |
| Distribution | Manual copy of .vst3 into plugin folder. No installer. |

## 3. Feature set

### 3.1 Bands

- Unlimited in principle, soft cap **32 bands** (UI/parameter practicality,
  not DSP)
- Each band: freely placed centre frequency, adjustable width/edges
- Per-band shapes for static EQ: Bell, Low Shelf, High Shelf, Low Cut,
  High Cut, Notch, Tilt, Band Pass
- Per-band slope on cut/band-edge filters: 6, 12, 18, 24, 30, 36, 42, 48 dB/oct
- Per-band bypass, solo, mute
- Per-band stereo placement: Stereo, Mid only, Side only, Left, Right
- Per-band output gain (makeup)

### 3.2 Dynamics per band (full mode)

- Threshold: -60 to 0 dB
- Ratio: 1:1 to 20:1 + infinity (limiter); below 1:1 for upward expansion
- Range control (max gain change cap), Pro-MB style
- Knee: 0-24 dB soft knee
- Attack: 0.1 - 100 ms
- Release: 10 - 2000 ms, plus program-dependent auto-release option
- Detector: Peak or RMS; internal or external sidechain input
- Detector audition (sidechain listen)
- Lookahead: 0 / 1 / 5 / 10 / 20 ms
- Upward compression, downward compression, expansion, gating behaviour
  determined by ratio + direction control

### 3.3 Dynamic EQ mode per band

- Simplified alternative to full dynamics: single signed Range control
  (e.g. -18 dB to +18 dB), threshold, auto program-dependent attack/release/knee
- Applies to Bell and Shelf shapes
- User picks per band: static only, dynamic EQ, or full dynamics

### 3.4 Saturation per band

- Positioned after dynamics in the band chain
- Drive + mix controls
- Models (start with 3): **Clean** (subtle even/odd harmonics),
  **Tube** (asymmetric, 2nd-harmonic forward), **Tape** (soft knee
  compression-like saturation)
- Saturation off => band does not pay for oversampling at all

### 3.5 Processing modes (global)

| Mode | Description | Latency |
|---|---|---|
| Minimum Phase | LR-style IIR crossovers, zero added latency, static phase shift at crossovers | 0 samples |
| Linear Phase | FIR crossovers via partitioned convolution, flat phase, constant latency per resolution setting | reported honestly, constant |
| Dynamic Phase (v1.1 stretch) | zero-latency, phase shift only when gain moves; research spike, gated by measurements | 0 samples |

- Latency must be **constant within a mode+oversampling configuration**:
  switching oversampling rate or lookahead compensates with internal delay so
  the reported latency never changes after prepare. Host delay compensation
  must never stutter.
- Linear phase crossover changes must be zipper-free.

### 3.6 Global features

- Input gain, output gain, dry/wet (with delay-aligned dry path)
- M/S encoding mode: process in L/R or M/S domain
- Simultaneous pre/post FFT spectrum analyser behind the curve
- Gain reduction metering per band, shown in display
- A/B compare, undo/redo
- Factory presets + user presets on disk
- Gain-matched bypass option

### 3.7 Out of scope for v1

- Surround/immersive (engine must not preclude it)
- EQ match feature
- Spectrum grab / resonance finder
- External sidechain per-band triggering on separate frequency range (v1.1)
- MIDI, automation extras beyond host-standard parameter automation

## 4. DSP architecture

### 4.1 Signal flow

```
input -> input gain
      -> [optional M/S encode]
      -> per-band parallel extraction network
         for each active band:
            band extraction filters (IIR or FIR per mode)
            -> dynamics envelope detection -> gain computer
            -> dynamic gain application (dynamics/dyn-EQ)
            -> static EQ filter stage
            -> [if saturation on: oversample -> saturate -> downsample]
            -> band output gain
      -> sum bands + untouched-spectrum passthrough
      -> [optional M/S decode]
      -> dry/wet mix (dry delay-aligned)
      -> output gain
```

### 4.2 Filters

- **EQ**: TPT (Zavalishin) state variable filters. Stable under fast
  modulation, correct discretisation. No raw biquads for modulated filters.
- **Crossover extraction (minimum phase)**: cascaded 2nd-order Butterworth
  sections (Q = 1/sqrt(2)) forming Linkwitz-Riley responses, always as
  cascaded SOS, never high-order single-stage IIR. Unity gain sum of all
  bands + passthrough must reconstruct magnitude-flat.
- **Crossover extraction (linear phase)**: windowed-sinc FIR via partitioned
  convolution for low-frequency fidelity at acceptable CPU.
- All filters double-precision coefficients, single-precision sample data
  (float32) in the bulk path.

### 4.3 Dynamics engine

- Feed-forward detector topology
- Envelope follower in dB domain, branchless where practical
- Gain computer: soft knee interpolation in dB
- Ballistics: separate attack/release smoothing, program-dependent
  auto-release as adaptive blend of fast/slow coefficients
- Lookahead: delay line on audio path only, never on detector
- Detectors run per band on the extracted band signal

### 4.4 Oversampling

- 2x/4x/8x per band, only active when that band's saturation is engaged
- Linear-phase FIR decimation/interpolation filters
- Latency constant across rates via compensation delay (target worst case)
- Per-band oversampling is parallelisable and SIMD-friendly

### 4.5 Correctness requirements (testable)

- **Unity passthrough**: all bands bypassed/flat => bit-transparent or
  near-bit-transparent output in minimum phase mode
- **Full-spectrum reconstruction**: contiguous snapped bands at unity gain =>
  magnitude-flat, measured via automated audio test
- No zipper noise under fast parameter automation, measured by automated
  modulation test (sine sweep + stepped parameters, analyse for discontinuities)
- Reported latency exact and stable

## 5. Real-time and performance discipline

Hard rules, enforced in code review and tests:

1. No memory allocation on the audio thread. Everything sized in
   `prepareToPlay()`. Band arrays preallocated to the 32-band cap.
2. No locks on the audio thread. No mutexes, no atomics with ordering heavier
   than needed, no shared data structure mutation.
3. No logging, no file I/O, no system calls on the audio thread.
4. `juce::ScopedNoDenormals` in processBlock; FTZ/DAZ verified.
5. Parameter updates: smoothed per-sample or per-block ramps; coefficient
   recalculation is allocation-free (`IIR::ArrayCoefficients`-style) and done
   at block rate on the audio thread.
6. Adding/removing/reconfiguring a band is a message-thread operation that
   builds a fully-prepared band object and publishes it to the audio thread
   via atomic pointer swap (RCU-style). Audio thread never waits.
7. FFT analyser: audio thread writes to lock-free FIFO (`AbstractFifo`),
   UI timer thread consumes, decimated to 30-60 fps. Same path for
   gain-reduction metering.
8. Skip-work: inactive bands cost nothing (no filter evaluation). Bands at
   unity with no dynamic activity and saturation off are skipped entirely.
9. Engine internally channel-count agnostic (per-channel filter state via
   ProcessorDuplicator-style expansion); v1 wires stereo and M/S.

### 5.1 Performance target

Benchmark harness (headless, part of the build) must measure and enforce:

- **Target**: 16 active bands, each with full dynamics + saturation at 4x
  oversampling, 48 kHz, 512-sample buffer, stereo: **< 10% of one core** on a
  mid-range modern x86-64 CPU (define exact reference machine in CI/docs)
- Zero-latency mode adds exactly 0 samples of latency
- Benchmark results printed per build; regression > 20% fails the perf gate
  (warning, not hard fail, since CI machines vary)

## 6. UI specification

- Single window, procedural rendering only (no raster assets), custom
  LookAndFeel. Dark theme.
- Central interactive display: FFT spectrum behind, bands on top. Two band
  types share one display (see docs/UI-DESIGN.md section 7):
  - region bands: plateau shapes with draggable crossover edges, rendered as
    strata layers with live dynamic curve and compression shadow
  - point EQ bands: parametric shapes rendered as clean thin lines
  - click/drag creates and positions bands
  - drag band blob: frequency/gain; drag edges: bandwidth
  - mouse wheel: Q/slope; Alt+wheel: dynamic range (Pro-Q style interaction)
  - gain reduction visible at a glance for ALL bands without selection
    (live line vs static line separation)
- Band selection exposes parameter panel below the display:
  static EQ controls, dynamics controls or dyn-EQ control, saturation controls
- Solo/mute/bypass per band on hover or in panel
- Bottom bar: processing mode selector, oversampling indicator, input/output
  gain, dry/wet, L/R-M/S toggle, presets, A/B, undo/redo
- Resizeable window, default ~1180x680, adaptive floating band control popup

## 7. Parameters and state

- `AudioProcessorValueTreeState` for all automatable parameters
- Audio thread reads via cached atomic parameter pointers, never via the
  tree inside processBlock
- Dynamic band count requires a fixed parameter schema: 32 band slots
  preallocated, each with an `active` flag. Stable automation IDs.
- Presets: XML on disk in user documents folder

## 8. Project structure

```
bandlab-eq-comp/
  CMakeLists.txt
  cmake/                  (JUCE fetch, helpers)
  source/
    PluginProcessor.cpp/h
    PluginEditor.cpp/h
    dsp/
      filters/            (TPT SVF, butterworth SOS, coefficient calc)
      crossover/          (LR network, FIR/convolution linear-phase)
      dynamics/           (detector, gain computer, ballistics, lookahead)
      saturation/         (models, oversampling)
      engine/             (band graph, extraction network, latency manager)
      analysis/           (FFT analyser, fifo)
    ui/
      display/            (spectrum, band interaction)
      panels/             (parameter panel, bottom bar)
      lookandfeel/
    shared/               (parameter layout, fifo types, constants)
  tests/
    audio/                (unity passthrough, reconstruction, zipper tests)
    perf/                 (benchmark harness)
  docs/
    SPEC.md (this file)
  third_party/            (JUCE, pluginval config)
```

## 9. Verification

1. **pluginval strictness 10** on VST3, run in CI/on demand, must pass clean
2. Automated audio tests (offline render harness):
   - unity passthrough reconstruction error < -100 dB
   - contiguous-band flat reconstruction magnitude error < 0.1 dB
   - automation zipper test: no discontinuities above noise floor
   - latency test: reported latency matches measured impulse delay exactly
3. Performance gate: benchmark harness as per section 5.1
4. Manual listening passes in at least one real DAW (Reaper or Cubase) at
   multiple buffer sizes (64/256/1024) and sample rates

## 10. Phased delivery

| Phase | Deliverable | Exit criteria |
|---|---|---|
| 1. Foundation | CMake project, passthrough plugin, pluginval clean, benchmark harness skeleton | Builds, loads in DAW, pluginval passes |
| 2. Static EQ | TPT filter bank, 32-band model, interactive display, FFT analyser | Feels Pro-Q class; unity test passes |
| 3. Min-phase dynamics | LR crossovers, compressor engine, full per-band dynamics | Multiband compression working, reconstruction test passes |
| 4. Dynamic EQ | Detector-driven band gain, Range UX | Dyn-EQ matches Pro-Q 3 behaviour class |
| 5. Saturation + oversampling | 3 models, per-band oversampling, constant latency | Aliasing measurements acceptable, perf gate holds |
| 6. Linear phase mode | FIR/convolution crossovers, latency plumbing | Flat phase verified, zipper-free crossover moves |
| 7. Polish | M/S, lookahead, sidechain, presets, A/B, undo, UI polish | Feature complete per spec |
| 8. (v1.1 spike) Dynamic Phase mode | Prototype measured against gates: unity transparency, no zipper, no pre-ringing | Merge only if measurements pass |

## 11. Risks and mitigations

| Risk | Impact | Mitigation |
|---|---|---|
| Dynamic Phase turns out to be research-grade hard | v1.1 feature slips | Not a launch blocker; min-phase + linear-phase already competitive |
| Linear-phase convolution CPU blows budget | Perf target missed | Partitioned convolution, per-band skip-work, cap active LP bands with honest UI indication |
| Modulated IIR zipper noise | audible artifacts | TPT filters, per-block coefficient recalc, zipper test gate |
| GUI interaction complexity (drag system) | schedule risk | Build display interaction early in phase 2, not at the end |
| Band add/remove glitching | audio dropouts | RCU publish pattern, tested with automation stress test |

## 12. Open questions (resolve during implementation, non-blocking)

1. Exact reference CPU for the perf target (whatever CI machine/dev box is,
   document it)
2. CLAP inclusion decision at phase 1 (cheap yes/no experiment)
3. Dyn-EQ auto-ballistics tuning values - needs listening iteration against
   reference material
