# JE-8086 memory benchmark

The H8S emulator previously kept a device pointer for each byte of its 24-bit address space. The page map allocates one dispatch pointer per 256-byte page. Uniform pages share a table per device, and partial or overlapping ranges use a private page table. The JP-8000 keyboard and rack maps each need three private tables. On a 64-bit build the page map removes about 127 MiB of allocation per engine. The H8S still addresses 16 MiB and uses the same snapshot layout.

## Local results

Windows x64, GCC 11.2.0, `-O3 -DNDEBUG`. The reference is commit `c924e10294f1c969c42628185131f596ba1f23e7`. Both versions use the same test program with the JP-8000 keyboard address map and stub peripherals. The test creates up to four H8S instances and repeats the cycle three times in each process. Working set and private commit come from `GetProcessMemoryInfo`. These numbers describe the H8S test process.

| Metric | Reference | Page map |
|---|---:|---:|
| Inline size of one H8S, MiB | 144.01 | 17.01 |
| Empty working set, MiB | 3.9 | 3.9 |
| One instance after construction, working set, MiB | 148.0 | 21.0 |
| Peak working set across three cycles up to four instances, MiB | 580.1 | 72.1 |
| Marginal private commit from one to four instances, MiB | 144.3 | 17.1 |
| Working set 200 ms after the last removal, MiB | 4.0 | 4.1 |

The two versions produced the same checksum and 50 million emulated cycles on the synthetic access sequence. The CTest regression covers full and partial pages, overlapping devices, mixed RAM and I/O accesses, and address wraparound. It can run without firmware.

In the six alternating timing samples per build, the synthetic access sequence took a median of 81 ms on the reference and 90 ms with the page map. The sequence deliberately reads emulated I/O on every iteration. Audio callback timing, output, and dropouts still need an A/B run with firmware.

The existing skin references 258 distinct PNGs, equivalent to 99.0 MiB if each were decoded once to RGBA. Backgrounds account for 39.9 MiB and knob and fader strips for 48.2 MiB. The host's cache lifetime and actual format determine the resident cost. Use the same skin on both builds to isolate the H8S change.

## Release candidate

The local candidate uses ARM64 Zig Release and MPC Plugin SDK 1.1 at `c2a720c87dd68cec2d95fe0382099f9b279c3707`. The two staged SDK folders match by file hash across 267 files, including all skin files. Their `VST/je8086-arm64.so` hashes differ.

| Artifact | SHA-256 |
|---|---|
| Staged reference | `206884dd1097a88e9c9271347a794faab5b74f8f387937b539948155bf036467` |
| Initial page-map candidate | `e4c4053c93fe0eab20d38e5ced6b0841ef87e4309dbaa503f982be6efb099c70` |
| Final candidate with teardown fixes | `5c4ee01ee33c4113b235e0c6dd57cf8fba52d3d09a7bcce523eda74994972a80` |

| Check | Result |
|---|---|
| H8S address and lifecycle test | Pass on Windows x64 and the physical MPC One G2. |
| BLD-01, BLD-02 and UI-01 | Pass. AArch64 ELF64, SDK dump with the expected UID and all 306 parameter slots, and strict SDK validation using the device dump with zero errors and warnings. |
| CNT-01, AUD-01, AUD-03, STA-01 and STA-02 | Tested in the ARM64 VST host on the MPC One G2. |
| LIF-01 and LIF-02 | Instance, thread, mapping and descriptor teardown passed in the One G2 test host. The residual allocator footprint is documented below. |
| PERF-01 and PERF-02 | Memory improvement confirmed. Four-instance audio endurance did not pass consistently. |
| AUD-05, STA-04 and UI-02 | Follow-up application results are recorded below. |

## Physical MPC One G2

The test ran on a One G2 with 4 GB of RAM and MPC OS 3.10.1 (system build `20261106132031`). A standalone ARM64 VST harness opened the exact release binaries and rendered the same default JP-8000 1.05 program at 44.1 kHz in 128-frame blocks. Both builds used private copies of the device's existing ROM and SRAM fixture on the MPC itself. The installed plugin and the running MPC application stayed in place.

The hardware run found that the original engine kept an unused ESP JIT file open per ASIC and left the shared engine log open after the last instance. The final candidate omits the unused ESP logger and closes the shared log after the last engine joins its worker. The initial local Zig builds also called C++ static destructors after the shared object had been unmapped. For the Zig glibc link, compile [the ELF finalizer](../cmake/zig_glibc_fini.c) with the same target and `-fPIC`, and pass the resulting object to the shared-library link. The standard GCC build already supplies the shared-library finalizer.

| Standalone VST host metric | Reference | Final candidate |
|---|---:|---:|
| Empty host PSS, MiB | 0.3 | 0.3 |
| PSS with one instance, MiB | 153.7 | 26.7 |
| PSS with two instances, MiB | 305.7 | 51.7 |
| PSS with four instances, MiB | 609.8 | 102.4 |
| Marginal PSS per instance from one to four, MiB | 152.0 | 25.2 |
| Peak observed RSS through four instances, MiB | 611.3 | 103.9 |
| Threads and plugin mappings after the last close | 1 thread, 0 mappings | 1 thread, 0 mappings |
| File descriptors after six opens and closes | 30 | 3, matching the empty host |

Neither test process reported locked pages or hugetlb pages. The application's filmstrip cache was stable at about 218 MiB while the standalone tests ran. The standalone host never opened the skin.

With one instance at 44.1 kHz, the reference and the final candidate returned the same checksum over the measured stereo PCM window. The final candidate also rendered at 48 kHz, restored a saved cutoff edit in a new instance and continued playing after removal of three other instances. It returned the expected error and closed cleanly when its firmware fixture was omitted.

The standalone H8S test on the One G2 returned the same checksum and emulated cycle count for both maps. The synthetic memory-access loop took about 95 ms on the reference and 129 ms on the candidate. This loop is weighted toward emulated I/O. It measures the H8S lookup, separate from the VST callback and DSP timing.

At four instances for 60 seconds, the reference reported 2 dropouts. The final candidate reported 2 on its first pass and 91 on its second. The highest per-instance callback p99 was 5.83 µs for the reference and 5.54 µs for the candidate, compared with a 2.90 ms block period. The second candidate pass had no late host blocks. These measurements establish the memory gain and leave four-instance audio endurance unqualified.

After several open and close cycles and a 60-second settling period, the reference host reported 5.4 MiB PSS and the final candidate reported 38.5 MiB PSS. A separate allocator diagnostic found about 38 MiB free in glibc arenas with only about 60 KiB of live arena allocations after removal and zero remaining allocations in glibc's mapped-block counter. Fixing the mmap threshold at 128 KiB for the diagnostic process reduced the post-removal PSS from 37.8 to 2.5 MiB. This setting was used only to attribute the retained pages.

Raw logs are in `build/ram-bench/mpc-one-g2-run.log`, `build/ram-bench/mpc-one-g2-verified.log`, `build/ram-bench/mpc-one-g2-soak-ab.log` and `build/ram-bench/mpc-one-g2-allocator.log`.

## Shared H8S page tables and dedicated address space

The follow-up builds use the same Zig ARM64 Release flags, SDK and JP-8000 fixture. The rebuilt reference matches the SHA-256 of the previous final candidate. The first variant shares one byte-dispatch table for all uniform pages attached to the same peripheral. A partial override copies the page into its own table. The bitmap still handles ordinary ROM and RAM accesses.

The second variant also allocates the 16 MiB address space as an anonymous Linux mapping, released with `munmap` on destruction. The mapping is zero-filled on demand. Other platforms use a zero-initialized array with the same lifetime. The internal snapshot still reads and writes exactly 16 MiB at the same byte offset.

| One G2 standalone test | Previous page map | Shared page tables | Shared pages and dedicated mapping |
|---|---:|---:|---:|
| Median synthetic H8S access loop, ms | 128.9 | 122.5 | 106.2 |
| PSS with four live VST instances, MiB | 102.4 | 100.4 | 39.4 |
| PSS at one live instance, MiB | 26.7 | 26.2 | 11.0 |

All three H8S probes produced checksum `803b8800` and 50 million emulated cycles. The dedicated mapping reduced settled PSS after repeated closure and reopen to 15.1 MiB in the first full VST pass. That process returned to one thread, three descriptors, and no plugin library mapping. After a restore performed during boot, the cutoff returned to the saved value. The Linux allocator and the system-wide mmap threshold were left at their default settings.

The memory change alone still produced 100 and 6 dropouts in the two four-instance passes. The matched reference produced 0 and 5, and the variant with shared tables alone produced 18. The empty audio rings were observed while the host continued meeting its block deadlines. The final candidate applies `SCHED_RR` priority 8 to the emulation producer and its inherited workers when fast-core affinity is available. The host audio thread has higher priority. The buffer sizing is unchanged.

The scheduling candidate (`7767ac259e78bbeed4444b21ad6badf7f5e5b622231193144134e0c3db01d90d`) completed two alternating 60-second four-instance passes with zero dropouts. The mapped-memory control between those passes also completed with zero dropouts. Within this pair of runs, the scheduling candidate maintained approximately 39.4 MiB PSS at four instances, 10.96 MiB at one and 18.1 MiB after the first four-instance close. The largest per-instance callback p99 was 4.38 µs. The worst observed callback was 1.33 ms under a 2.90 ms block deadline. Logs for the matched and scheduling runs are in `build/ram-next/mpc-one-g2-matched-ab.log` and `build/ram-next/mpc-one-g2-rt-ab.log`.

## Arrange bounce and touchscreen checks

With the scheduling candidate loaded in the One G2 application, Arrange's **Bounce To Audio Track** consumed the ring faster than the emulation producer could fill it. The bounce took about five seconds and registered 7,139 dropouts. The resulting waveform showed discontinuities. The updated VST waits for the emulation producer during an offline bounce. It handles the standard VST offline process level and the level-zero host callback sequence observed in Arrange. The offline render keeps a short reserve for the first live callback when the host resumes playback.

The final ARM64 candidate (`be697fde65d67594f25b5a30cd74c21a0033a1723ea93ba9c0d0499a962ebdb1`) created an audio track and displayed zero dropouts after the bounce. The saved project on SD contained a 22-second stereo PCM file at 44.1 kHz and 24 bits. Its three notes start at the expected positions near 0, 4 and 8 seconds, with a highest peak of 0.414 and no runs of silent stereo frames during their sustained portions. The audio track replayed on both mixer meters after reopening the project with the instrument track muted.

In the skin already installed on the MPC, MAIN and BANKS opened. A touchscreen drag changed cutoff from 59 to 0 while resonance, envelope depth and key follow kept their displayed values. After reopening the saved project, MAIN still displayed cutoff 0 and the Q-Link marker highlighted the filter panel. The remote connection did not expose rotation of the physical Q-Link encoder. Strict SDK validation of the staged package used the final ARM64 host dump from the device and reported zero errors and warnings across 306 parameters and 13 Q-Link maps.

The isolated VST host also tested the explicit offline callback at 44.1 kHz and the MPC-style accelerated callback sequence at 48 kHz. Both rendered with zero observed dropouts or silent blocks and returned to live audio with zero observed dropouts. A 60-second run with four instances at 44.1 kHz and 128 frames reported zero dropouts and no late host blocks. The highest instance callback p99 was 3.79 µs and the maximum was 1.41 ms for the 2.90 ms block period. The one-, two- and four-instance PSS readings were 11.0, 20.3 and 39.4 MiB, yielding a marginal cost of 9.5 MiB per instance from one to four. Peak RSS was 40.9 MiB. The four-instance process returned to one thread, three descriptors, zero plugin mappings and 18.1 MiB PSS immediately after close.

A separate lifecycle pass restored the saved cutoff exactly, removed three instances while a fourth continued playing, and closed an instance during ROM startup. After a further 60 seconds the process held 14.5 MiB PSS with the same recovered mapping, thread and descriptor counts. Loading without ROM returned the expected error and released the instance. The VST harness used no locked or hugetlb pages. The separate MPC application stayed at about 366.7 MiB PSS, with 406 MiB of private hugetlb, 362.8 MiB locked and a 205.5 MiB filmstrip cache before and after the harness pass.

The log is `build/ram-next/mpc-one-g2-release.log`. The project and audio evidence are `build/ram-next/saved-A-JE-RAM.xpj` and `build/ram-next/mpc-one-g2-arrange-bounce.wav`. The original installed binary was restored and its SHA-256 verified before the isolated host tests.

## Hardware comparison

JE-8086 targets ARM64 on MPC Gen 2. Run the final test on the available Gen 2 model with the lowest RAM. Record the model, firmware, SDK revision, plugin and skin hashes, presets, block size, sample rate and storage medium. Use the same JP-8000 firmware and project for both builds. Set comparable cold-start conditions for the two runs.

1. Capture the empty project and then the first load, the first notes and the steady state. Repeat with two and four instances, and with eight if the project and memory headroom permit. Measure minimum `MemAvailable`, process PSS, locked pages, private and shared hugetlb pages, and the host image cache separately.
2. With the same notes and automation, compare render output, timing, clipping and dropouts. The candidate should reduce peak and marginal memory, preserve the audio result, and sustain playback without additional dropouts. Recheck offline bounce or real-time resampling and project reopen.
3. Visit the skin pages and verify touch and Q-Links. Close the skin, remove one instance during playback and confirm that the other keeps playing. Repeat removal during startup. After removing the last instance, check mappings, threads and descriptors immediately and after 60 seconds. Repeat warm cycles and verify that residual memory does not grow. Where retention is host-wide, repeat with a control instrument.
