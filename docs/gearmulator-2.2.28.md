# Gearmulator 2.2.28 on MPC One Gen 2

The candidate uses Gearmulator's updated JP-8000 board, H8/3002 core and native ESP JIT. The MPC adapter owns the live and offline audio queues, SDK identity, parameter slots and project state. The reference is the local MPC optimization snapshot at `abf0f58`. The tested candidate source is `fe09487`.

Both binaries were built with Zig Release for `aarch64-linux-gnu.2.36`, targeting Cortex-A55, and MPC Plugin SDK 1.1 at `c2a720c87dd68cec2d95fe0382099f9b279c3707`. Tests ran in an isolated VST host on an MPC One Gen 2 with 4 GB of RAM and kernel `6.18.44-imb-2026-08-10-rt6`. Both runs used copies of the same JP-8000 1.05 ROM and SRAM, the Chariots U preset, and 128-frame blocks. The sustained playback and memory runs used 44.1 kHz with the skin closed.

| Binary | SHA-256 |
| --- | --- |
| Reference | `15423bbceeea7fc8ea2b5446524043ea10fb6982df2e30f521f25be28b645bed` |
| Gearmulator 2.2.28 candidate | `c3781b8ba92afb92705bedf26d6d17a3227955292b9dfc05b32096630fe46ad2` |

| Measured condition | Reference | Candidate |
| --- | ---: | ---: |
| PSS with one live instance | 11.0 MiB | 16.8 MiB |
| PSS with four live instances | 39.4 MiB | 61.6 MiB |
| Average process CPU with four instances holding notes, percentage of one core | 191.0% | 155.9% |
| Latest onset with four instances, including the patch attack and audio queue | 1,932 frames | 1,811 frames |
| Audio dropouts across four instances in a 60-second run | 0 | 0 |

CPU and onset values come from two passes per binary. Each candidate pass restarted four instances after a pause and generated audio on all four without a dropout. The audio producer used zero CPU ticks during the paused windows. Separating the ESP compiler threads from the producer's CPU mask corrected the dropouts observed in earlier migration variants. The candidate still has a higher resident memory cost than the reference.

- The H8 and ESP memory tests passed on ARM64. The BoardThread tests passed on ARM64 with direct rendering and with nonzero lookahead. Native tests covered H8 CPU and peripheral behavior, the ESP JIT worker and native/interpreter parity.
- The candidate read a 7,700-byte state saved by the reference and restored the edited cutoff to the same value. ROM absence produced the expected error.
- The lifecycle run passed removal during playback, state restore and close during boot. After the last close the host returned to one thread, three descriptors, and zero plugin mappings. It retained 18.3 MiB of PSS at 60 seconds. A separate allocator run showed about 18.5 MiB free in glibc arenas after the four instances closed.
- The explicit offline render at 44.1 kHz and the accelerated callback sequence at 48 kHz produced uninterrupted audio in the harness, followed by live playback. Arrange bounce on a distinct track and playback after reopening the project with the instrument muted remain to be verified in the MPC application.
- SDK 1.1 strict package validation passed with zero errors and warnings. The two device-side SDK dumps had identical metadata for all 306 parameter slots.

Local test evidence is in `build/gearmulator-2.2.28/mpc-one-g2-full.log` for the reference and interim candidate, `mpc-one-g2-affinity.log` for the final candidate and `package-validation-strict.log` for the packaged binary.

## CPU and memory optimization on December 2, 2026

The reference is the Gearmulator 2.2.28 module from `fe09487`, SHA-256 `c3781b8ba92afb92705bedf26d6d17a3227955292b9dfc05b32096630fe46ad2`. The candidate resolves JP-8000 and JP-8080 GRAM routes at compile time. The H8 bus allocates per-line index tables only for 4 KiB regions with mixed mappings. After extracting presets, the adapter transfers the ROM buffer to the device constructor, saving one 512 KiB copy per running JP-8000 instance.

The ARM64 Release candidate targets Cortex-A55 using Zig, glibc 2.36 and MPC Plugin SDK 1.1. Its module SHA-256 is `e9a7801c9e72ebc07727d964a55e13528bbe2c9a9b760d6c0689a473acb64420`. Only the module differs between the packages.

| Local check | Reference | Candidate |
| --- | ---: | ---: |
| Private committed memory per H8 bus on Windows x64, median of three runs of 16 buses | 17,070.8 KiB | 16,617.2 KiB |
| Synthetic JP-8000 ASIC sequence on Windows x64, median of four runs | 1,020.2 ms | 993.4 ms |
| Synthetic JP-8080 ASIC sequence on Windows x64, median of four runs | 1,269.9 ms | 1,149.9 ms |

The ASIC runs use synthetic GRAM transfers and 3.53 million frames without a ROM. The reference and candidate hashes match for each board. JP-8000 run-to-run variation exceeds the median difference. H8 private memory fell by 453.6 KiB per bus.

Six targeted Windows x64 tests passed in 3.67 s, including peripheral overlays crossing page boundaries. The log `native-core-ctest.log` records `je8086_h8_memory`, `je8086_esp_memory`, `h8300h_cpu`, `h8300h_periph`, `h8300h_periph2320` and `jitCompileWorkerTest`. The full x64 ESP parity test exceeded 35 s on both builds after five subtests without failure. The worktree base was `194f20c`. Local logs and packages are under `build/gearmulator-optimization/`.

### MPC test matrix

Compare both Release modules in the isolated VST harness and then the MPC One Gen 2 application using a project copy, the same ROM 1.05 and SRAM, Chariots U, and 128-frame blocks at 44.1 kHz. Record module and skin SHA-256, model, firmware, storage and allowed cores. Use reference, candidate, candidate, reference order and repeat at 48 kHz where applicable.

| Case | Check and criterion |
| --- | --- |
| BLD-01 / BLD-02 / UI-01 | Run the ARM64 low-level tests, compare VST identity and all 306 parameter slots, including types, defaults and ranges. Validate the package with the candidate dump and check all 13 Q-Link pages. |
| PERF-01 | Test one, two and four instances with callbacks paused, silent callbacks, held chords and preset changes. Compare per-process and per-thread CPU, boot time, callback p99 and max against 2.90 ms, deadline misses, dropouts, resume and note onset. Investigate any repeatable regression. |
| PERF-02 / LIF-02 | Run at least two 60 s four-instance passes and a longer application session. Record load peak, settled PSS with one, two and four instances, and residual memory at removal and after 60 s. Record MemAvailable, anonymous PSS, locked pages, hugetlb and graphics cache with the skin open and closed. Check zero dropouts, comparable output and onset, and residual memory across cycles. |
| LIF-01 / CNT-01 | Remove an instance during boot, restore or playback and confirm the survivor keeps playing. Check threads, descriptors and mappings after final removal. Verify a missing-ROM error and recovery with a valid ROM. |
| AUD-01 / AUD-03 / AUD-04 | Check notes, chords, releases, panic and transport, block sizes and 44.1/48 kHz switching. Compare two explicit 44.1 kHz and accelerated 48 kHz harness renders, then cancel and verify clean live recovery, finite stereo output and correct events and releases. |
| AUD-05 | Bounce twice to a separate Arranger track and try resampling where supported. Include known note positions, audible automation and a tail. Mute the source and verify the clip's position, duration, stereo sound and post-reopen playback. |
| STA-01–STA-04 / CNT-02 / CNT-03 | Restore a reference state, older project and edited two-instance states before first render and after pause. Exercise invalid state, fast preset changes and project reopen. Check sounds, edits, assignments and automation. |
| UI-02 / PAR-01 / PAR-02 | Check menus, touch, parameters and automation. Verify the physical filter Q-Link changes only its highlighted parameter and the audio continues when closing the skin. |
| REL-01 / REL-02 | Check package load and upgrade in a test setup with a copy of an existing project. Confirm user content and project playback and record model, firmware and module SHA-256. |

### December 3 MPC One Gen 2 isolated-host results

The MPC reported system build `20261106132031`, kernel `6.18.44-imb-2026-08-10-rt6`, 4 GB of RAM and CPUs 0–7 available to its application. The two Release hashes matched the staged modules. The isolated host used private copies of JP-8000 ROM 1.05 and SRAM, Chariots U, and 128-frame callbacks. Sustained tests ran at 44.1 kHz.

| Workload | Reference CPU | Candidate CPU |
| --- | ---: | ---: |
| One instance holding notes | 42.84% | 42.05% |
| Two instances holding notes | 83.52% | 82.30% |
| Four instances holding notes | 155.31% | 152.24% |
| Four instances with silent callbacks | 155.97% | 152.95% |
| Two instances changing presets | 130.94% | 128.57% |

CPU is the mean of two passes per version in reference, candidate, candidate, reference order and uses one core as 100%. The producer used zero CPU ticks during the paused windows. With four instances holding notes, the worst per-instance callback p99 was 23.63 µs on the reference and 3.79 µs on the candidate. The corresponding maxima were 2.15 ms and 1.20 ms against a 2.90 ms callback period. The latest onset was 1,811 frames in both versions, including the patch attack and buffering. No plugin dropouts were reported in these short runs. During two-instance preset changes, the worst host-cycle late count was three on the reference and six on the candidate. The maximum measured VST callback in that phase was 1.14 ms or less.

The ARM64 H8 memory, ESP delay-memory and BoardThread tests passed. VST identity and all 306 parameter slots matched across the two device dumps. Strict SDK validation against the candidate dump reported zero errors and zero warnings, including checks of the 13 Q-Link maps. The 7,700-byte reference chunk restored the edited cutoff at 0.417323. The one-instance live audio sample hash matched. The first explicit 44.1 kHz and accelerated 48 kHz harness renders had zero dropouts and zero silent blocks in the sustained window. Both resumed live playback.

| Memory and endurance | Reference | Candidate |
| --- | ---: | ---: |
| PSS, one live instance | 16.79 MiB | 15.81 MiB |
| PSS, two live instances | 31.55 MiB | 29.62 MiB |
| PSS, four live instances | 61.63 MiB | 57.90 MiB |
| Peak observed RSS through four instances | 63.11 MiB | 59.34 MiB |
| PSS immediately after removing all four instances | 18.48 MiB | 19.44 MiB |
| Plugin dropouts over two 60-second passes at four instances | 0 | 0 |

PSS is averaged across the two endurance passes per build. The candidate saved 3.74 MiB of PSS at four instances, about 6.1%. The maximum callback time during the candidate endurance passes was 2.30 ms and the worst p99 was 3.50 µs. The four PCM hashes in the first reference and candidate passes matched. The survivor continued playing during teardown and the candidate returned to one thread, three descriptors and zero module mappings. In the matched lifecycle scenario, PSS after 60 seconds was 18.42 MiB on the reference and 19.41 MiB on the candidate. The separate allocator runs showed about 1 MiB more free arena space after close on the candidate and the same 83,904 bytes of live arena allocation. It also reported the expected error with the ROM absent in the isolated data directory.

In the additional ARM64 tests, the JIT worker and the full ESP parity test passed. The latter reported 8,384 checks with zero failures. Two explicit and two accelerated renders, interruption and live recovery, and a live switch between 44.1 kHz/64 frames and 48 kHz/512 frames all completed without plugin dropouts. The candidate rejected malformed state and preserved distinct cutoff edits on two concurrently playing instances. The logs are `mpc-one-g2-2026-12-03-ab.log`, `mpc-one-g2-reference-lifecycle.log`, `mpc-one-g2-extras.log`, `mpc-one-g2-parity.log` and `package-device-validation.log` under `build/gearmulator-optimization/`.

### December 3 MPC application results

The application loaded the candidate module through a temporary mount at the installed VST path. The installed TUI and Q-Link definitions matched the staged package. The test used the copy `A JE OPT 20261203.xpj` on internal storage. Its instrument track reopened with the preset from the earlier project. The saved project contained two new Arrange bounces on tracks 8 and 9, each starting at bar 1, each 970,200 frames at 44.1 kHz in stereo, 24-bit PCM. The three attacks occurred near 0.041, 4.022 and 8.022 seconds, differing by at most six frames between takes. Neither take had fully silent stereo frames during the measured sustained portions. The last signal above −60 dBFS was around 10.20 seconds. After reopening, the instrument and first bounce were muted and track 9 showed both meters active with an indicated peak of −8.69 dB. The touch cutoff edit persisted at 91 after reopening, with resonance 0, envelope depth 34 and key follow 28.

The instrument then looped alone for more than two minutes and showed zero dropouts. The meter showed output with the skin closed. Rapid selection in BANKS settled on Juno Sub Bass. A cutoff movement recorded in Write mode replayed in Read mode with cutoff values of 105 and 51 at different playhead positions. That pass was transient. The two saved WAVs precede it.

The application raised a low-memory warning at 82–84%. The filmstrip cache was 2,005,112 KiB both with the instrument UI open and after closing the project. Application PSS and `MemAvailable` were 941,974 and 314,916 KiB with the skin open. The next blank project, in a new application process, reported 376,062 and 718,384 KiB. These application snapshots include project, host and system state. The isolated-host PSS rows provide the module comparison. The application screenshots, saved test project and WAVs are under `build/gearmulator-optimization/mpc/`, with WAV analysis in `mpc-app-wav-report.log`.

The first session verified the touchscreen and Q-Link highlight. It left the physical encoder, Sampler resampling, an Arrange WAV containing automation and the full touch sweep for the follow-up. The temporary mount was removed, the previously installed module hash `a82a64271fc5263a590dc722e0335e758ee17a5b3dbb549a367d969df80600e9` was restored, and the application returned to its project chooser. The saved test copy and its two bounces remain on the device.

### MPC application follow-up

The follow-up used the same MPC and Release module `e9a7801c9e72ebc07727d964a55e13528bbe2c9a9b760d6c0689a473acb64420` with the same installed skin. A second test copy, `A JE OPT 20261203 B.xpj`, kept the original test project and WAVs available for comparison.

| Case | Result | Observation |
| --- | --- | --- |
| Sampler Resample L + R | Pass | The stereo input captured all three notes from the instrument. The saved WAV contains 709,773 frames at 44.1 kHz and 24 bits, for 16.095 seconds, with a peak of 0.513. Sample Edit showed both waveforms and the audition playhead moved while the instrument track was muted. |
| Arrange bounce with cutoff automation | Pass | The saved instrument clip has three note events and 19 cutoff automation events. Cutoff reaches zero at approximately 5.28 seconds. In the 5.40–5.75 second window, the automated WAV has RMS 0.00524 versus 0.13625 in the unautomated reference, a 28.30 dB difference. The windows before and after the edit differ by +0.44 and −0.16 dB. The stereo WAV lasts 22 seconds at 44.1 kHz and 24 bits. Its track played after reopening with the instrument muted. |
| Touch sweep | Pass with visual finding | Navigation and at least one control responded on all 13 pages and sub-pages. The checks covered MAIN resonance, BANKS pagination, OSC waveform, FILTER mode, ENV depth, EFFECTS chorus and portamento, PERFORM output, and a depth control on each of the three CONTROL and three VELOCITY sub-pages. The Favourite keyboard accepted a character and Cancel returned to the skin with zero favourites. The filter Q-Link outline remained visible over the keyboard even though the overlay definition sets `hideQLinkBounds`. |
| Physical Q-Link encoder | Pending | The FILTER group was highlighted on MAIN. Cutoff, resonance, envelope depth and key follow remained at 82, 48, 34 and 28 during the observation window. A physical turn was not observed. |

The saved follow-up project, sampler WAV, automated Arrange WAV and screenshots are in `build/gearmulator-optimization/mpc/`. The comparison windows are in `mpc-followup-levels.log`. The application returned to its project chooser, the candidate mount was removed, and the original module hash was verified again. The follow-up project and both WAVs remain on the MPC.

### Favourite keyboard and Q-Links

The corrected skin opens the naming keyboard as a native overlay from MAIN and BANKS. The host suspends the Q-Link highlight while the overlay is open. The Save and Cancel controls send their momentary parameter before closing it. The MPC One Gen 2 validation used firmware build `20261106132031`, ARM64 module `e9a7801c9e72ebc07727d964a55e13528bbe2c9a9b760d6c0689a473acb64420` and generated TUI `9c7371d4845fdb637db4b2a9a0d63738ecea849cba850cf8114f17ef23edb0fe`, on base `8d783c0` with local skin changes.

| Case | Status | Observation |
| --- | --- | --- |
| UI-01 · SDK package and Q-Link bindings | Pass | Strict SDK validation reported zero errors and zero warnings. All 13 tab maps and highlight rectangles matched the reference, as did the keyboard control bindings, hitboxes and button images. MAIN's first row maps Q-Links 13–16 to Cutoff, Resonance, Env Depth and Key Follow. |
| UI-02 · Favourite keyboard | Pass | From MAIN and BANKS, the orange frame disappeared while entering a name and returned when closing the keyboard. Cancel on MAIN left the isolated favourite store empty. Save on BANKS added one favourite under the typed name in the isolated store. The count was still one after reopening the project. |
| UI-02 / PAR-02 · Physical Q-Link encoder | Blocked | No operator was at the MPC to turn the encoder. The screen mapping and touch results cover the corresponding software checks. |

The generated package and strict report are under `build/gearmulator-optimization/qlink-release-2/`. The before, during and after screenshots are `c23` through `c28` under `build/gearmulator-optimization/mpc/`. Screenshot `c32` shows the count after reopening the project. The host displayed its low-memory warning during the temporary package test. This UI check provides no new memory comparison.

The temporary mounts were removed and the executable, TUI and Q-Link file matched their pre-test hashes. The saved project retained SHA-256 `5411bb09050ec8fc459985799293a68e94a5f8f1976207e291f6486b3227c17c`. The real favourite store stayed empty and the MPC returned to the project chooser.

### JP-8000 input resampling, catalogue sharing and interface polling

The JP-8000 board advertises no audio inputs. The JP-8080 rack still advertises two. The adapter keeps the 88.2 kHz board rate, the output filter and the host-rate conversion. Instances using the same ROM bytes and bank files share an immutable preset catalogue. A newly opened instance checks the file metadata for additions, removals and edits. The interface worker polls every 50 ms when idle and returns to a 10 ms cadence during control activity. Its text and favourite refresh timers still use elapsed time.

The One Gen 2 isolated VST host compared Cortex-A55 ARM64 Release modules `e9a7801c9e72ebc07727d964a55e13528bbe2c9a9b760d6c0689a473acb64420` and `95d80096c12a64ca954a062e5ef77caa56f324376b1bed2a9d40814d59cd0cb6`. The A/B used JP-8000 ROM 1.05 and the same SRAM, Chariots U, and 128-frame callbacks. Results are means of two runs unless stated otherwise.

| Workload | Reference | Candidate |
| --- | ---: | ---: |
| Four instances, held notes, CPU in units of one core | 152.51% | 145.39% |
| Four instances, silent callbacks, CPU in units of one core | 153.33% | 146.97% |
| Four instances, callbacks stopped, CPU in units of one core | 3.00% | 0.81% |
| Four instances, callbacks stopped, voluntary context switches/s | 393.75 | 81.70 |
| Four instances, latest onset with held notes | 1,811 frames | 1,811 frames |
| Four instances, worst held-note callback p99 / maximum | 3.50 µs / 2.14 ms | 4.96 µs / 1.11 ms |
| Settled PSS with one instance | 15.80 MiB | 14.61 MiB |
| Settled PSS with four instances | 57.85 MiB | 52.79 MiB |
| Peak observed RSS through four instances | 59.29 MiB | 54.21 MiB |
| PSS immediately after removing all four | 21.63 MiB | 17.42 MiB |

With one instance holding notes the worst callback p99 increased from 4.08 µs to 24.79 µs. The candidate's longest callback in that phase was 43.17 µs. The one-instance PCM hash matched, and the explicit 44.1 kHz and accelerated 48 kHz harness renders completed with zero dropouts and no silent blocks in the sustained portion. Playback resumed after each render. Both device dumps reported identical metadata for all 306 parameter slots.

Both candidate endurance passes sustained four instances for 60 seconds with zero plugin dropouts and zero late host cycles. The candidate's worst callback p99 was 3.50 µs and the maximum was 2.31 ms, with 2.90 ms between callbacks. The post-removal PSS includes freed glibc arena pages. The allocator probe reported the same 83,904 bytes of live arena allocations after removal for both binaries. The separate lifecycle run reached 17.42 MiB PSS at 60 seconds after removal, with one thread, three descriptors and zero module mappings. Restore from the reference chunk and the missing-ROM case passed.

The ARM64 tests covered resampler latency, sample-rate changes, board rendering with and without lookahead, and ESP interpreter/JIT parity (8,384 checks). Two concurrent instances assembled a nested bank catalogue once. A third saw a same-size edit with a preserved modification time, the earlier instance retained its original catalogue, and a later reopen saw the bank removal.

Set `JE_PROFILE=1` in a standalone ARM64 host process to profile the producer separately from the A/B. The log measures one H8/ESP step out of 61. It also reports CPU time in device audio and in the remaining plugin processing, which includes resampling and host/MIDI work. In a four-second one-instance pass, 2,851 step samples put the ESP side at roughly four times the H8 side. The extrapolated step samples include clock-reading overhead and can sum to more than the independently timed device audio. Use the regular build with profiling disabled for deadline and dropout comparisons.

### 65-frame graphics profile and Arrange bounce

The MPC application reopened the same `A JE OPT 20261203 B.xpj` project under each skin with the candidate module. Each run started with an isolated filmstrip cache. The test switched through the main tabs and the CONTROL and VELOCITY sub-pages. The `optimized` TUI hash was `9c7371d4845fdb637db4b2a9a0d63738ecea849cba850cf8114f17ef23edb0fe`, and the `65` hash was `526a2fe045b996cd5cadcdac9dc0835649afdc4615a455d3eb1178085c3fbdf0`.

| Same-project application snapshot | 128 positions | 65 positions |
| --- | ---: | ---: |
| Referenced PNGs decoded once to RGBA, calculated | 88.81 MiB | 68.39 MiB |
| Allocated filmstrip cache before opening the skin | 296,384 KiB | 275,480 KiB |
| Allocated filmstrip cache after visiting the skin pages | 296,384 KiB | 275,480 KiB |
| Application PSS after visiting the pages | 472,293 KiB | 467,714 KiB |

The cache held 115 files in both runs. The difference was 20.41 MiB and was visible as soon as the project loaded. This was one matched pair of application runs. Strict SDK validation against the candidate's device dump reported zero errors and warnings for both packages. The parameter bindings and Q-Link definitions matched across profiles.

With the `65` skin, Arrange created a new audio track at bar 1 from the instrument clip with 19 cutoff automation events. The WAV export contains 970,200 frames at 44.1 kHz in stereo, 24-bit PCM. The attacks are at approximately 0.043, 4.022 and 8.019 seconds. The 5.40–5.75 second window measures 28.28 dB below the archived unautomated take and 0.02 dB above the archived automated take. The sustained note windows contain zero fully silent stereo frames. The new WAV was exported separately. The physical Q-Link encoder and post-reopen playback were checked in the [December 4 blank-project validation](#december-4-blank-project-validation).

The test restored the installed module and skin, verified all three installed hashes and removed its temporary mounts and fixture. The comparison project retained SHA-256 `5411bb09050ec8fc459985799293a68e94a5f8f1976207e291f6486b3227c17c`. Both packages, the device logs, screenshots and export are in `build/optimization-next/`.

### December 4 blank-project validation

The test created `Je qa 0412` from **New Project** on the MPC One Gen 2 and loaded JE-8086 as the only instrument. The saved starting file contained no samples or sequences. The test added a four-bar arrangement at 120 BPM with three MIDI notes and seven cutoff automation events. It used the candidate ARM64 module `95d80096c12a64ca954a062e5ef77caa56f324376b1bed2a9d40814d59cd0cb6` and the 65-frame TUI.

| Case | Result | Observation |
| --- | --- | --- |
| AUD-05 · Arrange bounce and project reopen | Pass | Arrange created track 3, `Bounce Plugin 001`, with the audio clip at bar 1 and source offset zero. The saved 44.1 kHz, 24-bit stereo WAV has 352,800 frames. Its attacks are at 0.043, 2.022 and 4.022 seconds. The cutoff automation attenuated the held middle note by 31.38 dB between the measured open and closed windows. After closing and reopening the project, track 2 was still muted. Both meters for track 3 showed signal with an indicated peak of −5.55 dB, while tracks 1 and 2 showed −∞. |
| UI-02 / PAR-02 · Physical Q-Link | Pass | The operator turned the physical cutoff encoder with FILTER highlighted on MAIN. Cutoff changed from 96 to 112. Resonance, envelope depth and key follow stayed at 0, 34 and 28. |

The saved project, WAV and screenshots are in `build/optimization-next/blank-qa/`. Screenshot `04` shows the empty project, `29` the new audio track, `33` through `35` the reopened clip, source mute, and playback, and `36`–`37` the values before and after the physical turn. The installed module, TUI and Q-Links were restored and all three hashes were verified. The project and its sample remain in **MPC Documents / Projects**.

## Cropped knob filmstrips

The `cropped` and `cropped-65` profiles draw the stationary pixels once and use a cropped SDK Knob for the changing area. A full-size transparent SDK Knob receives the original drag and double-tap gestures. Faders and parameter mappings use the existing definitions.

The local comparison reconstructed all 1,280 poses in `cropped` and all 650 in `cropped-65` against their full-size counterparts. The rendered previews matched on all 13 tabs for each pair. The parameter bindings, touch bounds, component actions and Q-Link definitions also matched. Both test packages passed strict MPC Plugin SDK 1.1 validation with zero errors and warnings. The calculated RGBA savings are 14.64 MiB for `cropped` and 7.28 MiB for `cropped-65`.

A matched MPC One Gen 2 run compared `optimized` with `cropped` using isolated filmstrip caches, the same project copy and module `c8840c75bb7b4682564ce9d4c73db7044871f1464b4e36a7accb2e514ee05952`. The TUI hashes were `9c7371d4845fdb637db4b2a9a0d63738ecea849cba850cf8114f17ef23edb0fe` and `8b0a1d9977e173aaead217216a44e3b9d967ea89765bcf6391c6dfc8d40ab2da`.

| Application snapshot on MAIN | Full-size | Cropped |
| --- | ---: | ---: |
| Allocated filmstrip cache, KiB | 296,384 | 281,408 |
| Files in filmstrip cache | 115 | 126 |
| Application PSS, KiB | 401,064 | 401,576 |

The allocated cache fell by 14.63 MiB. The MAIN screenshots differ only in the live CPU display. A drag from the left edge of Cutoff moved it from 59 to 127 and changed the indicator. A double-tap opened the Cutoff overlay at 127. The screen showed the FILTER Q-Link frame. This run covered MAIN and touch on the 128-pose candidate. The `cropped-65` profile has local and SDK results. Screen captures and validation logs are in `build/esp-skin-review/`. The installed files matched their original hashes after removal of the temporary mounts and test project.

### Full 128-pose MPC validation

The follow-up used the same One Gen 2, module `c8840c75bb7b4682564ce9d4c73db7044871f1464b4e36a7accb2e514ee05952` and a temporary copy of the blank QA project. On CONTROL 2, at the same displayed Resonance depth of 34, the original cropped SDK Image drew pose 80 and the reference Knob drew pose 81. Using a Knob for the cropped strip restored the reference selection. The PNGs and Q-Link definitions are byte-identical to the initial cropped package. The corrected TUI hash is `e7dff54f7459f68b16c99c7514a98ac9f8cac9fad5da7a9589e846ed6048c072`. Strict SDK validation against the 306-parameter device dump returned zero errors and warnings.

The reference and corrected captures match pixel for pixel in the content areas of all 13 tabs and sub-tabs, including both three-page groups. The comparison masks the live CPU display on MAIN. After visiting every tab, the isolated filmstrip cache again measured 296,384 KiB for the reference and 281,408 KiB for the corrected skin, a 14.63 MiB reduction. The original boundary-case captures, paired final screenshots and SDK validation logs are in `build/esp-skin-review/qa128/`.

Touchscreen sweeps reached both end stops for all 129 displayed rotary controls. The 258 endpoint checks compared the visible knob pointers with the corresponding reference frames. MAIN showed Cutoff from 0 to 127 and Envelope Depth and Key Follow from −64 to 63. A drag from the far left of Cutoff reached 127 and focused the FILTER Q-Link group. A double-tap opened the Cutoff overlay at 127. The evidence includes `sweep-results.json`, the endpoint captures and `edge-overlay.png`.

After the sweeps, the MPC application logged two `SIGSEGV` exits during a restart and reopen with the test mounts still active. The cause was not attributed. The same test copy reopened with fresh temporary mounts and a fresh cache. It reached MAIN with Cutoff selected at 59, Resonance at 0, Envelope Depth at 34 and Key Follow at 28. The recovery screen and clean reopen are recorded in `physical-start-state.png` and `physical-before.png`.

**UI-02 / PAR-02 · Physical Cutoff encoder — Pass.** On the corrected 128-pose skin, the operator turned the physical Cutoff Q-Link three detents clockwise with MAIN open and FILTER highlighted. Cutoff changed from 59 to 62 and the pointer advanced. Resonance stayed at 0, Envelope Depth at 34, Key Follow at 28 and the preset stayed on `001 Spit'n Slide Bs`. The before/after comparison found pixel changes in the Cutoff control and identical pixels in the other three controls and the preset display. Captures are `live-before.png` and `live-after.png` under `build/esp-skin-review/qa128/mpc/`. The original module, TUI and Q-Link files matched their recorded hashes after removal of the temporary mounts and project copy.

## Per-ASIC ESP profiling

`JE_PROFILE=1` now emits `JE_PROFILE_ESP` lines for each ASIC on the MPC producer. `sampled_ms` is the accumulated CPU time inside sampled `runProgram` calls. The frame and compilation counts are exact for the reported interval. Boot counters are reported separately from playback. Playback is sampled once per 61 H8 steps and can span workload transitions. Clock-reading overhead affects the timing sums, so use the frame counters for execution mix and an uninstrumented run for A/B CPU comparisons.

In a four-second one-instance pass on One Gen 2 at 44.1 kHz and 128 frames, each of the four ASICs ran more than 99.5% of its frames natively. The measured samples for ASIC 3 totalled 9.37 ms, versus 6.52–6.93 ms for the other three. In a later settled window, ASICs 0–2 ran 441,087 frames each without interpreting a frame. ASIC 3 ran 440,226 native frames and 861 interpreted frames in the same window. These results direct steady-state work toward generated ARM64 code. The run is recorded in `build/esp-skin-review/one-g2-profile.log`.

An experimental JIT reduced request-buffer clear and write traffic during GRAM arbitration. The A/B compared the profiling build `c8840c75bb7b4682564ce9d4c73db7044871f1464b4e36a7accb2e514ee05952` with the experimental build `28310e5e83d090920cd03ed09c1a4ccced0e09f270acc16abd457672077c5955`, with profiling disabled. The isolated One Gen 2 VST harness used JP-8000 ROM 1.05, the same SRAM and Chariots U, and 128-frame callbacks at 44.1 kHz. CPU is the mean of two runs per build in reference–candidate–candidate–reference order, with 100% representing one core.

| Workload | Reference | Experiment |
| --- | ---: | ---: |
| One instance holding notes | 40.31% | 40.30% |
| Four instances with silent callbacks | 147.38% | 146.94% |
| Four instances holding notes | 145.91% | 145.52% |
| Two instances changing presets | 127.23% | 125.67% |

The paired runs reported zero plugin dropouts. In the four-instance held-note phase, the worst p99 was 3.79 µs for both builds and the worst callback was 0.95 ms on the reference and 1.16 ms on the experiment, within the 2.90 ms block period. The experiment had two late host cycles on one four-instance pass. Both builds showed some variation in PCM hashes between passes. The experiment completed 8,384 interpreter/JIT checks on ARM64 and the explicit 44.1 kHz and accelerated 48 kHz harness renders with zero dropouts. A 384-case targeted Windows x64 parity run passed after the full x64 parity run timed out at 150 seconds. The steady-state CPU delta was smaller than the variation between passes. The final source retains the profiling counters and uses the original JIT request handling. The full A/B and targeted test logs are in `build/esp-skin-review/`.

## 1.1.0 release candidate on December 4, 2026

The initial SDK and OpenMPC archives contain the same ARM64 Release module, built with Zig for Cortex-A55 and glibc 2.36. The module SHA-256 is `a445e43911daa08b46dbf62e5f494e6aebd37483ac736884aad26cbed3b382bb`. Its only public function export is `VSTPluginMain` and the newest required glibc symbol version is 2.34. The initial `optimized` skin has the original 128 knob poses. Its TUI SHA-256 is `9c7371d4845fdb637db4b2a9a0d63738ecea849cba850cf8114f17ef23edb0fe`.

| Case | Result | Observation |
| --- | --- | --- |
| BLD-01 / BLD-02 / UI-01 | Pass | Both extracted formats passed strict SDK validation using a dump from the final module on the MPC. The OpenMPC catalog check passed. ZIP checksums, module and skin equality, 306 parameter slots, 13 Q-Link maps, and the absence of private data were verified. |
| ARM64 engine checks and offline rendering | Pass | The MPC One Gen 2 isolated host passed H8 memory, ESP delay memory, JIT worker and full ESP parity tests. Explicit 44.1 kHz and accelerated 48 kHz renders and their live resumes had zero dropouts and no silent blocks in the sustained windows. Six targeted Windows native core tests also passed. The wider Windows build hit platform-specific compiler and header errors. |
| STA-01 · State compatibility | Pass | The releases expose the same VST identity and metadata for all 306 slots. In separate processes, 1.1.0 restored the 7,700-byte state from 1.0.0, kept cutoff at 0.417323, rendered audible stereo and closed cleanly. The 1.0.0 process encountered a shutdown access violation after writing the state in the isolated host. A 1.1.0-to-1.1.0 round trip passed in one process. |
| AUD-05 · Arrange bounce and reopen | Pass | The copied project opened with `Spit'n Slide Bs`, cutoff 46 and its existing arrangement. The automated clip on track 9 starts at bar 1 and contains 970,200 frames of 44.1 kHz, 24-bit stereo. The three attacks occur at 0.043, 4.022 and 8.019 seconds. The 5.40–5.75 second window is 28.30 dB below the archived unautomated take. There are no fully silent frames in the measured sustained windows. Both track 9 meters showed signal when the saved project was reopened and track 2 was muted. |
| UI-02 / PAR-02 · Physical Cutoff Q-Link | Fail | On a fresh load of the same 1.1.0 SDK package, MAIN showed the FILTER outline. The operator turned the physical encoder with `CUTOFF` on its OLED three detents clockwise. Cutoff changed from 61 to 63, resonance from 80 to 0, envelope depth from 21 to 29, and key follow from 53 to 5. The preset changed from `047 UK Shorty` to `064 Phantom Lead`. The transport was stopped and no remote input was sent between the two captures. The initial attempt on the same package also coincided with a preset change. The earlier hardware pass used the 65-frame candidate. |

The test ran on an MPC One Gen 2 with kernel `6.18.44-imb-2026-08-10-rt6`. The application displayed system-wide low-memory warnings at 85–90% while the existing test project was open. The plugin display counted seven dropouts during the preset and encoder session, and returned to zero on project reopen. The two isolated render tests had zero dropouts. The logs, captures, project copy, WAV and extracted packages are under `build/release-1.1.0/`.

The application used temporary mounts for the extracted SDK module, skin, manifest and version file. After the test those mounts were removed, the five original file hashes and original project hash matched, and the MPC application was active. The separate `JE Release QA.xpj` copy and its bounce remain on the device. The device test covered the SDK layout. The OpenMPC archive was validated locally.

The Q-Link retest screenshots are `54-qlink-baseline.png` and `59-qlink-after-three-steps.png` under `build/release-1.1.0/mpc/`.

### SDK package with the default cropped skin

The SDK package retains version 1.1.0 from `ab41b77` and uses `cropped` as the build default. The nine files outside `Plugin Skins` match the initial SDK archive byte for byte, including the Release module `a445e43911daa08b46dbf62e5f494e6aebd37483ac736884aad26cbed3b382bb`. The 297 skin files match the corrected files used in the [full 128-pose MPC validation](#full-128-pose-mpc-validation). The TUI SHA-256 is `e7dff54f7459f68b16c99c7514a98ac9f8cac9fad5da7a9589e846ed6048c072`.

| Check | Result | Observation |
| --- | --- | --- |
| BLD-01 / BLD-02 / UI-01 | Pass | A fresh extraction passed MPC Plugin SDK 1.1 strict validation with zero errors and warnings against the existing device dump of the packaged module. The checks cover ELF64 AArch64, `VSTPluginMain`, glibc 2.34, 306 parameter slots and 13 Q-Link maps. The ZIP contains the ROM and bank placeholder files. |
| UI-02 / PAR-02 · Physical Cutoff Q-Link on MAIN | Pass | On the MPC with the final SDK module and default cropped 128-position skin, three clockwise detents on the physical Cutoff Q-Link moved the value from 59 to 62 and advanced the on-screen pointer. The preset remained `001 Spit'n Slide Bs`, with resonance at 0, envelope depth at 34 and key follow at 28. No remote control input was sent between captures. |

All 306 packaged files matched the SDK ZIP on the device before loading the test project. The MPC application mapped the packaged module. The before and after screenshots are `final-before.png` and `final-after.png` under `build/release-1.1.0/cropped-sdk/physical-qa/mpc/`.

The physical Cutoff Q-Link also passed after permanent installation on the MPC One Gen 2. All 306 packaged files matched the installed files on internal storage, and the MPC application loaded the installed module. Three clockwise detents on MAIN moved Cutoff from 59 to 62 and advanced the pointer. The preset and the three neighboring filter controls stayed at the same values. The test project remained open on MAIN. Screenshots are `installed-qlink-before.png` and `installed-qlink-after.png` in the same directory.

`dist/JE-8086-1.1.0-mpc-sdk.zip` has SHA-256 `7f42827eb551eafcfe4cddd393642d99fdc3d05db6f0b3bfa70100cbb6c051fd`. Both entries in `dist/JE-8086-1.1.0-SHA256SUMS.txt` were verified against their archives. Validation logs and the initial SDK archive are under `build/release-1.1.0/cropped-sdk/`.
