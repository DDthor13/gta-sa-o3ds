# SD Card Game Data Layout

This guide describes the required storage budget, the PC US 1.0 files to copy onto the New Nintendo 3DS SD card, the files to exclude, the `user/sa.ini` configuration file, and the resulting `sdmc:/` directory tree.

In this guide, `sdmc:/` refers to the root of the Nintendo 3DS SD card (for example `E:\` when the SD card mounts as drive `E:` on Windows).

## Storage requirements

- A FAT32-formatted SD card with at least `6 GiB` of free space is required.
- Space breakdown: `4.64 GiB` across the 407 clean PC 1.0 asset files, plus `698.96 MiB` (`~699 MiB`) for `textures.cache`, runtime caches (`collision.cache`, `geometry.cache`, player outfit caches), configuration, and saves.

## Files to copy

From the verified [PC US 1.0 working directory](01-downgrade-pc-1.0.md) (or directly from the `--3ds` output of `gta-sa-multiplatform-downgrader`), copy the following directories and files into `sdmc:/3ds/gtasa/`:

- `anim/`
- `audio/`
- `data/`
- `models/`
- `text/`
- `stream.ini`
- `gta3.ini` (optional, if present)

Generate [`textures.cache`](02-texcache-convert.md) using [gta-sa-3ds-texcache-convert](https://github.com/haritos90/gta-sa-3ds-texcache-convert/releases) into a separate folder on the computer first (for example `C:\gtasa-texcache` on Windows or `~/gtasa-texcache` on macOS/Linux) rather than writing directly to the SD card, then copy the finished `textures.cache` file into `sdmc:/3ds/gtasa/texcache/textures.cache`.

## Files to exclude

Do not copy any of the following to the SD card:

- `gta_sa.exe` (used only for baseline PC 1.0 hash verification on a computer)
- PC dynamic libraries (`*.dll`, such as `eax.dll`, `ogg.dll`, `vorbis.dll`, `vorbisFile.dll`, or DirectX / SDL / OpenAL DLLs)
- Downgrade backup files (`*.jpb`, `*.bak`, `*.orig`, `*.old`, `*~`)
- `movies/` (FMV cutscenes such as `Logo.mpg` and `GTAtitles.mpg` are unsupported on New 3DS and unnecessary on the SD card)
- PC mods, CLEO scripts, ModLoader directories, or ASI plugins

## Directory structure

```text
sdmc:/
├── 3ds/
│   ├── dspfirm.cdc                    # Optional dump via Rosalina or DSP1 (preferred; bundled OpenDSP fallback if absent)
│   └── gtasa/
│       ├── anim/                      # Copied from PC 1.0 install
│       ├── audio/                     # Copied from PC 1.0 install
│       ├── data/                      # Copied from PC 1.0 install
│       ├── models/                    # Copied from PC 1.0 install
│       ├── text/                      # Copied from PC 1.0 install
│       ├── stream.ini                 # Copied from PC 1.0 install (plus optional gta3.ini)
│       ├── texcache/
│       │   └── textures.cache         # Precomputed (recommended) or console-generated ETC1 cache (~699 MiB)
│       ├── cache/                     # Created at runtime: collision.cache, geometry.cache, player/<hash>.cache
│       └── user/                      # Created at runtime: sa.ini, saves (GTASAsf1.b–GTASAsf8.b), User Tracks/, Gallery/, optional cacert.pem
└── cias/
    └── gtasa-3ds-<version>.cia        # Optional staging folder for manual FBI installation
```

The `cache/` and `user/` directories are created automatically at runtime. Create `sdmc:/3ds/gtasa/texcache/` manually before copying a precomputed `textures.cache`.

## Custom radio tracks (`user/User Tracks/`)

The User Track Player radio station supports custom audio files placed in `sdmc:/3ds/gtasa/user/User Tracks/` (including nested subfolders):

- **Supported formats:** `.ogg` (Ogg Vorbis), `.mp3` (MPEG Audio Layer III), and `.wav` (uncompressed 16-bit PCM WAV), both mono and stereo.
- **Minimum duration:** Tracks must be at least 7 seconds long (matching the original PC game).
- **Scanning:** Open `Options` → `Audio` → `User Track Options` → `Scan User Tracks` (or enable `Automatic Media Scan` to scan on startup).
- **Controls:** Select `User Track Player` via the vehicle radio controls or the bottom-screen touch radio picker; press `SELECT + D-Pad Down` in-vehicle to skip to the next custom track.

## Configuration (`user/sa.ini`)

All game and port settings (display, bottom-screen HUD, graphics toggles, audio, controls, and language) are stored in a single plain-text file at `sdmc:/3ds/gtasa/user/sa.ini`.

- **Automatic one-time legacy import:** On first launch when `sdmc:/3ds/gtasa/user/sa.ini` does not yet exist, the port automatically imports existing settings from legacy `user/gta_sa.set` and `user/settings.ini` if present and writes `user/sa.ini`. The legacy files are left untouched on disk; subsequent launches read and write `user/sa.ini` exclusively.
- **Power-loss-safe persistence:** Updates to `user/sa.ini` and save slots use atomic `.tmp` write-through and `.bak` replacement with automatic startup recovery.

## Next steps

- [01 — Downgrade to clean PC 1.0](01-downgrade-pc-1.0.md)
- [02 — Offline texture cache conversion (`texcache-convert`)](02-texcache-convert.md)
- [04 — Install and update on New Nintendo 3DS](04-install-cia.md)
- [05 — Transfer PC 1.0 save games](05-save-transfer.md)
- [Project overview](../README.md)
