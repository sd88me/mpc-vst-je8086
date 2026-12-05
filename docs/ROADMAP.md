# Roadmap

## 1.1.0 release candidate

- The physical Cutoff Q-Link passed after installation of the final SDK ZIP with the corrected 128-pose `cropped` skin. The same test had failed with the earlier `optimized` skin. [Validation record](gearmulator-2.2.28.md#sdk-package-with-the-default-cropped-skin)
- The OpenMPC upgrade preserved files on One Gen 2 firmware 3.10.1.12. The upgraded folder loaded through `VST2 Plugins`. Legacy `Synths` registration failed on that firmware. [Device results](tests/2026-12-05-release-follow-up.md#openmpc-upgrade)
- Repeat Arrange bounce and Audio Mixdown on a Live III with MPC OS 3.10.1 for the [public bounce report](https://github.com/sd88me/mpc-vst-je8086/issues/1). Both workflows have test evidence from One Gen 2.

## Unreleased changes

- The combined ARM64 build with the `reference` skin passed physical pad recall and Cutoff Q-Link movement on One Gen 2 in ticket 85. Preset recall, automation, Arrange bounce and reopening passed in ticket 83. [Combined results](tests/2026-12-05-release-follow-up.md#combined-changes)
- Verify physical Q-Links and affected controls with the corrected `shared` and `compact` skins before offering them as release profiles.
