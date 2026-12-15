#!/usr/bin/env python3
"""Extract 3DS title icon, banner, and audio from PC 1.0 game data or overrides.

Reads RenderWare 3.6 TXD artwork (models/txd/LOADSCS.txd) and the PC 1.0 loading
tune bank (audio/CONFIG/BankLkup.dat, PakFiles.dat, audio/SFX/GENRL) using only
the Python standard library. Individual PNG or WAV overrides take precedence
over game-data extraction and are formatted to 48x48 (icon), 256x128 (banner),
and 16-bit PCM WAV (audio).
"""

import argparse
import importlib.util
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import wave

RW_ID_STRUCT = 0x0001
RW_ID_TEXTURENATIVE = 0x0015
RW_ID_TEXDICTIONARY = 0x0016

PLATFORM_D3D8 = 8
PLATFORM_D3D9 = 9

D3DFMT_A8R8G8B8 = 21
D3DFMT_X8R8G8B8 = 22
D3DFMT_R5G6B5 = 23
D3DFMT_X1R5G5B5 = 24
D3DFMT_A1R5G5B5 = 25
D3DFMT_A4R4G4B4 = 26
D3DFMT_P8 = 41
D3DFMT_L8 = 50
D3DFMT_DXT1 = 0x31545844
D3DFMT_DXT2 = 0x32545844
D3DFMT_DXT3 = 0x33545844
D3DFMT_DXT4 = 0x34545844
D3DFMT_DXT5 = 0x35545844

RASTER_PIXEL_MASK = 0x0F00
RASTER_1555 = 0x0100
RASTER_565 = 0x0200
RASTER_4444 = 0x0300
RASTER_LUM8 = 0x0400
RASTER_8888 = 0x0500
RASTER_888 = 0x0600
RASTER_555 = 0x0A00
RASTER_PAL8 = 0x2000
RASTER_PAL4 = 0x4000

SOURCE_HEADER_BYTES = 88
CHUNK_HEADER_BYTES = 12
ALL_ASSETS = ("icon", "banner", "audio")

# Default crops match PC 1.0 4:3-stretched loading and title textures.
ICON_TEXTURE_NAME = "loadsc8"
ICON_REF_SIZE = (512, 512)
ICON_REF_CROP = (238, 4, 186, 248)
ICON_FALLBACK_NAMES = ("loadsc0", "title_pc_US", "title_pc_EU")

BANNER_TITLE_NAMES = (
    "title_pc_US",
    "title_pc_EU",
    "title_pc_UK",
    "title_pc_FR",
    "title_pc_GE",
    "title_pc_IT",
    "title_pc_SP",
)
BANNER_REF_SIZE = (1024, 1024)
BANNER_REF_CROP = (0, 40, 1024, 682)
BANNER_FALLBACK_NAMES = ("loadsc0",)

R5_TABLE = tuple(((value << 3) | (value >> 2)) for value in range(32))
G6_TABLE = tuple(((value << 2) | (value >> 4)) for value in range(64))

_DXT1_STRUCT = struct.Struct("<HHI")
_DXT_ALPHA_STRUCT = struct.Struct("<QHHI")


def _load_title_art():
    """Load the sibling title-art.py tool module for PNG and sound helpers."""
    tool_path = Path(__file__).resolve().with_name("title-art.py")
    spec = importlib.util.spec_from_file_location("gtasa_title_art", tool_path)
    if spec is None or spec.loader is None:
        raise RuntimeError(f"cannot load {tool_path}")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


title_art = _load_title_art()


class TxdTexture:
    """Parsed RenderWare 3.6 D3D8/D3D9 texture record ready for level-0 decoding."""

    __slots__ = (
        "name",
        "mask",
        "platform",
        "pixel_format",
        "declared_alpha",
        "width",
        "height",
        "palette",
        "palette_entries",
        "level0_data",
    )

    def __init__(self, name, mask, platform, pixel_format, declared_alpha,
                 width, height, palette, palette_entries, level0_data):
        self.name = name
        self.mask = mask
        self.platform = platform
        self.pixel_format = pixel_format
        self.declared_alpha = declared_alpha
        self.width = width
        self.height = height
        self.palette = palette
        self.palette_entries = palette_entries
        self.level0_data = level0_data


def _dxt_format_name(fourcc):
    return {
        D3DFMT_DXT1: "DXT1",
        D3DFMT_DXT2: "DXT2",
        D3DFMT_DXT3: "DXT3",
        D3DFMT_DXT4: "DXT4",
        D3DFMT_DXT5: "DXT5",
    }.get(fourcc)


def _raster_pixel_format(raster_format):
    if raster_format & RASTER_PAL8:
        return "PAL8"
    if raster_format & RASTER_PAL4:
        return "PAL4"
    return {
        RASTER_1555: "1555",
        RASTER_565: "565",
        RASTER_4444: "4444",
        RASTER_LUM8: "LUM8",
        RASTER_8888: "8888",
        RASTER_888: "888",
        RASTER_555: "555",
    }.get(raster_format & RASTER_PIXEL_MASK)


def _d3d9_pixel_format(d3d_format, raster_format):
    if raster_format & (RASTER_PAL8 | RASTER_PAL4):
        return _raster_pixel_format(raster_format)
    mapped = {
        D3DFMT_A8R8G8B8: "8888",
        D3DFMT_X8R8G8B8: "888",
        D3DFMT_R5G6B5: "565",
        D3DFMT_X1R5G5B5: "555",
        D3DFMT_A1R5G5B5: "1555",
        D3DFMT_A4R4G4B4: "4444",
        D3DFMT_L8: "LUM8",
        D3DFMT_P8: "PAL8",
    }.get(d3d_format)
    if mapped is not None:
        return mapped
    return _dxt_format_name(d3d_format)


def _is_dxt(pixel_format):
    return pixel_format in ("DXT1", "DXT2", "DXT3", "DXT4", "DXT5")


def _bytes_per_pixel(pixel_format):
    if pixel_format in ("8888", "888"):
        return 4
    if pixel_format in ("565", "1555", "555", "4444"):
        return 2
    return 1


def _expected_level0_bytes(pixel_format, width, height):
    if _is_dxt(pixel_format):
        block_bytes = 8 if pixel_format == "DXT1" else 16
        return ((width + 3) // 4) * ((height + 3) // 4) * block_bytes
    if pixel_format == "PAL4":
        return (width * height + 1) // 2
    return width * height * _bytes_per_pixel(pixel_format)


def _read_chunk_header(data, offset, limit):
    if offset > limit or limit - offset < CHUNK_HEADER_BYTES:
        raise ValueError("RenderWare chunk header is truncated")
    chunk_type, chunk_size, _ = struct.unpack_from("<III", data, offset)
    payload_start = offset + CHUNK_HEADER_BYTES
    payload_end = payload_start + chunk_size
    if payload_end > limit:
        raise ValueError("RenderWare chunk payload extends past file end")
    return chunk_type, payload_start, payload_end


def _parse_native_texture(struct_data):
    if len(struct_data) < SOURCE_HEADER_BYTES:
        raise ValueError("RenderWare texture header is truncated")
    platform, _ = struct.unpack_from("<II", struct_data, 0)
    if platform not in (PLATFORM_D3D8, PLATFORM_D3D9):
        raise ValueError(f"unsupported RenderWare texture platform {platform}")
    name = struct_data[8:40].split(b"\0", 1)[0].decode("ascii", "replace")
    mask = struct_data[40:72].split(b"\0", 1)[0].decode("ascii", "replace")
    raster_format, field, width, height, _depth, levels, _raster_type, flags = struct.unpack_from(
        "<IIHHBBBB", struct_data, 72
    )
    if platform == PLATFORM_D3D9:
        pixel_format = _d3d9_pixel_format(field, raster_format)
        declared_alpha = (
            (flags & 1) != 0
            or field in (D3DFMT_A8R8G8B8, D3DFMT_A1R5G5B5, D3DFMT_A4R4G4B4)
            or (_is_dxt(pixel_format) and pixel_format != "DXT1")
        )
    else:
        fourccs = (0, D3DFMT_DXT1, D3DFMT_DXT2, D3DFMT_DXT3, D3DFMT_DXT4, D3DFMT_DXT5)
        if flags > 5:
            raise ValueError(f"unsupported D3D8 compression {flags}")
        pixel_format = _dxt_format_name(fourccs[flags]) if flags else _raster_pixel_format(raster_format)
        declared_alpha = field != 0 or (_is_dxt(pixel_format) and pixel_format != "DXT1")

    if pixel_format is None:
        raise ValueError(f"unsupported pixel format in texture '{name}'")
    if pixel_format in ("888", "565", "555", "LUM8"):
        declared_alpha = False
    if width == 0 or height == 0 or levels == 0:
        raise ValueError(f"invalid dimensions or mip count in texture '{name}'")

    offset = SOURCE_HEADER_BYTES
    palette = b""
    palette_entries = 0
    if pixel_format in ("PAL8", "PAL4"):
        palette_entries = 256 if pixel_format == "PAL8" else 32
        palette_bytes = palette_entries * 4
        if len(struct_data) - offset < palette_bytes:
            raise ValueError(f"truncated palette in texture '{name}'")
        palette = struct_data[offset:offset + palette_bytes]
        offset += palette_bytes

    if len(struct_data) - offset < 4:
        raise ValueError(f"missing level 0 size in texture '{name}'")
    level0_size = struct.unpack_from("<I", struct_data, offset)[0]
    offset += 4
    if level0_size > len(struct_data) - offset:
        raise ValueError(f"truncated level 0 data in texture '{name}'")
    expected = _expected_level0_bytes(pixel_format, width, height)
    if level0_size < expected:
        raise ValueError(f"short level 0 payload in texture '{name}'")
    level0_data = memoryview(struct_data)[offset:offset + level0_size]

    return TxdTexture(
        name=name,
        mask=mask,
        platform=platform,
        pixel_format=pixel_format,
        declared_alpha=declared_alpha,
        width=width,
        height=height,
        palette=palette,
        palette_entries=palette_entries,
        level0_data=level0_data,
    )


def parse_txd_bytes(data):
    """Parse all RenderWare native textures from an in-memory TXD payload."""
    chunk_type, txd_start, txd_end = _read_chunk_header(data, 0, len(data))
    if chunk_type != RW_ID_TEXDICTIONARY:
        raise ValueError("file does not begin with a RenderWare texture dictionary")

    # Skip dictionary header struct before iterating texture native chunks.
    header_type, header_start, offset = _read_chunk_header(data, txd_start, txd_end)
    if header_type != RW_ID_STRUCT or offset - header_start < 4:
        raise ValueError("missing texture dictionary header struct")

    textures = []
    while offset < txd_end:
        child_type, child_start, child_end = _read_chunk_header(data, offset, txd_end)
        offset = child_end
        if child_type != RW_ID_TEXTURENATIVE:
            continue
        inner_type, inner_start, inner_end = _read_chunk_header(data, child_start, child_end)
        if inner_type != RW_ID_STRUCT:
            raise ValueError("texture native chunk is missing its struct payload")
        textures.append(_parse_native_texture(data[inner_start:inner_end]))
    return textures


def parse_txd(path):
    """Read and parse all RenderWare native textures from a TXD file."""
    with open(path, "rb") as handle:
        data = handle.read()
    return parse_txd_bytes(data)


def _decode_dxt_region(texture, left, top, crop_w, crop_h):
    """Decode only the DXT1/2/3/4/5 blocks covering the requested crop region."""
    fmt = texture.pixel_format
    is_dxt1 = fmt == "DXT1"
    is_explicit_alpha = fmt in ("DXT2", "DXT3")
    punch_through = is_dxt1 and texture.declared_alpha
    block_bytes = 8 if is_dxt1 else 16
    blocks_wide = (texture.width + 3) // 4
    data = texture.level0_data

    bx_start = left // 4
    bx_end = (left + crop_w + 3) // 4
    by_start = top // 4
    by_end = (top + crop_h + 3) // 4

    out = bytearray(crop_w * crop_h * 4)
    out_stride = crop_w * 4
    r5 = R5_TABLE
    g6 = G6_TABLE
    unpack_dxt1 = _DXT1_STRUCT.unpack_from
    unpack_alpha = _DXT_ALPHA_STRUCT.unpack_from
    right_edge = left + crop_w
    bottom_edge = top + crop_h

    for by in range(by_start, by_end):
        y_base = by * 4
        row_block_offset = by * blocks_wide
        py_start = max(0, top - y_base)
        py_end = min(4, bottom_edge - y_base)
        for bx in range(bx_start, bx_end):
            x_base = bx * 4
            px_start = max(0, left - x_base)
            px_end = min(4, right_edge - x_base)
            pos = (row_block_offset + bx) * block_bytes

            if is_dxt1:
                c0, c1, indices = unpack_dxt1(data, pos)
                r0, g0, b0 = r5[(c0 >> 11) & 31], g6[(c0 >> 5) & 63], r5[c0 & 31]
                r1, g1, b1 = r5[(c1 >> 11) & 31], g6[(c1 >> 5) & 63], r5[c1 & 31]
                if c0 > c1:
                    palette = (
                        bytes((r0, g0, b0, 255)),
                        bytes((r1, g1, b1, 255)),
                        bytes(((2 * r0 + r1) // 3, (2 * g0 + g1) // 3, (2 * b0 + b1) // 3, 255)),
                        bytes(((r0 + 2 * r1) // 3, (g0 + 2 * g1) // 3, (b0 + 2 * b1) // 3, 255)),
                    )
                else:
                    palette = (
                        bytes((r0, g0, b0, 255)),
                        bytes((r1, g1, b1, 255)),
                        bytes(((r0 + r1) // 2, (g0 + g1) // 2, (b0 + b1) // 2, 255)),
                        b"\x00\x00\x00\x00" if punch_through else b"\x00\x00\x00\xff",
                    )
                if px_start == 0 and px_end == 4:
                    for py in range(py_start, py_end):
                        row_shift = py * 8
                        dst = (y_base + py - top) * out_stride + (x_base - left) * 4
                        out[dst:dst + 16] = (
                            palette[(indices >> row_shift) & 3]
                            + palette[(indices >> (row_shift + 2)) & 3]
                            + palette[(indices >> (row_shift + 4)) & 3]
                            + palette[(indices >> (row_shift + 6)) & 3]
                        )
                else:
                    for py in range(py_start, py_end):
                        dst_row = (y_base + py - top) * out_stride
                        row_idx = py * 4
                        for px in range(px_start, px_end):
                            dst = dst_row + (x_base + px - left) * 4
                            out[dst:dst + 4] = palette[(indices >> ((row_idx + px) * 2)) & 3]
            else:
                alpha_word, c0, c1, indices = unpack_alpha(data, pos)
                r0, g0, b0 = r5[(c0 >> 11) & 31], g6[(c0 >> 5) & 63], r5[c0 & 31]
                r1, g1, b1 = r5[(c1 >> 11) & 31], g6[(c1 >> 5) & 63], r5[c1 & 31]
                rgb = (
                    (r0, g0, b0),
                    (r1, g1, b1),
                    ((2 * r0 + r1) // 3, (2 * g0 + g1) // 3, (2 * b0 + b1) // 3),
                    ((r0 + 2 * r1) // 3, (g0 + 2 * g1) // 3, (b0 + 2 * b1) // 3),
                )
                if is_explicit_alpha:
                    for py in range(py_start, py_end):
                        dst_row = (y_base + py - top) * out_stride
                        row_idx = py * 4
                        for px in range(px_start, px_end):
                            p = row_idx + px
                            color = rgb[(indices >> (p * 2)) & 3]
                            alpha = ((alpha_word >> (p * 4)) & 15) * 17
                            dst = dst_row + (x_base + px - left) * 4
                            out[dst] = color[0]
                            out[dst + 1] = color[1]
                            out[dst + 2] = color[2]
                            out[dst + 3] = alpha
                else:
                    a0 = alpha_word & 255
                    a1 = (alpha_word >> 8) & 255
                    alpha_idx = alpha_word >> 16
                    if a0 > a1:
                        atable = (
                            a0,
                            a1,
                            (6 * a0 + a1) // 7,
                            (5 * a0 + 2 * a1) // 7,
                            (4 * a0 + 3 * a1) // 7,
                            (3 * a0 + 4 * a1) // 7,
                            (2 * a0 + 5 * a1) // 7,
                            (a0 + 6 * a1) // 7,
                        )
                    else:
                        atable = (
                            a0,
                            a1,
                            (4 * a0 + a1) // 5,
                            (3 * a0 + 2 * a1) // 5,
                            (2 * a0 + 3 * a1) // 5,
                            (a0 + 4 * a1) // 5,
                            0,
                            255,
                        )
                    for py in range(py_start, py_end):
                        dst_row = (y_base + py - top) * out_stride
                        row_idx = py * 4
                        for px in range(px_start, px_end):
                            p = row_idx + px
                            color = rgb[(indices >> (p * 2)) & 3]
                            alpha = atable[(alpha_idx >> (p * 3)) & 7]
                            dst = dst_row + (x_base + px - left) * 4
                            out[dst] = color[0]
                            out[dst + 1] = color[1]
                            out[dst + 2] = color[2]
                            out[dst + 3] = alpha

    if not texture.declared_alpha:
        out[3::4] = b"\xff" * (crop_w * crop_h)
    return out


def decode_texture_region(texture, crop=None):
    """Decode level 0 (or a sub-rectangle) of a parsed TxdTexture into RGBA."""
    if crop is None:
        left, top, crop_w, crop_h = 0, 0, texture.width, texture.height
    else:
        left, top, crop_w, crop_h = crop
        if crop_w <= 0 or crop_h <= 0:
            raise ValueError("crop is empty")
        if left < 0 or top < 0 or left + crop_w > texture.width or top + crop_h > texture.height:
            raise ValueError("crop reaches outside the texture")

    fmt = texture.pixel_format
    if _is_dxt(fmt):
        return crop_w, crop_h, _decode_dxt_region(texture, left, top, crop_w, crop_h)

    data = texture.level0_data
    out = bytearray(crop_w * crop_h * 4)
    width = texture.width
    height = texture.height
    r5 = R5_TABLE
    g6 = G6_TABLE

    if fmt == "PAL4" and len(data) < width * height:
        palette = texture.palette
        for dy in range(crop_h):
            sy = top + dy
            dst_row = dy * crop_w * 4
            for dx in range(crop_w):
                pixel_idx = sy * width + left + dx
                pidx = (data[pixel_idx // 2] >> ((pixel_idx & 1) * 4)) & 15
                dst = dst_row + dx * 4
                out[dst:dst + 4] = palette[pidx * 4:pidx * 4 + 4]
    else:
        bpp = _bytes_per_pixel(fmt)
        pitch = width * bpp
        if len(data) % height == 0 and len(data) // height > pitch:
            pitch = len(data) // height
        if fmt in ("8888", "888"):
            opaque = fmt == "888"
            for dy in range(crop_h):
                src_row = (top + dy) * pitch + left * 4
                dst_row = dy * crop_w * 4
                for dx in range(crop_w):
                    src = src_row + dx * 4
                    dst = dst_row + dx * 4
                    out[dst] = data[src + 2]
                    out[dst + 1] = data[src + 1]
                    out[dst + 2] = data[src]
                    out[dst + 3] = 255 if opaque else data[src + 3]
        elif fmt == "565":
            for dy in range(crop_h):
                src_row = (top + dy) * pitch + left * 2
                dst_row = dy * crop_w * 4
                for dx in range(crop_w):
                    pixel = struct.unpack_from("<H", data, src_row + dx * 2)[0]
                    dst = dst_row + dx * 4
                    out[dst] = r5[(pixel >> 11) & 31]
                    out[dst + 1] = g6[(pixel >> 5) & 63]
                    out[dst + 2] = r5[pixel & 31]
                    out[dst + 3] = 255
        elif fmt in ("1555", "555"):
            has_alpha_bit = fmt == "1555"
            for dy in range(crop_h):
                src_row = (top + dy) * pitch + left * 2
                dst_row = dy * crop_w * 4
                for dx in range(crop_w):
                    pixel = struct.unpack_from("<H", data, src_row + dx * 2)[0]
                    dst = dst_row + dx * 4
                    out[dst] = r5[(pixel >> 10) & 31]
                    out[dst + 1] = r5[(pixel >> 5) & 31]
                    out[dst + 2] = r5[pixel & 31]
                    out[dst + 3] = 0 if (has_alpha_bit and not (pixel & 0x8000)) else 255
        elif fmt == "4444":
            for dy in range(crop_h):
                src_row = (top + dy) * pitch + left * 2
                dst_row = dy * crop_w * 4
                for dx in range(crop_w):
                    pixel = struct.unpack_from("<H", data, src_row + dx * 2)[0]
                    dst = dst_row + dx * 4
                    out[dst] = ((pixel >> 8) & 15) * 17
                    out[dst + 1] = ((pixel >> 4) & 15) * 17
                    out[dst + 2] = (pixel & 15) * 17
                    out[dst + 3] = ((pixel >> 12) & 15) * 17
        elif fmt == "LUM8":
            for dy in range(crop_h):
                src_row = (top + dy) * pitch + left
                dst_row = dy * crop_w * 4
                for dx in range(crop_w):
                    value = data[src_row + dx]
                    dst = dst_row + dx * 4
                    out[dst] = value
                    out[dst + 1] = value
                    out[dst + 2] = value
                    out[dst + 3] = 255
        else:
            palette = texture.palette
            mask = texture.palette_entries - 1
            for dy in range(crop_h):
                src_row = (top + dy) * pitch + left
                dst_row = dy * crop_w * 4
                for dx in range(crop_w):
                    pidx = data[src_row + dx] & mask
                    dst = dst_row + dx * 4
                    out[dst:dst + 4] = palette[pidx * 4:pidx * 4 + 4]

    if not texture.declared_alpha:
        out[3::4] = b"\xff" * (crop_w * crop_h)
    return crop_w, crop_h, out


def _scale_reference_crop(width, height, ref_size, ref_crop):
    """Map a reference-resolution crop proportionally onto another texture size."""
    ref_w, ref_h = ref_size
    if (width, height) == (ref_w, ref_h):
        return ref_crop
    rx, ry, rw, rh = ref_crop
    left = max(0, min(width - 1, int(round(rx * width / ref_w))))
    top = max(0, min(height - 1, int(round(ry * height / ref_h))))
    crop_w = max(1, min(width - left, int(round(rw * width / ref_w))))
    crop_h = max(1, min(height - top, int(round(rh * height / ref_h))))
    return left, top, crop_w, crop_h


def _find_texture(textures, names):
    by_lower = {tex.name.lower(): tex for tex in textures}
    for name in names:
        found = by_lower.get(name.lower())
        if found is not None:
            return found
    return None


def _locate_loadscs(game_dir):
    for filename in ("LOADSCS.txd", "LOADSUK.txd"):
        try:
            return title_art.resolve(str(game_dir), "models", "txd", filename)
        except ValueError:
            continue
    raise ValueError(f"models/txd/LOADSCS.txd not found in {game_dir}")


def _select_game_texture(textures, kind, explicit_name=None, explicit_crop=None):
    if not textures:
        raise ValueError("texture dictionary contains no textures")
    if explicit_name:
        tex = _find_texture(textures, (explicit_name,))
        if tex is None:
            raise ValueError(f"texture '{explicit_name}' not found in TXD")
        crop = explicit_crop or title_art.default_crop(kind, tex.width, tex.height)
        return tex, crop

    if kind == "icon":
        tex = _find_texture(textures, (ICON_TEXTURE_NAME,))
        if tex is not None:
            crop = explicit_crop or _scale_reference_crop(
                tex.width, tex.height, ICON_REF_SIZE, ICON_REF_CROP
            )
            return tex, crop
        tex = _find_texture(textures, ICON_FALLBACK_NAMES) or textures[0]
        crop = explicit_crop or title_art.default_crop("icon", tex.width, tex.height)
        return tex, crop

    tex = _find_texture(textures, BANNER_TITLE_NAMES)
    if tex is not None:
        crop = explicit_crop or _scale_reference_crop(
            tex.width, tex.height, BANNER_REF_SIZE, BANNER_REF_CROP
        )
        return tex, crop
    tex = _find_texture(textures, BANNER_FALLBACK_NAMES) or textures[0]
    crop = explicit_crop or title_art.default_crop("banner", tex.width, tex.height)
    return tex, crop


def _validate_crop(crop, width, height):
    left, top, crop_w, crop_h = crop
    if crop_w <= 0 or crop_h <= 0:
        raise ValueError("crop is empty")
    if left < 0 or top < 0 or left + crop_w > width or top + crop_h > height:
        raise ValueError("crop reaches outside the picture")
    return crop


def _read_override_image(path):
    """Read an 8-bit RGB/RGBA PNG natively, falling back to Pillow when installed."""
    try:
        return title_art.read_png(path)
    except ValueError as original_error:
        try:
            from PIL import Image  # type: ignore
        except ImportError:
            raise original_error
        try:
            with Image.open(path) as img:
                rgba = img.convert("RGBA")
                return rgba.width, rgba.height, bytearray(rgba.tobytes())
        except Exception:
            raise original_error


def _write_scaled_image(kind, width, height, pixels, crop, output_path):
    out_w, out_h = title_art.SIZES[kind]
    left, top, crop_w, crop_h = _validate_crop(crop, width, height)
    if (left, top, crop_w, crop_h) == (0, 0, out_w, out_h) and (width, height) == (out_w, out_h):
        scaled = pixels
    else:
        scaled = title_art.scale(width, height, pixels, (left, top, crop_w, crop_h), out_w, out_h)
    title_art.write_png(output_path, out_w, out_h, scaled)
    return out_w, out_h


def _atomic_copy(src_path, dst_path):
    temporary = os.fspath(dst_path) + ".tmp"
    try:
        shutil.copyfile(src_path, temporary)
        os.replace(temporary, dst_path)
    except BaseException:
        try:
            os.unlink(temporary)
        except FileNotFoundError:
            pass
        raise


def _validate_pcm_wav(path):
    with wave.open(os.fspath(path), "rb") as handle:
        channels = handle.getnchannels()
        width = handle.getsampwidth()
        rate = handle.getframerate()
        frames = handle.getnframes()
        comptype = handle.getcomptype()
    if comptype != "NONE" or width != 2 or channels not in (1, 2) or rate <= 0 or frames <= 0:
        raise ValueError("WAV audio must be uncompressed 16-bit mono or stereo PCM")
    return channels, rate, frames


def _process_audio_override(source_path, output_path, max_seconds):
    try:
        channels, rate, frames = _validate_pcm_wav(source_path)
        _atomic_copy(source_path, output_path)
        return channels, rate, frames
    except (wave.Error, ValueError, EOFError) as wav_error:
        ffmpeg = shutil.which("ffmpeg")
        if not ffmpeg:
            raise ValueError(
                f"audio override '{source_path}' is not a valid 16-bit PCM WAV ({wav_error})"
            ) from None
        temporary = os.fspath(output_path) + ".tmp"
        command = [
            ffmpeg,
            "-y",
            "-v",
            "error",
            "-i",
            os.fspath(source_path),
            "-t",
            f"{max_seconds:g}",
            "-ac",
            "2",
            "-ar",
            "22050",
            "-sample_fmt",
            "s16",
            "-f",
            "wav",
            temporary,
        ]
        try:
            result = subprocess.run(command, capture_output=True, text=True, check=False)
            if result.returncode != 0:
                detail = result.stderr.strip().splitlines()[-1] if result.stderr.strip() else "conversion failed"
                raise ValueError(f"ffmpeg could not convert '{source_path}': {detail}")
            channels, rate, frames = _validate_pcm_wav(temporary)
            os.replace(temporary, output_path)
            return channels, rate, frames
        except BaseException:
            try:
                os.unlink(temporary)
            except FileNotFoundError:
                pass
            raise


def _parse_only(text):
    if text is None:
        return None
    parts = [item.strip().lower() for item in text.split(",") if item.strip()]
    if not parts:
        raise argparse.ArgumentTypeError("--only must name at least one of icon, banner, audio")
    unknown = [item for item in parts if item not in ALL_ASSETS]
    if unknown:
        raise argparse.ArgumentTypeError(f"unknown asset name(s): {', '.join(unknown)}")
    ordered = []
    for item in ALL_ASSETS:
        if item in parts:
            ordered.append(item)
    return tuple(ordered)


def extract_assets(
    out_dir,
    game_dir=None,
    icon_override=None,
    banner_override=None,
    audio_override=None,
    only=None,
    icon_out=None,
    banner_out=None,
    audio_out=None,
    icon_texture=None,
    banner_texture=None,
    icon_crop=None,
    banner_crop=None,
    tune=0,
    start=0.0,
    seconds=3.0,
):
    """Extract and format requested 3DS title assets into out_dir."""
    if seconds <= 0.0:
        raise ValueError("--seconds must be positive")
    out_path = Path(out_dir)
    if only is not None:
        selected = only
    elif game_dir is not None:
        selected = ALL_ASSETS
    else:
        selected = tuple(
            asset
            for asset, override in (
                ("icon", icon_override),
                ("banner", banner_override),
                ("audio", audio_override),
            )
            if override is not None
        )
    if not selected:
        raise ValueError("specify --game-dir or at least one --*-override input")

    out_path.mkdir(parents=True, exist_ok=True)
    outputs = {
        "icon": Path(icon_out) if icon_out else out_path / "icon.png",
        "banner": Path(banner_out) if banner_out else out_path / "banner.png",
        "audio": Path(audio_out) if audio_out else out_path / "banner.wav",
    }

    txd_textures = None
    txd_path = None
    messages = []

    for asset in selected:
        target_path = outputs[asset]
        target_path.parent.mkdir(parents=True, exist_ok=True)

        if asset in ("icon", "banner"):
            override = icon_override if asset == "icon" else banner_override
            explicit_crop = icon_crop if asset == "icon" else banner_crop
            if override is not None:
                width, height, pixels = _read_override_image(override)
                out_w, out_h = title_art.SIZES[asset]
                if explicit_crop is not None:
                    crop = explicit_crop
                elif (width, height) == (out_w, out_h):
                    crop = (0, 0, width, height)
                else:
                    crop = title_art.default_crop(asset, width, height)
                _write_scaled_image(asset, width, height, pixels, crop, target_path)
                messages.append(f"extract-game-art: wrote {target_path} ({out_w}x{out_h}) from override {override}")
            else:
                if game_dir is None:
                    raise ValueError(f"{asset} requires --game-dir or --{asset}-override")
                if txd_textures is None:
                    txd_path = _locate_loadscs(game_dir)
                    txd_textures = parse_txd(txd_path)
                explicit_name = icon_texture if asset == "icon" else banner_texture
                tex, crop = _select_game_texture(
                    txd_textures, asset, explicit_name=explicit_name, explicit_crop=explicit_crop
                )
                crop = _validate_crop(crop, tex.width, tex.height)
                region_w, region_h, pixels = decode_texture_region(tex, crop)
                out_w, out_h = _write_scaled_image(
                    asset, region_w, region_h, pixels, (0, 0, region_w, region_h), target_path
                )
                crop_text = ",".join(str(value) for value in crop)
                messages.append(
                    f"extract-game-art: wrote {target_path} ({out_w}x{out_h}) from "
                    f"{txd_path}:{tex.name} [{crop_text}]"
                )
        else:
            if audio_override is not None:
                channels, rate, frames = _process_audio_override(audio_override, target_path, seconds)
                ch_label = "mono" if channels == 1 else "stereo"
                messages.append(
                    f"extract-game-art: wrote {target_path} ({frames / rate:.2f} s, {rate} Hz {ch_label}) "
                    f"from override {audio_override}"
                )
            else:
                if game_dir is None:
                    raise ValueError("audio requires --game-dir or --audio-override")
                rate, left, right = title_art.read_tune(str(game_dir), tune)
                count, frames = title_art.cut_sound(rate, left, right, start, seconds)
                title_art.write_wav(str(target_path), rate, frames)
                messages.append(
                    f"extract-game-art: wrote {target_path} ({count / rate:.2f} s, {rate} Hz stereo) "
                    f"from loading tune {tune}"
                )

    return messages


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out-dir", required=True, metavar="DIR", help="Destination folder for extracted files")
    parser.add_argument("--game-dir", metavar="DIR", help="PC 1.0 game data directory")
    parser.add_argument("--icon-override", metavar="FILE", help="Custom icon PNG override")
    parser.add_argument("--banner-override", metavar="FILE", help="Custom banner PNG override")
    parser.add_argument("--audio-override", metavar="FILE", help="Custom banner WAV override")
    parser.add_argument("--only", type=_parse_only, metavar="LIST", help="Comma-separated subset of icon,banner,audio")
    parser.add_argument("--icon-out", metavar="FILE", help="Explicit output path for icon.png")
    parser.add_argument("--banner-out", metavar="FILE", help="Explicit output path for banner.png")
    parser.add_argument("--audio-out", metavar="FILE", help="Explicit output path for banner.wav")
    parser.add_argument("--icon-texture", metavar="NAME", help="Override TXD texture name for icon extraction")
    parser.add_argument("--banner-texture", metavar="NAME", help="Override TXD texture name for banner extraction")
    parser.add_argument("--icon-crop", type=title_art.parse_crop, metavar="X,Y,W,H", help="Override icon crop")
    parser.add_argument("--banner-crop", type=title_art.parse_crop, metavar="X,Y,W,H", help="Override banner crop")
    parser.add_argument("--tune", type=int, default=0, metavar="N", help="Loading tune variant index (default 0)")
    parser.add_argument("--start", type=float, default=0.0, metavar="S", help="Loading tune start offset in seconds")
    parser.add_argument("--seconds", type=float, default=3.0, metavar="S", help="Banner audio length in seconds")
    options = parser.parse_args(argv)

    try:
        messages = extract_assets(
            out_dir=options.out_dir,
            game_dir=options.game_dir,
            icon_override=options.icon_override,
            banner_override=options.banner_override,
            audio_override=options.audio_override,
            only=options.only,
            icon_out=options.icon_out,
            banner_out=options.banner_out,
            audio_out=options.audio_out,
            icon_texture=options.icon_texture,
            banner_texture=options.banner_texture,
            icon_crop=options.icon_crop,
            banner_crop=options.banner_crop,
            tune=options.tune,
            start=options.start,
            seconds=options.seconds,
        )
    except (OSError, ValueError) as error:
        reason = error.strerror if isinstance(error, OSError) and error.strerror else str(error)
        print(f"extract-game-art: {reason}", file=sys.stderr)
        return 1

    for line in messages:
        print(line)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
