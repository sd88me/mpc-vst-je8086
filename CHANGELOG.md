# Changelog

## Unreleased

### Presets

- Recall the plugin's favourites from physical pads with the optional Pad Favourites control on BANKS. [Setup and compatibility checks](docs/tests/2026-12-04-pad-favourites.md)
- Add RANDOM to MAIN and make RELOAD restore the active favourite or the selected bank preset. Keep favourite slot numbers stable after deletion and defer MIDI Bank Select until a valid Program Change. [Preset compatibility checks](docs/tests/2026-12-04-preset-compatibility.md)

### Optimizations

- Share native ESP kernels between instances running identical programs and configurations. Use vector stores to clear the GRAM request buffer in ARM64 kernels and count reused compilations in `JE_PROFILE`. [Performance validation](docs/tests/2026-12-04-ram-cpu-optimization.md)
- Add `shared` and `compact` SDK skin profiles with shared backgrounds. `shared` keeps the 128 rotary poses and fader filmstrips. `compact` uses 65 rotary poses and native faders. [Skin validation](docs/tests/2026-12-04-ram-cpu-optimization.md)

### Fixes

- Keep an ESP JIT compile failure on the interpreter fallback path without blocking the shared kernel initializer on Windows. [ARM64 rebuild and ESP regression test](docs/tests/2026-12-05-arm64-esp-retest.md)
- Use the `reference` skin by default for SDK builds after a blank editor was observed with the combined candidate's `cropped` skin on MPC One Gen 2 firmware 3.10.1.12. [Hardware checks](docs/tests/2026-12-04-pad-favourites.md)
- Display the `shared` and `compact` editors on MPC One Gen 2 by referencing shared background bands directly from each tab. [Hardware validation](docs/tests/2026-12-05-shared-skin-render.md)

## 1.1.0

### Engine and SDK

- Update the JP-8000 emulation to Gearmulator 2.2.28 and build the ARM64 plugin with MPC Plugin SDK 1.1. [Migration and validation](docs/gearmulator-2.2.28.md)

### Fixes

- Support explicit offline and accelerated Arrange bounce, and keep audio queued for the first live callback afterward. [Arrange bounce and project reopen](docs/gearmulator-2.2.28.md#december-4-blank-project-validation)
- Preserve the restored project's preset when a bank selection is pending.
- Hide the Q-Link highlight while naming a favourite and restore the active group when the keyboard closes. [MPC validation](docs/gearmulator-2.2.28.md#favourite-keyboard-and-q-links)

### Optimizations

- Reduce H8 bus mapping storage, resolve GRAM routes at compile time and transfer ROM ownership to the device after reading factory presets. [Engine validation](docs/gearmulator-2.2.28.md#cpu-and-memory-optimization-on-december-2-2026)
- Reuse radio-button faces while preserving the original option labels and states. [Skin validation](docs/tests/2026-12-02-radio-buttons.md)
- Skip audio input resampling for the JP-8000, share preset catalogues across compatible instances, and reduce idle interface polling. [CPU and RAM validation](docs/gearmulator-2.2.28.md#jp-8000-input-resampling-catalogue-sharing-and-interface-polling)
- Default to the 128-pose `cropped` skin for SDK builds. It saves 14.6 MiB of filmstrip cache on MPC One Gen 2 while preserving the original knob poses. `cropped-65` remains available for local builds. [Hardware validation](docs/gearmulator-2.2.28.md#full-128-pose-mpc-validation)
- Extend `JE_PROFILE` with per-ASIC CPU samples and counts of native frames, interpreted frames, and compile requests.
