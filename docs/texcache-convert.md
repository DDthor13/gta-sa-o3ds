# Offline Texture Cache Conversion

This guide explains how to precompute `textures.cache` on Windows, macOS, or Linux using `texcache-convert` and copy it to the New Nintendo 3DS SD card.

## Why precompute `textures.cache`

The New Nintendo 3DS PICA200 GPU consumes tiled ETC1 and ETC1A4 textures packaged in `textures.cache` (`3,654` texture dictionaries / `32,431` textures, `698.96 MiB`, encoded with `rg_etc1` at `medium` quality).

If `sdmc:/3ds/gtasa/texcache/textures.cache` is absent on first launch, the console generates the cache automatically across Core 2 and Core 0 before entering the menu. That one-time on-console run takes approximately `8.4–14` hours on hardware (progress is saved per entry and resumes after interruption). Running `texcache-convert` on a Windows PC, macOS, or Linux machine uses the same shared encoder and produces byte-identical native texture payloads in minutes.

## Option 1: Prebuilt binaries from GitHub Releases

1. Download the archive for the host platform from [GitHub Releases](https://github.com/haritos90/gta-sa-3ds/releases) and verify its SHA-256 checksum against `SHA256SUMS`:
   - **Windows (x64):** `texcache-convert-<version>-windows-x64.zip`
   - **macOS (arm64):** `texcache-convert-<version>-macos-arm64.tar.gz`
   - **Linux (x64):** `texcache-convert-<version>-linux-x64.tar.gz`
2. Extract the archive to obtain `texcache-convert.exe` (Windows) or `texcache-convert` (macOS / Linux).
3. On macOS, if Gatekeeper blocks the unsigned downloaded binary, clear its quarantine attribute once before running it: `xattr -d com.apple.quarantine ./texcache-convert`.

## Option 2: Build from source

Run the commands for the host operating system from the root of a cloned repository.

### Windows (PC)

Requires Visual Studio with the **Desktop development with C++** workload and CMake (`>= 3.16`). Run in PowerShell:

```powershell
cmake -S port/3ds/tools/texcache -B build/3ds-texcache
cmake --build build/3ds-texcache --config Release
```

The compiled executable is written to `build\3ds-texcache\Release\texcache-convert.exe`.

### macOS

Requires Xcode Command Line Tools and CMake (`>= 3.16`):

```sh
cmake -S port/3ds/tools/texcache -B build/3ds-texcache -DCMAKE_BUILD_TYPE=Release && cmake --build build/3ds-texcache -j$(sysctl -n hw.ncpu)
```

The compiled executable is written to `build/3ds-texcache/texcache-convert`.

### Linux

Requires GCC or Clang and CMake (`>= 3.16`):

```sh
cmake -S port/3ds/tools/texcache -B build/3ds-texcache -DCMAKE_BUILD_TYPE=Release && cmake --build build/3ds-texcache -j$(nproc)
```

The compiled executable is written to `build/3ds-texcache/texcache-convert`.

## Running `texcache-convert`

`texcache-convert` reads the verified [PC 1.0 game directory](downgrade-pc-1.0.md) (`GAME_DIR`) in read-only mode and writes `textures.cache` into `OUTPUT_DIR`. By default it uses the `medium` (`rg_etc1`) encoder setting (matching on-console conversion) and all host CPU cores.

- **Windows (PowerShell):**

```powershell
.\texcache-convert.exe "C:\path\to\gtasa-1.0" "C:\path\to\texcache-out"
```

- **macOS / Linux:**

```sh
./texcache-convert /path/to/gtasa-1.0 /path/to/texcache-out
```

Common flags:

- `--jobs N`: set the number of worker threads (default: every host core).
- `--encoder SETTING`: select the ETC1 setting (`medium` is the default and console setting; `low`, `fast-worst`, `fast-none`, and `fast-all` are also accepted).
- `--rebuild`: reconvert every entry instead of resuming an existing cache file.
- `--verify GAME_DIR CACHE_FILE`: compare every committed entry in `CACHE_FILE` against a fresh conversion at its recorded encoder setting:
  - Windows (PowerShell): `.\texcache-convert.exe --verify "C:\path\to\gtasa-1.0" "C:\path\to\texcache-out\textures.cache"`
  - macOS / Linux: `./texcache-convert --verify /path/to/gtasa-1.0 /path/to/texcache-out/textures.cache`

## Copying `textures.cache` to the SD card

1. Create `sdmc:/3ds/gtasa/texcache/` on the SD card if it does not already exist.
2. Copy the generated `textures.cache` (`~699 MiB`) from `OUTPUT_DIR` to `sdmc:/3ds/gtasa/texcache/textures.cache`.
3. Launch the game on the New Nintendo 3DS and verify that it skips on-console texture conversion and proceeds directly to loading the main menu.

## Next steps

- [SD card game data layout](game-data.md)
- [Install on New Nintendo 3DS](install-cia.md)
- [Transfer PC 1.0 save games](save-transfer.md)
- [Project overview](../README.md)
