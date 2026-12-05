# JE-8086 1.1.0 release follow-up

## SDK release archive

The local release draft uses the existing SDK ZIP, SHA-256 `7f42827eb551eafcfe4cddd393642d99fdc3d05db6f0b3bfa70100cbb6c051fd`. Its source snapshot records base `ab41b776d8c48ecab129be8628ccf2e3a0657859`, the pinned SDK and OpenMPC tool revisions, the cropped skin default, and the Knob rounding correction. Both skin definitions matched regenerated output byte for byte. All PNGs matched pixel for pixel. The snapshot also includes the exact PNG files from the tested archive. The archived ARM64 engine was reused from the existing package.

The installed SDK ZIP passed the physical Cutoff Q-Link test on MPC One Gen 2. See the [original device record](../gearmulator-2.2.28.md#sdk-package-with-the-default-cropped-skin). The release draft contains the tested ZIP, the source snapshot, their SHA-256 files and the release notes.

## OpenMPC upgrade

The OpenMPC QA package pairs the 1.1.0 release module with the same cropped skin as the tested SDK ZIP. Its SHA-256 is `da04cf2000bf519d34ae526d4234aa12a50d039219654f1515c7067b0ff6ac29`. The catalog checker and strict SDK validation passed.

- **REL-02 · Pass, Windows Git Bash and MPC One Gen 2.** Both installers ran against copied settings and test content. The checks found one JE-8086 registration at version 1.1.0 and verified the module, skin, ROM, bank and favourite checksums. Ticket 84 also upgraded the files in the real `Synths` location with copied settings and verified the ROM and SRAM.
- **REL-01 · Fail, legacy `Synths` path on firmware 3.10.1.12.** The entry existed in the settings used by the application. The saved project reported JE-8086 unavailable, and a fresh plugin track listed the other sd88me instruments without JE-8086.
- **UI-02, AUD-01 · Pass, `VST2 Plugins` on firmware 3.10.1.12.** A temporary mount presented the OpenMPC installer output at that path. The app mapped the exact `je8086.so`, reopened the project, displayed the cropped editor, restored the sound and Cutoff 96, and played the isolated plugin track in stereo. Audio Mixdown exported an eight-second, stereo 24-bit / 44.1 kHz file with a −3.92 dBFS peak and 31.69 dB of attenuation during the automated filter closure.

The temporary installation and mounts were removed. The original settings, plugin and skin hashes matched, and the MPC application was active. Logs are under `build/openmpc-cropped-1.1.0-qa/`.

## Combined changes

The ARM64 candidate from the current source tree includes Pad Favourites, preset changes and shared ESP kernels. It uses the `reference` skin for ticket 83. ZIP SHA-256 `5d52bfc5735330fffc422c9fb83e45436ceb0b9ac83b6e8c13ded283ac93123c`, module SHA-256 `0144a62ca30ad4be88524f7aea8c0d45191658dd80e6aa8baaa83099198239d2`.

| Case | Environment | Observation |
| --- | --- | --- |
| BLD-01 | MPC One Gen 2, isolated ARM64 host | Pass. VST identity and all 306 prior parameter slots matched the release metadata. Slot 306 adds the five-position Pad Favourites control, default Off, without automation. |
| BLD-02, UI-01 | Local, SDK 1.1 strict validator | Pass. The `reference`, `shared` and `compact` packages each passed with zero errors and warnings against the dump of the combined binary. |
| AUD-03, AUD-04 | MPC One Gen 2, isolated ARM64 host | Pass for explicit offline at 44.1 kHz and accelerated at 48 kHz. Both produced finite audio with zero silent blocks and dropouts, then resumed paced live playback. |
| AUD-05, STA-04 | MPC One Gen 2, MPC application 3.10.1.12 | Pass. Arrange bounced the four-bar Cutoff automation fixture to a distinct audio track starting at bar 1. The stereo 24-bit / 44.1 kHz WAV contains 352,800 frames and peaks at −3.23 dBFS. The automated section attenuates the second sustained note by 31.8 dB between the measured windows. The saved project reopened with the instrument muted and the new stereo track metered signal. |
| STA-03 | MPC One Gen 2, isolated ARM64 host | Pass. The candidate restored the 7,700-byte chunk written by release 1.0.0, kept Cutoff at 0.417323, rendered audible stereo and exited normally. The 1.0.0 reference process reproduced its previously recorded shutdown crash after writing the chunk. |
| CNT-02, UI-02 | MPC One Gen 2, MPC application 3.10.1.12 | Pass for the reference skin, the naming keyboard and the observed PRESET selections. Two distinct favourites were saved and the first was recalled from the MPC PRESET selector. BANKS displayed the new Pad Favourites control, with Off selected after project reopen. |
| PAR-02 | MPC One Gen 2, isolated ARM64 host | Pass. MIDI notes for pads 1 and 2 recalled distinct legacy favourites, an empty slot kept the sound, and restore turned pad mode Off. Keeping slot indices across deletion, RELOAD, rename, and Bank Select / Program Change also passed. |
| PAR-02 | MPC One Gen 2, MPC application 3.10.1.12 | Pass, ticket 85. Pad 1 recalled Spit'n Slide Bs (Cutoff 59) and pad 2 recalled Velo Decay Bass (Cutoff 0) in Chromatic mode with Pad Favourites 1–16. Three clockwise detents on the physical Cutoff Q-Link moved Cutoff from 59 to 62 on the first favourite. The favourite, resonance (0), envelope depth (34) and key follow (28) stayed steady. |
| H8 and ESP memory, H8 peripherals, and JIT compiler worker | Windows x64 | Pass. Six CTest cases passed. The H8 and ESP memory programs also passed on the MPC's ARM64 host. |

The temporary mount was removed and all 448 original installation files matched their recorded hashes. Build and validation logs are under `build/combined-qa-20261205/`.

Ticket 85 used the same ZIP, module and reference skin as ticket 83. All 448 original files matched after the ticket 85 mount was removed, and the MPC application was active. [Pad 1](evidence/ticket85-pad1-after.png) · [Cutoff Q-Link](evidence/ticket85-cutoff-after.png) · [Pad 2](evidence/ticket85-pad2-after.png)

Ticket 83's mixer capture shows the muted instrument track and stereo signal on the reopened bounce track. [Bounce playback](evidence/reopened-playback.png)

## Live III bounce report

The [public report](https://github.com/sd88me/mpc-vst-je8086/issues/1) concerns static during bounce and export on MPC Live III with MPC OS 3.10.1. That model was unavailable. The remaining reproduction uses the final SDK ZIP and the four-bar Cutoff automation fixture. Run Arrange Bounce to Audio Track and Audio Mixdown from the isolated instrument track. Compare the three note onsets, sustained-note attenuation and stereo levels with the recorded One Gen 2 files. Reopen the bounced project and replay the soloed audio track with the instrument muted.
