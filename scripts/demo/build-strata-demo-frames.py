from pathlib import Path
import platform
import shlex
import subprocess
import sys

script_dir = Path(__file__).resolve().parent
root = script_dir.parents[1]
build = root / 'build'
out_dir = build / 'demo'
out_dir.mkdir(parents=True, exist_ok=True)
object_file = out_dir / 'strata-demo-frames.o'
binary_file = out_dir / 'strata-demo-frames'
source_file = script_dir / 'strata-demo-frames.cpp'

defs = '-DJUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1 -DJUCE_IN_APP_PURCHASES=0 -DJUCE_MODULE_AVAILABLE_juce_audio_basics=1 -DJUCE_MODULE_AVAILABLE_juce_audio_devices=1 -DJUCE_MODULE_AVAILABLE_juce_audio_formats=1 -DJUCE_MODULE_AVAILABLE_juce_audio_processors=1 -DJUCE_MODULE_AVAILABLE_juce_audio_processors_headless=1 -DJUCE_MODULE_AVAILABLE_juce_audio_utils=1 -DJUCE_MODULE_AVAILABLE_juce_core=1 -DJUCE_MODULE_AVAILABLE_juce_data_structures=1 -DJUCE_MODULE_AVAILABLE_juce_dsp=1 -DJUCE_MODULE_AVAILABLE_juce_events=1 -DJUCE_MODULE_AVAILABLE_juce_graphics=1 -DJUCE_MODULE_AVAILABLE_juce_gui_basics=1 -DJUCE_MODULE_AVAILABLE_juce_gui_extra=1 -DJUCE_STANDALONE_APPLICATION=1 -DNDEBUG=1 -D_NDEBUG=1'
incs = [
    build / 'strata-render_artefacts/JuceLibraryCode',
    root / 'source',
    build / '_deps/juce-src/modules',
    build / '_deps/juce-src/modules/juce_audio_processors_headless/format_types/VST3_SDK',
    build / '_deps/juce-src/modules/juce_audio_processors_headless/format_types/LV2_SDK',
    build / '_deps/juce-src/modules/juce_audio_processors_headless/format_types/LV2_SDK/lv2',
    build / '_deps/juce-src/modules/juce_audio_processors_headless/format_types/LV2_SDK/serd',
    build / '_deps/juce-src/modules/juce_audio_processors_headless/format_types/LV2_SDK/sord',
    build / '_deps/juce-src/modules/juce_audio_processors_headless/format_types/LV2_SDK/sord/src',
    build / '_deps/juce-src/modules/juce_audio_processors_headless/format_types/LV2_SDK/sratom',
    build / '_deps/juce-src/modules/juce_audio_processors_headless/format_types/LV2_SDK/lilv',
    build / '_deps/juce-src/modules/juce_audio_processors_headless/format_types/LV2_SDK/lilv/src',
]

machine = platform.machine()
arch_flags = ['-arch', machine] if sys.platform == 'darwin' and machine in {'arm64', 'x86_64'} else []
compile_cmd = ['/usr/bin/c++', '-O2', '-DNDEBUG', '-std=c++20'] + arch_flags
if sys.platform == 'darwin':
    compile_cmd += ['-mmacosx-version-min=12.0']
compile_cmd += shlex.split(defs) + [f'-I{x}' for x in incs] + [
    '-c', str(source_file), '-o', str(object_file)
]

print('compiling')
r = subprocess.run(compile_cmd, capture_output=True, text=True)
if r.returncode:
    print(r.stdout)
    print(r.stderr)
    sys.exit(r.returncode)

link_path = build / 'CMakeFiles/strata-render.dir/link.txt'
if not link_path.exists():
    print(f'missing {link_path}; build the repository first', file=sys.stderr)
    sys.exit(1)

link_text = link_path.read_text().strip()
parts = shlex.split(link_text)
parts = [str(object_file) if p == 'CMakeFiles/strata-render.dir/tests/ui/strata-render.cpp.o' else p for p in parts]
for i, p in enumerate(parts[:-1]):
    if p == '-o' and parts[i + 1] == 'tests/strata-render':
        parts[i + 1] = str(binary_file)

print('linking')
r = subprocess.run(parts, cwd=build, capture_output=True, text=True)
if r.returncode:
    print(r.stdout[-4000:])
    print(r.stderr[-4000:])
    sys.exit(r.returncode)

print(binary_file)
