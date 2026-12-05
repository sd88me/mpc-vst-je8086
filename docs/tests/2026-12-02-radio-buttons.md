# JE-8086 radio button skin validation

The Windows graphics run compared the reference with the local `tools/skin_pages.py` change on base `194f20c`. Both states of each radio choice were composited from the generated assets and checked against the reference. The recorded comparison covered 43 choices and 14 previews.

| Case | Status | Observation |
| --- | --- | --- |
| UI-01 | Pass, generated artwork | Graphics footprint changed from 94,408,612 to 93,126,884 bytes in the offline comparison, a reduction of 1,281,728 bytes. |
| UI-02 | Pass, SDK assets | SDK validation on the generated candidate reported zero errors and zero warnings. The Q-Link map was byte-identical. |
| UI-02 | Not run on the MPC application | The archived comparison ran on Windows. Touch hitboxes and physical Q-Links were outside this run. |

Candidate TUI SHA-256 `1c6dfe47afb2e660df79624d0d82eca58b3057363158b14b5239367942ff6fe1`. Reference and candidate Q-Links SHA-256 `73c561c3adc1a0795fd4bd8f057915db696d9d09a87c9887115bfdadc7ecf59c`. Source records are `buttons.txt`, `sdk.txt` and `sha256.txt` from the workspace graphics run `2026-12-02-verification-01`. The byte count describes the generated graphics comparison. The MPC cache has its own measurement.
