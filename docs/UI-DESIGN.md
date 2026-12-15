# Strata - UI/UX Design Deep Dive

Extends SPEC.md section 6. Purpose: define the design language, interaction
model and layout system precisely enough that the three mockup concepts
(mockups/concept-a/b/c) can be evaluated against it.

## 1. Design principles

1. **The display is the plugin.** 80% of interaction happens directly on the
   frequency display. Panels are for precision, not primary workflow.
2. **Bands are objects, not settings.** A band is something you grab, move,
   widen, mute. It has a physical presence (a blob/node) not just a curve.
3. **Dynamics are visible, not just audible.** Gain reduction must be legible
   at a glance across all bands simultaneously, without selecting anything.
4. **One latency budget, one truth.** Mode/oversampling state is always
   visible in the bottom bar. No hidden processing.
5. **Density without clutter.** Pro-Q succeeds because controls appear only
   in context. Idle state is calm; interaction reveals depth.

## 2. Layout system

```
+----------------------------------------------------------+
|  header: logo | preset browser | A/B | undo/redo | menu  |
+----------------------------------------------------------+
|                                                          |
|  MAIN DISPLAY (60-65% of height)                         |
|  FFT spectrum + band curves + band blobs + GR overlay    |
|                                                          |
+----------------------------------------------------------+
|  BAND STRIP (contextual, appears when a band selected)   |
|  shape | freq | gain | Q | slope || dynamics section ||  |
|  saturation section | routing (stereo/mid/side)          |
+----------------------------------------------------------+
|  bottom bar: mode | oversampling | in/out gain | dry/wet |
|  L/R-M/S | analyser pre/post | latency readout           |
+----------------------------------------------------------+
```

- Resizeable, min size ~900x500, default ~1100x650, vector/procedural all the
  way down. DPI-aware.
- Dark theme. Reference palette per concept in mockups.

## 3. The display

### 3.1 Frequency mapping
- Log frequency axis 10 Hz - 40 kHz (extended range because saturation +
  oversampling gives us usable content above 20k).
- dB scale vertical, switchable range (6/12/24/48 dB) - Pro-Q style auto or
  manual. Default +/-12 dB.
- Frequency grid lines at octave-anchored positions (20/50/100/200/500/1k/...),
  subtle, never brighter than the dimmest curve.

### 3.2 Spectrum analyser
- Behind everything, pre/post toggle (bottom bar).
- Smoothed FFT, fast decay peak + slow average fill, 60 fps target.
- Must be visually quieter than band curves: low alpha fill, no hard lines.

### 3.3 The combined curve problem (the hard design problem)

A band in Strata is not one curve - it is potentially:
1. Static EQ shape
2. Dynamic gain offset (moving with the music)
3. Compression/expansion gain reduction
4. Saturation contribution (not frequency-shaped, but affects level)

Naive rendering = 4 overlapping curves per band x 32 bands = unreadable.

**Resolution:**
- Per band, render exactly TWO lines:
  - **Static curve** - the EQ shape at rest (solid line, band colour)
  - **Live curve** - static shape modulated by current dynamic gain
    (brighter/thicker or animated version of the same line)
- Gain reduction legibility comes from the *distance* between static and
  live curve, plus a translucent fill between them. This is exactly what
  makes Pro-Q 3's dynamic bands readable and it generalises to compression.
- The TOTAL response of all bands + untouched spectrum is a separate
  white/neutral curve on top (thin), like Pro-Q's composite curve.

### 3.4 Band blobs
- One draggable node per band at its centre frequency.
- Blob shows band index number; colour = band colour (auto-assigned from
  palette, user-changeable).
- Horizontal handles/lines indicate band width (Pro-MB style vertical edge
  lines when width matters, i.e. for dynamics bands).
- Hover reveals quick actions: bypass, solo, mute, delete, shape menu.
- Selected blob is emphasised; shift-click multi-select; drag-box select.

### 3.5 States of a band (visual encoding)

| State | Encoding |
|---|---|
| Static EQ only | curve + blob, no edge lines |
| Dynamic EQ | curve + animated live-curve separation, subtle pulsing of blob ring |
| Full dynamics | band region shading between edge lines, GR fill, edge lines draggable |
| Saturation on | small flame/dot glyph on blob (no extra curve) |
| Bypassed | 40% opacity everything |
| Muted | greyed, no curve contribution |
| Soloed | others dimmed to 25% |
| Mid/Side only | M/S/L/R letter tag on blob |

## 4. Interaction model (gesture map)

| Gesture | Action |
|---|---|
| Double-click empty display | create band (static bell) at that freq |
| Double-click + drag vertically | create and set gain in one motion |
| Drag blob horizontally/vertically | freq / gain |
| Shift+drag | fine adjust (1/10 speed) |
| Mouse wheel on blob | Q/bandwidth |
| Alt+wheel on blob | dynamic range (makes band dynamic, Pro-Q style) |
| Ctrl+wheel on blob | slope (for cuts/dynamics edges) |
| Drag band edge line | move crossover edge; edges snap when adjacent |
| Right-click blob | context menu: shape, mode (static/dynEQ/full), routing, colour, delete |
| Hover + key 'S' / 'M' / 'B' | solo / mute / bypass without clicking |
| Drag on empty display | rubber-band multi-select |
| Click frequency readout | type exact values |

Non-negotiable: every action achievable on the display must also be reachable
numerically in the band strip, for accessibility and precision.

## 5. Band strip (contextual panel)

Appears only when band(s) selected. Sections left to right:

1. **Shape/static**: shape selector, freq, gain, Q, slope, stereo placement
2. **Dynamics mode switch**: Off / DynEQ / Full - the key per-band decision
   - DynEQ exposes: range ring, threshold, direction auto
   - Full exposes: threshold, ratio, knee, attack, release(+auto), range,
     direction, detector (peak/rms), lookahead
3. **Saturation**: on/off, model, drive, mix
4. **Band output gain**

Multi-select adjusts all selected relatively (drag) or absolutely (type).

## 6. Bottom bar (always visible)

Processing mode (Min Phase / Linear Phase / Dyn Phase when available) with
resolution submenu for LP, oversampling readout, input gain, output gain,
dry/wet, L/R-M/S, analyser pre/post, latency in samples+ms, CPU meter
(small, honest, per-instance).

## 7. Final direction (decided after mockup review)

Mockups iterated A-F in mockups/. Outcome:

- Concepts A (line EQ), B (territory), C (strata) explored the space.
- D and E proved the full control strip (threshold/ratio/attack/release/knee
  + GR meter + saturation + routing + band out) works in both visual languages,
  and that it barely fits 1100px: **the strip is adaptive** - it only shows
  sections the selected band actually uses.
- B's full-height territory shading is rejected as a default (too heavy).
- **Concept F is the chosen direction**: one display, two band types.

### 7.1 The two band types

The display hosts two kinds of bands simultaneously:

1. **Region bands** - wide frequency ranges (plateau shape, draggable dashed
   crossover edges), primarily dynamics carriers. Rendered as strata layers:
   translucent depth fills, static surface line, white live line showing
   instantaneous dynamic gain, compression shadow fill between them.
   Region bands can be free-floating (spectrum outside them untouched) or
   snapped contiguous into a traditional crossover network.
2. **Point EQ bands** - narrow parametric shapes (bell/shelf/cut/notch/tilt).
   Rendered as clean thin lines (Pro-Q lineage) with faint fill. Dynamic
   point bands (dynEQ) show the thicker live line + GR fill + pulsing ring.

Both types share the same engine band model - the difference is shape and
rendering. Any band can carry static gain, dynamics (DynEQ or Full) and
saturation. Both types compose into the single white composite curve.

### 7.2 Rendering density fallback

Strata rendering is the default. When active band count exceeds ~10, region
bands automatically simplify toward thin-line rendering (no depth-fill
passes) to preserve legibility - the same skip-work philosophy as the DSP.

### 7.3 State encoding on blobs (both types)

- number = band index, colour = band colour
- orange dot = saturation engaged
- MID/SIDE/L/R tag = routing
- dashed edges = draggable crossover points (region bands)
- white live line + shadow = dynamics active right now
- ring pulse = dynEQ band

## 8. Control strip (final)

Adaptive per selected band, left to right:
1. Identity block: band n, type, frequency range or centre
2. Dynamics section (if dynamics on): threshold, ratio, attack, release,
   knee, GR meter + numeric readout. DynEQ mode collapses this to
   range + threshold.
3. Static section: gain (+ freq/Q for point bands)
4. Saturation section (if on): model pills, drive
5. Routing: Stereo/Mid/Side (+L/R)
6. Band out gain

Strip height fixed at 120px; window default widened to ~1180px to fit the
full strip without density hacks.
