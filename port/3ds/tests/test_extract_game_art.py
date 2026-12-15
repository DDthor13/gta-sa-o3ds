#!/usr/bin/env python3

import contextlib
import importlib.util
import io
from pathlib import Path
import re
import shutil
import struct
import subprocess
import tempfile
import unittest
import wave

ROOT = Path(__file__).resolve().parents[3]


def load(name, path):
    """Load a Python tool module from an explicit file path."""
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


extract_art = load("extract_game_art", ROOT / "port" / "3ds" / "tools" / "extract-game-art.py")
title_art = load("title_art", ROOT / "port" / "3ds" / "tools" / "title-art.py")


def rw_chunk(chunk_type, payload):
    return struct.pack("<III", chunk_type, len(payload), 0x1803FFFF) + payload


def build_native_struct(
    name,
    width,
    height,
    level0,
    platform=extract_art.PLATFORM_D3D9,
    raster_format=extract_art.RASTER_8888,
    field=extract_art.D3DFMT_A8R8G8B8,
    flags=1,
    palette=b"",
):
    name_bytes = name.encode("ascii")[:31].ljust(32, b"\0")
    mask_bytes = b"\0" * 32
    header = struct.pack(
        "<II32s32sIIHHBBBB",
        platform,
        0x1102,
        name_bytes,
        mask_bytes,
        raster_format,
        field,
        width,
        height,
        32,
        1,
        4,
        flags,
    )
    return header + palette + struct.pack("<I", len(level0)) + level0


def build_txd(native_structs):
    inner = bytearray()
    inner.extend(rw_chunk(extract_art.RW_ID_STRUCT, struct.pack("<HH", len(native_structs), 2)))
    for payload in native_structs:
        native = rw_chunk(extract_art.RW_ID_STRUCT, payload) + rw_chunk(0x0003, b"")
        inner.extend(rw_chunk(extract_art.RW_ID_TEXTURENATIVE, native))
    inner.extend(rw_chunk(0x0003, b""))
    return rw_chunk(extract_art.RW_ID_TEXDICTIONARY, bytes(inner))


def rgb565(r, g, b):
    return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)


def solid_dxt1_block(color_rgb, transparent_idx3=False):
    c0 = rgb565(*color_rgb)
    if transparent_idx3:
        return struct.pack("<HHI", c0, c0, 0xFFFFFFFF)
    c1 = 0 if c0 > 0 else 1
    if c0 <= c1:
        c0, c1 = c1, c0
    return struct.pack("<HHI", c0, c1, 0x00000000)


def make_dxt1_grid(width, height, block_color_fn):
    out = bytearray()
    for by in range((height + 3) // 4):
        for bx in range((width + 3) // 4):
            out.extend(solid_dxt1_block(block_color_fn(bx, by)))
    return bytes(out)


def write_synthetic_sound_bank(root, rate=28000, frames=90000, config_dir="CONFIG", sfx_dir="SFX", pack_name="GENRL"):
    tunes = (
        ([1200 + (i % 500) for i in range(frames)], [-1200 - (i % 500) for i in range(frames)]),
        ([6000 for _ in range(frames)], [-6000 for _ in range(frames)]),
    )
    sounds = []
    for left, right in tunes:
        sounds.append(struct.pack(f"<{len(left)}h", *left))
        sounds.append(struct.pack(f"<{len(right)}h", *right))
    header = bytearray(title_art.BANK_HEADER_BYTES)
    struct.pack_into("<H", header, 0, len(sounds))
    data = bytearray()
    for idx, sample_bytes in enumerate(sounds):
        struct.pack_into("<iiHh", header, 4 + idx * 12, len(data), 0, rate, 200)
        data.extend(sample_bytes)
    lead = b"\xAA" * 64
    (root / "audio" / config_dir).mkdir(parents=True, exist_ok=True)
    (root / "audio" / sfx_dir).mkdir(parents=True, exist_ok=True)
    (root / "audio" / sfx_dir / pack_name).write_bytes(lead + bytes(header) + bytes(data))
    lookup = bytearray((title_art.LOADING_BANK + 1) * 12)
    struct.pack_into("<B3xII", lookup, title_art.LOADING_BANK * 12, 1, len(lead), len(data))
    (root / "audio" / config_dir / "BankLkup.dat").write_bytes(lookup)
    packs = bytearray(2 * 52)
    packs[0:4] = b"FEET"
    packs[52:52 + len(pack_name)] = pack_name.encode("ascii")
    (root / "audio" / config_dir / "PakFiles.dat").write_bytes(packs)


def write_pcm_wav(path, channels=2, rate=22050, frames=1000, sampwidth=2):
    with wave.open(str(path), "wb") as handle:
        handle.setnchannels(channels)
        handle.setsampwidth(sampwidth)
        handle.setframerate(rate)
        if sampwidth == 2:
            samples = [((i * 131) % 20000) - 10000 for i in range(frames * channels)]
            handle.writeframes(struct.pack(f"<{len(samples)}h", *samples))
        else:
            handle.writeframes(bytes([128] * (frames * channels * sampwidth)))
    return path


def run_tool(*arguments):
    out, err = io.StringIO(), io.StringIO()
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
        code = extract_art.main([str(item) for item in arguments])
    return code, out.getvalue(), err.getvalue()


class TxdDecodeTests(unittest.TestCase):
    def test_d3d9_dxt1_opaque_and_punchthrough(self):
        c0 = rgb565(255, 0, 0)
        c1 = rgb565(0, 0, 255)
        # Pixel 0 -> c0, pixel 1 -> c1, pixel 2 -> c2, pixel 3 -> c3.
        indices = 0 | (1 << 2) | (2 << 4) | (3 << 6)
        block_opaque = struct.pack("<HHI", c0, c1, indices)
        tex_opaque = extract_art.parse_txd_bytes(
            build_txd([
                build_native_struct(
                    "dxt1_op", 4, 4, block_opaque,
                    raster_format=extract_art.RASTER_565,
                    field=extract_art.D3DFMT_DXT1,
                    flags=0,
                )
            ])
        )[0]
        w, h, rgba = extract_art.decode_texture_region(tex_opaque)
        self.assertEqual((w, h), (4, 4))
        self.assertEqual(tuple(rgba[0:4]), (255, 0, 0, 255))
        self.assertEqual(tuple(rgba[4:8]), (0, 0, 255, 255))
        self.assertEqual(tuple(rgba[8:12]), (170, 0, 85, 255))
        self.assertEqual(tuple(rgba[12:16]), (85, 0, 170, 255))

        # Punch-through alpha when c0 <= c1 and declared alpha flag is set.
        block_alpha = struct.pack("<HHI", c1, c0, indices)
        tex_alpha = extract_art.parse_txd_bytes(
            build_txd([
                build_native_struct(
                    "dxt1_pt", 4, 4, block_alpha,
                    raster_format=extract_art.RASTER_1555,
                    field=extract_art.D3DFMT_DXT1,
                    flags=1,
                )
            ])
        )[0]
        _, _, rgba_pt = extract_art.decode_texture_region(tex_alpha)
        self.assertEqual(tuple(rgba_pt[8:12]), (127, 0, 127, 255))
        self.assertEqual(tuple(rgba_pt[12:16]), (0, 0, 0, 0))

    def test_d3d9_dxt3_and_dxt5(self):
        c0 = rgb565(0, 255, 0)
        c1 = rgb565(0, 0, 0)
        # DXT3 explicit 4-bit alpha: pixel 0 -> 0xF (255), pixel 1 -> 0x5 (85), pixel 2 -> 0x0 (0).
        alpha_dxt3 = 0x00F | (0x5 << 4)
        block_dxt3 = struct.pack("<QHHI", alpha_dxt3, c0, c1, 0)
        tex_dxt3 = extract_art.parse_txd_bytes(
            build_txd([
                build_native_struct(
                    "dxt3_tex", 4, 4, block_dxt3,
                    raster_format=extract_art.RASTER_8888,
                    field=extract_art.D3DFMT_DXT3,
                    flags=1,
                )
            ])
        )[0]
        _, _, rgba3 = extract_art.decode_texture_region(tex_dxt3)
        self.assertEqual(tuple(rgba3[0:4]), (0, 255, 0, 255))
        self.assertEqual(tuple(rgba3[4:8]), (0, 255, 0, 85))
        self.assertEqual(tuple(rgba3[8:12]), (0, 255, 0, 0))

        # DXT5 interpolated alpha (a0 > a1): pixel 0 -> a0 (210), pixel 1 -> a1 (70), pixel 2 -> (6*210+70)//7 = 190.
        a0, a1 = 210, 70
        idx_bits = 0 | (1 << 3) | (2 << 6)
        alpha_dxt5 = a0 | (a1 << 8) | (idx_bits << 16)
        block_dxt5 = struct.pack("<QHHI", alpha_dxt5, c0, c1, 0)
        tex_dxt5 = extract_art.parse_txd_bytes(
            build_txd([
                build_native_struct(
                    "dxt5_tex", 4, 4, block_dxt5,
                    raster_format=extract_art.RASTER_8888,
                    field=extract_art.D3DFMT_DXT5,
                    flags=1,
                )
            ])
        )[0]
        _, _, rgba5 = extract_art.decode_texture_region(tex_dxt5)
        self.assertEqual((rgba5[3], rgba5[7], rgba5[11]), (210, 70, 190))

        # DXT5 interpolated alpha (a0 <= a1): indices 6 and 7 produce 0 and 255.
        a0_b, a1_b = 50, 150
        idx_bits_b = 6 | (7 << 3) | (2 << 6)
        alpha_dxt5_b = a0_b | (a1_b << 8) | (idx_bits_b << 16)
        block_dxt5_b = struct.pack("<QHHI", alpha_dxt5_b, c0, c1, 0)
        tex_dxt5_b = extract_art.parse_txd_bytes(
            build_txd([
                build_native_struct(
                    "dxt5_b", 4, 4, block_dxt5_b,
                    raster_format=extract_art.RASTER_8888,
                    field=extract_art.D3DFMT_DXT5,
                    flags=1,
                )
            ])
        )[0]
        _, _, rgba5_b = extract_art.decode_texture_region(tex_dxt5_b)
        self.assertEqual((rgba5_b[3], rgba5_b[7], rgba5_b[11]), (0, 255, (4 * 50 + 150) // 5))

    def test_uncompressed_paletted_and_d3d8_formats(self):
        # BGRA8888 (2x2) with extra padded row pitch (12 bytes per row instead of 8).
        row0 = bytes((30, 20, 10, 200, 60, 50, 40, 128, 0, 0, 0, 0))
        row1 = bytes((90, 80, 70, 255, 120, 110, 100, 64, 0, 0, 0, 0))
        tex_bgra = extract_art.parse_txd_bytes(
            build_txd([build_native_struct("bgra", 2, 2, row0 + row1)])
        )[0]
        _, _, rgba = extract_art.decode_texture_region(tex_bgra)
        self.assertEqual(tuple(rgba[0:8]), (10, 20, 30, 200, 40, 50, 60, 128))
        self.assertEqual(tuple(rgba[8:16]), (70, 80, 90, 255, 100, 110, 120, 64))

        # X8R8G8B8 forces opaque alpha even when alpha byte is zero.
        tex_xrgb = extract_art.parse_txd_bytes(
            build_txd([
                build_native_struct(
                    "xrgb", 1, 1, bytes((3, 2, 1, 0)),
                    raster_format=extract_art.RASTER_888,
                    field=extract_art.D3DFMT_X8R8G8B8,
                    flags=0,
                )
            ])
        )[0]
        self.assertEqual(tuple(extract_art.decode_texture_region(tex_xrgb)[2]), (1, 2, 3, 255))

        # PAL8 palette lookup.
        pal8 = bytearray(256 * 4)
        pal8[7 * 4:7 * 4 + 4] = bytes((201, 102, 53, 180))
        tex_pal8 = extract_art.parse_txd_bytes(
            build_txd([
                build_native_struct(
                    "pal8", 2, 1, bytes((7, 0)),
                    raster_format=extract_art.RASTER_PAL8 | extract_art.RASTER_8888,
                    field=extract_art.D3DFMT_P8,
                    flags=1,
                    palette=bytes(pal8),
                )
            ])
        )[0]
        self.assertEqual(tuple(extract_art.decode_texture_region(tex_pal8)[2][:4]), (201, 102, 53, 180))

        # PAL4 packed nibble lookup.
        pal4 = bytearray(32 * 4)
        pal4[2 * 4:2 * 4 + 4] = bytes((11, 22, 33, 255))
        pal4[9 * 4:9 * 4 + 4] = bytes((44, 55, 66, 255))
        tex_pal4 = extract_art.parse_txd_bytes(
            build_txd([
                build_native_struct(
                    "pal4", 2, 1, bytes((2 | (9 << 4),)),
                    raster_format=extract_art.RASTER_PAL4 | extract_art.RASTER_8888,
                    field=extract_art.D3DFMT_A8R8G8B8,
                    flags=1,
                    palette=bytes(pal4),
                )
            ])
        )[0]
        self.assertEqual(tuple(extract_art.decode_texture_region(tex_pal4)[2]), (11, 22, 33, 255, 44, 55, 66, 255))

        # D3D8 DXT1 (flags=1 indicates DXT1 compression on platform 8).
        tex_d3d8 = extract_art.parse_txd_bytes(
            build_txd([
                build_native_struct(
                    "d3d8_dxt1", 4, 4, solid_dxt1_block((0, 255, 255)),
                    platform=extract_art.PLATFORM_D3D8,
                    raster_format=extract_art.RASTER_565,
                    field=0,
                    flags=1,
                )
            ])
        )[0]
        self.assertEqual(tuple(extract_art.decode_texture_region(tex_d3d8)[2][:4]), (0, 255, 255, 255))

        # 16-bit and luminance formats: R5G6B5, A1R5G5B5, A4R4G4B4, LUM8.
        tex_565 = extract_art.parse_txd_bytes(
            build_txd([
                build_native_struct(
                    "fmt565", 1, 1, struct.pack("<H", rgb565(255, 0, 255)),
                    raster_format=extract_art.RASTER_565,
                    field=extract_art.D3DFMT_R5G6B5,
                    flags=0,
                )
            ])
        )[0]
        self.assertEqual(tuple(extract_art.decode_texture_region(tex_565)[2]), (255, 0, 255, 255))

        tex_1555 = extract_art.parse_txd_bytes(
            build_txd([
                build_native_struct(
                    "fmt1555", 2, 1, struct.pack("<HH", (1 << 15) | (31 << 10), (31 << 5)),
                    raster_format=extract_art.RASTER_1555,
                    field=extract_art.D3DFMT_A1R5G5B5,
                    flags=1,
                )
            ])
        )[0]
        self.assertEqual(tuple(extract_art.decode_texture_region(tex_1555)[2]), (255, 0, 0, 255, 0, 255, 0, 0))

        tex_4444 = extract_art.parse_txd_bytes(
            build_txd([
                build_native_struct(
                    "fmt4444", 1, 1, struct.pack("<H", 0x8F42),
                    raster_format=extract_art.RASTER_4444,
                    field=extract_art.D3DFMT_A4R4G4B4,
                    flags=1,
                )
            ])
        )[0]
        self.assertEqual(tuple(extract_art.decode_texture_region(tex_4444)[2]), (255, 68, 34, 136))

        tex_lum8 = extract_art.parse_txd_bytes(
            build_txd([
                build_native_struct(
                    "fmtlum8", 1, 1, bytes((140,)),
                    raster_format=extract_art.RASTER_LUM8,
                    field=extract_art.D3DFMT_L8,
                    flags=0,
                )
            ])
        )[0]
        self.assertEqual(tuple(extract_art.decode_texture_region(tex_lum8)[2]), (140, 140, 140, 255))

    def test_unaligned_dxt_crop_matches_full_decode(self):
        raw = make_dxt1_grid(
            16,
            16,
            lambda bx, by: (((bx * 60 + 20) & 255), ((by * 60 + 40) & 255), ((bx + by) * 35) & 255),
        )
        tex = extract_art.parse_txd_bytes(
            build_txd([
                build_native_struct(
                    "grid", 16, 16, raw,
                    raster_format=extract_art.RASTER_565,
                    field=extract_art.D3DFMT_DXT1,
                    flags=0,
                )
            ])
        )[0]
        _, _, full = extract_art.decode_texture_region(tex)
        crop = (3, 5, 10, 9)
        cw, ch, sub = extract_art.decode_texture_region(tex, crop)
        self.assertEqual((cw, ch), (10, 9))
        expected = bytearray()
        for y in range(crop[1], crop[1] + crop[3]):
            start = (y * 16 + crop[0]) * 4
            expected.extend(full[start:start + crop[2] * 4])
        self.assertEqual(sub, expected)


class ExtractionWorkflowTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="extract-game-art-")
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)

    def _make_synthetic_game(self, txd_name="LOADSCS.txd", title_name="title_pc_US", lowercase_audio=False):
        game = self.root / "game"
        (game / "models" / "txd").mkdir(parents=True, exist_ok=True)

        # loadsc8 (64x64 proportional to 512x512): green inside icon crop, red outside.
        def icon_block(bx, by):
            x, y = bx * 4, by * 4
            if 28 <= x < 54 and 0 <= y < 32:
                return (0, 255, 0)
            return (255, 0, 0)

        # title texture (128x128 proportional to 1024x1024): blue inside banner crop, yellow in bottom legal zone.
        def title_block(bx, by):
            y = by * 4
            if 4 <= y < 90:
                return (0, 128, 255)
            return (255, 255, 0)

        loadsc8 = build_native_struct(
            "loadsc8", 64, 64, make_dxt1_grid(64, 64, icon_block),
            raster_format=extract_art.RASTER_565, field=extract_art.D3DFMT_DXT1, flags=0,
        )
        title_tex = build_native_struct(
            title_name, 128, 128, make_dxt1_grid(128, 128, title_block),
            raster_format=extract_art.RASTER_565, field=extract_art.D3DFMT_DXT1, flags=0,
        )
        (game / "models" / "txd" / txd_name).write_bytes(build_txd([title_tex, loadsc8]))

        if lowercase_audio:
            write_synthetic_sound_bank(game, config_dir="config", sfx_dir="sfx", pack_name="genrl")
        else:
            write_synthetic_sound_bank(game)
        return game

    def test_default_game_data_extraction_produces_icon_banner_and_wav(self):
        game = self._make_synthetic_game()
        out_dir = self.root / "out"
        code, out, err = run_tool("--game-dir", game, "--out-dir", out_dir)
        self.assertEqual((code, err), (0, ""))
        self.assertIn("icon.png (48x48)", out)
        self.assertIn("banner.png (256x128)", out)
        self.assertIn("banner.wav (3.00 s, 28000 Hz stereo)", out)

        iw, ih, icon_px = title_art.read_png(out_dir / "icon.png")
        self.assertEqual((iw, ih), (48, 48))
        center_icon = (24 * 48 + 24) * 4
        self.assertGreater(icon_px[center_icon + 1], 200)
        self.assertLess(icon_px[center_icon], 20)

        bw, bh, banner_px = title_art.read_png(out_dir / "banner.png")
        self.assertEqual((bw, bh), (256, 128))
        center_banner = (64 * 256 + 128) * 4
        self.assertGreater(banner_px[center_banner + 2], 200)
        self.assertLess(banner_px[center_banner], 20)

        with wave.open(str(out_dir / "banner.wav"), "rb") as handle:
            self.assertEqual((handle.getnchannels(), handle.getsampwidth(), handle.getframerate()), (2, 2, 28000))
            self.assertEqual(handle.getnframes(), 84000)
            samples = struct.unpack("<168000h", handle.readframes(84000))
        self.assertEqual(samples[:2], (1200, -1200))
        self.assertEqual(samples[-2:], (0, 0))

    def test_eu_txd_and_case_insensitive_audio_layout(self):
        game = self._make_synthetic_game(txd_name="loadsuk.txd", title_name="title_pc_EU", lowercase_audio=True)
        out_dir = self.root / "eu-out"
        code, out, err = run_tool("--game-dir", game, "--out-dir", out_dir)
        self.assertEqual((code, err), (0, ""))
        self.assertIn("title_pc_EU", out)
        self.assertTrue((out_dir / "icon.png").is_file())
        self.assertTrue((out_dir / "banner.png").is_file())
        self.assertTrue((out_dir / "banner.wav").is_file())

    def test_fallback_texture_selection_when_named_defaults_absent(self):
        game = self.root / "fallback-game"
        (game / "models" / "txd").mkdir(parents=True)
        fallback_tex = build_native_struct(
            "loadsc0", 16, 16, make_dxt1_grid(16, 16, lambda bx, by: (180, 90, 240)),
            raster_format=extract_art.RASTER_565, field=extract_art.D3DFMT_DXT1, flags=0,
        )
        (game / "models" / "txd" / "LOADSCS.txd").write_bytes(build_txd([fallback_tex]))
        out_dir = self.root / "fallback-out"
        code, out, err = run_tool("--game-dir", game, "--out-dir", out_dir, "--only", "icon,banner")
        self.assertEqual((code, err), (0, ""))
        self.assertIn("loadsc0", out)
        self.assertEqual(title_art.read_png(out_dir / "icon.png")[:2], (48, 48))
        self.assertEqual(title_art.read_png(out_dir / "banner.png")[:2], (256, 128))

    def test_standalone_overrides_without_game_dir(self):
        # Non-48x48 icon override scales cleanly to 48x48.
        custom_icon = self.root / "my-icon.png"
        title_art.write_png(custom_icon, 96, 64, bytearray([220, 40, 80, 255] * (96 * 64)))
        out_icon = self.root / "out-icon"
        code, _, err = run_tool("--out-dir", out_icon, "--icon-override", custom_icon)
        self.assertEqual((code, err), (0, ""))
        iw, ih, ipx = title_art.read_png(out_icon / "icon.png")
        self.assertEqual((iw, ih), (48, 48))
        self.assertEqual(tuple(ipx[0:4]), (220, 40, 80, 255))
        self.assertFalse((out_icon / "banner.png").exists())
        self.assertFalse((out_icon / "banner.wav").exists())

        # Non-256x128 banner override scales cleanly to 256x128.
        custom_banner = self.root / "my-banner.png"
        title_art.write_png(custom_banner, 300, 300, bytearray([30, 180, 210, 255] * (300 * 300)))
        out_banner = self.root / "out-banner"
        code, _, err = run_tool("--out-dir", out_banner, "--banner-override", custom_banner)
        self.assertEqual((code, err), (0, ""))
        bw, bh, bpx = title_art.read_png(out_banner / "banner.png")
        self.assertEqual((bw, bh), (256, 128))
        self.assertEqual(tuple(bpx[0:4]), (30, 180, 210, 255))
        self.assertFalse((out_banner / "icon.png").exists())

        # Mono 16-bit PCM WAV override copies verbatim.
        custom_wav = write_pcm_wav(self.root / "my-tune.wav", channels=1, rate=22050, frames=500)
        out_audio = self.root / "out-audio"
        code, _, err = run_tool("--out-dir", out_audio, "--audio-override", custom_wav)
        self.assertEqual((code, err), (0, ""))
        self.assertEqual((out_audio / "banner.wav").read_bytes(), custom_wav.read_bytes())
        self.assertFalse((out_audio / "icon.png").exists())

    def test_game_dir_combined_with_single_override_and_only_filter(self):
        game = self._make_synthetic_game()
        custom_icon = self.root / "override-icon.png"
        title_art.write_png(custom_icon, 48, 48, bytearray([250, 200, 10, 255] * (48 * 48)))
        out_dir = self.root / "combined"
        code, _, err = run_tool("--game-dir", game, "--out-dir", out_dir, "--icon-override", custom_icon)
        self.assertEqual((code, err), (0, ""))
        _, _, ipx = title_art.read_png(out_dir / "icon.png")
        self.assertEqual(tuple(ipx[0:4]), (250, 200, 10, 255))
        self.assertTrue((out_dir / "banner.png").is_file())
        self.assertTrue((out_dir / "banner.wav").is_file())

        only_dir = self.root / "only-icon-audio"
        code, _, err = run_tool("--game-dir", game, "--out-dir", only_dir, "--only", "icon,audio")
        self.assertEqual((code, err), (0, ""))
        self.assertTrue((only_dir / "icon.png").is_file())
        self.assertFalse((only_dir / "banner.png").exists())
        self.assertTrue((only_dir / "banner.wav").is_file())

    def test_error_paths_fail_cleanly_without_leftover_temps(self):
        out_dir = self.root / "err-out"
        code, out, err = run_tool("--out-dir", out_dir)
        self.assertEqual((code, out), (1, ""))
        self.assertTrue(err.startswith("extract-game-art: "), err)
        self.assertEqual(len(err.splitlines()), 1)

        empty_game = self.root / "empty-game"
        empty_game.mkdir()
        code, out, err = run_tool("--game-dir", empty_game, "--out-dir", out_dir)
        self.assertEqual((code, out), (1, ""))
        self.assertTrue(err.startswith("extract-game-art: "), err)
        self.assertFalse(list(out_dir.glob("*.tmp")))

        bad_audio = self.root / "not-a-wav.bin"
        bad_audio.write_bytes(b"not valid audio data")
        code, out, err = run_tool("--out-dir", out_dir, "--audio-override", bad_audio)
        self.assertEqual((code, out), (1, ""))
        self.assertTrue(err.startswith("extract-game-art: "), err)
        self.assertFalse((out_dir / "banner.wav").exists())
        self.assertFalse((out_dir / "banner.wav.tmp").exists())


class PackagingMetadataTests(unittest.TestCase):
    def test_build_id_cmake_emits_custom_branding_flag(self):
        cmake = shutil.which("cmake")
        if not cmake:
            self.skipTest("cmake is not installed")
        with tempfile.TemporaryDirectory(prefix="build-id-test-") as tmp:
            header = Path(tmp) / "build_id_3ds.h"
            script = ROOT / "port" / "3ds" / "tools" / "build-id.cmake"

            for extra_args, expected_flag in (
                ([], "0"),
                (["-DGTASA_3DS_CUSTOM_BRANDING=0"], "0"),
                (["-DGTASA_3DS_CUSTOM_BRANDING=1"], "1"),
            ):
                with self.subTest(extra_args=extra_args):
                    proc = subprocess.run(
                        [cmake, f"-DROOT={ROOT}", f"-DOUT={header}", *extra_args, "-P", str(script)],
                        capture_output=True,
                        text=True,
                        check=False,
                    )
                    self.assertEqual(proc.returncode, 0, proc.stderr)
                    content = header.read_text(encoding="utf-8")
                    self.assertRegex(content, r'#define GTASA_3DS_BUILD_ID "[^"]+"')
                    self.assertRegex(content, r'#define GTASA_3DS_VERSION "[^"]+"')
                    self.assertIn(f"#define GTASA_3DS_CUSTOM_BRANDING {expected_flag}", content)

    def test_container_rsf_and_cmake_cia_versioning(self):
        rsf_text = (ROOT / "port" / "3ds" / "packaging" / "container.rsf").read_text(encoding="utf-8")
        self.assertIn("- gsp::Lcd", rsf_text)
        self.assertNotIn("RemasterVersion: 2", rsf_text)
        # Verify gsp::Lcd appears right after gsp::Gpu in ServiceAccessControl.
        self.assertRegex(rsf_text, r"- gsp::Gpu\n\s+- gsp::Lcd\n\s+- hid:USER")

        # Verify am:net appears alongside am:u for direct in-menu CIA updates.
        self.assertIn("- am:net", rsf_text)

        cmake_text = (ROOT / "port" / "3ds" / "CMakeLists.txt").read_text(encoding="utf-8")
        self.assertIn("-ver ${GTASA_CIA_VERSION_U16}", cmake_text)
        self.assertNotIn("-major ${GTASA_CIA_MAJOR}", cmake_text)
        self.assertNotIn("-minor ${GTASA_CIA_MINOR}", cmake_text)
        self.assertNotIn("-micro ${GTASA_CIA_MICRO}", cmake_text)
        self.assertIn("-DGTASA_3DS_CUSTOM_BRANDING=${GTASA_3DS_CUSTOM_BRANDING_VAL}", cmake_text)

        # Verify current VERSION maps cleanly above legacy 2.0.0 (0x0800) with minor=0.
        version_text = (ROOT / "port" / "3ds" / "VERSION").read_text(encoding="utf-8").strip()
        match = re.match(r"^(\d+)\.(\d+)\.(\d+)", version_text)
        self.assertIsNotNone(match)
        major = 2 + (int(match.group(1)) * 10) + int(match.group(2))
        minor = 0
        micro = int(match.group(3))
        version_u16 = (major * 1024) + (minor * 16) + micro
        self.assertGreater(version_u16, 0x0800)
        if version_text == "0.1.0":
            self.assertEqual(version_u16, 0x0C00)


if __name__ == "__main__":
    unittest.main()
