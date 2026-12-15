#!/usr/bin/env bash
set -eu

root_dir=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
plugin_path="$root_dir/build/Strata_artefacts/Release/VST3/Strata.vst3"
log_dir="$root_dir/build/pluginval"
log_file="$log_dir/strata-pluginval.log"

if [ -n "${PLUGINVAL_BIN:-}" ]; then
    pluginval_bin=$PLUGINVAL_BIN
elif command -v pluginval >/dev/null 2>&1; then
    pluginval_bin=$(command -v pluginval)
elif [ -x /Applications/pluginval.app/Contents/MacOS/pluginval ]; then
    pluginval_bin=/Applications/pluginval.app/Contents/MacOS/pluginval
else
    echo "pluginval not found; install it or set PLUGINVAL_BIN" >&2
    exit 1
fi

if [ ! -d "$plugin_path" ]; then
    echo "VST3 artefact not found: $plugin_path" >&2
    echo "build first with: cmake --build build -j" >&2
    exit 1
fi

mkdir -p "$log_dir"

set +e
"$pluginval_bin" \
    --strictness-level 10 \
    --validate-in-process \
    --output-dir "$log_dir" \
    --output-filename strata-pluginval \
    "$plugin_path" 2>&1 | tee "$log_file"
status=${PIPESTATUS[0]}
set -e

if [ "$status" -ne 0 ]; then
    exit "$status"
fi

if grep -Eq 'FAILED|[1-9][0-9]* failure' "$log_file"; then
    echo "pluginval reported failures; see $log_file" >&2
    exit 1
fi
