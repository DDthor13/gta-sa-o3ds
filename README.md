# Grand Theft Auto: San Andreas — New Nintendo 3DS

Native **alpha** port of _Grand Theft Auto: San Andreas_ (PC 1.0) to the **New Nintendo 3DS**, **New Nintendo 3DS XL**, and **New Nintendo 2DS XL**.

This repository builds the reusable game code (`src/`), RenderWare 3.6 (`src/RenderWare/`), and vendored libraries (`thirdparty/`) natively for ARM11/VFP (`devkitARM`, `libctru`, `citro3d`, `mbedtls`), with native platform, renderer, audio, streaming, and persistence backends under [`port/3ds/`](port/3ds/).

- **New 3DS hardware only:** Old Nintendo 3DS, Old 3DS XL, and Old 2DS consoles are not supported. Startup requires at least `69 MiB` of application memory, the `804 MHz` L2-cached ARM11 CPU, Core 2 worker access, and C-Stick / `ZL` / `ZR` controls.
- **No game assets included:** No game files are distributed in this repository; a downgraded **PC 1.0** installation of _Grand Theft Auto: San Andreas_ is required.
- **Repository lineage:** Downstream fork of [Almamu/sa_modern](https://github.com/Almamu/sa_modern). Branch `main` carries the verified New Nintendo 3DS port; branch `upstream` tracks `Almamu/sa_modern` `main`. Desktop builds (Windows, Linux, macOS) remain intact in the tree alongside `port/3ds/`.

## Status

Port version `0.1.0` ([`port/3ds/VERSION`](port/3ds/VERSION)) is in **pre-public alpha**. Releases on [GitHub Releases](https://github.com/haritos90/gta-sa-3ds/releases) follow Semantic Versioning 2.0.0 starting at `v0.1.0` (incrementing `PATCH` for fixes and `MINOR` for features and optimizations; `1.0.0` is reserved for the first public release, with `MAJOR` increments afterward for breaking changes, stereoscopic 3D completion, or multiplayer) and ship optimized production `.cia` packages (with an FBI Remote Install QR code), `.3dsx` executables, prebuilt Windows/macOS/Linux `texcache-convert` archives, and `SHA256SUMS`.

### Working today

- **Menus and system:** Title and main menu, New Game, Save/Load/Delete, Pause menu, unstretched `400×240` frontend UI, hardware display brightness ramp, and native on-console texture cache conversion progress screens.
- **Streaming open world and gameplay:** Streaming open world, combat, vehicles, and player outfit caching.
- **Hardware-accelerated PICA200 rendering:** `400×240` top-screen rendering via `citro3d` with GPU vertex skinning, day/night vertex color blending, fog, lighting, vehicle environment and specular passes, sky/clouds/water, grass, coronas, shadows, screen post-effects, and optional effect toggles under `OPTIONS > DISPLAY SETUP > ADVANCED > VISUAL EFFECTS` (bloom/radiosity, player shadow, ped fragment lighting, stencil shadows, world reflections, high-quality vehicle/effects textures, and GPU skinning).
- **NDSP audio:** `32728 Hz` NDSP stereo software mixer (`23` SFX channels plus streamed Vorbis music and dialogue); uses `sdmc:/3ds/dspfirm.cdc` when present, automatically falls back to bundled BSD-2-Clause OpenDSP firmware when `dspfirm.cdc` is absent, and falls back to silent mixing only if DSP initialization still fails.
- **PC-compatible saves:** PC-compatible 32-bit saves (`GTASAsf1.b`–`GTASAsf8.b`), `gta_sa.set`, and `settings.ini` with FAT-safe atomic backup recovery.
- **In-menu GitHub Releases auto-updater:** Built-in HTTPS updater (`Main Menu > UPDATE AVAILABLE` and `Options > CHECK FOR UPDATES`) with SemVer comparison and SHA-256 verification for both `.3dsx` and `.cia` packages.

### Known limitations

- **Performance tuning ongoing:** Dense urban and heavy-traffic areas (such as Los Santos Market and the Las Venturas Strip) are still being optimized.
- **Audio tuning and unsupported features:** Real-console audio and radio underrun tuning under sustained gameplay is ongoing. EAX hardware reverb, custom User Tracks, and FMV cutscenes (`Logo.mpg`, `GTAtitles.mpg`) are unsupported.
- **Visual omissions:** Expensive optional visual effects default to off under `OPTIONS > DISPLAY SETUP > ADVANCED > VISUAL EFFECTS`, and offscreen mirror render targets are not drawn.
- **Controls and HOME stability:** Control mapping is read-only in the Controls menu (`Vehicle Mouse Look` is unbound). Pressing `HOME` after extended play sessions has triggered a HOME Menu crash on hardware.

## Requirements

1. **Console:** New Nintendo 3DS, New Nintendo 3DS XL, or New Nintendo 2DS XL running custom firmware (such as Luma3DS).
2. **DSP firmware (recommended, optional):** `sdmc:/3ds/dspfirm.cdc` on the SD card, dumped once on the console via Luma3DS Rosalina (`L + Down + Select` → `Miscellaneous options` → `Dump DSP firmware`, or using the `DSP1` homebrew app). Preferred when present; if absent, the port automatically loads the bundled BSD-2-Clause OpenDSP firmware for audio output.
3. **SD space:** At least `6 GiB` free on a FAT32 SD card (`4.64 GiB` across the 407 clean PC 1.0 asset files, plus `698.96 MiB` for `textures.cache`, saves, and runtime caches).
4. **PC 1.0 game data:** A downgraded **PC 1.0** copy of _Grand Theft Auto: San Andreas_ (`1.01`, Rockstar Games Launcher, and un-downgraded Steam installs are not supported directly). Expected file hashes:

| File | Purpose | Expected Identifier |
| --- | --- | --- |
| `gta_sa.exe` | Baseline check only (do not copy to SD) | MD5 `170b3a9108687b26da2d8901c6948a18` |
| `data/script/main.scm` | Verified 1.0 script | SHA-256 `601def3baae766ce6a23e2f0b9b48f6b33c9a64e2fc32eb4f22ddea8b868b0fa` |
| `data/script/script.img` | Verified 1.0 script image | SHA-256 `582b2ad47aafa9867238aff2d2b07cce5cc85496612157e759a4f25aa9e83187` |
| `audio/CONFIG/TrakLkup.dat` | Verified after downgrade patch | MD5 `78c9a387cd645327f40db34cddb4f54e` |

## Installation

### Quick How-To Guides

- [Install on New Nintendo 3DS (`install-cia.md`)](docs/install-cia.md) — FBI Remote Install QR code, manual `.cia` / `.3dsx` install, DSP firmware, and in-menu updates.
- [Downgrade to clean PC 1.0 (`downgrade-pc-1.0.md`)](docs/downgrade-pc-1.0.md) — Downgrade Rockstar Games Launcher and Steam copies to PC 1.0 and verify baseline hashes.
- [SD card game data layout (`game-data.md`)](docs/game-data.md) — Required PC 1.0 folders, excluded files, storage budget, and complete `sdmc:/` tree.
- [Offline texture cache conversion (`texcache-convert.md`)](docs/texcache-convert.md) — Prebuilt Windows, macOS, and Linux binaries, building from source, and installing `textures.cache`.
- [Transfer PC 1.0 save games (`save-transfer.md`)](docs/save-transfer.md) — Copying unmodified `GTASAsf1.b`–`GTASAsf8.b` saves between PC and `sdmc:/3ds/gtasa/user/`.

### 1. Copy PC 1.0 game files to the SD card

Copy `anim/`, `audio/`, `data/`, `models/`, `text/`, and `stream.ini` (plus `gta3.ini` if present) from a verified clean PC 1.0 installation into `sdmc:/3ds/gtasa/`. Exclude `movies/`, downgrade backup files (`*.jpb`, `*.bak`, `*.orig`, `*.old`, `*~`), `gta_sa.exe`, and PC DLLs. See [`docs/downgrade-pc-1.0.md`](docs/downgrade-pc-1.0.md) and [`docs/game-data.md`](docs/game-data.md) for downgrade verification and layout details.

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
│       │   └── textures.cache         # Optional precomputed or console-generated ETC1 cache (~699 MiB)
│       ├── cache/                     # Created at runtime: collision.cache, player/<hash>.cache
│       └── user/                      # Created at runtime: saves (GTASAsf1-8.b), settings.ini, gta_sa.set
└── cias/
    └── gtasa-3ds.cia                  # Recommended CIA package (Title ID 000400000F8A5A00)
```

### 2. Choose `.cia` (recommended) or `.3dsx`

- **`.cia` via FBI Remote Install QR code (recommended):** Open [GitHub Releases](https://github.com/haritos90/gta-sa-3ds/releases), open **FBI** on the console, choose **Remote Install** → **Scan QR Code**, and scan the QR code on the latest release page to install `gtasa-3ds-<version>.cia` directly over Wi-Fi.
- **Manual `.cia` install:** Download `gtasa-3ds-<version>.cia` (`Title ID 000400000F8A5A00`, product code `CTR-P-SA3D`), verify it against `SHA256SUMS`, copy it to `sdmc:/cias/`, and install it with FBI. Installing as a title grants full `124 MiB` `SystemModeExt` memory, `804 MHz` clock with L2 cache, and Core 2 access.
- **`.3dsx`:** Place at `sdmc:/3ds/gtasa-3ds.3dsx` (or `sdmc:/3ds/<folder>/<name>.3dsx`) and launch only under an environment providing at least `69 MiB` of application memory. Standard `64 MiB` Homebrew Launcher takeovers halt at startup with `"Not enough memory to start. ... Launch the installed title. The .3dsx start has too little memory."`

See [`docs/install-cia.md`](docs/install-cia.md) for step-by-step installation instructions.

### 3. Dump DSP firmware (`dspfirm.cdc`, recommended)

On the console, open the Luma3DS Rosalina menu (`L + Down + Select`), choose **Miscellaneous options** → **Dump DSP firmware**, and wait for the confirmation prompt (alternatively, run the `DSP1` homebrew app once). This extracts the console's own DSP firmware to `sdmc:/3ds/dspfirm.cdc` once for all homebrew, and the port uses it whenever it is present. If `dspfirm.cdc` is absent, the port automatically loads the bundled BSD-2-Clause OpenDSP firmware so audio still works out of the box, falling back to silent mixing only if DSP initialization still fails.

### 4. Texture cache (`textures.cache`)

- **Option A — Precompute on Windows, macOS, or Linux (faster, identical `medium` ETC1 quality):** Download a prebuilt `texcache-convert` archive from [GitHub Releases](https://github.com/haritos90/gta-sa-3ds/releases) (Windows x64, macOS arm64, or Linux x64) or build from [`port/3ds/tools/texcache/`](port/3ds/tools/texcache/), generate `textures.cache` (`3,654` dictionaries / `32,431` textures, `698.96 MiB`) using the default `medium` (`rg_etc1`) ETC1 encoder, and copy `textures.cache` to `sdmc:/3ds/gtasa/texcache/textures.cache`. Produces byte-identical native texture payloads and the exact same visual quality as on-console generation, significantly faster. See [`docs/texcache-convert.md`](docs/texcache-convert.md) for platform commands and options.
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

Outputs are written to `build/3ds/gtasa-3ds-link.elf`, `build/3ds/gtasa-3ds-link.3dsx`, and `build/3ds/gtasa-3ds-link.cia`. Pass `-DGTASA_3DS_DIAGNOSTICS_SCREEN=OFF -DGTASA_3DS_COUNTERS=OFF` to disable the diagnostics overlay and performance counter instrumentation. Use CMake above (`port/3ds/Makefile` builds only the minimal standalone entry stub).

### Build from source using game data

Local `.cia` and `.3dsx` builds can automatically extract the HOME Menu icon, title banner, and loading tune from a verified PC 1.0 installation directory using [`port/3ds/tools/extract-game-art.py`](port/3ds/tools/extract-game-art.py) (Python 3 standard library only; `bannertool` must be installed on `PATH` or under `$DEVKITPRO/tools/bin` to package custom `.bnr` banners):

```sh
cmake -S port/3ds -B build/3ds-custom -DCMAKE_TOOLCHAIN_FILE="$PWD/port/3ds/arm11-toolchain.cmake" -DCMAKE_BUILD_TYPE=RelWithDebInfo -DGTASA_GAME_DATA_DIR=/path/to/gtasa-1.0
cmake --build build/3ds-custom --target gtasa-3ds-link -j2
cmake --build build/3ds-custom --target gtasa-3ds-cia -j2
```

- **Default automatic extraction (`-DGTASA_GAME_DATA_DIR=<dir>`):** Extracts `icon.png` (`48×48`, from `models/txd/LOADSCS.txd`), `banner.png` (`256×128`, from `models/txd/LOADSCS.txd`), and `banner.wav` (3-second stereo 16-bit PCM clip from the PC 1.0 loading tune bank in `audio/SFX/GENRL`) into `build/3ds-custom/game-art/` at build time.
- **Individual overrides (combinable with `-DGTASA_GAME_DATA_DIR` or used standalone):**
  - `-DGTASA_CIA_ICON_FILE=/path/to/icon.png` — custom icon PNG (automatically cropped and scaled to `48×48`).
  - `-DGTASA_CIA_BANNER_FILE=/path/to/banner.png` — custom banner PNG (automatically cropped and scaled to `256×128`).
  - `-DGTASA_CIA_AUDIO_FILE=/path/to/banner.wav` — custom banner audio (uncompressed 16-bit mono or stereo PCM WAV; other formats convert via `ffmpeg` when installed).
  - `-DGTASA_TITLE_ART_DIR=/path/to/art-dir` — folder supplying `icon.png`, `banner.png`, and/or `banner.wav` (for example prepared with [`port/3ds/tools/title-art.py`](port/3ds/tools/title-art.py)).
- **Override precedence:** Individual `-DGTASA_CIA_*_FILE` options override `-DGTASA_TITLE_ART_DIR`, which overrides `-DGTASA_GAME_DATA_DIR`, falling back to stock packaging artwork for any unset asset. When iterating on an icon at the same `port/3ds/VERSION`, pass `-DGTASA_CIA_VERSION_MICRO=<1..15>` to increment the CIA TMD version so the HOME Menu refreshes its cached icon.
- **Local-only artifacts and in-menu updates:** Extracted artwork stays inside the local build directory and is not committed or distributed. Custom-branded builds set `GTASA_3DS_CUSTOM_BRANDING=1` so the in-menu updater warns before applying a GitHub Release update: installing an official release replaces the custom banner, icon, and tune with stock release art, whereas rebuilding from source with the flags above preserves custom art.

### Host texture cache converter (`texcache-convert`)

Prebuilt Windows (x64), macOS (arm64), and Linux (x64) archives are published on [GitHub Releases](https://github.com/haritos90/gta-sa-3ds/releases); see [`docs/texcache-convert.md`](docs/texcache-convert.md) for usage and verification options. To build from source:

- **macOS / Linux:**

```sh
cmake -S port/3ds/tools/texcache -B build/3ds-texcache -DCMAKE_BUILD_TYPE=Release
cmake --build build/3ds-texcache -j8
build/3ds-texcache/texcache-convert <GAME_DIR> <OUT_DIR>
```

- **Windows (PowerShell, Visual Studio C++ workload + CMake):**

```powershell
cmake -S port/3ds/tools/texcache -B build/3ds-texcache
cmake --build build/3ds-texcache --config Release
.\build\3ds-texcache\Release\texcache-convert.exe <GAME_DIR> <OUT_DIR>
```

### Host and tool tests

```sh
cmake -S port/3ds/tests -B build/3ds-host-tests -DCMAKE_BUILD_TYPE=Debug
cmake --build build/3ds-host-tests -j2
ctest --test-dir build/3ds-host-tests --output-on-failure
python3 -m unittest discover -s port/3ds/tests -p 'test_*.py'
```

## Desktop builds (Windows, Linux, macOS)

Upstream desktop builds remain supported in the same source tree alongside `port/3ds/`.

### Linux (`i386`, `x86-64`, `aarch64`)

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
  - `GTASA_USER_DIR=<dir>`: override the user directory (defaults to `$XDG_DATA_HOME/gtasa-pc` or `~/.local/share/gtasa-pc`) holding saves, `gta_sa.set`, `settings.ini`, `User Tracks/`, and crash or hang reports.
  - `GTASA_RENDERER=gles2|vulkan`: preselect OpenGL ES 2 or Vulkan in the startup dialog.
  - `GTASA_PORT_WINDOWED=1`: force windowed mode at the active resolution for that run (desktop builds default to fullscreen).
  - `SkipIntro=1` under `[GTA:San Andreas]` in `settings.ini`: skip intro movies and startup titles straight into loading.
  - `gamecontrollerdb.txt` in the user directory: add or override SDL2 controller mappings (omit any `platform:` field).

### macOS (`arm64`, `x86-64`, universal `.app`)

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
- **Metal runtime behavior:** Uses Metal (`rq/metal`) with runtime GLSL-to-SPIR-V-to-MSL compilation and background shader precompilation, launching directly without a renderer selector dialog. Launching from Finder opens an AppKit folder picker (`NSOpenPanel`) on first run to locate and remember the PC 1.0 data folder (`--data` and `GTASA_DATA` also work from Terminal). User data (`saves`, `gta_sa.set`, `settings.ini`, `gamecontrollerdb.txt`) is stored in `~/Library/Application Support/gtasa-pc` (or `$GTASA_USER_DIR`). Set `Windowed=1` under `[GTA:San Andreas]` in `settings.ini` or `GTASA_PORT_WINDOWED=1` for windowed mode.

### Windows (`x86`, `x64`)

- **Prerequisites:** Visual Studio 2019–2026 (Community or later) with the **Desktop development with C++** workload and a Windows 10 or 11 SDK, Python 3.8+ (for `tools/windows.py`), and an internet connection on the first build to download and SHA-256-verify prebuilt D3DX9, OpenAL Soft, SDL2, and FFmpeg archives into `build/windows-libs/`.
- **Command-line build:** Run `python tools/windows.py --arch x86` or `python tools/windows.py --arch x64` to produce `build/windows-<arch>/gta_sa.exe`, PDB/symbols files, and runtime DLLs.
- **Visual Studio build:** Open `ide/vs2025/gtasa.sln`, choose the `Normal` configuration for `Win32` or `x64`, and build (`build/ide/vs2025/<platform>/`).
- **Running:** Copy `gta_sa.exe` and its DLLs (`D3DX9_43.dll`, `OpenAL32.dll`, `SDL2.dll`, and the FFmpeg DLLs) into the PC 1.0 game directory, then choose Direct3D 9, OpenGL, or Vulkan in the startup dialog.

### Scripts and data tools

- `python3 tools/build-scm.py` — build the script compiler submodule and compile `scm/sources` into `build/scm/main.scm` and `build/scm/script.img` (`--base`, `--check`).
- `python3 tools/data-files.py` — verify PC 1.0 data/text baselines (`--check`), list applied data fixes (`--fixes`), or stage fixed data files and `.gxt` tables (`--stage <dir>`).
- `python3 tools/gxt.py` — decompile, compile, build, and hash `.gxt` localization tables (`decompile`, `compile`, `build`, `hash`).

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
