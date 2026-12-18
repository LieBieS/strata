# State compatibility

Plug-in state and parameter IDs are compatibility surfaces. Do not reuse an existing parameter ID for a different meaning, remove or reorder parameters casually, or change the interpretation of an existing value without a migration.

## Current schema

- Plug-in state uses the APVTS `PARAMETERS` ValueTree.
- Root property `stateVersion` is `1` for newly saved state.
- State without `stateVersion` is treated as version `0` and migrated to version `1`.
- Unknown properties and parameter nodes are preserved when the state tree is accepted.
- A state version newer than the plug-in supports is ignored safely.
- Preset containers have their own format version in `PresetManager`.

## Adding a parameter

1. Add a new stable parameter ID. Never reuse an ID.
2. Choose a default that preserves the sound of an older session.
3. Append the parameter where practical and avoid changing existing host ordering.
4. Add a state compatibility test covering the absent-parameter default.
5. Add a migration step only when the state structure or old parameter meaning requires it.
6. Update the parameter compatibility record below.
7. Validate the change in representative hosts before release.

## Compatibility record

| Release | State version | Change |
|---|---:|---|
| 0.1.0 | 0 | Initial prototype state without an explicit schema version |
| Current development | 1 | Add explicit state version; accept unversioned state as version 0 |
| Current development | 1 | Keep `analyserPost` as a UI emphasis preference while pre and post analysers run simultaneously |

The automated `state-compat` test covers current roundtrip, absent newer parameters, preserved extension fields and safe rejection of a future state version. It does not replace loading real sessions in target DAWs.

## Analyser parameter note

`analyserPost` remains in the parameter layout so older sessions, automation lanes and presets keep their stored values. It no longer selects a single analyser feed. Input and processed-output analysers are always captured. The stored value now controls only which trace is visually emphasised: post over pre when true, pre over post when false. This is a presentation preference and does not change audio processing.
