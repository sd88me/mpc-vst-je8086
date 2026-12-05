# Pad Favourites

## Operation

In the MPC plugin track, stop the transport. In Pad Perform, select Chromatic and set the lowest row so pad 1 shows C0 and pad 2 shows C#0. Select bank A or use the octave controls to reach those notes. On the plugin's BANKS page, select a range under PAD FAVOURITES. The sixteen pads select the sixteen favourite slots in that range. Empty slots leave the current sound in place. Select OFF to play those notes again. The control opens on OFF when a project is loaded. It shares the same slots as the track's PRESET selector.

The control appends a non-automatable parameter. The VST identity, previous parameter indices, favourite files and existing project state reader retain their formats.

## Verification

- **PAR-02 · Pass, isolated MIDI routing test on Windows.** All 64 slots, channel handling, note-on and note-off pairs, empty request state, normal notes, and playback bypass were checked for this implementation.
- **BLD-01 · Pass, ARM64 QA artifact.** The SDK validator accepted the packaged binary and skin. Hardware evidence is tracked in the shared MPC One Gen 2 queue.
- **CNT-02, PAR-02 and UI-02 · Pass with the reference skin, MPC One Gen 2 firmware 3.10.1.12, queue ticket 16.** PRESET still recalls the legacy Wall Bob favourites. Physical pads 1 and 2 selected the corresponding slots. The cutoff read 27 after pad 1 and 63 on the Lower panel after pad 2.
- **STA-03 · Pass for the legacy project fixture.** The copy of `A JE Gearmulator Test.xpj` reopened on Spit'n Slide Bs with cutoff 0, gain 100 and PAD FAVOURITES on OFF.
- **Cropped skin · Failed on the MPC, queue ticket 12.** The same ARM64 module loaded but the editor stayed blank. The SDK build now defaults to the reference skin used for ticket 16. `JE_SKIN_PROFILE` selects a profile for an explicit test.
- **STA-04 · Outside this run.** The original installation and project hashes were verified after the temporary test. Saving a new project and checking playback, automation and Q-Links were outside this run.
