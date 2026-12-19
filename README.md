# Strata

Strata is a JUCE 8 audio plug-in prototype that combines parametric EQ, dynamic EQ, multiband dynamics and per-band saturation in one frequency display. It follows the Concept F direction: wide region bands rendered as strata layers and narrow point EQ bands rendered as clean lines.

The deployment target is Windows VST3. macOS is the development and verification host, with Standalone and VST3 artefacts produced locally. This is a personal research project, not a release candidate.

> Important for Windows users: the macOS artefacts produced on the development machine do not run on Windows. Build the VST3 on Windows with MSVC before sharing or installing it there.

## Screenshots

### Adaptive regions with pre/post analysis

![Adaptive region bands reacting whilst the input and processed-output spectra diverge](docs/images/strata-marketing-adaptive-regions.png)

Adaptive region bands react as the blue input and amber processed output diverge.

### Tube saturation with floating band controls

![Tube saturation driven in the mid region with the floating selected-band control popup visible](docs/images/strata-marketing-saturation-popup.png)

Tube saturation is driven in the mid region whilst the floating popup exposes the selected band controls.

### Finished mix state

![Finished demonstration state with region bands, precision bands and simultaneous pre/post analysis](docs/images/strata-marketing-finished-mix.png)

The finished state combines broad region shaping, precision cuts and simultaneous pre/post analysis.

### Built-in shortcut list

The shortcut list opens from the gear menu or by pressing `?` whilst the spectrum display has focus.

![Strata built-in shortcut and gesture list](docs/images/strata-shortcuts.png)

### Concept F comparison

The manual visual comparison is the important fidelity check for the interface direction. The headless DSP tests are the independent proof that processing still behaves correctly.

![Concept F reference on the left and the current implementation on the right](docs/images/concept-f-comparison.png)

## What is implemented

- Up to 32 bands, split freely between point EQ bands and region bands
- Point shapes: bell, low shelf, high shelf, low cut, high cut, notch, tilt and band-pass
- Cut slopes from 6 dB/oct to 48 dB/oct
- Region bands with draggable crossover edges and exact numeric frequency entry
- Dynamic EQ and full dynamics modes
- Threshold, ratio, attack, release, knee, range, detector, direction, lookahead and external sidechain controls
- Downward and upward dynamics behaviour
- Per-band solo, mute, bypass, audition, limiter and output gain
- Per-band saturation with Clean, Tube and Tape models
- Per-band 2x, 4x and 8x saturation oversampling
- Stereo, Mid, Side, Left and Right routing for region dynamics
- Minimum Phase and Linear Phase processing modes
- L/R and M/S processing domains
- Input gain, output gain, dry/wet, simultaneous pre/post analysis and gain-matched bypass
- Presets, A/B comparison, undo and redo
- In-app shortcut and gesture reference
- Floating selected-band control popup
- Deterministic offline editor renderer for visual inspection

Dynamic Phase remains outside the working feature set. External sidechain behaviour depends on host support for the plug-in's sidechain input bus.

## Build

Requirements:

- CMake 3.22 or newer
- A C++20 compiler
- Git and network access for the first JUCE fetch
- macOS 12.0 or newer for the local development build

From the repository root:

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

Outputs are written under `build/Strata_artefacts/Release/`:

```text
Standalone/Strata.app
VST3/Strata.vst3
```

Open the standalone directly:

```sh
open build/Strata_artefacts/Release/Standalone/Strata.app
```

To test in a macOS host, copy the VST3 bundle into the user plug-in folder and rescan plug-ins:

```sh
mkdir -p ~/Library/Audio/Plug-Ins/VST3
cp -R build/Strata_artefacts/Release/VST3/Strata.vst3 ~/Library/Audio/Plug-Ins/VST3/
```

## Build a Windows copy for sharing

A Windows machine must produce its own binary. Do not copy the macOS `Strata.vst3` bundle across and expect it to load.

Requirements on Windows:

- Visual Studio 2022 or newer with the C++ desktop workload
- CMake 3.22 or newer
- Git and network access for the first JUCE fetch

Clone the repository and build the main branch:

```bat
git clone https://github.com/LieBieS/strata.git
cd strata
git checkout main
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

The Windows VST3 is written under the build tree at:

```text
build\Strata_artefacts\Release\VST3\Strata.vst3
```

Copy that Windows-built bundle into the shared VST3 folder or the host's configured scan folder:

```text
C:\Program Files\Common Files\VST3\
```

Run `strata-tests.exe` from the `build\tests` output tree before sending the build to someone else. If the tests or plug-in validation fail on Windows, the build is not ready to share.

The repeatable local Windows validation and packaging path is:

```bat
powershell -ExecutionPolicy Bypass -File scripts\validate-windows.ps1
```

Set `PLUGINVAL_BIN` first when a Windows `pluginval` executable is available. The script builds, runs the tests, measurements and benchmark, optionally runs `pluginval`, and writes a versioned zip plus SHA256 checksum under `artifacts\`. GitHub Actions also builds and packages Windows x64 artefacts on the `windows-2022` runner through `.github/workflows/windows.yml`.

Host behaviour still needs validation in real DAWs. Use the evidence matrix and repeatable sidechain, latency, restore and automation procedures in [docs/HOST_MATRIX.md](docs/HOST_MATRIX.md); automated tests cannot replace host-specific routing checks.

Listening-led preset and DSP tuning should follow the level-matched protocol in [docs/LISTENING_TUNING.md](docs/LISTENING_TUNING.md). No manual listening result is implied by the automated preset regression.

After a macOS Release build, `bash scripts/package-macos.sh` creates a versioned VST3 zip and SHA256 file in `artifacts/`. Neither platform package is signed or notarised by the current CI workflows. Follow [docs/RELEASE_CHECKLIST.md](docs/RELEASE_CHECKLIST.md) before public distribution.

## Use

Read the full operating guide here: [docs/HOWTO.md](docs/HOWTO.md)

The shortest useful path:

1. Open the standalone or insert the VST3 on a stereo track.
2. Double-click the display to create a point EQ band.
3. Alt+double-click to create a region dynamics band.
4. Drag a blob to change frequency and gain.
5. Use the wheel over a blob for Q or bandwidth.
6. Alt+wheel over a blob for dynamic range.
7. Right-click a blob for shape, dynamics, routing, saturation, conversion and deletion.
8. Select a band to use the floating control popup for threshold, gain, saturation, routing and output.
9. Press `?` or open the gear menu for the built-in shortcut list.

macOS uses the physical Option key where the documentation says Alt.

## Demo material

`assets/demo/multichannel-ambience-8s.wav` is an eight-second, six-channel 48 kHz ambience file intended for surround-minded evaluation. Strata itself remains stereo or mono, so the file is a test asset rather than a claim of surround processing support. `scripts/generate-multichannel-demo.py` regenerates a deterministic version of the asset. `assets/demo/strata-marketing.mp4` is a 33-second rendered demonstration video using the plug-in's processed output audio, with the ad-hoc frame harness preserved in `scripts/demo/`.

## Architecture

### Component structure

```mermaid
flowchart LR
    host["Host or standalone shell"] --> processor["StrataAudioProcessor"]
    processor --> parameters["AudioProcessorValueTreeState"]
    parameters --> layout["Processor parameter layout"]
    processor --> engine["strata::AudioEngine"]
    engine --> bandModel["BandModel: 32 managed band slots"]
    engine --> dsp["DSP processing objects"]
    engine --> preAnalyser["Pre SpectrumAnalyser FIFO"]
    engine --> postAnalyserTap["Post SpectrumAnalyser FIFO"]
    processor --> presets["PresetManager"]

    editor["StrataAudioProcessorEditor"] --> header["HeaderBarComponent"]
    editor --> display["SpectrumDisplayComponent"]
    editor --> popup["BandControlPopupComponent"]
    editor --> bottom["BottomBarComponent"]
    editor --> shortcuts["ShortcutOverlayComponent"]

    display --> interaction["BandInteractionController"]
    popup --> interaction
    interaction --> processor
    processor --> visual["BandVisualStateProvider"]
    visual --> display

    tests["strata-tests"] --> processor
    render["strata-render"] --> processor
    bench["strata-bench"] --> processor
```

`StrataAudioProcessor` is the host-facing integration point. It owns the parameter tree, preset state, undo state, band interaction implementation and visual state provider. Parameter construction lives in `ProcessorParameterLayout`, while `ProcessorParameterValues` publishes atomic parameter pointers for realtime reads. `strata::AudioEngine` owns the prepared DSP objects and executes the audio pipeline as named stages. The UI stays behind small interfaces rather than reaching into processor internals directly.

### Audio signal flow

```mermaid
flowchart TD
    input["Input bus"] --> preAnalyser["Pre analyser tap"]
    preAnalyser --> bypassRef["Capture bypass reference"]
    bypassRef --> inputGain["Input gain"]
    inputGain --> latencyDelay["Latency coordination delay"]
    latencyDelay --> dryCapture["Capture aligned dry signal"]
    dryCapture --> msEncode["Optional M/S encode"]
    msEncode --> regions["Region extraction and region dynamics"]
    regions --> points["Point EQ and point dynamics"]
    points --> audition["Audition or solo replacement"]
    audition --> msDecode["Optional M/S decode"]
    msDecode --> dryWet["Dry/wet mix"]
    dryWet --> modeFade["Processing mode crossfade when required"]
    modeFade --> outputGain["Output gain"]
    outputGain --> bypassMix["Gain-matched bypass mix"]
    bypassMix --> postAnalyser["Post analyser tap"]
    postAnalyser --> output["Output bus"]

    sidechain["Optional sidechain input bus"] --> regions
    sidechain --> points
```

Region processing is delta-based. The untouched input remains in the main path, each region extracts its frequency range, processes that extraction, subtracts the unprocessed extraction and adds only the processing delta back into the main signal. This is the mechanism that keeps spectrum outside active regions intact.

Point bands process the main signal directly. Saturation is applied as a per-band delta so saturated processing can coexist with the untouched-spectrum design instead of turning the whole plug-in into a full-band saturation stage.

### UI interaction and state propagation

```mermaid
flowchart TD
    gesture["Mouse, wheel or keyboard gesture"] --> interaction["BandInteractionController"]
    interaction --> params["APVTS band parameters"]
    params --> cached["Parameter listeners and cached band bits"]
    cached --> audio["Audio-thread parameter reads"]
    audio --> meters["Gain reduction and analyser state"]
    meters --> visual["BandVisualStateProvider"]
    visual --> repaint["Spectrum and band popup repaint"]
    params --> undo["State snapshot undo actions"]
    params --> compare["A/B compare state"]
```

Gestures write parameters through the interaction controller. The audio thread reads the published parameter state without waiting for the UI. Visual feedback travels back through meter state, analyser FIFO data and the visual-state provider.

## Real-time discipline

The audio path follows these rules:

- no memory allocation on the audio thread
- no locks, logging, file I/O or system calls on the audio thread
- buffers and band processors are prepared before playback
- band slots use deferred reuse so a removed slot is not recycled underneath an active callback
- parameter changes are smoothed or applied without allocating in the processing path
- saturation oversampling, lookahead and Linear Phase latency are included in the reported latency budget
- inactive and unity bands are skipped where the processing result would be unchanged

`scripts/audit-audio-thread.sh` is a lightweight source audit for forbidden operations in the main audio path. It is a guardrail, not a substitute for profiling.

## Verification

Run the complete DSP and UI unit suite:

```sh
./build/tests/strata-tests
```

Useful focused cases:

```sh
./build/tests/strata-tests --testcase=region-comp
./build/tests/strata-tests --testcase=dyneq-region
./build/tests/strata-tests --testcase=point-full-dynamics
./build/tests/strata-tests --testcase=workflow-ui
./build/tests/strata-tests --testcase=interaction-polish
```

Run the independent DSP measurement harness:

```sh
./build/tests/strata-dsp-measurements --output-dir=build/measurements
```

This writes CSV measurements for the analytic EQ oracle, static dynamics curves, detector timing, reconstruction, Linear Phase latency and saturation aliasing. The measurement contract is documented in [docs/DSP_SPECIFICATION.md](docs/DSP_SPECIFICATION.md).

Run the combined DSP validation gate:

```sh
scripts/validate-dsp.sh
```

Run the performance benchmark:

```sh
./build/tests/strata-bench
```

Run the audio-thread audit:

```sh
scripts/audit-audio-thread.sh
```

Run plug-in validation when `pluginval` is installed:

```sh
scripts/validate.sh
```

### Deterministic visual harness

Render the editor without opening a host:

```sh
./build/tests/strata-render build/ui/strata-editor.png
```

Render the shortcut overlay:

```sh
./build/tests/strata-render build/ui/strata-shortcuts.png --shortcuts
```

Render using recorded 48 kHz input:

```sh
./build/tests/strata-render \
  build/ui/strata-editor-ambient.png \
  build/ui/ambient-mic-30s.wav
```

Compare the generated editor image against `mockups/concept-f.png`. The visual comparison is intentional manual verification, since small layout regressions are easy to miss in headless numeric tests.

## Repository layout

| Path | Purpose |
|---|---|
| `source/PluginProcessor.*` | Processor integration, parameter state, audio graph, latency, workflow actions |
| `source/PluginEditor.*` | Editor composition and top-level layout |
| `source/dsp/` | Filters, dynamics, saturation, crossover extraction, analyser and delay utilities |
| `source/engine/` | Band lifecycle, preset management and workflow interfaces |
| `source/ui/display/` | Spectrum geometry and rendering, frequency entry, band selection and context menus |
| `source/ui/panels/` | Floating band control popup, adaptive band controls and multi-band adjustment controller |
| `source/ui/chrome/` | Header, bottom bar and shortcut overlay |
| `tests/audio/strata-tests.cpp` | Headless DSP, state and workflow regression tests |
| `tests/audio/strata-ui-tests.cpp` | Display, interaction, control-strip and band-popup regression tests |
| `tests/perf/strata-bench.cpp` | Performance benchmark harness |
| `tests/perf/README.md` | Performance scenarios, measurement conventions and platform budget policy |
| `tests/ui/strata-render.cpp` | Deterministic editor snapshot harness |
| `docs/SPEC.md` | Product and engineering specification |
| `docs/UI-DESIGN.md` | Interaction and visual design specification |
| `docs/HOWTO.md` | Build, test and operating guide |
| `docs/HOST_MATRIX.md` | DAW host validation evidence matrix |
| `docs/LISTENING_TUNING.md` | Repeatable listening and tuning protocol |
| `docs/STATE_COMPATIBILITY.md` | State schema and parameter migration rules |
| `docs/RELEASE_CHECKLIST.md` | Signing, packaging and release evidence checklist |
| `assets/demo/` | Multichannel demo WAV and rendered demonstration video |
| `scripts/demo/` | Ad-hoc demonstration frame generator and linker |
| `mockups/` | Concept mockups, including the chosen Concept F reference |

## Current status

Strata is a working prototype with a broad headless test suite, deterministic visual harness and native package automation. It still needs host-by-host validation, signed public releases, a completed listening programme and broader real-time performance profiling before it should be treated as a dependable mixing tool.

## Licence

Strata is free software licensed under the [GNU General Public License version 3](LICENSE). You may use, study, modify and redistribute it under those terms.

This licensing choice follows directly from JUCE: without a commercial JUCE licence, distributed binaries must comply with the GPLv3, so the copyleft terms apply to the combined work rather than only to these sources. Contributions are welcome, on the understanding that they are contributed under the same licence.

Copyright (C) 2026 LieBieS and contributors.
