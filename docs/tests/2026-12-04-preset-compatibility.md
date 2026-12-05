# JE-8086 preset compatibility

## Test setup

On December 4, 2026, an isolated ARM64 VST2 harness ran on an MPC One Gen 2 with firmware 3.10.1.12 and the installed JP-8000 ROM. It ran a copy of the previously installed module to save two distinct favourites and a project chunk with cutoff 98. It then opened those files with the candidate built from local worktree changes based on \`ab41b77\`. The harness used 44.1 kHz audio and 128-frame blocks.

| Module | VST version code | Parameters | SHA-256 |
| --- | ---: | ---: | --- |
| Installed reference | 1100 | 306 | \`a445e43911daa08b46dbf62e5f494e6aebd37483ac736884aad26cbed3b382bb\` |
| ARM64 candidate | 1100 | 306 | \`ef8079857f4edd6c52acefa4b8487ce10de482ae74324ec6489b2ba7b975486e\` |

## Project state

- **BLD-01 · Pass for the upgrade contract.** The VST UID \`4a453836\` matched and the previous parameter key order in \`params.lock\` was preserved. The candidate module and repository host-test executable linked for ARM64.
- **STA-01 and STA-03 · Pass for the tested reference.** The candidate restored the bank, preset and cutoff edit from the previous module's chunk. A MIDI note produced audio after recall.
- **STA-02 · Pass for early restoration.** The harness applied the chunk before audio started and issued the host PRESET selection. The project edit was present after the engine settled, before the first played note. Paused save and malformed input were outside this run.

## Favourites

- **CNT-02 and PAR-02 · Pass.** Both existing slot numbers, names and saved sounds were retained. RELOAD restored the active favourite after a cutoff edit. Deleting the earlier slot preserved the later number and sound. Renaming that sound updated the same slot. A fresh instance loaded the retained slot and the vacancy.
- The reader accepts both the contiguous version 1 store and the sparse version 2 store. The candidate writes version 2 on its next successful favourite edit. Older builds expect version 1.
- The second existing performance preserved distinct Upper and Lower cutoffs of 27 and 63. The test read each part separately. Project readback settled to cutoff 98 after the engine booted.

## MIDI selection

- **PAR-02 · Pass.** Bank Select left the displayed bank and preset in place until Program Change. The valid subsequent Program Change selected the requested sound. An out-of-range Program Change left the bank and preset in place.

## MPC application

The MPC One Gen 2 application on firmware 3.10.1.12 loaded the candidate SHA-256 listed above from a temporary mount using the installed skin and a copy of the previous-format favourite store. The test used a copy of `A JE Gearmulator Test.xpj` and its project data with the plugin track preselected. The original project and installed binary passed their SHA-256 checks after the test.

- **STA-03 and STA-04 · Pass for the observed parameters and reference project.** 001 Spit'n Slide Bs, cutoff 0, and gain 100 matched the stored state.
- **CNT-02 and PAR-02 · Pass for the tested favourite in the MPC PRESET selector.** Selecting `1 Wall Bob` recalled cutoff 27. Saving and reopening `1 Wall Bob.xpl` through the MPC editor also recalled cutoff 27. The Sounds view showed the file under JE-8086 / USER, and the Favorites grid still refused to store it.
- **UI-02 · Native Favorites assignment failed.** A long press on an empty slot in the touchscreen Sounds / Favorites grid returned `No plugin selected - cannot save favorite`. Physical pad recall remained unverified because the slot could not be populated. This run checked the installed skin and sampled parameter values on the selected track. It did not include listening tests or a full pass over the project's other tracks.
- **REL-01 · Not run.** The candidate binaries were mounted for this test and the previously installed versions were restored.
