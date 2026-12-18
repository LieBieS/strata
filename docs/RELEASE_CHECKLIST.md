# Release checklist

This checklist distinguishes reproducible build evidence from manual release approval. The CI packages are unsigned development artefacts unless signing credentials and signing steps are deliberately configured.

## Before a release

1. Update the CMake project version.
2. Review `docs/STATE_COMPATIBILITY.md` and add migration tests for any state changes.
3. Run the full validation script on macOS.
4. Run `pluginval` at strictness 10 and the Steinberg VST3 validator.
5. Confirm macOS and Windows CI builds, tests, measurements and packaging pass.
6. Review the host matrix and document unsupported host behaviour.
7. Complete listening-led tuning for changed defaults and presets.
8. Build the distributable packages on their native platforms.
9. Verify SHA256 checksums after downloading the artifacts.
10. Install each package on a clean machine or VM and scan it in a reference host.
11. Publish release notes with tested hosts, limitations and installation instructions.

## macOS signing and notarisation

For public distribution, sign the VST3 bundle and any app or installer with the configured Developer ID identity. Submit the outermost distributed container using `notarytool`, staple where supported, then run Gatekeeper assessment against the final package. Store credentials in CI secrets and never in the repository.

The current macOS workflow does not sign or notarise. It produces an unsigned zip and checksum for validation only.

## Windows signing

For public distribution, sign each executable artefact with the release certificate and timestamp the signature. Verify the signature after packaging. A valid signature does not guarantee immediate SmartScreen reputation.

The current Windows workflow does not sign. It produces a zip and checksum for validation only.

## Required release evidence

- macOS and Windows package names and SHA256 checksums
- CI run links and test output
- pluginval and Steinberg validator results
- exact host, OS, sample rate and buffer settings from `docs/HOST_MATRIX.md`
- known limitations and any untested hosts
- state migration outcome
- signing and notarisation status
- listening notes for changed sonic defaults
