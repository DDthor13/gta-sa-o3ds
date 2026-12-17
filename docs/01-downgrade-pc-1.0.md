# Downgrading to Clean PC 1.0

The New Nintendo 3DS port requires clean **PC US 1.0** game files from _Grand Theft Auto: San Andreas_. Version `1.01`, Rockstar Games Launcher (RGL), and un-downgraded Steam installations are not supported directly because their executables, `main.scm` and `script.img` mission scripts, and audio lookup tables differ from the PC 1.0 layout expected by the engine.

## GUI downgrader: `gtasa-open-downgrader` (Windows and Linux, Steam)

[xxanqw/gtasa-open-downgrader](https://github.com/xxanqw/gtasa-open-downgrader) provides a graphical interface on Windows and Linux for downgrading Steam (`NewSteam R2`) installations to **v1.0 US**:

1. Copy your Steam _Grand Theft Auto: San Andreas_ folder to a separate working directory (for example `C:\gtasa-1.0`) so Steam stays untouched.
2. Download the Windows `.exe` or Linux `.AppImage` from [gtasa-open-downgrader Releases](https://github.com/xxanqw/gtasa-open-downgrader/releases) and select the copied folder.
3. Apply the downgrade to **v1.0 US** and let file verification finish.
4. Skip optional mods, CLEO/ASI plugins, and multiplayer add-ons, and do not copy the tool's `backups/` directory onto the 3DS SD card.

## Cross-platform CLI alternative: `gta-sa-multiplatform-downgrader` (Windows, macOS, and Linux, RGL and Steam)

[haritos90/gta-sa-multiplatform-downgrader](https://github.com/haritos90/gta-sa-multiplatform-downgrader) is a CLI (command-line interface) alternative for Windows, macOS, and Linux supporting both **Rockstar Games Launcher (RGL)** and **Steam** installations; it has no graphical interface (GUI) and is executed from a terminal or command prompt. It reads the installed game folder without modifying it, restores all 10 cut PC 1.0 audio and radio music streams (`audio/CONFIG/TrakLkup.dat`, `BEATS`, `CUTSCENE`, `CH`, `CR`, `DS`, `MH`, `MR`, `RE`, and `RG`) together with the 5 patched script, animation, and model archives (`anim.img`, `main.scm`, `script.img`, `gta_int.img`, and `gta3.img`) in one pass, and verifies every output digest. Its `--3ds` mode outputs an SD-card-ready directory tree without PC executables, DLLs, FMV movies, or patch backup files.

### 1. Obtain the CLI downgrader

- **Prebuilt archive:** Download the archive for Windows, macOS, or Linux from [gta-sa-multiplatform-downgrader Releases](https://github.com/haritos90/gta-sa-multiplatform-downgrader/releases) and extract the `gta-sa-downgrader` binary.
- **Build from source with Go:**

```sh
git clone https://github.com/haritos90/gta-sa-multiplatform-downgrader.git
cd gta-sa-multiplatform-downgrader
go build -o gta-sa-downgrader .
```

### 2. Run with `--3ds` into a separate output directory

1. Install _Grand Theft Auto: San Andreas_ through the Rockstar Games Launcher or Steam.
2. Run the downgrader with `--3ds` pointing at the installed game folder and a new, separate output directory outside the launcher's managed path (the source directory is never modified):

```sh
./gta-sa-downgrader --3ds <SOURCE_GAME_DIR> <OUTPUT_3DS_DIR>
```

No separate music downgrade step is required. The `--3ds` output directory contains the restored PC US 1.0 folders and INI files needed by the New Nintendo 3DS (`anim/`, `audio/`, `data/`, `models/`, `text/`, `stream.ini`, and `gta3.ini` when present), ready for [`texcache-convert`](02-texcache-convert.md) and copying to `sdmc:/3ds/gtasa/`.

## Verifying baseline hashes

Confirm that the downgraded files match the clean PC US 1.0 digests below before proceeding to texture conversion and SD card setup:

| File | Purpose | Algorithm | Expected Digest |
| --- | --- | --- | --- |
| `data/script/main.scm` | Verified 1.0 mission script | SHA-256 | `601def3baae766ce6a23e2f0b9b48f6b33c9a64e2fc32eb4f22ddea8b868b0fa` |
| `data/script/script.img` | Verified 1.0 script image | SHA-256 | `582b2ad47aafa9867238aff2d2b07cce5cc85496612157e759a4f25aa9e83187` |
| `audio/CONFIG/TrakLkup.dat` | Verified after downgrade patch | MD5 | `78c9a387cd645327f40db34cddb4f54e` |
| `gta_sa.exe` | Full PC 1.0 baseline check only (omitted by `--3ds`; do not copy to SD) | MD5 | `170b3a9108687b26da2d8901c6948a18` |

Run the command for the host operating system from the root of the downgraded directory (hex digests are case-insensitive; include `gta_sa.exe` in the MD5 command only when verifying a full PC 1.0 folder that still contains it):

- **Windows (PowerShell):**

```powershell
Get-FileHash audio\CONFIG\TrakLkup.dat -Algorithm MD5; Get-FileHash data\script\main.scm, data\script\script.img -Algorithm SHA256
```

- **macOS:**

```sh
md5 audio/CONFIG/TrakLkup.dat && shasum -a 256 data/script/main.scm data/script/script.img
```

- **Linux:**

```sh
md5sum audio/CONFIG/TrakLkup.dat && sha256sum data/script/main.scm data/script/script.img
```

## Next steps

- [02 — Offline texture cache conversion (`texcache-convert`)](02-texcache-convert.md)
- [03 — SD card game data layout](03-game-data.md)
- [04 — Install and update on New Nintendo 3DS](04-install-cia.md)
- [05 — Transfer PC 1.0 save games](05-save-transfer.md)
- [Project overview](../README.md)
