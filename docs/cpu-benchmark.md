# JE-8086 CPU benchmark

The emulation thread previously slept for 500 µs at a time whenever the output ring was full. It kept polling even if the host had stopped requesting audio. After 20 ms without a read from a full ring, the candidate parks the thread until the consumer advances or the instance shuts down. When callbacks are arriving, it keeps the original refill cadence. The ring size, refill targets, emulation clock and DSP are identical between the two builds.

An intermediate candidate parked every time the ring filled. On a One G2 with one instance playing a chord, this raised the VST callback p99 from about 3.5 µs to 106 µs. A callback that wakes the real-time producer can be preempted by it. The final candidate limits such a wakeup to resume after a gap in callbacks. The RT callback remains nonblocking.

## Builds and workload

| Item | Value |
|---|---|
| MPC | Akai MPC One Gen 2, 4 GB, system build `20261106132031`, kernel `6.18.44-imb-2026-08-10-rt6` |
| CPU topology | Allowed CPUs 0–7, frequency domains 0–3, 4–5 and 6–7 |
| SDK | 1.1 at `c2a720c87dd68cec2d95fe0382099f9b279c3707` |
| Reference source | `c924e10294f1c969c42628185131f596ba1f23e7` plus the pre-existing working-tree changes |
| Reference SHA-256 | `be697fde65d67594f25b5a30cd74c21a0033a1723ea93ba9c0d0499a962ebdb1` |
| Candidate SHA-256 | `a82a64271fc5263a590dc722e0335e758ee17a5b3dbb549a367d969df80600e9` |
| Build | Zig ARM64 Release, Cortex-A55 target, glibc 2.36 target, engine `-O3 -DNDEBUG`, VST wrapper `-O2` |
| Fixture | The same JP-8000 1.05 ROM and SRAM copy for both builds, default Chariots U, three held notes per instance |
| Measurement | 44.1 kHz, 128 frames, 2.90 ms block period. One, two and four instances in a standalone VST host on the MPC. |

The host runs the variants in reference–candidate–candidate–reference order. Each trial warms each instance count for two seconds, then measures four seconds with callbacks stopped, five seconds of silent callbacks and eight seconds of held notes. The two-instance run also changes presets every 173 blocks for seven seconds. Process CPU is user plus system time divided by wall time, with 100% representing one core. Worker values are summed by thread name from `/proc/self/task/*/stat`. Callback timings cover one plugin's full VST `processReplacing` call. The test host's deadline counts cover the complete cycle across all instances.

## One G2 standalone VST results

CPU and voluntary context switches are means across the two trials per variant. The callback columns show the worst value across all instances and trials.

| Workload | Process CPU, % of one core | Producer CPU, % of one core | Voluntary context switches/s | Callback p99 / max, µs |
|---|---:|---:|---:|---:|
| 1 instance, callbacks stopped | 1.16 → 0.77 | 0.50 → 0.00 | 2,084 → 99 | — |
| 2 instances, callbacks stopped | 2.19 → 1.44 | 0.88 → 0.00 | 4,168 → 198 | — |
| 4 instances, callbacks stopped | 3.84 → 2.81 | 1.38 → 0.00 | 8,338 → 395 | — |
| 1 instance, silent callbacks | 52.29 → 52.49 | 3.20 → 3.40 | 2,717 → 2,712 | 5.54 / 27.71 → 7.29 / 75.83 |
| 2 instances, silent callbacks | 102.09 → 103.09 | 6.70 → 6.50 | 5,082 → 5,088 | 7.29 / 130.09 → 6.12 / 323.75 |
| 4 instances, silent callbacks | 190.02 → 190.51 | 13.51 → 14.30 | 7,709 → 7,674 | 5.83 / 1,248.40 → 6.71 / 47.84 |
| 1 instance, held notes | 52.85 → 52.60 | 3.13 → 3.38 | 2,735 → 2,726 | 5.83 / 23.04 → 10.21 / 82.25 |
| 2 instances, held notes | 103.53 → 104.24 | 6.57 → 6.25 | 5,097 → 5,107 | 5.83 / 267.75 → 3.50 / 85.75 |
| 4 instances, held notes | 192.58 → 192.41 | 14.19 → 14.01 | 7,671 → 7,721 | 6.12 / 1,251.90 → 7.88 / 60.67 |
| 2 instances, repeated presets | 110.39 → 111.03 | 9.93 → 9.72 | 20,987 → 20,858 | 8.75 / 82.84 → 6.71 / 32.38 |

The pause cuts total process CPU by 27–34% and voluntary context switches by about 95%. The producer uses zero CPU ticks during the four-second paused windows with the candidate. Active CPU changes are small in both directions. The JP-8000 emulation thread accounts for most of the process CPU during note playback.

All short A/B callbacks stayed within the 2,902 µs VST deadline, with zero reported plugin dropouts. Up to 26 host cycles per run missed their deadline during repeated preset changes on both versions. The plugin callback maxima in that workload stayed below 83 µs. At a stereo threshold of 0.001 from the scheduled Note On, the latest measured onset was 1,932 frames (43.8 ms) on both versions. This includes the patch attack and the audio queue.

The explicit offline test at 44.1 kHz and the accelerated host sequence at 48 kHz both delivered their four-second take with zero reported dropouts and zero silent blocks in the sustained measurement window. The explicit test's measured samples had an identical hash. The accelerated run's RMS was 0.155365 on the reference and 0.155370 on the candidate. At both rates, the live callback resumed and a live sample-rate switch between 44.1 and 48 kHz played successfully.
