# OpenDSP v1.3.1 (vendored)

`OpenDSP` provides a clean-room, open-source Nintendo 3DS DSP firmware binary used by the New Nintendo 3DS build (`port/3ds/source/audio_3ds.cpp`) as an automatic fallback when `sdmc:/3ds/dspfirm.cdc` is absent. When `sdmc:/3ds/dspfirm.cdc` is present, libctru loads it first and the bundled fallback is not used. Nothing of it is in the PC, Linux, macOS, or Windows builds.

- **Upstream:** [Cellenseres/OpenDSP](https://github.com/Cellenseres/OpenDSP), release `v1.3.1` at commit `f115ee7564f1d09a3110bda4bdbd70a8d4cb7a63`.
- **Taken from:** <https://github.com/Cellenseres/OpenDSP/releases/tag/v1.3.1>, `opendsp.cdc` (`222528` bytes, SHA-256 `0039935e1f4dc4962d7331f557a88c110beea3144276de1a477d4dec71c7e500`) and `LICENSE` from the same commit.
- **Unchanged:** `opendsp.cdc` and `LICENSE`, byte for byte.
- **Origin:** Clean-room open-source DSP firmware implementation targeting the libctru NDSP interface without proprietary DSP firmware binaries or assets.
- **Build integration:** `port/3ds/CMakeLists.txt` embeds `opendsp.cdc` via `bin2s` (`opendsp_cdc`, `opendsp_cdc_size`), and `port/3ds/source/audio_3ds.cpp` registers it with `ndspUseComponent(..., 0xFF, 0xFF)` only if the primary `ndspInit()` call fails.
- **Licence:** BSD-2-Clause, in [`LICENSE`](LICENSE).
