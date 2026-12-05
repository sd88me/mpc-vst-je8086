# JE-8086 validation

The recorded runs cover local package validation, native engine tests, an isolated ARM64 host on the MPC, and the MPC application. Each report identifies the tested artifact and environment. The hardware results apply to the packages identified in the reports.

| Area | Record |
| --- | --- |
| SDK and Gearmulator migration, audio and Q-Links | [Gearmulator 2.2.28 migration and validation](../gearmulator-2.2.28.md) |
| CPU and memory | [Baseline CPU](../cpu-benchmark.md), [baseline memory](../memory-benchmark.md), [shared ESP JIT and ARM64 follow-up](2026-12-04-ram-cpu-optimization.md) |
| Preset and project compatibility | [Preset, MIDI and legacy state](2026-12-04-preset-compatibility.md), [combined candidate and 1.0.0 state](2026-12-05-release-follow-up.md#combined-changes) |
| Pad Favourites and physical controls | [Pad setup and compatibility](2026-12-04-pad-favourites.md), [combined candidate and captures](2026-12-05-release-follow-up.md#combined-changes) |
| Skin rendering | [Radio button artwork](2026-12-02-radio-buttons.md), [shared and compact profiles](2026-12-05-shared-skin-render.md) |
| SDK package and OpenMPC upgrade | [Release archive and upgrade results](2026-12-05-release-follow-up.md) |
| Cold ARM64 rebuild and complete ESP parity test | [ARM64 and ESP retest](2026-12-05-arm64-esp-retest.md) |

## Checks on the upstream branch

- Windows x64 Release passed all six selected CTest cases covering H8 and ESP memory, the H8 CPU and peripherals, and the JIT worker.
- The three archived ARM64 QA packages passed strict SDK 1.1 validation against the combined candidate's parameter dump with zero errors and warnings. Regenerating `reference`, `shared` and `compact` from this branch reproduced the QA skin definitions and PNG pixels. The SDK parameter generator reproduced the checked-in header with 307 slots.

## Reproduce the Arrange bounce and export checks

1. On a standalone MPC Gen 2, record the firmware and the SHA-256 of the SDK ZIP under test. Use your own JP-8000 ROM and start a blank project at 120 BPM in 4/4.
2. Load JE-8086, press INIT and create four bars on the instrument track. Enter three sustained C4 notes at bars 1, 2 and 3 with equal velocity and leave bar 4 empty. Set the amp sustain high and use the same note length for all three notes. Automate Cutoff from open to nearly closed during the second note and reopen it before the third. Play the sequence once and confirm that the filter change is audible.
3. Use Arrange Bounce to Audio Track. Check that the clip starts at bar 1, plays independently with the instrument muted and retains stereo signal and the filter change. Compare the three note onsets with the sequence and confirm there is no unexpected silence or static. Save and reopen the project, then replay the bounced track with the instrument still muted.
4. With only the instrument track audible, run Audio Mixdown over the same four bars. Check timing, stereo playback and the automated change as above. At 44.1 kHz, the four-bar range at 120 BPM is eight seconds, or 352,800 stereo frames. The peak and attenuation depend on the settings chosen for this recreation. Record the observed values and the exported file format for comparison.

The original One Gen 2 bounce measurements and screenshots are in the [combined candidate report](2026-12-05-release-follow-up.md#combined-changes). The Live III bounce and export report remains open. [GitHub issue #1](https://github.com/sd88me/mpc-vst-je8086/issues/1)
