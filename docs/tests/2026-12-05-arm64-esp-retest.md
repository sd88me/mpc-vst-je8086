# ARM64 rebuild and ESP regression test

Source revision `93e28eb7293ae9e9eca76714d91fc21b25c33e34`. MPC Plugin SDK 1.1 at `c2a720c87dd68cec2d95fe0382099f9b279c3707` and wrapper at `a9a02a0969b84a315b06f6b56d0c03d0db427f28`.

## Zig cache recovery

The earlier Windows cross-build failed while moving temporary files into the Zig cache. The rebuild used a fresh CMake output directory and separate, initially empty `ZIG_LOCAL_CACHE_DIR` and `ZIG_GLOBAL_CACHE_DIR` on the same workspace volume. `TEMP` and `TMP` pointed to a private scratch directory on that volume, and the build process had permission to rename its own cache files. The existing caches were retained.

When the workspace volume filled during compilation, the task's two caches and scratch directory were moved together to a volume with free space. Ninja resumed in the same build directory and retained the objects it had already compiled.

The Windows Release configuration used Zig 0.17.1 and Ninja with `-target aarch64-linux-gnu.2.36 -mcpu=cortex_a55`, `CMAKE_SYSTEM_NAME=Linux`, `CMAKE_SYSTEM_PROCESSOR=aarch64`, and `CMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY`. Both the C and C++ compiler ABI probes completed using the isolated cache. The ARM64 module was staged through `build-sdk.sh stage` with `JE_SKIN_PROFILE=reference`.

## ARM64 Release artifact

| Case | Result | Observation |
| --- | --- | --- |
| BLD-01 · ARM64 Release | Pass | The extracted module is AArch64, exports `VSTPluginMain`, requires at most GLIBC 2.34 and depends on `libc.so.6` and `libm.so.6`. The SDK validator found JE-8086's VST identity (`JE86`) and two output channels. |
| BLD-02 and UI-01 · SDK package | Pass | ZIP integrity and the embedded module hash matched. Strict SDK 1.1 validation against the archived 307-slot parameter dump reported zero errors and warnings across the manifest, 13 tabs and Q-Links. |

| Artifact | SHA-256 |
| --- | --- |
| `je8086-arm64.so` | `29f94eeeb5171ccd782bbfcd86685af8d092038f320cee3042ed69dd45bc0f3a` |
| `JE-8086-1.1.0-mpc-sdk-arm64-rebuild.zip` | `92b1bb582dad704ffac5a88f35308f9ceeda880e521be97a02644840988c9eb3` |

## ESP failure and regression

The first extended Windows x64 run stopped making progress after the saturation cases. GDB showed the test thread waiting in `std::call_once`, called by `compileLimitChecks`, while the JIT worker waited for work. The test deliberately exceeds the native code-size limit and then edits the program to make it compilable again. The initializer now handles compilation exceptions inside the once callback, allowing waiting requests to receive the interpreter fallback.

The Windows x64 Release retest used GNU 11.2.0 (MinGW) and the original CTest target with a 1,200-second limit. The compile-limit case verified the expected fallback and the return to native execution after the structural edit.

```text
ctest --test-dir <native-release-build> -R "^esp_whole_core_test$" --verbose --timeout 1200
checks=8384 failures=0
```

**Pass.** The full interpreter/JIT matrix completed 8,384 cases in 685.50 seconds. All six preliminary ESP groups also reported zero failures. The same run passed the six companion tests for H8/ESP memory, the H8 CPU and peripherals, and the JIT worker, for seven passing CTest targets overall.

## MPC Live III

| Case | Result | Observation |
| --- | --- | --- |
| AUD-05 · Arrange Bounce to Audio Track and reopen | Blocked | No Live III test target was identified in the configured hardware inventory or among the connected devices. |
| Audio Mixdown from the isolated instrument track | Blocked | The same Live III and firmware are needed to reproduce the reported static. |

The earlier One Gen 2 results apply to the artifact in the [combined candidate report](2026-12-05-release-follow-up.md#combined-changes). The Live III reproduction remains tracked in [issue #1](https://github.com/sd88me/mpc-vst-je8086/issues/1).
