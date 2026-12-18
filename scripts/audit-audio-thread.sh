#!/usr/bin/env bash
set -euo pipefail

root_dir=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
processor_source="$root_dir/source/PluginProcessor.cpp"
engine_source="$root_dir/source/engine/AudioEngine.cpp"
engine_header="$root_dir/source/engine/AudioEngine.h"
band_model_source="$root_dir/source/engine/BandModel.cpp"
pattern='\b(new|malloc|calloc|realloc|free|Mutex|lock|printf|cout|File|Logger)\b'

strip_line_comments() {
    # Explanatory comments cannot affect realtime safety, so strip them
    # before scanning. Otherwise a comment mentioning "lock free fifo"
    # or "no allocation" trips the forbidden token patterns.
    sed 's://.*::'
}

process_block=$(awk '/void StrataAudioProcessor::processBlock/,/^}/' "$processor_source")

if printf '%s\n' "$process_block" | strip_line_comments | grep -E "$pattern"; then
    echo "forbidden operation found in processBlock" >&2
    exit 1
fi

for audio_path in \
    "$engine_source" \
    "$engine_header" \
    "$band_model_source" \
    "$root_dir/source/dsp/StaticEQBand.h" \
    "$root_dir/source/dsp/filters/TPTFilter.h" \
    "$root_dir/source/dsp/analysis/SpectrumAnalyser.h" \
    "$root_dir/source/dsp/dynamics/PointDynamicsBand.h" \
    "$root_dir/source/dsp/dynamics/RegionDynamicsBand.h" \
    "$root_dir/source/dsp/dynamics/EnvelopeDetector.h" \
    "$root_dir/source/dsp/dynamics/GainComputer.h"
do
    if strip_line_comments < "$audio_path" | grep -E '\b(new|malloc|calloc|realloc|free|Mutex|printf|cout|File|Logger)\b'; then
        echo "forbidden operation found in audio path: $audio_path" >&2
        exit 1
    fi
done

echo "audio-thread audit clean"
