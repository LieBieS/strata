#!/usr/bin/env bash
set -euo pipefail

root_dir=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$root_dir"

cmake --build build --config Release --target strata-tests strata-dsp-measurements -j 10
./build/tests/strata-tests
./build/tests/strata-dsp-measurements --output-dir="$root_dir/build/measurements"
bash scripts/audit-audio-thread.sh
