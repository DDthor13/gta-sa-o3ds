# Installing and Updating on New Nintendo 3DS

This guide covers installing the New Nintendo 3DS `.cia` title package, dumping optional DSP audio firmware, checking for updates in-game, and updating locally built custom-branded `.cia` packages. No game assets are distributed with releases; clean PC US 1.0 game data must be copied to the SD card separately.

## Hardware prerequisite

- **Supported consoles:** New Nintendo 3DS, New Nintendo 3DS XL, and New Nintendo 2DS XL running custom firmware (such as Luma3DS).
- **Unsupported consoles:** Old Nintendo 3DS, Old Nintendo 3DS XL, and Old Nintendo 2DS models are not supported. Startup requires New 3DS `124 MiB` `SystemModeExt` memory, the `804 MHz` L2-cached ARM11 CPU, Core 2 worker access, and C-Stick / `ZL` / `ZR` controls.
- **Installed title only (`.cia`):** The port is packaged and installed as a `.cia` title (Title ID `000400000F8A5A00`, product code `CTR-P-SA3D`), which grants the full `124 MiB` `SystemModeExt` memory budget, `804 MHz` clock with L2 cache, and Core 2 access.

## Primary method: FBI Remote Install (QR Code)

Installing the `.cia` title via FBI Remote Install avoids manual SD card transfers for the application package.

1. Connect the console to Wi-Fi.
2. Open [GitHub Releases](https://github.com/haritos90/gta-sa-3ds/releases) on a computer or phone and locate the QR code on the latest release page.
3. Open **FBI** on the console and select **Remote Install** → **Scan QR Code**.
4. Point the console camera at the release QR code and confirm the installation prompt.

The release QR code encodes the direct HTTPS URL to `gtasa-3ds-<version>.cia` and works with FBI or any remote installer supporting HTTPS QR links to `.cia` packages.

## Manual `.cia` install via FBI

1. Download `gtasa-3ds-<version>.cia` and `SHA256SUMS` from [GitHub Releases](https://github.com/haritos90/gta-sa-3ds/releases).
2. Verify the downloaded `.cia` digest against `SHA256SUMS`:
   - **Windows (PowerShell):** `Get-FileHash gtasa-3ds-<version>.cia -Algorithm SHA256`
   - **macOS:** `shasum -a 256 --ignore-missing -c SHA256SUMS`
   - **Linux:** `sha256sum --ignore-missing -c SHA256SUMS`
3. Copy `gtasa-3ds-<version>.cia` to `sdmc:/cias/` on the SD card.
4. Open **FBI**, navigate to **SD** → **cias**, select `gtasa-3ds-<version>.cia`, and choose **Install and delete CIA** (or **Install CIA**).

## DSP audio firmware (`dspfirm.cdc`)

Dumping the console's own DSP firmware once is recommended for audio playback:

1. Open the Luma3DS Rosalina menu (`L + Down + Select`).
2. Select **Miscellaneous options** → **Dump DSP firmware** and wait for the confirmation prompt (alternatively, run the `DSP1` homebrew app once).
3. Confirm that `sdmc:/3ds/dspfirm.cdc` exists on the SD card.

The port uses `sdmc:/3ds/dspfirm.cdc` whenever it is present. If `dspfirm.cdc` is absent, the port automatically loads the bundled BSD-2-Clause OpenDSP firmware as a fallback so audio works out of the box, falling back to silent mixing only if DSP initialization still fails.

## In-menu updates (`Options > Check for Updates`)

After the initial installation, newer official releases published on [GitHub Releases](https://github.com/haritos90/gta-sa-3ds/releases) can be checked and applied directly inside the game via **Main Menu > UPDATE AVAILABLE** or **Options > CHECK FOR UPDATES**.

The updater uses TLS 1.2 (pinned root certificates plus optional `sdmc:/3ds/gtasa/user/cacert.pem`), compares versions using Semantic Versioning, verifies downloaded packages against the release `SHA256SUMS`, and installs the `.cia` directly via `am:u` (staging to `sdmc:/cias/` on fallback).

## Updating locally built custom-branded `.cia` packages

Builds compiled from source with custom title artwork (`-DGTASA_GAME_DATA_DIR=...`, `-DGTASA_TITLE_ART_DIR=...`, or `-DGTASA_CIA_ICON_FILE=...` / `-DGTASA_CIA_BANNER_FILE=...` / `-DGTASA_CIA_AUDIO_FILE=...`) set `GTASA_3DS_CUSTOM_BRANDING=1`. The in-menu updater warns before applying a GitHub Release update because installing an official `.cia` replaces custom banner, icon, and audio assets with stock release artwork.

To update a custom-branded installation while preserving its HOME Menu icon, banner, and tune:

1. Pull the latest repository changes with `git pull`.
2. Reconfigure and rebuild `--target gtasa-3ds-cia` with the same `-DGTASA_GAME_DATA_DIR=...` or `-DGTASA_CIA_*_FILE=...` flags (see [Building from source with game data](../README.md#building-from-source-with-game-data)).
3. If updating at the same `port/3ds/VERSION` (for example between tagged releases or while changing custom artwork), pass `-DGTASA_CIA_VERSION_MICRO=<1..15>` and increment the micro value so the CIA TMD version increases and the 3DS HOME Menu refreshes its cached icon and banner.
4. Copy the rebuilt `build/3ds-custom/gtasa-3ds-link.cia` to `sdmc:/cias/` and install it over the existing title with **FBI**.

## Next steps

- [01 — Downgrade to clean PC 1.0](01-downgrade-pc-1.0.md)
- [02 — Offline texture cache conversion (`texcache-convert`)](02-texcache-convert.md)
- [03 — SD card game data layout](03-game-data.md)
- [05 — Transfer PC 1.0 save games](05-save-transfer.md)
- [Project overview](../README.md)
