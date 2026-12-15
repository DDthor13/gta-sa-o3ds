# Installing on New Nintendo 3DS

This guide covers installing the New Nintendo 3DS engine package and optional DSP audio firmware. No game assets are included in releases; clean PC 1.0 game data must be copied to the SD card separately.

## Hardware prerequisite

- **Supported consoles:** New Nintendo 3DS, New Nintendo 3DS XL, and New Nintendo 2DS XL running custom firmware (such as Luma3DS).
- **Unsupported consoles:** Old Nintendo 3DS, Old Nintendo 3DS XL, and Old Nintendo 2DS models are not supported. Startup requires at least `69 MiB` of application memory, the `804 MHz` L2-cached ARM11 CPU, Core 2 worker access, and C-Stick / `ZL` / `ZR` controls.

## Recommended: FBI Remote Install (QR Code)

Installing the `.cia` title directly via QR code avoids manual SD card transfers for the application package.

1. Connect the console to Wi-Fi.
2. Open [GitHub Releases](https://github.com/haritos90/gta-sa-3ds/releases) on a computer or phone and locate the QR code on the latest release page.
3. Open **FBI** on the console and select **Remote Install** → **Scan QR Code**.
4. Point the console camera at the release QR code and confirm the installation prompt.

Installing as a `.cia` title (Title ID `000400000F8A5A00`, product code `CTR-P-SA3D`) grants the full `124 MiB` `SystemModeExt` memory budget, `804 MHz` clock with L2 cache, and Core 2 access. The release QR code encodes the direct HTTPS URL to `gtasa-3ds-<version>.cia` and works with FBI or any remote installer supporting HTTPS QR links to `.cia` packages.

## Manual `.cia` install

1. Download `gtasa-3ds-<version>.cia` and `SHA256SUMS` from [GitHub Releases](https://github.com/haritos90/gta-sa-3ds/releases).
2. Verify the downloaded `.cia` digest against `SHA256SUMS`:
   - **Windows (PowerShell):** `Get-FileHash gtasa-3ds-<version>.cia -Algorithm SHA256`
   - **macOS:** `shasum -a 256 --ignore-missing -c SHA256SUMS`
   - **Linux:** `sha256sum --ignore-missing -c SHA256SUMS`
3. Copy `gtasa-3ds-<version>.cia` to `sdmc:/cias/` on the SD card.
4. Open **FBI**, navigate to **SD** → **cias**, select `gtasa-3ds-<version>.cia`, and choose **Install and delete CIA** (or **Install CIA**).

## Homebrew `.3dsx` executable

Download `gtasa-3ds-<version>.3dsx`, verify its SHA-256 digest against `SHA256SUMS`, and copy it to `sdmc:/3ds/gtasa-3ds.3dsx` (or `sdmc:/3ds/<folder>/<name>.3dsx`).

The `.3dsx` build is only usable under a launcher environment that grants at least `69 MiB` of application memory. Standard `64 MiB` Homebrew Launcher takeovers halt at startup with an insufficient-memory message; install the `.cia` package instead.

## DSP audio firmware (`dspfirm.cdc`)

Dumping the console's own DSP firmware once is recommended for audio playback:

1. Open the Luma3DS Rosalina menu (`L + Down + Select`).
2. Select **Miscellaneous options** → **Dump DSP firmware** and wait for the confirmation prompt (alternatively, run the `DSP1` homebrew app once).
3. Confirm that `sdmc:/3ds/dspfirm.cdc` exists on the SD card.

The port uses `sdmc:/3ds/dspfirm.cdc` whenever it is present. If `dspfirm.cdc` is absent, the port automatically loads the bundled BSD-2-Clause OpenDSP firmware as a fallback so audio works out of the box, falling back to silent mixing only if DSP initialization still fails.

## In-menu updates

After the initial installation, newer releases published on [GitHub Releases](https://github.com/haritos90/gta-sa-3ds/releases) can be checked and applied directly inside the game via **Main Menu > UPDATE AVAILABLE** or **Options > CHECK FOR UPDATES**.

The updater uses TLS 1.2 (with pinned root certificates plus optional `sdmc:/3ds/gtasa/user/cacert.pem`) and verifies downloads against the release `SHA256SUMS`. `.cia` installations update directly via `am:u` (staging to `sdmc:/cias/` on fallback); `.3dsx` launches atomically replace the running `.3dsx` binary. Custom-branded builds compiled from source with local artwork display an in-menu warning before installing a GitHub Release update because official packages ship stock banner, icon, and audio assets; rebuilding from source preserves custom artwork.

## Next steps

- [Downgrade Rockstar Games Launcher or Steam to clean PC 1.0](downgrade-pc-1.0.md)
- [SD card game data layout](game-data.md)
- [Offline texture cache conversion (`texcache-convert`)](texcache-convert.md)
- [Transfer PC 1.0 save games](save-transfer.md)
- [Project overview](../README.md)
