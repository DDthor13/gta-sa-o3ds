Pre-public alpha patch release `v0.2.1` for the New Nintendo 3DS, New Nintendo 3DS XL, and New Nintendo 2DS XL.

## Highlights Since `v0.2.0`

- **HOME Menu suspend & `800×240` wide-mode fix:** Quiesces worker threads, GPU command queues, hardware gamma/backlight, and `gsp::Lcd` before `APT_PrepareToJumpToHomeMenu`, detaches the wide-mode render target and downsamples a `240×400` HOME Menu preview in-place, and enforces bounded suspend timeouts on all background workers so pressing HOME during play no longer leaves a black top screen or frozen bottom screen.
- **Seamless in-game self-update relaunch:** Switches post-install relaunch to `aptSetChainloaderToSelf()` with automatic 1-second restart right after `AM_FinishCiaInstall` so updated builds launch directly without hanging on a black screen or dropping back to the HOME Menu; also verifies the external title database, streams CIA writes in `128 KiB` blocks without per-chunk SD flushes, and clears pending titles on cancelled or failed installs.
- **Circle Pad menu sliders & options:** Fixes analog stick edge handling and held-axis repeat so the New 3DS Circle Pad adjusts Top Brightness, Bottom Brightness, Draw Distance, and audio sliders and cycles menu options alongside the D-Pad without affecting gameplay or pause-map controls.
- **All-Linux release CI & CIA version bump:** Moves all release jobs onto `ubuntu-24.04` (building pinned Mbed TLS `2.28.8` from source and cross-compiling Windows and macOS `texcache-convert` binaries with pinned Zig `0.17.1`) and increments the CIA TMD title version to `4.0.1`.
