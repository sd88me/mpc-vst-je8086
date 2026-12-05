# JE-8086 shared skin rendering on MPC One Gen 2

Ticket 7 ran on MPC One Gen 2 firmware 3.10.1.12 with the ARM64 module `2e79ec1158056be257e50d3a1f84a8b474ed8f6b0307416391f7c88921ec8d52`. The module came from base revision `ab41b77` with local ESP kernel sharing changes.

| Case | Environment | Result |
| --- | --- | --- |
| UI-02 | MPC application, original `shared` package | Fail. The editor header appeared while the panel and tabs stayed blank. The same loaded module rendered the `cropped` editor. |
| UI-01 | Local, corrected `shared` and `compact` packages | Pass. Strict ARM64 SDK validation produced zero errors and warnings on both packages. The package check verified that only `TUI.json` changed in each ZIP. |
| UI-02 | MPC application, corrected `shared` and `compact` assets | The corrected `shared` editor rendered the Main, Banks, Osc, Filter, Env, Effects, Perform and three Control pages. The corrected `compact` editor rendered 12 distinct pages in the captures, including two Velocity pages. Physical Q-Links were outside this remote run. |
| AUD-05 | MPC application, original `shared` package | Pass. Bounce created a clip at tick 0 with warp enabled. The 22-second stereo 24-bit WAV at 44.1 kHz peaked at −6.01 dBFS. The new track showed signal in the mixer before and after reopening the saved test project, with the instrument track muted and its meter at −∞. |

The fix keeps the same background-band images and binds them directly in each tab. The JE-8086 SDK validation wrapper excludes these noninteractive images from Q-Link rectangle geometry checks. Asset existence, parameter ranges and interactive control checks still use the SDK validator.

| Corrected ARM64 package | SHA-256 |
| --- | --- |
| `JE-8086-1.1.0-shared-skin-fix-arm64.zip` | `5b733640b4534e224b790cfb74a77ff61a7fb04ddceb4e481c33961fd66ee7c1` |
| `JE-8086-1.1.0-compact-skin-fix-arm64.zip` | `5bdc4c19031ab5371d069b225473be8d91846e08004b34ae52a3810dde4a80d1` |

After the run, the original module, `TUI.json` and Q-Link definitions matched their recorded SHA-256 values and the MPC application was active. The proof files and test-only packages are in the shared hardware session `2026-12-05-execution-file`.

## Endurance follow-up

Ticket 40 compared the exact module above with the previous ARM64 build in an isolated 60-second run at 44.1 kHz and 128 frames. Four instances held notes. Both builds reported zero engine dropouts and zero late host cycles, and the audio hashes matched across all four instances. PSS during playback was 54,076 KiB on the reference and 54,468 KiB with the candidate. Unloaded PSS was 17,833 and 16,665 KiB, respectively.

Ticket 48 opened a copy of the source project in the MPC application with the instrument unmuted and its notes and automation repeated across 44 bars. The MPC track and master meters showed stereo signal at bar 1, and the transport reached bar 40 with both peak indicators still visible. Application PSS stayed at 407,192 KiB across the snapshots. This includes the rest of the MPC application. The original module SHA-256 and active service were verified after restoration. Evidence is in the shared hardware session `2026-12-05-perf-qualification-01`.
