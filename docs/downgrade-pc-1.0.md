# Downgrading to Clean PC 1.0

The New Nintendo 3DS port requires clean **PC 1.0** game files from _Grand Theft Auto: San Andreas_. Version `1.01`, Rockstar Games Launcher (RGL), and un-downgraded Steam installations are not supported directly because their executables, `main.scm` and `script.img` mission scripts, and audio lookup tables differ from the PC 1.0 layout expected by the engine.

## Rockstar Games Launcher (RGL)

1. Install _Grand Theft Auto: San Andreas_ via the Rockstar Games Launcher.
2. Copy the entire installation folder to a separate working directory outside the launcher's managed path (for example `C:\gtasa-1.0`). Do not downgrade inside the RGL-managed folder, because launcher integrity verification and repair can overwrite downgraded files.
3. Obtain the community GTA San Andreas 1.0 downgrader (`gtasa_downgrader` / GTA SA Downgrader) and select the copied working directory as the target.
4. Configure the downgrade for **v1.0 US** with original 1.0 script and audio restoration enabled, and disable all optional gameplay, visual, or scripting mods (skip CLEO, ModLoader, and ASI add-ons for the 3DS data copy).
5. Run the downgrade to completion.

## Steam

1. Install _Grand Theft Auto: San Andreas_ via Steam.
2. Copy the `Grand Theft Auto San Andreas` directory from `steamapps/common/` to a separate working directory (recommended), or disable automatic updates and avoid running file integrity verification on the downgraded copy.
3. Run the community GTA San Andreas 1.0 downgrader against that directory targeting **v1.0 US**, with original 1.0 script and audio restoration enabled and without optional mods (skip CLEO, ModLoader, and ASI add-ons).

## Post-downgrade cleanup

Downgraders frequently leave backup copies of patched files in the game directory. Delete all backup files matching `*.jpb`, `*.bak`, `*.orig`, `*.old`, and `*~` from the working directory before copying game data to the SD card or running `texcache-convert`.

## Verifying baseline hashes

Confirm that the downgraded working directory matches all four baseline digests below before copying files to the SD card:

| File | Purpose | Algorithm | Expected Digest |
| --- | --- | --- | --- |
| `gta_sa.exe` | Baseline check only (do not copy to SD) | MD5 | `170b3a9108687b26da2d8901c6948a18` |
| `data/script/main.scm` | Verified 1.0 script | SHA-256 | `601def3baae766ce6a23e2f0b9b48f6b33c9a64e2fc32eb4f22ddea8b868b0fa` |
| `data/script/script.img` | Verified 1.0 script image | SHA-256 | `582b2ad47aafa9867238aff2d2b07cce5cc85496612157e759a4f25aa9e83187` |
| `audio/CONFIG/TrakLkup.dat` | Verified after downgrade patch | MD5 | `78c9a387cd645327f40db34cddb4f54e` |

Run the command for the host operating system from the root of the downgraded PC 1.0 working directory (hex digests are case-insensitive):

- **Windows (PowerShell):**

```powershell
Get-FileHash gta_sa.exe, audio\CONFIG\TrakLkup.dat -Algorithm MD5; Get-FileHash data\script\main.scm, data\script\script.img -Algorithm SHA256
```

- **macOS:**

```sh
md5 gta_sa.exe audio/CONFIG/TrakLkup.dat && shasum -a 256 data/script/main.scm data/script/script.img
```

- **Linux:**

```sh
md5sum gta_sa.exe audio/CONFIG/TrakLkup.dat && sha256sum data/script/main.scm data/script/script.img
```

## Next steps

- [SD card game data layout](game-data.md)
- [Offline texture cache conversion (`texcache-convert`)](texcache-convert.md)
- [Install on New Nintendo 3DS](install-cia.md)
- [Project overview](../README.md)
