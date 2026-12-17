import math
from pathlib import Path
import struct
import sys
import wave

sample_rate = 48000
duration = 8.0
frames = int(sample_rate * duration)
channels = 6

# Deterministic procedural ambience. Channel order follows the common WAV 5.1
# order: FL, FR, C, LFE, SL, SR.
out = [[0.0] * frames for _ in range(channels)]

def envelope(t, attack=0.8, release=1.6):
    a = min(1.0, t / attack)
    r = min(1.0, max(0.0, (duration - t) / release))
    return min(a, r)

for n in range(frames):
    t = n / sample_rate
    env = envelope(t)

    # Slow stereo pad with small channel-dependent detuning.
    pad_freqs = (110.0, 165.0, 220.0, 330.0)
    for ch, detune, width in ((0, -0.08, 1.0), (1, 0.09, 1.0), (2, 0.0, 0.35), (4, -0.16, 0.42), (5, 0.17, 0.42)):
        value = 0.0
        for index, freq in enumerate(pad_freqs):
            harmonic_env = 0.75 + 0.25 * math.sin(2.0 * math.pi * (0.045 + index * 0.013) * t + ch)
            value += math.sin(2.0 * math.pi * (freq + detune) * t + ch * 0.31) * harmonic_env / (index + 2)
        out[ch][n] += value * 0.18 * env * width

    # Low pulse shared by front channels and reinforced on LFE.
    pulse_phase = (t % 2.0) / 2.0
    pulse_env = math.exp(-pulse_phase * 7.0)
    low = math.sin(2.0 * math.pi * 55.0 * t) * pulse_env
    out[0][n] += low * 0.24 * env
    out[1][n] += low * 0.24 * env
    out[2][n] += low * 0.10 * env
    out[3][n] += low * 0.38 * env

    # Gentle high-frequency air, decorrelated per channel without random state.
    for ch in range(channels):
        noise = math.sin((n + ch * 197) * 12.9898) * 43758.5453
        frac = noise - math.floor(noise)
        air = (frac - 0.5) * (0.018 if ch < 2 else 0.010)
        shimmer = math.sin(2.0 * math.pi * (7200.0 + ch * 90.0) * t) * 0.012
        out[ch][n] += (air + shimmer) * env

    # Sparse bell-like accents moving around the surround field.
    for strike_index, start in enumerate((2.0, 4.7, 7.4, 9.8)):
        local = t - start
        if 0.0 <= local < 1.4:
            strike_env = math.exp(-local * 5.2)
            freq = 660.0 * (1.0 + 0.25 * (strike_index % 3))
            bell = math.sin(2.0 * math.pi * freq * local) * strike_env * 0.11
            primary = (strike_index * 2) % channels
            secondary = (primary + 1) % channels
            out[primary][n] += bell
            out[secondary][n] += bell * 0.45

# Normalise all channels together to preserve the spatial balance.
peak = max(abs(x) for channel in out for x in channel)
gain = 0.82 / max(peak, 1e-9)

path = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[1] / "assets/demo/multichannel-ambience-8s.wav"
path.parent.mkdir(parents=True, exist_ok=True)
with wave.open(str(path), "wb") as wav:
    wav.setnchannels(channels)
    wav.setsampwidth(2)
    wav.setframerate(sample_rate)
    interleaved = bytearray()
    for n in range(frames):
        for ch in range(channels):
            value = max(-1.0, min(1.0, out[ch][n] * gain))
            interleaved += struct.pack("<h", int(value * 32767.0))
    wav.writeframes(interleaved)

print(path)
print(f"channels={channels} sample_rate={sample_rate} duration={duration:.1f}s peak={peak * gain:.3f}")
