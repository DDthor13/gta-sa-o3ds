# Grand Theft Auto: San Andreas — New Nintendo 3DS

Native **alpha** port of _Grand Theft Auto: San Andreas_ (PC 1.0) to the **New Nintendo 3DS**, **New Nintendo 3DS XL**, and **New Nintendo 2DS XL**.

This repository builds the reusable game code (`src/`), RenderWare 3.6 (`src/RenderWare/`), and vendored libraries (`thirdparty/`) natively for ARM11/VFP (`devkitARM`, `libctru`, `citro3d`, `mbedtls`), with native platform, renderer, audio, streaming, and persistence backends under [`port/3ds/`](port/3ds/).

- **New 3DS hardware only:** Old Nintendo 3DS, Old 3DS XL, and Old 2DS consoles are not supported. Startup requires at least `69 MiB` of application memory, the `804 MHz` L2-cached ARM11 CPU, Core 2 worker access, and C-Stick / `ZL` / `ZR` controls.
- **No game assets included:** No game files are distributed in this repository; a downgraded **PC 1.0** installation of _Grand Theft Auto: San Andreas_ is required.
- **Repository lineage:** Downstream fork of [Almamu/sa_modern](https://github.com/Almamu/sa_modern). Branch `main` carries the verified New Nintendo 3DS port; branch `upstream` tracks `Almamu/sa_modern` `main`. Desktop builds (Windows, Linux, macOS) remain intact in the tree alongside `port/3ds/`.

## Status

Port version `0.1.0` ([`port/3ds/VERSION`](port/3ds/VERSION)) is in **alpha**.

### Working today

- **Menus and system:** Title and main menu, New Game, Save/Load/Delete, Pause menu, unstretched `400×240` frontend UI, hardware display brightness ramp, and native on-console texture cache conversion progress screens.
- **Streaming open world and gameplay:** Streaming open world, combat, vehicles, and player outfit caching.
- **Hardware-accelerated PICA200 rendering:** `400×240` top-screen rendering via `citro3d` with GPU vertex skinning, day/night vertex color blending, fog, lighting, vehicle environment and specular passes, sky/clouds/water, grass, coronas, shadows, screen post-effects, and optional effect toggles under `OPTIONS > DISPLAY SETUP > ADVANCED > VISUAL EFFECTS` (bloom/radiosity, player shadow, ped fragment lighting, stencil shadows, world reflections, high-quality vehicle/effects textures, and GPU skinning).
- **NDSP audio:** `32728 Hz` NDSP stereo software mixer (`23` SFX channels plus streamed Vorbis music and dialogue) with automatic silent fallback if `dspfirm.cdc` is absent.
- **PC-compatible saves:** PC-compatible 32-bit saves (`GTASAsf1.b`–`GTASAsf8.b`), `gta_sa.set`, and `settings.ini` with FAT-safe atomic backup recovery.
- **In-menu GitHub Releases auto-updater:** Built-in HTTPS updater (`Main Menu > UPDATE AVAILABLE` and `Options > CHECK FOR UPDATES`) with SemVer comparison and SHA-256 verification for both `.3dsx` and `.cia` packages.

### Known limitations

- **Performance tuning ongoing:** Dense urban and heavy-traffic areas (such as Los Santos Market and the Las Venturas Strip) are still being optimized.
- **Audio tuning and unsupported features:** Real-console audio and radio underrun tuning under sustained gameplay is ongoing. EAX hardware reverb, custom User Tracks, and FMV cutscenes (`Logo.mpg`, `GTAtitles.mpg`) are unsupported.
- **Visual omissions:** Expensive optional visual effects default to off under `OPTIONS > DISPLAY SETUP > ADVANCED > VISUAL EFFECTS`, and offscreen mirror render targets are not drawn.
- **Controls and HOME stability:** Control mapping is read-only in the Controls menu (`Vehicle Mouse Look` is unbound). Pressing `HOME` after extended play sessions has triggered a HOME Menu crash on hardware.

## Requirements

1. **Console:** New Nintendo 3DS, New Nintendo 3DS XL, or New Nintendo 2DS XL running custom firmware (such as Luma3DS).
2. **DSP firmware:** `sdmc:/3ds/dspfirm.cdc` on the SD card (required for NDSP audio output; without it, the game runs muted).
3. **SD space:** At least `6 GiB` free on a FAT32 SD card (`4.64 GiB` across the 407 clean PC 1.0 asset files, plus `698.96 MiB` for `textures.cache`, saves, and runtime caches).
4. **PC 1.0 game data:** A downgraded **PC 1.0** copy of _Grand Theft Auto: San Andreas_ (`1.01`, Rockstar Games Launcher, and un-downgraded Steam installs are not supported directly). Expected file hashes:

| File | Purpose | Expected Identifier |
| --- | --- | --- |
| `gta_sa.exe` | Baseline check only (do not copy to SD) | MD5 `170b3a9108687b26da2d8901c6948a18` |
| `data/script/main.scm` | Verified 1.0 script | SHA-256 `601def3baae766ce6a23e2f0b9b48f6b33c9a64e2fc32eb4f22ddea8b868b0fa` |
| `data/script/script.img` | Verified 1.0 script image | SHA-256 `582b2ad47aafa9867238aff2d2b07cce5cc85496612157e759a4f25aa9e83187` |
| `audio/CONFIG/TrakLkup.dat` | Verified after downgrade patch | MD5 `78c9a387cd645327f40db34cddb4f54e` |

## Installation

### 1. Copy PC 1.0 game files to the SD card

Copy `anim/`, `audio/`, `data/`, `models/`, `text/`, and `stream.ini` (plus `gta3.ini` if present) from the clean PC 1.0 installation into `sdmc:/3ds/gtasa/`. Exclude any downgrade backup files (`*.jpb`, `*.bak`, `*.orig`, `*.old`, `*~`) and do not copy `gta_sa.exe` or PC DLLs.

```text
sdmc:/
├── 3ds/
│   ├── dspfirm.cdc                    # Required on hardware for audio output
│   ├── gtasa-3ds.3dsx                 # Optional .3dsx executable (requires >= 69 MiB memory grant)
│   └── gtasa/
│       ├── anim/                      # Copied from PC 1.0 install
│       ├── audio/                     # Copied from PC 1.0 install
│       ├── data/                      # Copied from PC 1.0 install
│       ├── models/                    # Copied from PC 1.0 install
│       ├── text/                      # Copied from PC 1.0 install
│       ├── stream.ini                 # Copied from PC 1.0 install (plus optional gta3.ini)
│       ├── texcache/
│       │   └── textures.cache         # Optional precomputed or console-generated ETC1 cache (~699 MiB)
│       ├── cache/                     # Created at runtime: collision.cache, player/<hash>.cache
│       └── user/                      # Created at runtime: saves (GTASAsf1-8.b), settings.ini, gta_sa.set
└── cias/
    └── gtasa-3ds.cia                  # Recommended CIA package (Title ID 000400000F8A5A00)
```

### 2. Choose `.cia` (recommended) or `.3dsx`

- **`.cia` (recommended):** Copy the `.cia` release (`Title ID 000400000F8A5A00`, product code `CTR-P-SA3D`) to `sdmc:/cias/` and install it with FBI. Installing as a title grants full `124 MiB` `SystemModeExt` memory, `804 MHz` clock with L2 cache, and Core 2 access.
- **`.3dsx`:** Place at `sdmc:/3ds/gtasa-3ds.3dsx` (or `sdmc:/3ds/<folder>/<name>.3dsx`) and launch only under an environment providing at least `69 MiB` of application memory. Standard `64 MiB` Homebrew Launcher takeovers halt at startup with `"Not enough memory to start. ... Launch the installed title. The .3dsx start has too little memory."`

### 3. Texture cache (`textures.cache`)

- **Option A — Precompute on a PC (faster, identical `medium` ETC1 quality):** Build `texcache-convert` from [`port/3ds/tools/texcache/`](port/3ds/tools/texcache/) and generate `textures.cache` (`3,654` dictionaries / `32,431` textures, `698.96 MiB`) using the default `medium` (`rg_etc1`) ETC1 encoder, then copy `textures.cache` to `sdmc:/3ds/gtasa/texcache/textures.cache`. Produces byte-identical native texture payloads and the exact same visual quality as on-console generation, significantly faster.
- **Option B — Generate on console (same `medium` ETC1 quality, longer one-time run):** If `textures.cache` is missing on first launch, the console automatically builds it across Core 2 and Core 0 before starting the game using the same `medium` (`rg_etc1`) ETC1 encoder, producing byte-identical native texture payloads and identical quality to Option A (approximately `8.4–14` hours on hardware; keep the charger connected). Progress is saved safely per entry and resumes automatically after interruption.

### Updating installed builds

Releases published on [GitHub Releases](https://github.com/haritos90/gta-sa-3ds/releases) can be applied directly inside the game menu via **Main Menu > UPDATE AVAILABLE** or **Options > CHECK FOR UPDATES** (pinned TLS 1.2 root certificates plus optional `sdmc:/3ds/gtasa/user/cacert.pem`, verified against the release `SHA256SUMS`). `.3dsx` builds atomically replace the launched `.3dsx` (fallback `sdmc:/3ds/gtasa-3ds.3dsx`); `.cia` builds install directly via `am:u` (or stage to `sdmc:/cias/` on fallback).

## Default controls

Controls use a fixed PlayStation 2-style layout and are currently read-only in the Controls menu (`Vehicle Mouse Look` is unbound).

| New 3DS Input | Menus / System | On Foot | In Vehicle |
| --- | --- | --- | --- |
| **Circle Pad** | Navigate menus | Move | Steer, lean |
| **C-Stick** | — | Camera rotation, 1st-person look | Camera rotation, turret, special-vehicle vertical control |
| **A** | Confirm, Skip cutscene | Sprint, Sniper zoom out | Accelerate |
| **B** | Back (Map: Set waypoint) | Fire | Fire |
| **X** | — | Jump, Sniper zoom in | Brake, reverse |
| **Y** | Map: Leave screen | Enter vehicle | Exit vehicle |
| **L** | — | Answer phone, Alt fire, Center camera | Alt fire |
| **R** | — | Lock target | Handbrake |
| **ZL / ZR** | — | Previous / next weapon, Cycle target | Look left / right |
| **ZL + ZR** | — | — | Look behind |
| **D-Pad Up / Down** | Navigate menus | Group forward / back | Next / previous radio station |
| **D-Pad Right / Left** | Navigate menus | Conversation yes / no | Conversation yes / no (Right: Trip skip) |
| **SELECT** (on release) | — | Change camera view | Change camera view |
| **SELECT + L** | — | Crouch | Horn |
| **SELECT + R** | — | Look behind | Toggle sub-mission / landing gear |
| **SELECT + D-Pad Up** | — | Walk | — |
| **SELECT + D-Pad Down** | — | — | Skip user radio track _(stubbed)_ |
| **START** | Unpause / Confirm | Pause menu | Pause menu |
| **HOME** | Return to HOME Menu / Exit | _(Known crash after long play)_ | _(Known crash after long play)_ |

## Building from source

### New Nintendo 3DS prerequisites

- `devkitPro`: `devkitARM`, `libctru`, `citro3d`, `3ds-mbedtls`, `picasso`, `bin2s`, `3dsxtool`, `smdhtool`, `makerom` (for `.cia`), and optional `bannertool` (for custom CIA banners)
- `CMake >= 3.16`, `Python 3`, and `git`

### Build `.elf`, `.3dsx`, and `.cia`

```sh
cmake -S port/3ds -B build/3ds -DCMAKE_TOOLCHAIN_FILE="$PWD/port/3ds/arm11-toolchain.cmake" -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build/3ds --target gtasa-3ds-link -j2
cmake --build build/3ds --target gtasa-3ds-cia -j2
```

Outputs are written to `build/3ds/gtasa-3ds-link.elf`, `build/3ds/gtasa-3ds-link.3dsx`, and `build/3ds/gtasa-3ds-link.cia`. Optional `-DGTASA_TITLE_ART_DIR=<dir>` supplies custom `icon.png`, `banner.png`, and `banner.wav` (generated with [`port/3ds/tools/title-art.py`](port/3ds/tools/title-art.py)); `-DGTASA_3DS_DIAGNOSTICS_SCREEN=OFF -DGTASA_3DS_COUNTERS=OFF` disables the overlay and performance counter instrumentation. Use CMake above (`port/3ds/Makefile` builds only the minimal standalone entry stub).

### Host texture cache converter (`texcache-convert`)

```sh
cmake -S port/3ds/tools/texcache -B build/3ds-texcache -DCMAKE_BUILD_TYPE=Release
cmake --build build/3ds-texcache -j8
build/3ds-texcache/texcache-convert <GAME_DIR> <OUT_DIR>
```

### Host and tool tests

```sh
cmake -S port/3ds/tests -B build/3ds-host-tests -DCMAKE_BUILD_TYPE=Debug
cmake --build build/3ds-host-tests -j2
ctest --test-dir build/3ds-host-tests --output-on-failure
python3 -m unittest discover -s port/3ds/tests -p 'test_*.py'
```

## Upstream desktop ports and tools

Upstream builds from [Almamu/sa_modern](https://github.com/Almamu/sa_modern) (`upstream` branch) remain supported in the same source tree:

| Target | Build | Output | Documentation |
| --- | --- | --- | --- |
| Windows x86 / x64 | `python tools/windows.py --arch x86` (or `x64`), or `ide/vs2025/gtasa.sln` | `build/windows-<arch>/gta_sa.exe` | [`ide/README.md`](ide/README.md) |
| Linux i386 / x86-64 / aarch64 | `nix-shell nix/linux-port-shell.nix --run 'cmake -S port/linux -B build/linux && cmake --build build/linux'` | `build/linux/gta_sa` | [`docs/linux-port.md`](docs/linux-port.md) |
| macOS arm64 / x86-64 | `cmake -S port/linux -B build/macos -DCMAKE_BUILD_TYPE=RelWithDebInfo && cmake --build build/macos -j8` | `build/macos/gtasa-pc.app` | [`docs/macos-port.md`](docs/macos-port.md#building) |
| Recompiled scripts & data | `python3 tools/build-scm.py`, `python3 tools/data-files.py`, `python3 tools/gxt.py` | `main.scm`, `script.img`, fixed data and `.gxt` | [`tools/README.md`](tools/README.md) |

## Contributing

Pull requests target `main` (New Nintendo 3DS port). Decompilation matching fixes belong upstream in [Almamu/gtasa-windows-matching](https://github.com/Almamu/gtasa-windows-matching) and desktop changes upstream in [Almamu/sa_modern](https://github.com/Almamu/sa_modern). See [`CONTRIBUTING.md`](CONTRIBUTING.md) for code provenance, portability, and verification rules.

## Licence

The project source code (`src/`, `port/`, `tools/`, build configuration, and documentation) is free software under the [GNU General Public License, version 3](LICENSE) or later.

Third-party libraries under `thirdparty/` retain their upstream licences ([`docs/third-party.md`](docs/third-party.md)).

_Grand Theft Auto: San Andreas_ and its game executables, scripts, audio, textures, and assets belong to Rockstar Games and Take-Two Interactive. No game files are included in this repository; a copy of the PC 1.0 game is required to run any build. This is an unofficial community project and is not affiliated with, endorsed by, or supported by Rockstar Games, Take-Two Interactive, or Nintendo.
