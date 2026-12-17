# Grand Theft Auto: San Andreas — New Nintendo 3DS

Native port of _Grand Theft Auto: San Andreas_ (PC US 1.0) to the **New Nintendo 3DS**, **New Nintendo 3DS XL**, and **New Nintendo 2DS XL**.

This repository builds the reusable game code (`src/`), RenderWare 3.6 (`src/RenderWare/`), and vendored libraries (`thirdparty/`) natively for ARM11/VFP (`devkitARM`, `libctru`, `citro3d`, `mbedtls`), with native platform, renderer, audio, streaming, and persistence backends under [`port/3ds/`](port/3ds/).

- **New 3DS hardware only:** Old Nintendo 3DS, Old 3DS XL, and Old 2DS consoles are not supported. The port installs as a `.cia` title (`Title ID 000400000F8A5A00`, product code `CTR-P-SA3D`) and requires the extra memory, faster multi-core CPU, and C-Stick / `ZL` / `ZR` controls of New 3DS hardware.
- **No game assets included:** No game files are distributed in this repository; a downgraded **PC US 1.0** installation of _Grand Theft Auto: San Andreas_ is required.
- **Repository lineage:** Downstream fork of [Almamu/sa_modern](https://github.com/Almamu/sa_modern). Branch `main` carries the verified New Nintendo 3DS port; branch `upstream` tracks `Almamu/sa_modern` `main`. Desktop builds (Windows, Linux, macOS) remain intact in the tree alongside `port/3ds/`.

## Screenshots

![](docs/screenshots/01-las-venturas-sunset-flight.png) ![](docs/screenshots/02-vinewood-sign-dodo.png)

![](docs/screenshots/03-grove-street.png) ![](docs/screenshots/04-police-chase-action.png)

![](docs/screenshots/05-menu-display-hud.png) ![](docs/screenshots/06-menu-graphics.png)

## What changed for New 3DS

Running a full PC open-world engine on New Nintendo 3DS hardware required substantial changes across rendering, threading, asset caching, memory management, audio, and UI:

- **Native 3DS renderer and GPU work:** Replaced the PC graphics backend with a native 3DS renderer featuring hardware character skinning, mesh and vehicle batching, hot texture caching in fast GPU memory, and tuned visual effects (bloom, shadows, reflections, particles, and water) for the handheld GPU.
- **Multi-core CPU support:** Added multi-core offloading across the extra New 3DS CPU cores for world rendering preparation, character skinning, audio mixing and decoding, asset streaming from the SD card, and background cache generation.
- **Pre-converted textures and runtime caches:** Converted all game textures into a native 3DS format (`textures.cache`) to eliminate in-game decoding stalls and shrink memory usage (on-console conversion **TAKES APPROXIMATELY 8.4–14 HOURS ON HARDWARE**, so precomputing with [`texcache-convert`](docs/02-texcache-convert.md) on PC, macOS, or Linux is strongly recommended). Additional caches store pre-processed map geometry, collision bounds, and assembled player outfits to speed up loading and streaming.
- **Frame limiter and display modes:** Changed the frame limiter to `30` FPS and `20` FPS modes, added hardware Stereoscopic 3D support, added an optional high-detail `800×240` 2D top-screen mode, and added independent top and bottom screen brightness controls.
- **Dual-screen layout and handheld controls:** Moved the map, HUD layouts, touch shortcuts, aircraft flight instruments (horizon, altimeter, airspeed, landing gear), and menu option descriptions onto the bottom screen, paired with a PlayStation 2-style New 3DS control scheme using the C-Stick, `ZL`, and `ZR`.
- **Memory and streaming rework:** Rebuilt asset streaming, texture eviction, and memory pools to keep long multi-city sessions stable within the New 3DS RAM budget and SD card file-handle limits.
- **Audio and storage reliability:** Built a native 3DS audio backend (with an automatic built-in OpenDSP fallback if `dspfirm.cdc` is missing) that prioritizes radio and dialogue over background disk activity, plus power-loss-safe saving for unified `sa.ini` settings and PC-compatible save slots.
- **Console integration:** Added safe HOME Menu suspend/exit handling, sleep-mode support, and an in-game updater for official releases.

## Requirements

1. **Console:** New Nintendo 3DS, New Nintendo 3DS XL, or New Nintendo 2DS XL running custom firmware (such as Luma3DS).
2. **DSP firmware (recommended, optional):** `sdmc:/3ds/dspfirm.cdc` on the SD card, dumped once on the console via Luma3DS Rosalina (`L + Down + Select` → `Miscellaneous options` → `Dump DSP firmware`, or using the `DSP1` homebrew app). Preferred when present; if absent, the port automatically loads the bundled BSD-2-Clause OpenDSP firmware for audio output.
3. **SD space:** At least `6 GiB` free on a FAT32 SD card (`4.64 GiB` across the 407 clean PC 1.0 asset files, plus `698.96 MiB` for `textures.cache`, runtime caches, configuration, and saves).
4. **PC US 1.0 game data:** A downgraded **PC US 1.0** copy of _Grand Theft Auto: San Andreas_ (`1.01`, Rockstar Games Launcher, and un-downgraded Steam installs are not supported directly). Expected baseline digests:

| File | Purpose | Expected Identifier |
| --- | --- | --- |
| `data/script/main.scm` | Verified 1.0 script | SHA-256 `601def3baae766ce6a23e2f0b9b48f6b33c9a64e2fc32eb4f22ddea8b868b0fa` |
| `data/script/script.img` | Verified 1.0 script image | SHA-256 `582b2ad47aafa9867238aff2d2b07cce5cc85496612157e759a4f25aa9e83187` |
| `audio/CONFIG/TrakLkup.dat` | Verified after downgrade patch | MD5 `78c9a387cd645327f40db34cddb4f54e` |
| `gta_sa.exe` | Full PC 1.0 baseline check only (do not copy to SD) | MD5 `170b3a9108687b26da2d8901c6948a18` |

## Quick setup

Follow the five guides in order:

1. [Downgrade to clean PC 1.0 (`01-downgrade-pc-1.0.md`)](docs/01-downgrade-pc-1.0.md) — Downgrade the game files and verify baseline digests using either option:
   - **GUI:** [xxanqw/gtasa-open-downgrader](https://github.com/xxanqw/gtasa-open-downgrader) (Windows/Linux, Steam) — graphical interface.
   - **CLI (command-line interface — no GUI; run from a terminal or command prompt):** [haritos90/gta-sa-multiplatform-downgrader](https://github.com/haritos90/gta-sa-multiplatform-downgrader) (`--3ds`, Windows/macOS/Linux, Rockstar Games Launcher and Steam).
2. [Offline texture cache conversion (`02-texcache-convert.md`)](docs/02-texcache-convert.md) — Precompute `textures.cache` on Windows, macOS, or Linux with prebuilt [`texcache-convert`](https://github.com/haritos90/gta-sa-3ds-texcache-convert/releases) binaries using the built-in interactive guided terminal mode (double-click on Windows or run `./texcache-convert` — no GUI window, zero command syntax, auto-detected folder suggestions, and a live progress bar with ETA) or command-line usage (strongly recommended: console generation **TAKES APPROXIMATELY 8.4–14 HOURS ON HARDWARE**).
3. [SD card game data layout (`03-game-data.md`)](docs/03-game-data.md) — Copy PC US 1.0 folders and `textures.cache` onto the SD card and review the `sdmc:/3ds/gtasa/` tree and `user/sa.ini`.
4. [Install and update on New Nintendo 3DS (`04-install-cia.md`)](docs/04-install-cia.md) — Install the `.cia` title via FBI Remote Install QR code or local `.cia`, dump optional `dspfirm.cdc`, and apply in-menu or custom-CIA updates.
5. [Transfer PC 1.0 save games (`05-save-transfer.md`)](docs/05-save-transfer.md) — Optional copy of unmodified `GTASAsf1.b`–`GTASAsf8.b` saves between PC and `sdmc:/3ds/gtasa/user/`.

### SD card layout summary

Copy `anim/`, `audio/`, `data/`, `models/`, `text/`, and `stream.ini` (plus `gta3.ini` if present) from a verified clean PC US 1.0 tree into `sdmc:/3ds/gtasa/`, and copy the precomputed `textures.cache` to `sdmc:/3ds/gtasa/texcache/textures.cache`. Exclude `movies/`, downgrade backups (`*.jpb`, `*.bak`, `*.orig`, `*.old`, `*~`), `gta_sa.exe`, and PC DLLs.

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
│       └── user/                      # Created at runtime: sa.ini, saves (GTASAsf1.b–GTASAsf8.b), optional cacert.pem
└── cias/
    └── gtasa-3ds-<version>.cia        # Optional staging folder for manual FBI installation
```

### Installing and updating the `.cia` package

- **FBI Remote Install (recommended):** Open [GitHub Releases](https://github.com/haritos90/gta-sa-3ds/releases), launch **FBI** on the console, choose **Remote Install** → **Scan QR Code**, and scan the QR code on the latest release page to install `gtasa-3ds-<version>.cia` directly over Wi-Fi.
- **Manual `.cia` install:** Download `gtasa-3ds-<version>.cia` and `SHA256SUMS` from [GitHub Releases](https://github.com/haritos90/gta-sa-3ds/releases), verify the SHA-256 digest, copy the `.cia` to `sdmc:/cias/`, and install it in FBI.
- **In-menu updates:** Official releases can be checked and applied inside the game via **Main Menu > UPDATE AVAILABLE** or **Options > CHECK FOR UPDATES** (TLS 1.2 with pinned root certificates plus optional `sdmc:/3ds/gtasa/user/cacert.pem`, verified against `SHA256SUMS`, installed via `am:u` with `sdmc:/cias/` fallback). Locally built custom-branded `.cia` packages warn before installing stock updates; rebuild from source to preserve custom title art (see [`docs/04-install-cia.md`](docs/04-install-cia.md)).

### Texture cache (`textures.cache`)

- **Precompute on Windows, macOS, or Linux (strongly recommended):** Download a prebuilt `texcache-convert` archive from [gta-sa-3ds-texcache-convert Releases](https://github.com/haritos90/gta-sa-3ds-texcache-convert/releases) (Windows x64, macOS Apple Silicon `arm64`, or Linux x64), extract it, and run interactive mode (double-click `texcache-convert.exe` on Windows or run `./texcache-convert` on macOS/Linux — zero command syntax required) to generate `textures.cache`, then copy it to `sdmc:/3ds/gtasa/texcache/textures.cache`. See [`docs/02-texcache-convert.md`](docs/02-texcache-convert.md) for step-by-step instructions and command-line flags.
- **On-console fallback:** If `textures.cache` is missing on first launch, the console generates it automatically across Core 2 and Core 0 before entering the menu using the same `medium` (`rg_etc1`) encoder (resumable across interruptions; keep the charger connected). On-console conversion **TAKES APPROXIMATELY 8.4–14 HOURS ON HARDWARE**.

## Default controls

Controls use a fixed PlayStation 2-style layout and are read-only in the Controls menu (`Vehicle Mouse Look` is unbound).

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
| **HOME** | Return to HOME Menu / Exit | Return to HOME Menu | Return to HOME Menu |

## Building from source

### New Nintendo 3DS prerequisites

- `devkitPro`: `3ds-dev` (`devkitARM`, `libctru`, `citro3d`, `picasso`, `bin2s`, `smdhtool`), `3ds-mbedtls`, and `makerom` (for `.cia`)
- `CMake >= 3.16`, `Python 3`, and `git`

### Build the `.cia` package

```sh
cmake -S port/3ds -B build/3ds -DCMAKE_TOOLCHAIN_FILE="$PWD/port/3ds/arm11-toolchain.cmake" -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build/3ds --target gtasa-3ds-cia -j2
```

Outputs are written to `build/3ds/gtasa-3ds-link.cia` and `build/3ds/gtasa-3ds-link.elf`. Pass `-DGTASA_3DS_LTO=ON -DGTASA_3DS_DIAGNOSTICS_SCREEN=OFF -DGTASA_3DS_COUNTERS=OFF -DGTASA_3DS_TEST_HARNESS=OFF` for an optimized production `.cia` build matching GitHub Releases. Use CMake above (`port/3ds/Makefile` builds only the minimal standalone entry stub).

### Building from source with game data

Local `.cia` builds can automatically extract the HOME Menu icon, title banner, and loading tune from a verified PC 1.0 installation directory using [`port/3ds/tools/extract-game-art.py`](port/3ds/tools/extract-game-art.py) and package a rotating double-sided 3D `.bnr` banner via [`port/3ds/tools/banner_3d.py`](port/3ds/tools/banner_3d.py) (Python 3 standard library only; no external `bannertool` required):

```sh
cmake -S port/3ds -B build/3ds-custom -DCMAKE_TOOLCHAIN_FILE="$PWD/port/3ds/arm11-toolchain.cmake" -DCMAKE_BUILD_TYPE=RelWithDebInfo -DGTASA_GAME_DATA_DIR=/path/to/gtasa-1.0
cmake --build build/3ds-custom --target gtasa-3ds-cia -j2
```

- **Default automatic extraction (`-DGTASA_GAME_DATA_DIR=<dir>`):** Extracts `icon.png` (`48×48`, from `models/txd/LOADSCS.txd`), `banner.png` (`256×128`, from `models/txd/LOADSCS.txd`), and `banner.wav` (3-second stereo 16-bit PCM clip from the PC 1.0 loading tune bank in `audio/SFX/GENRL`) into `build/3ds-custom/game-art/` at build time.
- **Individual overrides (combinable with `-DGTASA_GAME_DATA_DIR` or used standalone):**
  - `-DGTASA_CIA_ICON_FILE=/path/to/icon.png` — custom icon PNG (automatically cropped and scaled to `48×48`).
  - `-DGTASA_CIA_BANNER_FILE=/path/to/banner.png` — custom banner PNG (automatically cropped and scaled to `256×128`).
  - `-DGTASA_CIA_AUDIO_FILE=/path/to/banner.wav` — custom banner audio (uncompressed 16-bit mono or stereo PCM WAV; other formats convert via `ffmpeg` when installed).
  - `-DGTASA_TITLE_ART_DIR=/path/to/art-dir` — folder supplying `icon.png`, `banner.png`, and/or `banner.wav` (for example prepared with [`port/3ds/tools/title-art.py`](port/3ds/tools/title-art.py)).
- **Override precedence and HOME Menu icon refresh:** Individual `-DGTASA_CIA_*_FILE` options override `-DGTASA_TITLE_ART_DIR`, which overrides `-DGTASA_GAME_DATA_DIR`, falling back to stock packaging artwork for any unset asset. When rebuilding at the same `port/3ds/VERSION` (such as iterating on artwork or updating between releases), pass `-DGTASA_CIA_VERSION_MICRO=<1..15>` to increment the CIA TMD version so the HOME Menu refreshes its cached icon and banner.
- **Local-only artifacts and updates:** Extracted artwork stays inside the local build directory and is not committed or distributed. Custom-branded builds set `GTASA_3DS_CUSTOM_BRANDING=1` so the in-menu updater warns before applying a GitHub Release update: installing an official release replaces the custom banner, icon, and tune with stock release art, whereas running `git pull` and rebuilding from source with the flags above preserves custom art.

### Host texture cache converter (`texcache-convert`)

The offline PC converter is maintained in its own companion repository, [haritos90/gta-sa-3ds-texcache-convert](https://github.com/haritos90/gta-sa-3ds-texcache-convert). Download prebuilt Windows (x64), macOS (Apple Silicon `arm64`), and Linux (x64) archives from [gta-sa-3ds-texcache-convert Releases](https://github.com/haritos90/gta-sa-3ds-texcache-convert/releases) and follow [`docs/02-texcache-convert.md`](docs/02-texcache-convert.md). Interactive mode (double-click `texcache-convert.exe` on Windows or run `./texcache-convert` in Terminal) requires zero command syntax, auto-detects downgraded PC 1.0 folders (the folder directly containing `models/`, `data/`, and `audio/`), and displays a live progress bar with ETA.

<details>
<summary>Build texcache-convert from source (macOS, Linux, Windows)</summary>

Clone [haritos90/gta-sa-3ds-texcache-convert](https://github.com/haritos90/gta-sa-3ds-texcache-convert) and run the commands below from that repository root (required for Intel Macs or local builds). Replace the concrete example paths with your downgraded PC 1.0 game folder (directly containing `models/`, `data/`, and `audio/`) and a separate output folder (created automatically; **must be outside the game folder**). Do not type `< >` angle brackets; keep `"..."` quotes around any path containing spaces (avoiding a trailing `\` before `"` on Windows; on macOS and Linux, use full paths when quoting because `~` does not expand inside quotes), or drag folders from File Explorer or Finder into the terminal window. Omit both paths to launch interactive mode.

- **macOS / Linux:**

```sh
git clone https://github.com/haritos90/gta-sa-3ds-texcache-convert.git
cd gta-sa-3ds-texcache-convert
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j8
./build/texcache-convert ~/gtasa-1.0 ~/gtasa-texcache
```

- **Windows (PowerShell, Visual Studio C++ workload + CMake):**

```powershell
git clone https://github.com/haritos90/gta-sa-3ds-texcache-convert.git
cd gta-sa-3ds-texcache-convert
cmake -S . -B build
cmake --build build --config Release
.\build\Release\texcache-convert.exe "C:\gtasa-1.0" "C:\gtasa-texcache"
```

</details>

### Host and tool tests

```sh
cmake -S port/3ds/tests -B build/3ds-host-tests -DCMAKE_BUILD_TYPE=Debug
cmake --build build/3ds-host-tests -j2
ctest --test-dir build/3ds-host-tests --output-on-failure
python3 -m unittest discover -s port/3ds/tests -p 'test_*.py'
```

## Desktop builds (Windows, Linux, macOS)

<details>
<summary>Show desktop build instructions (Windows, Linux, macOS, and data tools)</summary>

Upstream desktop builds remain supported in the same source tree alongside `port/3ds/`.

<details>
<summary>Linux (i386, x86-64, aarch64)</summary>

- **Compiler requirement:** **Clang** is required (`CC=clang CXX=clang++`); GCC rejects four units in `src/` that rely on delayed template instantiation.
- **Nix shell (reproducible toolchain and dependencies):**
  - `i386` (default): `nix-shell nix/linux-port-shell.nix --run 'cmake -S port/linux -B build/linux && cmake --build build/linux'`
  - `x86-64`: `nix-shell nix/linux-port-shell.nix --arg x64 true --run 'cmake -S port/linux -B build/linux64 -DGTASA_PORT_ARCH=x86_64 && cmake --build build/linux64'`
  - `aarch64` (cross-compiled): `nix-shell nix/linux-port-shell.nix --arg arm64 true --run 'cmake -S port/linux -B build/linux-arm64 -DCMAKE_TOOLCHAIN_FILE=$PWD/port/linux/cmake/aarch64-linux-gnu.cmake && cmake --build build/linux-arm64'`
- **Distribution packages:**
  - **Debian / Ubuntu (`i386`):** run `sudo dpkg --add-architecture i386 && sudo apt update`, install `gcc-multilib g++-multilib clang cmake pkg-config libsdl2-dev:i386 libgles-dev:i386 libegl-dev:i386 libgl1-mesa-dri:i386 libopenal-dev:i386 libvorbis-dev:i386 libogg-dev:i386 libavcodec-dev:i386 libavformat-dev:i386 libswscale-dev:i386` (plus optional `libvulkan-dev:i386 libshaderc-dev:i386 mesa-vulkan-drivers:i386` for Vulkan), and export `CC=clang CXX=clang++ PKG_CONFIG_LIBDIR=/usr/lib/i386-linux-gnu/pkgconfig:/usr/share/pkgconfig` before configuring CMake. For `x86-64`, install the non-`:i386` packages with `g++` instead of multilib and omit `PKG_CONFIG_LIBDIR`.
  - **Fedora (`i686`):** install `glibc-devel.i686 libstdc++-devel.i686 clang cmake SDL2-devel.i686 mesa-libGLES-devel.i686 mesa-libEGL-devel.i686 openal-soft-devel.i686 libvorbis-devel.i686 libogg-devel.i686` (plus optional FFmpeg and Vulkan `.i686` packages).
  - **Arch (`[multilib]` enabled):** install `lib32-glibc lib32-gcc-libs clang cmake lib32-sdl2-compat lib32-mesa lib32-libglvnd lib32-openal lib32-libvorbis lib32-libogg lib32-ffmpeg` (plus optional `lib32-vulkan-icd-loader vulkan-headers shaderc` for Vulkan).
- **CMake build and options:** Run `cmake -S port/linux -B build/linux && cmake --build build/linux` to produce `build/linux/gta_sa` and `gta_sa.symbols.txt`. Cross-compile for `aarch64` with `-DCMAKE_TOOLCHAIN_FILE="$PWD/port/linux/cmake/aarch64-linux-gnu.cmake"` (and `-DGTASA_AARCH64_SYSROOT=<sysroot>` outside the Nix shell if not using the system cross sysroot). Key options:
  - `-DGTASA_PORT_ARCH=i386|x86_64|aarch64`
  - `-DGTASA_PORT_WINDOW=auto|sdl2|headless`
  - `-DGTASA_PORT_RENDERER=auto|gles2|null`
  - `-DGTASA_PORT_VULKAN=auto|on|off`
  - `-DGTASA_PORT_AUDIO=auto|openal|null`
  - `-DGTASA_PORT_USERTRACKS=auto|ffmpeg|null`
  - `-DGTASA_PORT_MOVIES=auto|ffmpeg|null`
- **Runtime flags and configuration:**
  - `--data <dir>` (or `--data=<dir>`) and `GTASA_DATA`: locate the PC 1.0 game data directory (otherwise the current working directory is used).
  - `--diagnose`: print SDL, OpenGL ES, EGL, and Vulkan driver diagnostics and exit without game files.
  - `GTASA_USER_DIR=<dir>`: override the user directory (defaults to `$XDG_DATA_HOME/gtasa-pc` or `~/.local/share/gtasa-pc`) holding saves, `sa.ini` (imported once from legacy `gta_sa.set` and `settings.ini`), `User Tracks/`, and crash or hang reports.
  - `GTASA_RENDERER=gles2|vulkan`: preselect OpenGL ES 2 or Vulkan in the startup dialog.
  - `GTASA_PORT_WINDOWED=1`: force windowed mode at the active resolution for that run (desktop builds default to fullscreen).
  - `SkipIntro=1` under `[Game]` in `sa.ini`: skip intro movies and startup titles straight into loading.
  - `gamecontrollerdb.txt` in the user directory: add or override SDL2 controller mappings (omit any `platform:` field).

</details>

<details>
<summary>macOS (arm64, x86-64, universal .app)</summary>

- **Prerequisites:** Xcode Command Line Tools and Homebrew packages:

```sh
brew install cmake pkgconf sdl2 openal-soft ffmpeg libvorbis libogg shaderc spirv-cross
```

- **Build `.app`:**

```sh
cmake -S port/linux -B build/macos -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build/macos -j8
```

This produces `build/macos/gtasa-pc.app` with Homebrew dynamic libraries copied into `Contents/Frameworks` and signed ad hoc. Pass `-DCMAKE_OSX_ARCHITECTURES=arm64` or `x86_64` to target a specific slice, or `-DGTASA_MACOS_BUNDLE_LIBS=OFF` to sign without bundling libraries.

- **Universal `.app`:** Build the `arm64` and `x86_64` bundles separately and join them with `python3 port/macos/tools/make-universal.py arm64/gtasa-pc.app x86_64/gtasa-pc.app gtasa-pc.app`.
- **Metal runtime behavior:** Uses Metal (`rq/metal`) with runtime GLSL-to-SPIR-V-to-MSL compilation and background shader precompilation, launching directly without a renderer selector dialog. Launching from Finder opens an AppKit folder picker (`NSOpenPanel`) on first run to locate and remember the PC 1.0 data folder (`--data` and `GTASA_DATA` also work from Terminal). User data (`saves`, `sa.ini`, `gamecontrollerdb.txt`) is stored in `~/Library/Application Support/gtasa-pc` (or `$GTASA_USER_DIR`). Set `Windowed=1` under `[Port]` in `sa.ini` or `GTASA_PORT_WINDOWED=1` for windowed mode.

</details>

<details>
<summary>Windows (x86, x64)</summary>

- **Prerequisites:** Visual Studio 2019–2026 (Community or later) with the **Desktop development with C++** workload and a Windows 10 or 11 SDK, Python 3.8+ (for `tools/windows.py`), and an internet connection on the first build to download and SHA-256-verify prebuilt D3DX9, OpenAL Soft, SDL2, and FFmpeg archives into `build/windows-libs/`.
- **Command-line build:** Run `python tools/windows.py --arch x86` or `python tools/windows.py --arch x64` to produce `build/windows-<arch>/gta_sa.exe`, PDB/symbols files, and runtime DLLs.
- **Visual Studio build:** Open `ide/vs2025/gtasa.sln`, choose the `Normal` configuration for `Win32` or `x64`, and build (`build/ide/vs2025/<platform>/`).
- **Running:** Copy `gta_sa.exe` and its DLLs (`D3DX9_43.dll`, `OpenAL32.dll`, `SDL2.dll`, and the FFmpeg DLLs) into the PC 1.0 game directory, then choose Direct3D 9, OpenGL, or Vulkan in the startup dialog.

</details>

<details>
<summary>Scripts and data tools</summary>

- `python3 tools/build-scm.py` — build the script compiler submodule and compile `scm/sources` into `build/scm/main.scm` and `build/scm/script.img` (`--base`, `--check`).
- `python3 tools/data-files.py` — verify PC 1.0 data/text baselines (`--check`), list applied data fixes (`--fixes`), or stage fixed data files and `.gxt` tables (`--stage <dir>`).
- `python3 tools/gxt.py` — decompile, compile, build, and hash `.gxt` localization tables (`decompile`, `compile`, `build`, `hash`).

</details>

</details>

## Contributing

Pull requests target `main` (New Nintendo 3DS port). Decompilation matching fixes belong upstream in [Almamu/gtasa-windows-matching](https://github.com/Almamu/gtasa-windows-matching) and desktop changes upstream in [Almamu/sa_modern](https://github.com/Almamu/sa_modern). See [`CONTRIBUTING.md`](CONTRIBUTING.md) for code provenance, portability, and verification rules.

## Licence

The project source code (`src/`, `port/`, `tools/`, build configuration, and documentation) is free software under the [GNU General Public License, version 3](LICENSE) or later.

Third-party libraries and headers in `thirdparty/` and Windows build-time dependencies remain under their upstream licences:

| Component | Source / Origin | Licence |
| --- | --- | --- |
| `zlib-1.1.3` | `thirdparty/zlib-1.1.3` | zlib License |
| `libpng-1.0.12` | `thirdparty/libpng-1.0.12` | libpng License |
| `jpeg-6b` | `thirdparty/jpeg-6b` | IJG License |
| `libogg-1.3.6` | `thirdparty/libogg-1.3.6` | BSD-3-Clause |
| `libvorbis-1.3.7` | `thirdparty/libvorbis-1.3.7` | BSD-3-Clause |
| `rg_etc1` `1.04` | `thirdparty/rg_etc1` | zlib License |
| `OpenDSP` `v1.3.1` | `thirdparty/opendsp` | BSD-2-Clause |
| Khronos GLES2 / EGL headers | `thirdparty/khronos` | MIT (`gl2.h`, `gl2ext.h`, `khrplatform.h`), Apache-2.0 (`gl2platform.h`, `egl.h`, `eglplatform.h`) |
| Vulkan Headers `1.4.357` | `thirdparty/vulkan-headers-1.4.357` | Apache-2.0 OR MIT |
| SilentPatch fixes | `thirdparty/silentpatch/LICENSE` (plain-source PC bug fixes) | MIT License |
| D3DX9 `9.29.952.8` (Windows prebuilt) | `Microsoft.DXSDK.D3DX` (`build/windows-libs/d3dx`) | Microsoft DirectX Redistributable License |
| OpenAL Soft `1.25.2` (Windows prebuilt) | `openal-soft.org` (`build/windows-libs/openal-soft`) | LGPL-2.1-or-later |
| SDL2 `2.32.10` (Windows prebuilt) | `libsdl.org` (`build/windows-libs/sdl2`) | zlib License |
| FFmpeg (`8.1.4` x64, `6.0` x86 Windows prebuilt) | `FFmpeg-Builds` (`build/windows-libs/ffmpeg-*`) | LGPL-3.0-or-later |

_Grand Theft Auto: San Andreas_ and its game executables, scripts, audio, textures, and assets belong to Rockstar Games and Take-Two Interactive. No game files are included in this repository; a copy of the PC 1.0 game is required to run any build. This is an unofficial community project and is not affiliated with, endorsed by, or supported by Rockstar Games, Take-Two Interactive, or Nintendo.
