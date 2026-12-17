Pre-public alpha release `v0.3.0` for the New Nintendo 3DS, New Nintendo 3DS XL, and New Nintendo 2DS XL.

## Highlights Since `v0.2.1`

- **Pixel-exact hybrid 3DS fonts:** Adds a crisp integer-snapped bitmap sans tier for small top- and bottom-screen HUD, menu, subtitle, and radar labels, eliminates `ETC1A4` alpha ringing on `fonts.txd` by storing font atlases in lossless `LA8` with box-filtered mipmaps and pixel-snapped quads, and preserves authentic styled display typography for titles and headings.
- **Rotating double-sided 3D HOME Menu banner:** Replaces the flat billboarded 2D title banner with a rotating convex 3D beveled plaque showing identical un-mirrored artwork on both front and back sides in 24-bit `RGB8` color, responding natively to 3DS HOME Menu rotation, stereoscopic 3D depth, and microphone input.
- **Built-in Python 3D banner packaging & CIA version bump:** Replaces the optional `bannertool` requirement for local custom-artwork builds (`-DGTASA_GAME_DATA_DIR`, `-DGTASA_TITLE_ART_DIR`, `-DGTASA_CIA_BANNER_FILE`, `-DGTASA_CIA_AUDIO_FILE`) with a zero-dependency standard-library builder (`port/3ds/tools/banner_3d.py`) and increments the CIA TMD title version to `5.0.0`.
