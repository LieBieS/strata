# Strata DSP specification

This document is the measurement contract for Strata. Tests should prove the implementation against these semantics rather than merely repeating the implementation.

## Filters

Strata uses topology-preserving transform state variable filters. The bell response is constructed as:

```text
output = input + (A - 1) * band
A = 10^(gainDb / 20)
```

The state variable band output is scaled so that a bell reaches exactly `gainDb` at the centre frequency in the analytic response. The analytic oracle uses bilinear frequency prewarping through the tangent ratio:

```text
r(f) = tan(pi * f / sampleRate) / tan(pi * centreFrequency / sampleRate)
```

Low shelf, high shelf, notch and band-pass responses are combinations of the simultaneous low-pass, band-pass and high-pass state variable outputs. Low and high cuts use cascaded first-order and Butterworth-section second-order TPT sections. The slope parameter is expressed in dB per octave and rounded to an order in steps of 6 dB per octave.

The RBJ cookbook is a useful external sanity reference, but it is not the primary oracle for every shape because the production design is TPT rather than direct-form biquad based.

## Region extraction

Minimum Phase regions are extracted with cascaded low-edge and high-edge TPT cut filters. The untouched region is the input minus the sum of the extracted regions. Linear Phase regions are extracted using windowed-sinc band-pass kernels and partitioned convolution.

A correctly reconstructed processor output with neutral bands must equal the delayed input. The required delay is exactly the processor latency reported to the host.

## Dynamics

The static gain computer uses threshold, ratio, knee, range and direction. A ratio greater than or equal to one is compressive on the processed side of threshold. A ratio below one is expansive. Direction selects whether the processed side is above or below threshold.

The gain equation outside the knee is:

```text
gainDb = sign * (1 / ratio - 1) * distanceIntoProcessedSide
```

where `sign` selects the processed side and the result is clamped to the absolute range control. Inside the knee the quadratic interpolation is:

```text
gainDb = sign * (1 / ratio - 1) * (distance + knee / 2)^2 / (2 * knee)
```

DynEQ uses threshold exceedance to scale a signed dynamic-range target. The current implementation reaches full modulation over 24 dB of threshold exceedance and smooths the transition over a 6 dB smoothstep knee.

Attack and release are one-pole time constants. The measurement point is the time at which a step envelope crosses approximately 63 percent of its final movement for attack and approximately 37 percent of its initial value for release. Auto-release preserves these nominal controls but scales release between one quarter and four times the nominal release according to short-term versus long-term detector activity.

Peak detection uses absolute sample magnitude. RMS detection uses the square root of the smoothed squared input.

## Saturation

The saturation models are memoryless waveshapers inside cascaded half-band oversampling. The supported factors are 2x, 4x and 8x. Saturation latency is compensated by delaying unaffected or reference material by the maximum saturation latency so mixed paths remain aligned.

Aliasing performance is a measured design constraint. If oversampling does not meet the accepted alias budget, antiderivative antialiasing is a candidate rather than automatic implementation.

## Latency policy

Strata currently uses feature-dependent latency. Dynamics lookahead, saturation compensation, Linear Phase mode and Linear Phase resolution can change the reported latency. This is a deliberate prototype policy, not an unexamined implementation accident.

A latency change can cause a VST3 host to restart or recompute delay compensation. Consequently latency changes must be treated as host-visible events and regression-tested. A future product release may choose fixed latency per processing mode, but changing the current policy is a compatibility and performance decision rather than a refactor.

Required invariants:

- measured impulse latency must equal `getLatencySamples()`
- neutral processing must reconstruct exactly after that latency
- bypassed audio must use the same latency alignment as processed audio
- mixed saturation paths must remain aligned
- changing parameters must not produce stale convolution, detector or sidechain tails

## External sidechain

The main bus is stereo input to stereo output. The sidechain bus is an optional stereo input and may be disabled by the host.

Required invariants:

- external sidechain audio controls detection only and is never copied to the main output
- an absent or disabled sidechain behaves as silence
- disconnecting a sidechain must not reuse the last connected buffer as live input
- mono sidechain input is reproduced on both detector channels where the host supplies one channel
- lookahead alignment applies equally to internal and external detector sources

## Bypass

Bypass is a processor-controlled crossfade. When gain-matched bypass is enabled, the bypass gain compensation is measured from long-term input and output levels. The bypassed path must remain latency-aligned with the processed path.

## Automation accuracy

Parameters are applied once per audio block and smoothed inside the DSP where needed. Strata does not currently claim sample-accurate VST3 automation reconstruction. Regression tests must therefore stress block-boundary automation and rapid parameter movement, but they must not claim sample-accurate automation semantics that the engine does not implement.
