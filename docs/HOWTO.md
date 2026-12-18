# Strata how-to guide

This guide explains how to build, open, test and use Strata. It is written for
both manual evaluation and day-to-day use in a host.

## 1. What Strata does

Strata combines three kinds of processing in one frequency display:

- static parametric EQ
- dynamic EQ and multiband dynamics
- per-band saturation

There are two band types:

- **Point bands** are narrow parametric EQ shapes such as bells, shelves,
  cuts, notch, tilt and band-pass filters.
- **Region bands** cover a wider frequency range between two draggable edges.
  They are the main carriers for multiband compression, expansion-style
  directional processing, external sidechain detection and routing.

Audio outside active regions is intended to pass through untouched. The white
curve on the display is the composite response of the active bands.

## 2. Build and open

From the repository root:

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

Open the standalone application:

```sh
open build/Strata_artefacts/Release/Standalone/Strata.app
```

The VST3 is written to:

```text
build/Strata_artefacts/Release/VST3/Strata.vst3
```

To make it available to macOS hosts, copy it into the user VST3 folder or the
system VST3 folder. The user folder is normally:

```text
~/Library/Audio/Plug-Ins/VST3/
```

Restart or rescan plug-ins in the host after copying.

## 3. Interface map

The window has four main areas:

1. **Header** - preset browser, A/B comparison, undo, redo, preset menu and
   the options gear.
2. **Spectrum display** - simultaneous input and processed-output analysers,
   composite response, point bands, region strata and band blobs. The blue
   trace is the input and the amber trace is the processed output.
3. **Band popup** - contextual controls for the selected band, floating near
   the bottom-left of the spectrum display.
4. **Bottom bar** - processing mode, stereo or mid-side domain, input gain,
   output gain, dry/wet, latency and CPU readouts.

The options gear contains bypass, gain-matched bypass, post-analyser emphasis,
linear-phase resolution, latency, CPU, oversampling guidance and the built-in
shortcut list.

## 4. Built-in shortcut list

Open the shortcut list in either of these ways:

- click the **gear** in the header and choose **Shortcuts and gestures**
- press **`?`** while the spectrum display has keyboard focus

Close it with **`Escape`**, press **`?`** again, click the close control or
click outside the panel.

## 5. Shortcut and gesture reference

| Input | Action |
|---|---|
| `?` | Show or hide the built-in shortcut list |
| `Escape` | Close the shortcut list, cancel numeric entry or close the band popup |
| Double-click empty display | Create a point EQ band |
| Alt+double-click empty display | Create a region dynamics band |
| Double-click and drag vertically | Create a band and set gain in one movement |
| Click a blob | Select one band |
| Shift+click a blob | Add or remove one band from the selection |
| Drag empty display | Rubber-band select every intersecting band |
| Shift+drag empty display | Add rubber-band selection to the current selection |
| Click empty display | Clear the selection |
| Drag a blob horizontally | Change frequency |
| Drag a blob vertically | Change gain |
| Shift+drag | Fine adjustment |
| Mouse wheel over a blob | Change Q or bandwidth |
| Shift+wheel over a blob | Fine Q or bandwidth adjustment |
| Alt+wheel over a blob | Change dynamic range |
| Alt+Shift+wheel over a blob | Fine dynamic-range adjustment |
| Ctrl+wheel over a blob | Change filter slope |
| Drag a dashed region edge | Move a crossover frequency |
| Click a frequency readout | Type an exact centre or edge frequency |
| Return in a frequency editor | Apply the typed frequency |
| Right-click a blob | Open the band context menu |
| Hover or select a band, then `S` | Solo the band |
| Hover or select a band, then `M` | Mute the band |
| Hover or select a band, then `B` | Bypass the band |
| Delete or Backspace | Delete every selected band |

macOS uses the physical Option key where the table says Alt.

## 6. Create and edit point EQ bands

Point bands are the narrow Pro-Q-style processors.

### Create

1. Double-click an empty part of the spectrum at the required frequency.
2. Drag vertically before releasing the mouse to set the initial gain.
3. Drag horizontally to adjust frequency.
4. Use the mouse wheel over the blob to adjust Q.
5. Hold Shift while dragging for precise adjustment.

### Choose a shape

Right-click the blob and choose **Shape**. Available shapes are:

- Bell
- Low Shelf
- High Shelf
- Low Cut
- High Cut
- Notch
- Tilt
- Band Pass

Cut slopes can be adjusted with Ctrl+wheel over the blob or numerically from
the selected-band popup when that control is visible.

### Make a point band dynamic

Alt+wheel over the blob changes its signed dynamic range. Negative range pulls
the gain down when the detector exceeds threshold. Positive range lifts it.
This is the fast way to create a dynamic EQ movement without opening a menu.

## 7. Create and edit region bands

Region bands are broad frequency ranges with draggable dashed edges.

### Create

1. Alt+double-click an empty part of the spectrum.
2. Drag the left and right dashed edges to the required crossover frequencies.
3. Click either edge readout to type an exact frequency.
4. Select the blob to expose the region controls in the floating band popup.

### Dynamics modes

Right-click the region blob and choose **Dynamics Mode**, or click the mode
text in the identity line of the band popup:

- **Off** - static region gain only
- **DynEQ** - threshold-driven gain movement with signed range
- **Full Dynamics** - threshold, ratio, attack, release, knee and range

The popup adapts to the selected mode. Full Dynamics shows the complete
dynamics section and gain-reduction meter. DynEQ collapses the control set to
the controls needed for dynamic EQ movement.

### Advanced dynamics settings

Right-click a region blob and open **Dynamics** for:

- Peak or RMS detector
- Lookahead time
- Downward or upward direction
- Internal or external sidechain
- Auto release
- Dynamics range

The context menu also provides the band limiter and audition control where
supported. External sidechain requires a host that routes audio into the
plug-in's sidechain input bus. Not every standalone or host configuration
exposes that bus.

## 8. Saturation

Saturation is per band. Select a band and use the **SATURATE** section in the
band popup:

- **Tube**
- **Tape**
- **Clean**

Clicking the active model again switches saturation off. Use **DRIVE** for the
amount and the band context menu for mix and oversampling. Oversampling choices
are 2x, 4x and 8x. Higher oversampling reduces aliasing at increased CPU cost.

Saturation can be combined with static EQ, dynamic EQ and full dynamics. The
small orange indicator on a blob means saturation is active.

## 9. Routing and stereo domain

Region dynamics can be routed from the context menu or the route pills:

- Stereo
- Mid
- Side
- Left
- Right

The bottom bar also has the global processing domain control. Use L/R for
normal stereo-linked processing or M/S when the bands should operate in the
mid-side domain. A routing tag appears on bands that are not plain stereo.

## 10. Solo, mute, bypass and audition

Use these to understand what one band is doing independently of the others:

- **Solo** isolates the band's contribution and dims the other bands visually.
- **Mute** removes the band while leaving the rest active.
- **Bypass** disables the band processing without deleting its settings.
- **Audition** is available from the context menu for supported detector or
  band-listening workflows.

The fastest path is to hover a blob and press `S`, `M` or `B`. The same states
are available from the right-click menu for mouse-driven use and accessibility.

## 11. Recreate the Concept F demonstration manually

This sequence recreates the shape of the reference mockup:

1. **Low region**
   - Alt+double-click near 55 Hz.
   - Set the edges to about 20 Hz and 130 Hz.
   - Enable Full Dynamics.
   - Start with a threshold around -13 dB.

2. **Mid region**
   - Alt+double-click near 500 Hz.
   - Set the edges to about 130 Hz and 1.8 kHz.
   - Enable Full Dynamics.
   - Route it to Mid.
   - Enable Tube saturation with moderate drive.

3. **Static point cut**
   - Double-click near 3.4 kHz.
   - Drag downwards for a cut of roughly 2 dB to 3 dB.
   - Narrow it with the mouse wheel.

4. **Dynamic point cut**
   - Double-click near 7.2 kHz.
   - Drag downwards slightly.
   - Alt+wheel downwards to add negative dynamic range.

5. **High region**
   - Alt+double-click in the high-frequency area.
   - Set the edges to about 5.5 kHz and 20 kHz.
   - Enable Full Dynamics.

Solo each band in turn. Bands 1, 2 and 5 demonstrate region processing. Bands
3 and 4 demonstrate static and dynamic point EQ.

## 12. Global controls

### Header

- Click the preset name or presets button to browse factory and user presets.
- Use **A** and **B** to compare two states.
- Use the circular undo and redo controls for parameter gestures.
- Use the gear for global options and the shortcut list.

### Bottom bar

- Choose Min Phase or Linear Phase.
- Choose L/R or M/S processing domain.
- Adjust input gain, output gain and dry/wet.
- Read reported latency and CPU use at the right.

Linear Phase uses convolution crossovers and introduces real, reported
latency. The resolution can be changed from the gear menu. Dynamic Phase is
not currently available and is deliberately not presented as a working mode.

## 13. Demo assets

`assets/demo/multichannel-ambience-8s.wav` is an eight-second, six-channel
48 kHz ambience file for surround-minded evaluation and visual tests. Strata
itself is a stereo or mono plug-in. The file is useful because it has distinct
low, mid, high and spatial content when folded down or auditioned through a
multichannel-aware host. Regenerate a deterministic multichannel ambience version
with:

```sh
python3 scripts/generate-multichannel-demo.py
```

The generated file is written back to `assets/demo/multichannel-ambience-8s.wav`
by default. Pass an output path as the first argument to write it elsewhere.

`assets/demo/strata-demo.mp4` is a short rendered product demonstration. Its
frame generator and ad-hoc linker live in `scripts/demo/`. They are not part of
the normal CMake build. After building the repository, the harness can be
compiled on macOS with:

```sh
python3 scripts/demo/build-strata-demo-frames.py
```

Run the resulting binary from the repository root so the default relative demo
asset path resolves. The first argument is the frame output directory, the
second is an optional input WAV and the third is an optional frame count.

## 14. Deterministic visual test

The render harness creates the editor offline and writes a PNG snapshot. It
can use either the built-in synthetic test signal or a recorded WAV file.

Synthetic input:

```sh
./build/tests/strata-render build/ui/strata-editor.png
```

Recorded input:

```sh
./build/tests/strata-render \
  build/ui/strata-editor-ambient.png \
  build/ui/ambient-mic-30s.wav
```

Shortcut overlay:

```sh
./build/tests/strata-render build/ui/strata-shortcuts.png --shortcuts
```

When a recording is supplied, the harness chooses the strongest sustained
section, normalises it within a safety cap and renders it through the real
processor before taking the snapshot. If no file is supplied, it falls back to
the deterministic synthetic signal.

Open the result beside the design reference:

```sh
open build/ui/strata-editor-ambient.png
open mockups/concept-f.png
```

## 15. Independent DSP tests

Run the complete headless suite:

```sh
./build/tests/strata-tests
```

Useful focused tests are:

```sh
./build/tests/strata-tests --testcase=region-comp
./build/tests/strata-tests --testcase=dyneq-region
./build/tests/strata-tests --testcase=point-full-dynamics
./build/tests/strata-tests --testcase=region-directions
./build/tests/strata-tests --testcase=region-band-controls
./build/tests/strata-tests --testcase=point-solo
./build/tests/strata-tests --testcase=workflow-ui
./build/tests/strata-tests --testcase=interaction-polish
```

Run the performance benchmark:

```sh
./build/tests/strata-bench
```

Run host validation:

```sh
scripts/validate.sh
```

Audit the audio thread for allocation, locking, logging and file I/O:

```sh
scripts/audit-audio-thread.sh
```

A release validation pass should include all four commands.

## 16. Good manual test material

Use programme material that exposes the behaviour you are testing:

- solo bass or full mixes for low-region compression
- vocals for dynamic cuts and mid-side routing
- drum buses for attack, release, lookahead and saturation
- pink noise or noise sweeps for visual response and crossover inspection
- quiet room tone for analyser noise-floor behaviour
- external kick or bass audio for sidechain compression in a host

For repeatable visual comparisons, use the deterministic render harness rather
than judging a moving live input.

## 17. Troubleshooting

### The analyser is flat or almost empty

Check that audio is actually reaching the plug-in. In the standalone, inspect
the audio device input selection and operating-system microphone permission.
In a host, confirm that the track is not muted and that the plug-in is in the
signal path.

### Keyboard shortcuts do nothing

Click the spectrum display once so it has keyboard focus. The band shortcuts
are contextual and only apply when a band is hovered or selected.

### External sidechain is unavailable

The host must support the sidechain input bus and route audio into it. The
standalone application is not a reliable way to test host-specific sidechain
routing.

### Linear Phase changes the sound or latency

This is expected. Linear-phase crossovers use convolution and introduce
constant reported latency. Use the gear menu to choose a lower resolution when
CPU or latency is more important than low-frequency crossover accuracy.

### CPU rises sharply

Check these first:

- number of active saturated bands
- per-band oversampling factor
- Linear Phase resolution
- number of active Full Dynamics regions
- host buffer size

Disable oversampling or saturation on individual bands before changing the
global processing mode.
