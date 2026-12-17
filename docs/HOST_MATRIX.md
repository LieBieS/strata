# Host validation matrix

This matrix is the manual host-validation record for Strata. Automated tests prove the engine in a controlled harness. They do not prove host scanning, routing, delay compensation, session restore or sidechain negotiation.

Do not mark a host as supported because the plug-in loads once. A host is supported only when the core script and the relevant sidechain script pass on the same host version.

## Evidence conventions

For every host record:

- host name and exact version
- operating system and architecture
- plug-in format and architecture
- sample rate
- buffer size
- test date
- tester
- pass, fail or not tested for each row
- notes and linked issue for every failure

Use a click or short transient loop for latency tests. Use a steady kick-like source for sidechain tests. Use the same test session structure across hosts where possible.

## Core host script

1. Scan or rescan plug-ins.
2. Insert Strata on a stereo track.
3. Open and close the editor.
4. Create one point band.
5. Create one region band.
6. Enable full dynamics on the region.
7. Enable saturation on the region.
8. Switch between Minimum Phase and Linear Phase.
9. Switch between L/R and M/S.
10. Test bypass and gain-matched bypass.
11. Confirm the reported plug-in latency or host delay compensation behaviour.
12. Automate frequency, gain, threshold, drive and bypass.
13. Save the session.
14. Close the host completely.
15. Reopen the session.
16. Confirm parameter state, band state, routing and sidechain state.
17. Render offline where supported.
18. Compare the offline render with realtime playback for unexpected clicks, silence or misalignment.
19. Remove the sidechain source and confirm the detector does not keep acting on stale input.
20. Reopen the editor and confirm the spectrum, control strip and meter state still repaint.

## Matrix

| Host | Version | OS | Scan | Insert | Editor | Latency | Automation | Restore | Offline render | Sidechain | Status |
|---|---|---|---|---|---|---|---|---|---|---|---|
| Reaper | untested | Windows | NT | NT | NT | NT | NT | NT | NT | NT | Not tested |
| Reaper | untested | macOS | NT | NT | NT | NT | NT | NT | NT | NT | Not tested |
| Cubase Pro | untested | Windows | NT | NT | NT | NT | NT | NT | NT | NT | Not tested |
| Cubase Pro | untested | macOS | NT | NT | NT | NT | NT | NT | NT | NT | Not tested |
| FL Studio | untested | Windows | NT | NT | NT | NT | NT | NT | NT | NT | Not tested |
| FL Studio | untested | macOS | NT | NT | NT | NT | NT | NT | NT | NT | Not tested |
| Ableton Live | untested | Windows | NT | NT | NT | NT | NT | NT | NT | NT | Not tested |
| Ableton Live | untested | macOS | NT | NT | NT | NT | NT | NT | NT | NT | Not tested |
| Studio One | untested | Windows | NT | NT | NT | NT | NT | NT | NT | NT | Not tested |
| Studio One | untested | macOS | NT | NT | NT | NT | NT | NT | NT | NT | Not tested |

`NT` means not tested. Do not replace it with a pass without evidence.

## Reaper sidechain procedure

Reaper routes sidechain audio through track channels rather than dedicated sidechain-only mixer objects. For VST3 plug-ins, the bus channel count request can be important.

1. Insert Strata on the destination track.
2. Set the destination track channel count to at least 4.
3. Send the source track to destination channels 3/4.
4. Open Strata's pin connector or input/output routing window.
5. Map input channels 3/4 to the plug-in sidechain input.
6. If Strata switches into a wider main layout, use Reaper's VST3 bus channel count request so the main bus remains stereo.
7. Enable external sidechain in the band dynamics controls.
8. Confirm compression follows the source track.
9. Remove the send and confirm compression releases.
10. Reload the session and confirm routing survives.

Reference: REAPER User Guide, VST3 compatibility and pin connector sections: https://dlx.reaper.fm/userguide/ReaperUserGuide767.pdf

## Cubase sidechain procedure

1. Insert Strata on the destination track.
2. Open the plug-in control panel.
3. Activate sidechaining.
4. Open sidechain routing.
5. Add the source track as a sidechain source.
6. Choose pre-fader or post-fader deliberately and record the choice.
7. Confirm compression follows the source.
8. Remove the source and confirm compression releases.
9. Move the plug-in within the same channel and confirm routing.
10. Copy it to another channel and document that Cubase may not preserve sidechain routing.
11. Reload the session and confirm routing that is expected to survive.

References:

- https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/audio_effects/audio_effects_sidechain_input_c.html
- https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/audio_effects/audio_effects_side_chain_input_setup_r.html

## FL Studio sidechain procedure

FL Studio uses mixer sidechain sends plus wrapper input mapping. The input numbering offset is a common failure mode because the plug-in main stereo pair is inputs 1/2 and the first stereo sidechain pair is normally plug-in inputs 3/4.

1. Insert the VST3 version of Strata on the destination mixer track.
2. Select the source mixer track.
3. Right-click the destination track routing control and choose sidechain to this track.
4. Note the sidechain input number assigned by the mixer.
5. Open the plug-in wrapper processing page.
6. Open the input or VFX pin mapping.
7. Map the mixer sidechain input to Strata's secondary input pair, normally plug-in inputs 3/4.
8. Do not map it over the main input pair.
9. Confirm compression follows the source.
10. Save, close and reload the project.
11. Reopen the wrapper and confirm the mapping survived.
12. Remove the send and confirm compression releases.

References:

- Wrapper manual: https://ww2.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/wrapper.htm
- Mixer routing manual: https://ww2.image-line.com/fl-studio-learning/fl-studio-online-manual/html/mixer.htm

## Ableton Live sidechain procedure

Live 10.1 and later expose sidechain routing for compatible third-party plug-ins. The plug-in's own external sidechain mode must also be enabled.

1. Insert Strata on the destination track.
2. Enable external sidechain in Strata's band dynamics controls.
3. Open Live's plug-in sidechain panel.
4. Select the source track in the external source chooser.
5. Select the tap point: pre-FX, post-FX or post-mixer.
6. Set sidechain mix to 100 percent for a pure external detector test.
7. Confirm compression follows the source.
8. Set mix to 0 percent and confirm the external contribution is bypassed.
9. Remove the source and confirm compression releases.
10. Save, close and reload the set.
11. Confirm the routing and Strata sidechain state.

References:

- https://www.ableton.com/en/live-manual/12/using-plug-ins/
- https://help.ableton.com/hc/en-us/articles/209775325-Sidechaining-a-third-party-plug-in

## Studio One sidechain procedure

1. Insert Strata on the destination channel.
2. Open the plug-in header sidechain menu.
3. Enable the sidechain input.
4. Select the source channel.
5. Prefer Send rather than Output for normal ducking tests so the source remains audible through its own path.
6. Confirm compression follows the source.
7. Remove the source and confirm compression releases.
8. Save, close and reload the song.
9. Confirm routing and detector state.

Studio One Artist versions may restrict third-party plug-in support. Record the exact edition as well as the version.

## Sidechain lifecycle script

Run this in every host that can expose a sidechain input:

1. Start with no sidechain connected.
2. Enable external sidechain in Strata.
3. Confirm the detector uses internal input or silence rather than stale audio.
4. Connect the source.
5. Confirm external detection.
6. Disconnect the source while playback continues.
7. Confirm compression releases according to the release control.
8. Reconnect a different source.
9. Confirm detection follows the new source, not the old one.
10. Change stereo to mono where the host permits it.
11. Change mono back to stereo.
12. Bypass and unbypass Strata.
13. Save and reload.
14. Repeat at 64, 512 and 1024 sample buffer sizes where practical.

Any stale-input behaviour is a release blocker.

## Latency and bypass script

1. Create a track with a short click loop.
2. Duplicate the track.
3. Insert Strata on one copy.
4. Keep the other copy dry.
5. Flip polarity on one copy only if the host routing makes that safe and clear.
6. Compare processed and dry alignment with host delay compensation enabled.
7. Repeat in Minimum Phase and Linear Phase.
8. Repeat with dynamics enabled.
9. Repeat with saturation enabled.
10. Automate bypass on and off across a click.
11. Listen and inspect for clicks, jumps or misalignment.
12. Save, close and reload.
13. Confirm delay compensation is unchanged.

Expected behaviour: the host should keep processed and dry material time-aligned when delay compensation is enabled. If a host restarts or drops audio after a latency change, record the exact parameter change that caused it.

## Automation inspection script

1. Open the host automation parameter list.
2. Count whether the list is usable without excessive scrolling.
3. Confirm names are intelligible.
4. Record automation for frequency, gain, threshold and drive.
5. Play it back.
6. Confirm no zipper artefacts beyond accepted smoothing behaviour.
7. Confirm bypass automation remains click-free.
8. Save and reload.
9. Confirm automation lanes still target the correct parameters.

Parameter grouping is a possible improvement, but it must pass the Steinberg validator before it is considered shippable.

## Release-blocking host defects

The following are release blockers if reproducible:

- host crash or scan failure
- session restore failure
- stale external sidechain input
- audible click on normal bypass
- incorrect latency compensation in Linear Phase mode
- automation lane targeting the wrong parameter after reload
- output silence after editor close and reopen
- offline render differing materially from realtime output without a documented host cause
