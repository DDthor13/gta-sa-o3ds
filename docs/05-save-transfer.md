# Transferring PC 1.0 Save Games

This optional guide explains how to copy compatible PC 1.0 save games onto the New Nintendo 3DS SD card.

## Compatibility

- The New Nintendo 3DS port uses the standard 32-bit PC 1.0 save format: slots `GTASAsf1.b` through `GTASAsf8.b`, each exactly `202,752` bytes in size.
- Only unmodified **PC 1.0** save files matching the clean PC 1.0 `main.scm` script are compatible.
- Save files produced with modified scripts (CLEO, story or mission mods), PC version `1.01`, or un-downgraded Steam or Rockstar Games Launcher scripts will fail to load or crash.

## Locating PC save files

- **Original Windows PC installation:** `%USERPROFILE%\Documents\GTA San Andreas User Files\GTASAsf1.b` through `GTASAsf8.b`.
- **Desktop port builds (macOS):** `~/Library/Application Support/gtasa-pc/GTASAsf1.b` through `GTASAsf8.b` (or `$GTASA_USER_DIR` if overridden).
- **Desktop port builds (Linux):** `$XDG_DATA_HOME/gtasa-pc/GTASAsf1.b` through `GTASAsf8.b`, defaulting to `~/.local/share/gtasa-pc/` (or `$GTASA_USER_DIR` if overridden).

## Copying saves to the SD card

1. Ensure the game is closed before modifying files on the SD card.
2. Create `sdmc:/3ds/gtasa/user/` on the SD card if it does not already exist.
3. Copy the desired `GTASAsf1.b`–`GTASAsf8.b` files into `sdmc:/3ds/gtasa/user/`.

The slot digit `1`–`8` in the filename maps directly to slots 1–8 under **Start Game > Load Game**. The slot digit may be renamed (for example, `GTASAsf1.b` to `GTASAsf8.b`) to place a transferred save into an unused slot without overwriting an existing save.

## Safety notes

- Back up any existing `GTASAsf*.b` files from `sdmc:/3ds/gtasa/user/` before overwriting them.
- The 3DS port writes `GTASAsf1.b`–`GTASAsf8.b` and `user/sa.ini` atomically using `.bak` and `.tmp` sidecars and recovers incomplete writes at startup. When manually replacing or deleting a save slot while the game is closed, also delete any stale `GTASAsf<N>.b.bak` or `GTASAsf<N>.b.tmp` file for that same slot so startup recovery does not restore an older backup.
- Copy only `.b` save files. Do not overwrite `sdmc:/3ds/gtasa/user/sa.ini` (or legacy `gta_sa.set` and `settings.ini`) with desktop configuration files unless intentional, because display, bottom-screen HUD, control, and audio defaults differ between desktop and New 3DS builds.

## Related guides

- [01 — Downgrade to clean PC 1.0](01-downgrade-pc-1.0.md)
- [02 — Offline texture cache conversion (`texcache-convert`)](02-texcache-convert.md)
- [03 — SD card game data layout](03-game-data.md)
- [04 — Install and update on New Nintendo 3DS](04-install-cia.md)
- [Project overview](../README.md)
