#!/usr/bin/env bash
set -euo pipefail

root_dir=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
build_dir=${BUILD_DIR:-build}
output_dir=${OUTPUT_DIR:-artifacts}
cmake_lists="$root_dir/CMakeLists.txt"
plugin_path="$root_dir/$build_dir/Strata_artefacts/Release/VST3/Strata.vst3"

version=$(sed -nE 's/^project\(Strata VERSION ([0-9]+\.[0-9]+\.[0-9]+).*/\1/p' "$cmake_lists" | head -n 1)
if [[ -z "$version" ]]; then
    echo "Could not read Strata version from CMakeLists.txt" >&2
    exit 1
fi

if [[ ! -d "$plugin_path" ]]; then
    echo "macOS VST3 artefact not found: $plugin_path" >&2
    exit 1
fi

artifact_root="$root_dir/$output_dir"
package_name="Strata-$version-macOS-VST3"
zip_path="$artifact_root/$package_name.zip"
checksum_path="$zip_path.sha256"

mkdir -p "$artifact_root"
if [[ -e "$zip_path" || -e "$checksum_path" ]]; then
    echo "Package output already exists. Move it or choose a new version before packaging: $zip_path" >&2
    exit 1
fi

stage_root=$(mktemp -d "$artifact_root/.stage-macos.XXXXXX")
payload_dir="$stage_root/$package_name"
cleanup() {
    rm -rf "$stage_root"
}
trap cleanup EXIT

mkdir -p "$payload_dir"
ditto "$plugin_path" "$payload_dir/Strata.vst3"
cat > "$payload_dir/INSTALL.txt" <<EOF
Strata $version macOS VST3

Installation
1. Copy Strata.vst3 to ~/Library/Audio/Plug-Ins/VST3/
   or to your host's configured VST3 scan folder.
2. Rescan plug-ins in your host.
3. Report the host name, host version, macOS version, sample rate and
   buffer size with any problem.

This is a prototype build. External sidechain routing is host dependent.
EOF

ditto -c -k --sequesterRsrc --keepParent "$payload_dir" "$zip_path"
shasum -a 256 "$zip_path" > "$checksum_path"
cat "$checksum_path"
