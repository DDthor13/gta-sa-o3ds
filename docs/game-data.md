# SD Card Game Data Layout

This guide describes the required storage budget, the PC 1.0 files to copy onto the New Nintendo 3DS SD card, the files to exclude, and the resulting `sdmc:/` directory structure.

## Storage requirements

- A FAT32-formatted SD card with at least `6 GiB` of free space is required.
- Space breakdown: `4.64 GiB` across the 407 clean PC 1.0 asset files, plus `~699 MiB` (`698.96 MiB`) for `textures.cache`, runtime caches (`collision.cache`, `geometry.cache`, player outfit caches), and saves.

## Files to copy

From the verified [PC 1.0 working directory](downgrade-pc-1.0.md), copy the following directories and files into `sdmc:/3ds/gtasa/`:

- `anim/`
- `audio/`
- `data/`
- `models/`
- `text/`
- `stream.ini`
- `gta3.ini` (optional, if present)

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
│   ├── gtasa-3ds.3dsx                 # Optional .3dsx executable (requires >= 69 MiB memory grant)
│   └── gtasa/
│       ├── anim/                      # Copied from PC 1.0 install
│       ├── audio/                     # Copied from PC 1.0 install
│       ├── data/                      # Copied from PC 1.0 install
│       ├── models/                    # Copied from PC 1.0 install
│       ├── text/                      # Copied from PC 1.0 install
│       ├── stream.ini                 # Copied from PC 1.0 install (plus optional gta3.ini)
│       ├── texcache/
│       │   └── textures.cache         # Precomputed or console-generated ETC1 cache (~699 MiB)
│       ├── cache/                     # Created at runtime: collision.cache, geometry.cache, player/<hash>.cache
│       └── user/                      # Created at runtime: saves (GTASAsf1.b–GTASAsf8.b), settings.ini, gta_sa.set
└── cias/
    └── gtasa-3ds-<version>.cia        # Optional staging folder for manual FBI installation
```

The `cache/` and `user/` directories are created automatically at runtime. Create `sdmc:/3ds/gtasa/texcache/` manually if copying a precomputed `textures.cache` before first launch.

## Next steps

- [Offline texture cache conversion (`texcache-convert`)](texcache-convert.md)
- [Install on New Nintendo 3DS](install-cia.md)
- [Transfer PC 1.0 save games](save-transfer.md)
- [Project overview](../README.md)
