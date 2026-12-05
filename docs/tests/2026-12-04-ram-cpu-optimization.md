# JE-8086 RAM and CPU optimization validation

## Skin profiles

All four profiles were generated from the same working tree. Image totals count each packaged PNG once at four bytes per pixel. MPC application PSS, system available memory, and the allocated filmstrip cache require a hardware run.

| Profile | Background surfaces | Fader surfaces | All PNGs | Reduction from `cropped` |
| --- | ---: | ---: | ---: | ---: |
| `cropped` | 30.86 MiB | 6.69 MiB | 74.17 MiB | — |
| `cropped-65` | 30.86 MiB | 6.69 MiB | 61.12 MiB | 13.05 MiB |
| `shared` | 27.13 MiB | 6.69 MiB | 70.44 MiB | 3.73 MiB |
| `compact` | 27.13 MiB | 0.01 MiB | 50.71 MiB | 23.46 MiB |

The 13 tab backgrounds reconstructed pixel for pixel in `cropped` versus `shared` and in `cropped-65` versus `compact`. Each pair retained its tab control placements, parameter remaps, and Q-Link definitions. The `cropped` and `shared` page previews also matched byte for byte. The `compact` moving faders use the SDK slider, so live travel and gestures require their own MPC check.

## Engine

The candidate shares compiled ESP code when its complete program words, mode and frame clock count match. Each dispatcher retains its own runtime image and adoption key. The allocator releases the executable code when the final holder retires it. ARM64 GRAM arbitration still clears the entire request buffer between frames. The emitter now uses 24 paired vector stores and a zeroing instruction in place of 48 dependent paired scalar stores.

The ESP parity test also exercises concurrent kernel reuse, isolation of different programs, closing an instance while another uses the shared kernel, and compilation on subsequent reopen. `JE_PROFILE=1` reports reused, adopted kernels per ASIC as `shared`.

## Verification

The candidate was built from `ab41b77` with the local engine, skin, and pre-existing preset changes. The ARM64 Release module was built for Cortex-A55 with Zig 0.17.1 and MPC Plugin SDK 1.1. Its SHA-256 is `2e79ec1158056be257e50d3a1f84a8b474ed8f6b0307416391f7c88921ec8d52`.

| Package | SHA-256 |
| --- | --- |
| `cropped` | `2bf3dc0f7c431d5fd0bc046c65a7d57d29420870d21a42f17ec9d7585fbe47e6` |
| `shared` | `0a4434e1fbdcd52c59a576d9c1d49e0dccca18ae412b59171068861082fc527e` |
| `compact` | `6ade4cc553ec85608d1fa6c065e73823cbbf46939029846a9746e2b35a543b29` |

| Check | Environment | Result |
| --- | --- | --- |
| H8 and ESP memory, H8 CPU and peripherals, JIT worker | Windows x64, Release | Pass. Six CTest targets passed. |
| Shared ESP kernel and targeted interpreter/JIT parity | Windows x64, Release | Pass. The asynchronous reuse, isolation, removal, and reopen checks returned zero failures. A 384-case matrix across ERAM modes, branch modes, normalization and two frame clock counts also returned zero failures. |
| Full ESP interpreter/JIT matrix | Windows x64, Release | Interrupted after the targeted run passed. The full ARM64 matrix is in the hardware plan. |
| BLD-01, BLD-02, UI-01 | Local ARM64 package validation | Pass. All three archives passed strict SDK validation with zero errors and warnings against the archived 1.1.0 parameter dump. |
| AUD-01, AUD-03–05, CNT-01, LIF-01–02, STA-01, PERF-01–02, UI-02 and PAR-02 | MPC One Gen 2 | Blocked by an active reservation and an earlier ticket. The combined ticket 7 remains in the shared queue and supersedes the engine-only ticket 6. |

## December 5 isolated ARM64 follow-up

Shared queue ticket 25 ran the CPU harness in reference, candidate, candidate, reference order on the One Gen 2 with firmware 3.10.1.12, at 44.1 kHz and 128 frames. The harness used the same JP-8000 ROM 1.05 and SRAM copy for all takes. The candidate module SHA-256 was `2e79ec1158056be257e50d3a1f84a8b474ed8f6b0307416391f7c88921ec8d52` and the reference was `a445e43911daa08b46dbf62e5f494e6aebd37483ac736884aad26cbed3b382bb`. The candidate module matches the corrected shared-skin QA ZIP. The skin was outside the harness.

| Metric | Reference | Candidate |
| --- | ---: | ---: |
| CPU, two instances changing presets, median | 127.49% | 122.23% |
| CPU, four instances holding notes, median | 146.66% | 145.98% |
| PSS after closing all instances, median | 17,471 KiB | 17,163 KiB |
| Worst held-note callback p99 / maximum | 3.79 / 1,125.86 µs | 3.79 / 1,108.35 µs |
| Reported audio dropouts | 0 | 0 |

CPU is expressed as a percentage of one core. The held-note windows were eight seconds each. Preset changes reported 14 and 16 late-driver tallies across both takes per build, respectively, and no engine dropouts. The candidate released its plugin mappings and returned to one thread and three descriptors in both runs. The application PID stayed unchanged throughout. The result supports the tested isolated workloads. A longer run in the MPC application remains outside this comparison.

The local build, validation logs, and candidate packages are under `build/optimization-ram-cpu/`. The isolated hardware plan compares the candidate against the 1.1.0 SDK module `a445e43911daa08b46dbf62e5f494e6aebd37483ac736884aad26cbed3b382bb` with the same JP-8000 ROM 1.05 and SRAM, Chariots U, and 128-frame callbacks. The MPC application plan uses the candidate module for all three skins and a copy of the Arrange automation fixture.
