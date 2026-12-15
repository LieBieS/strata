#!/usr/bin/env bash
set -euo pipefail

root_dir=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
processor_source="$root_dir/source/PluginProcessor.cpp"
band_model_source="$root_dir/source/engine/BandModel.cpp"
pattern='\b(new|malloc|calloc|realloc|free|Mutex|lock|printf|cout|File|Logger)\b'

process_block=$(awk '/void StrataAudioProcessor::processBlock/,/^}/' "$processor_source")

if printf '%s\n' "$process_block" | grep -E "$pattern"; then
    echo "forbidden operation found in processBlock" >&2
    exit 1
fi

if grep -E '\b(new|malloc|calloc|realloc|free|Mutex|printf|cout|File|Logger)\b' "$band_model_source"; then
    echo "forbidden operation found in band model" >&2
    exit 1
fi

echo "audio-thread audit clean"
