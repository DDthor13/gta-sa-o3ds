#!/usr/bin/env python3
"""Build a rotating double-sided 3D Nintendo 3DS HOME Menu banner (CBMD).

Generates a self-contained CBMD binary containing an LZ11-compressed CGFX
3D scene and a CWAV audio clip from an 8-bit RGB/RGBA PNG image and a 16-bit
PCM WAV file, using only the Python standard library.

The 3D plaque displays the same un-mirrored image on both its front (+Z) and
back (-Z) faces, joined by a solid beveled metallic rim harmonized to the
artwork's border palette. Root bone billboarding is disabled so the 3DS HOME
Menu natively rotates the plaque in 3D and reacts to microphone input.
"""

import argparse
import math
import os
from pathlib import Path
import struct
import sys
import wave
import zlib

PNG_SIGNATURE = b"\x89PNG\r\n\x1a\n"
BANNER_WIDTH = 256
BANNER_HEIGHT = 128
MAX_CGFX_BYTES = 512 * 1024

# 3DS HOME Menu world geometry dimensions for the 2:1 banner plaque.
PLAQUE_WIDTH = 26.0
PLAQUE_HEIGHT = 13.0
PLAQUE_HALF_DEPTH = 0.85
BEVEL_DEPTH = 0.22
BEVEL_FLARE = 0.16
CORNER_ARC_SEGMENTS = 6

# CGFX / PICA200 texture format constants.
TEX_FORMAT_RGB8 = 1
TEX_FORMAT_RGBA4 = 4
GL_FORMAT_RGBA = 0x6752
GL_FORMAT_RGB = 0x6754
GL_TYPE_UNSIGNED_BYTE = 0x1401
GL_TYPE_UNSIGNED_SHORT_4_4_4_4 = 0x8033

# 8x8 Morton Z-order lookup table for PICA200 tiled textures.
MORTON_LUT = tuple(
    ((x & 1) << 0)
    | ((y & 1) << 1)
    | ((x & 2) << 1)
    | ((y & 2) << 2)
    | ((x & 4) << 2)
    | ((y & 4) << 3)
    for y in range(8)
    for x in range(8)
)


def _clamp(value, lo, hi):
    if value < lo:
        return lo
    if value > hi:
        return hi
    return value


def _paeth(left, above, upper_left):
    estimate = left + above - upper_left
    dl = abs(estimate - left)
    da = abs(estimate - above)
    du = abs(estimate - upper_left)
    if dl <= da and dl <= du:
        return left
    if da <= du:
        return above
    return upper_left


def read_png_rgba(path):
    """Read an 8-bit non-interlaced RGB or RGBA PNG into (width, height, rgba_bytes)."""
    with open(path, "rb") as handle:
        data = handle.read()
    if len(data) < 8 or data[:8] != PNG_SIGNATURE:
        raise ValueError(f"{path}: invalid PNG signature")
    header = None
    compressed = bytearray()
    offset = 8
    while offset < len(data):
        if len(data) - offset < 12:
            raise ValueError(f"{path}: truncated PNG chunk")
        length = struct.unpack_from(">I", data, offset)[0]
        kind = data[offset + 4:offset + 8]
        offset += 8
        if length > len(data) - offset - 4:
            raise ValueError(f"{path}: truncated PNG chunk payload")
        payload = data[offset:offset + length]
        offset += length + 4
        if kind == b"IHDR":
            if len(payload) != 13:
                raise ValueError(f"{path}: invalid IHDR chunk")
            header = struct.unpack(">IIBBBBB", payload)
        elif kind == b"IDAT":
            compressed.extend(payload)
        elif kind == b"IEND":
            break
    if header is None or not compressed:
        raise ValueError(f"{path}: missing IHDR or IDAT chunk")
    width, height, depth, color_type, compression, filtering, interlace = header
    if width == 0 or height == 0:
        raise ValueError(f"{path}: empty image")
    if depth != 8 or color_type not in (2, 6):
        raise ValueError(f"{path}: only 8-bit RGB and RGBA PNG files are supported")
    if compression != 0 or filtering != 0 or interlace != 0:
        raise ValueError(f"{path}: unsupported PNG encoding or interlacing")
    raw = zlib.decompress(bytes(compressed))
    channels = 3 if color_type == 2 else 4
    stride = width * channels
    if len(raw) < height * (stride + 1):
        raise ValueError(f"{path}: truncated decompressed PNG image")
    rgba = bytearray(width * height * 4)
    previous = bytearray(stride)
    pos = 0
    dst = 0
    for _ in range(height):
        flt = raw[pos]
        pos += 1
        if flt > 4:
            raise ValueError(f"{path}: unsupported PNG row filter {flt}")
        row = bytearray(raw[pos:pos + stride])
        pos += stride
        for i in range(stride):
            left = row[i - channels] if i >= channels else 0
            above = previous[i]
            upper_left = previous[i - channels] if i >= channels else 0
            if flt == 1:
                row[i] = (row[i] + left) & 255
            elif flt == 2:
                row[i] = (row[i] + above) & 255
            elif flt == 3:
                row[i] = (row[i] + ((left + above) >> 1)) & 255
            elif flt == 4:
                row[i] = (row[i] + _paeth(left, above, upper_left)) & 255
        if channels == 4:
            rgba[dst:dst + width * 4] = row
            dst += width * 4
        else:
            src = 0
            for _ in range(width):
                rgba[dst] = row[src]
                rgba[dst + 1] = row[src + 1]
                rgba[dst + 2] = row[src + 2]
                rgba[dst + 3] = 255
                src += 3
                dst += 4
        previous = row
    return width, height, bytes(rgba)


def scale_rgba(width, height, pixels, out_width, out_height):
    """Area-average scale RGBA pixels to (out_width, out_height)."""
    if (width, height) == (out_width, out_height):
        return pixels

    def _spans(src_size, dst_size):
        result = []
        for out_i in range(dst_size):
            begin = out_i * src_size
            end = (out_i + 1) * src_size
            first = begin // dst_size
            last = (end - 1) // dst_size
            items = []
            for src_i in range(first, last + 1):
                w = min(end, (src_i + 1) * dst_size) - max(begin, src_i * dst_size)
                if w:
                    items.append((src_i, w))
            result.append(items)
        return result

    cols = _spans(width, out_width)
    rows = _spans(height, out_height)
    total = width * height
    out = bytearray(out_width * out_height * 4)
    for oy, y_spans in enumerate(rows):
        for ox, x_spans in enumerate(cols):
            a_sum = 0
            rgb_sum = [0, 0, 0]
            for sy, yw in y_spans:
                row_off = sy * width * 4
                for sx, xw in x_spans:
                    w = xw * yw
                    off = row_off + sx * 4
                    a = pixels[off + 3] * w
                    a_sum += a
                    rgb_sum[0] += pixels[off] * a
                    rgb_sum[1] += pixels[off + 1] * a
                    rgb_sum[2] += pixels[off + 2] * a
            dst = (oy * out_width + ox) * 4
            if a_sum:
                out[dst] = (2 * rgb_sum[0] + a_sum) // (2 * a_sum)
                out[dst + 1] = (2 * rgb_sum[1] + a_sum) // (2 * a_sum)
                out[dst + 2] = (2 * rgb_sum[2] + a_sum) // (2 * a_sum)
                out[dst + 3] = (2 * a_sum + total) // (2 * total)
    return bytes(out)


def _rounded_rect_sdf(px, py, width, height, radius):
    cx = width * 0.5
    cy = height * 0.5
    hw = width * 0.5
    hh = height * 0.5
    dx = abs(px - cx) - (hw - radius)
    dy = abs(py - cy) - (hh - radius)
    return math.hypot(max(dx, 0.0), max(dy, 0.0)) + min(max(dx, dy), 0.0) - radius


def analyze_banner_alpha(width, height, pixels):
    """Classify banner alpha as ('opaque', 0.0), ('rounded', radius_px), or ('cutout', 0.0)."""
    min_alpha = 255
    for idx in range(3, len(pixels), 4):
        if pixels[idx] < min_alpha:
            min_alpha = pixels[idx]
    if min_alpha >= 250:
        return "opaque", 0.0

    # Check if the four corners are transparent while edge midpoints are opaque.
    def alpha_at(x, y):
        return pixels[(y * width + x) * 4 + 3]

    corners = (
        alpha_at(0, 0),
        alpha_at(width - 1, 0),
        alpha_at(0, height - 1),
        alpha_at(width - 1, height - 1),
    )
    midpoints = (
        alpha_at(width // 2, 2),
        alpha_at(width // 2, height - 3),
        alpha_at(2, height // 2),
        alpha_at(width - 3, height // 2),
    )
    if max(corners) >= 128 or min(midpoints) < 200:
        return "cutout", 0.0

    # Estimate corner radius from first opaque pixel along the outer edges.
    max_r = min(width, height) // 3
    estimates = []
    for x in range(max_r):
        if alpha_at(x, 0) >= 128 or alpha_at(x, 1) >= 128:
            estimates.append(float(x))
            break
    for y in range(max_r):
        if alpha_at(0, y) >= 128 or alpha_at(1, y) >= 128:
            estimates.append(float(y))
            break
    if not estimates:
        return "cutout", 0.0
    radius = sum(estimates) / len(estimates)
    if radius < 3.0 or radius > max_r:
        return "cutout", 0.0

    # Verify interior opacity and exterior transparency against the rounded-rect SDF.
    in_total = in_ok = out_total = out_ok = 0
    for y in range(height):
        py = y + 0.5
        row_off = y * width * 4
        for x in range(width):
            sdf = _rounded_rect_sdf(x + 0.5, py, width, height, radius)
            a = pixels[row_off + x * 4 + 3]
            if sdf <= -2.0:
                in_total += 1
                if a >= 200:
                    in_ok += 1
            elif sdf >= 2.0:
                out_total += 1
                if a < 64:
                    out_ok += 1
    if in_total > 0 and out_total > 0 and (in_ok / in_total) >= 0.98 and (out_ok / out_total) >= 0.98:
        return "rounded", radius
    return "cutout", 0.0


def dilate_opaque_edges(width, height, pixels):
    """Fill transparent or semi-transparent pixels from nearest opaque neighbors.

    Prevents dark corner fringe artifacts when an RGB8 texture is mapped onto a
    geometrically clipped rounded-rectangle plaque.
    """
    out = bytearray(pixels)
    solid = [pixels[i + 3] >= 220 for i in range(0, len(pixels), 4)]
    for _ in range(16):
        changed = False
        next_out = bytearray(out)
        next_solid = list(solid)
        for y in range(height):
            for x in range(width):
                idx = y * width + x
                if solid[idx]:
                    continue
                r = g = b = cnt = 0
                for dy in (-1, 0, 1):
                    ny = y + dy
                    if ny < 0 or ny >= height:
                        continue
                    for dx in (-1, 0, 1):
                        if dx == 0 and dy == 0:
                            continue
                        nx = x + dx
                        if nx < 0 or nx >= width:
                            continue
                        nidx = ny * width + nx
                        if solid[nidx]:
                            off = nidx * 4
                            r += out[off]
                            g += out[off + 1]
                            b += out[off + 2]
                            cnt += 1
                if cnt:
                    off = idx * 4
                    next_out[off] = r // cnt
                    next_out[off + 1] = g // cnt
                    next_out[off + 2] = b // cnt
                    next_out[off + 3] = 255
                    next_solid[idx] = True
                    changed = True
        out = next_out
        solid = next_solid
        if not changed:
            break
    for i in range(3, len(out), 4):
        out[i] = 255
    return bytes(out)


def sample_border_palette(width, height, pixels):
    """Derive harmonious metallic base and accent RGB colors from the banner border."""
    border_samples = []
    for y in range(height):
        for x in range(width):
            if 5 <= x < width - 5 and 5 <= y < height - 5:
                continue
            off = (y * width + x) * 4
            if pixels[off + 3] >= 200:
                r, g, b = pixels[off], pixels[off + 1], pixels[off + 2]
                luma = 0.299 * r + 0.587 * g + 0.114 * b
                border_samples.append((luma, r, g, b))
    if not border_samples:
        return (44, 34, 62), (220, 182, 126)
    border_samples.sort(key=lambda item: item[0])
    n = len(border_samples)
    # Dark body tone around the 30th percentile, lifted slightly so the rim reads cleanly.
    low_slice = border_samples[n // 8 : max(n // 8 + 1, n // 2)]
    br = sum(s[1] for s in low_slice) / len(low_slice)
    bg = sum(s[2] for s in low_slice) / len(low_slice)
    bb = sum(s[3] for s in low_slice) / len(low_slice)
    base_rgb = (
        int(_clamp(br * 1.15 + 24.0, 28.0, 110.0)),
        int(_clamp(bg * 1.15 + 22.0, 24.0, 105.0)),
        int(_clamp(bb * 1.15 + 28.0, 32.0, 120.0)),
    )
    # Accent highlight around the top 10% brightest border pixels.
    hi_slice = border_samples[max(0, int(n * 0.88)) :]
    ar = sum(s[1] for s in hi_slice) / len(hi_slice)
    ag = sum(s[2] for s in hi_slice) / len(hi_slice)
    ab = sum(s[3] for s in hi_slice) / len(hi_slice)
    accent_rgb = (
        int(_clamp(ar * 0.85 + 48.0, 120.0, 255.0)),
        int(_clamp(ag * 0.85 + 44.0, 110.0, 245.0)),
        int(_clamp(ab * 0.85 + 36.0, 96.0, 235.0)),
    )
    return base_rgb, accent_rgb


def build_rim_texture(base_rgb, accent_rgb, size=32):
    """Build a 32x32 RGBA metallic bevel shading map harmonized to the banner palette.

    U runs across plaque thickness (front bevel -> center rim -> back bevel).
    V runs with outward rim normal elevation (V=1 top row lit, V=0 bottom row shaded).
    """
    pixels = bytearray(size * size * 4)
    for y in range(size):
        # y=0 maps to V=1.0 (top edge facing light), y=size-1 maps to V=0.0 (bottom edge).
        v = 1.0 - (y + 0.5) / size
        elev_shade = 0.42 + 0.82 * (v ** 0.85)
        for x in range(size):
            u = (x + 0.5) / size
            dist_center = abs(u - 0.5) * 2.0  # 0 at center core, 1 at face boundary
            # Sharp metallic highlight ridges near the bevel shoulders (u ~ 0.24 and 0.76).
            bevel_ridge = math.exp(-(((dist_center - 0.52) / 0.14) ** 2))
            center_sheen = math.exp(-((dist_center / 0.28) ** 2))
            lip_accent = max(0.0, (dist_center - 0.68) / 0.32)
            # Blend base metallic tone toward accent highlight along bevel ridges and lips.
            mix_t = _clamp(0.18 * center_sheen + 0.62 * bevel_ridge + 0.48 * lip_accent, 0.0, 0.92)
            r = (base_rgb[0] * (1.0 - mix_t) + accent_rgb[0] * mix_t) * elev_shade
            g = (base_rgb[1] * (1.0 - mix_t) + accent_rgb[1] * mix_t) * elev_shade
            b = (base_rgb[2] * (1.0 - mix_t) + accent_rgb[2] * mix_t) * elev_shade
            # Add a subtle specular glint on top-facing bevel shoulders.
            spec = 42.0 * bevel_ridge * (v ** 1.6)
            off = (y * size + x) * 4
            pixels[off] = int(_clamp(r + spec, 0.0, 255.0))
            pixels[off + 1] = int(_clamp(g + spec * 0.96, 0.0, 255.0))
            pixels[off + 2] = int(_clamp(b + spec * 0.88, 0.0, 255.0))
            pixels[off + 3] = 255
    return size, size, bytes(pixels)


def swizzle_pica200(width, height, rgba_pixels, tex_format):
    """Swizzle top-to-bottom RGBA8 pixels into 8x8 Morton-tiled PICA200 texture bytes."""
    if width % 8 != 0 or height % 8 != 0:
        raise ValueError(f"texture dimensions must be multiples of 8, got {width}x{height}")
    if tex_format == TEX_FORMAT_RGB8:
        bpp = 3
    elif tex_format == TEX_FORMAT_RGBA4:
        bpp = 2
    else:
        raise ValueError(f"unsupported texture format {tex_format}")
    out = bytearray(width * height * bpp)
    tiles_x = width // 8
    tiles_y = height // 8
    for ty in range(tiles_y):
        for tx in range(tiles_x):
            tile_base = (ty * tiles_x + tx) * 64 * bpp
            for y in range(8):
                row_off = (ty * 8 + y) * width * 4
                for x in range(8):
                    src = row_off + (tx * 8 + x) * 4
                    r = rgba_pixels[src]
                    g = rgba_pixels[src + 1]
                    b = rgba_pixels[src + 2]
                    a = rgba_pixels[src + 3]
                    dst = tile_base + MORTON_LUT[y * 8 + x] * bpp
                    if tex_format == TEX_FORMAT_RGB8:
                        # PICA200 RGB8 stores bytes in B, G, R order.
                        out[dst] = b
                        out[dst + 1] = g
                        out[dst + 2] = r
                    else:
                        # PICA200 RGBA4 little-endian u16: R[15:12] G[11:8] B[7:4] A[3:0].
                        out[dst] = (a >> 4) | (b & 0xF0)
                        out[dst + 1] = (g >> 4) | (r & 0xF0)
    return bytes(out)


def _rounded_perimeter_ccw(half_w, half_h, radius, arc_segments):
    """Return CCW perimeter points [(x, y, nx, ny), ...] around the rounded rectangle."""
    if radius <= 1e-4:
        return [
            (half_w, -half_h, 0.70710678, -0.70710678),
            (half_w, half_h, 0.70710678, 0.70710678),
            (-half_w, half_h, -0.70710678, 0.70710678),
            (-half_w, -half_h, -0.70710678, -0.70710678),
        ]
    r = min(radius, half_w - 0.1, half_h - 0.1)
    corners = (
        (half_w - r, -half_h + r, -math.pi * 0.5, 0.0),
        (half_w - r, half_h - r, 0.0, math.pi * 0.5),
        (-half_w + r, half_h - r, math.pi * 0.5, math.pi),
        (-half_w + r, -half_h + r, math.pi, math.pi * 1.5),
    )
    pts = []
    for cx, cy, a0, a1 in corners:
        for step in range(arc_segments + 1):
            t = step / arc_segments
            ang = a0 + (a1 - a0) * t
            nx = math.cos(ang)
            ny = math.sin(ang)
            pts.append((cx + r * nx, cy + r * ny, nx, ny))
    return pts


def build_plaque_meshes(corner_radius_px):
    """Build watertight convex double-sided face mesh and 3D beveled rim mesh.

    Returns (faces_mesh, rim_mesh), where each mesh dict carries:
    - vertices: list of (x, y, z, u, v) tuples
    - indices: list of uint8 triangle indices (outward CCW winding)
    - bbox_center: (cx, cy, cz)
    - bbox_size: (sx, sy, sz)
    """
    half_w = PLAQUE_WIDTH * 0.5
    half_h = PLAQUE_HEIGHT * 0.5
    radius_world = corner_radius_px * (PLAQUE_WIDTH / BANNER_WIDTH)
    perimeter = _rounded_perimeter_ccw(half_w, half_h, radius_world, CORNER_ARC_SEGMENTS)
    n_perim = len(perimeter)

    # 1. Front (+Z) and Back (-Z) artwork faces with identical un-mirrored UVs.
    face_verts = []
    face_indices = []

    # Front face: center at index 0, perimeter at 1..n_perim, outward normal +Z.
    front_center = len(face_verts)
    face_verts.append((0.0, 0.0, PLAQUE_HALF_DEPTH, 0.5, 0.5))
    front_start = len(face_verts)
    for x, y, _, _ in perimeter:
        u = _clamp((x + half_w) / PLAQUE_WIDTH, 0.0, 1.0)
        v = _clamp((y + half_h) / PLAQUE_HEIGHT, 0.0, 1.0)
        face_verts.append((x, y, PLAQUE_HALF_DEPTH, u, v))
    for i in range(n_perim):
        nxt = (i + 1) % n_perim
        face_indices.extend((front_center, front_start + i, front_start + nxt))

    # Back face: viewed from -Z, +X is viewer-left so u = 1 - u_front keeps text readable.
    back_center = len(face_verts)
    face_verts.append((0.0, 0.0, -PLAQUE_HALF_DEPTH, 0.5, 0.5))
    back_start = len(face_verts)
    for x, y, _, _ in perimeter:
        u = _clamp((half_w - x) / PLAQUE_WIDTH, 0.0, 1.0)
        v = _clamp((y + half_h) / PLAQUE_HEIGHT, 0.0, 1.0)
        face_verts.append((x, y, -PLAQUE_HALF_DEPTH, u, v))
    for i in range(n_perim):
        nxt = (i + 1) % n_perim
        # Reversed winding produces outward normal -Z for back-face culling.
        face_indices.extend((back_center, back_start + nxt, back_start + i))

    # 2. Solid 3-band beveled rim connecting front (+Z) and back (-Z) silhouettes.
    # For sharp rectangular plaques, emit split edge segments for crisp corner shading.
    if radius_world <= 1e-4:
        rim_segments = [
            ((half_w, -half_h), (half_w, half_h), (1.0, 0.0), (1.0, -1.0), (1.0, 1.0)),
            ((half_w, half_h), (-half_w, half_h), (0.0, 1.0), (1.0, 1.0), (-1.0, 1.0)),
            ((-half_w, half_h), (-half_w, -half_h), (-1.0, 0.0), (-1.0, 1.0), (-1.0, -1.0)),
            ((-half_w, -half_h), (half_w, -half_h), (0.0, -1.0), (-1.0, -1.0), (1.0, -1.0)),
        ]
    else:
        rim_segments = None

    ring_specs = (
        (PLAQUE_HALF_DEPTH, 0.0, 0.04),
        (PLAQUE_HALF_DEPTH - BEVEL_DEPTH, BEVEL_FLARE, 0.26),
        (-PLAQUE_HALF_DEPTH + BEVEL_DEPTH, BEVEL_FLARE, 0.74),
        (-PLAQUE_HALF_DEPTH, 0.0, 0.96),
    )

    rim_verts = []
    rim_indices = []
    if rim_segments is not None:
        # Four discrete beveled edges with watertight mitered corners.
        for (x0, y0), (x1, y1), (_, ny), (ox0, oy0), (ox1, oy1) in rim_segments:
            v_coord = 0.06 + 0.88 * (0.5 + 0.5 * ny)
            base = len(rim_verts)
            for z_val, flare, u_coord in ring_specs:
                rim_verts.append((x0 + ox0 * flare, y0 + oy0 * flare, z_val, u_coord, v_coord))
                rim_verts.append((x1 + ox1 * flare, y1 + oy1 * flare, z_val, u_coord, v_coord))
            for band in range(3):
                a0 = base + band * 2
                a1 = base + band * 2 + 1
                b0 = base + (band + 1) * 2
                b1 = base + (band + 1) * 2 + 1
                rim_indices.extend((a0, b0, b1, a0, b1, a1))
    else:
        # Smooth continuous rounded-rectangle loop across the 4 bevel rings.
        ring_starts = []
        for z_val, flare, u_coord in ring_specs:
            ring_starts.append(len(rim_verts))
            for x, y, nx, ny in perimeter:
                v_coord = 0.06 + 0.88 * (0.5 + 0.5 * ny)
                rim_verts.append((x + nx * flare, y + ny * flare, z_val, u_coord, v_coord))
        for band in range(3):
            ra = ring_starts[band]
            rb = ring_starts[band + 1]
            for i in range(n_perim):
                nxt = (i + 1) % n_perim
                a0, a1 = ra + i, ra + nxt
                b0, b1 = rb + i, rb + nxt
                rim_indices.extend((a0, b0, b1, a0, b1, a1))

    def _bbox(verts):
        xs = [v[0] for v in verts]
        ys = [v[1] for v in verts]
        zs = [v[2] for v in verts]
        cx = 0.5 * (min(xs) + max(xs))
        cy = 0.5 * (min(ys) + max(ys))
        cz = 0.5 * (min(zs) + max(zs))
        return (cx, cy, cz), (max(xs) - min(xs), max(ys) - min(ys), max(zs) - min(zs))

    faces_c, faces_s = _bbox(face_verts)
    rim_c, rim_s = _bbox(rim_verts)
    faces_mesh = {
        "vertices": face_verts,
        "indices": face_indices,
        "bbox_center": faces_c,
        "bbox_size": faces_s,
    }
    rim_mesh = {
        "vertices": rim_verts,
        "indices": rim_indices,
        "bbox_center": rim_c,
        "bbox_size": rim_s,
    }
    return faces_mesh, rim_mesh


# ---------------------------------------------------------------------------
# NW4C Patricia Trie (DICT) builder verified against CTR SDK CGFX banners.
# ---------------------------------------------------------------------------


def _name_bit(name_bytes, bit_index):
    byte_index = bit_index >> 3
    if byte_index >= len(name_bytes):
        return 0
    return (name_bytes[byte_index] >> (bit_index & 7)) & 1


def _highest_diff_bit(a_bytes, b_bytes):
    max_len = max(len(a_bytes), len(b_bytes))
    for byte_idx in range(max_len - 1, -1, -1):
        av = a_bytes[byte_idx] if byte_idx < len(a_bytes) else 0
        bv = b_bytes[byte_idx] if byte_idx < len(b_bytes) else 0
        diff = av ^ bv
        if diff:
            return (byte_idx << 3) | (diff.bit_length() - 1)
    raise ValueError("duplicate dictionary key in CGFX DICT")


def build_patricia_nodes(names):
    """Build NW4C DICT Patricia trie nodes: [(ref_bit, left, right, name), ...]."""
    nodes = [[-1, 0, 0, None]]  # Root sentinel at index 0.
    for name in names:
        key = name.encode("ascii")
        new_idx = len(nodes)
        if new_idx == 1:
            ref_bit = _highest_diff_bit(key, b"")
            nodes[0][1] = 1
            nodes.append([ref_bit, 0, 1, name])
            continue
        # Descend until reference bit stops decreasing to find closest existing leaf.
        cur = nodes[0][1]
        prev = 0
        while nodes[cur][0] > nodes[prev][0] or prev == 0:
            if prev != 0 and nodes[cur][0] >= nodes[prev][0]:
                break
            prev = cur
            branch = _name_bit(key, nodes[cur][0])
            cur = nodes[cur][2] if branch else nodes[cur][1]
            if cur == 0 or nodes[cur][0] >= nodes[prev][0]:
                break
        target_key = b"" if cur == 0 else nodes[cur][3].encode("ascii")
        diff_bit = _highest_diff_bit(key, target_key)
        # Re-descend from root to insert above the first node with ref_bit < diff_bit.
        parent = 0
        child = nodes[0][1]
        while child != 0 and nodes[child][0] > diff_bit:
            parent = child
            branch = _name_bit(key, nodes[child][0])
            nxt = nodes[child][2] if branch else nodes[child][1]
            if nxt == 0 or nodes[nxt][0] >= nodes[child][0]:
                child = nxt
                break
            child = nxt
        new_bit = _name_bit(key, diff_bit)
        left = child if new_bit else new_idx
        right = new_idx if new_bit else child
        nodes.append([diff_bit, left, right, name])
        if parent == 0:
            nodes[0][1] = new_idx
        else:
            p_branch = _name_bit(key, nodes[parent][0])
            if p_branch:
                nodes[parent][2] = new_idx
            else:
                nodes[parent][1] = new_idx
    return [tuple(n) for n in nodes]


def lookup_patricia(nodes, name):
    """Traverse NW4C DICT Patricia trie for verification; returns 1-based index or 0."""
    if len(nodes) <= 1:
        return 0
    key = name.encode("ascii")
    cur = nodes[0][1]
    prev_bit = 0x7FFFFFFF
    while cur != 0 and nodes[cur][0] < prev_bit:
        prev_bit = nodes[cur][0]
        cur = nodes[cur][2] if _name_bit(key, prev_bit) else nodes[cur][1]
    if cur != 0 and nodes[cur][3] == name:
        return cur
    return 0


# ---------------------------------------------------------------------------
# Self-relocating binary buffer builder for CGFX DATA + IMAG sections.
# ---------------------------------------------------------------------------


class _CgfxBuilder:
    """Minimal self-relocating writer for CTR CGFX DATA and IMAG blocks."""

    def __init__(self):
        self.buf = bytearray()
        self.relocs = []  # (field_offset, target_label)
        self.str_relocs = []  # (field_offset, string_value)
        self.imag_relocs = []  # (field_offset, blob_name)
        self.labels = {}
        self.imag_blobs = []  # [(blob_name, align, payload_bytes)]

    def pos(self):
        return len(self.buf)

    def mark(self, label):
        self.labels[label] = len(self.buf)

    def align(self, boundary):
        rem = len(self.buf) % boundary
        if rem:
            self.buf.extend(b"\x00" * (boundary - rem))

    def emit(self, fmt, *values):
        self.buf.extend(struct.pack("<" + fmt, *values))

    def emit_bytes(self, data):
        self.buf.extend(data)

    def emit_rel(self, target_label):
        self.relocs.append((len(self.buf), target_label))
        self.buf.extend(b"\x00\x00\x00\x00")

    def emit_str(self, text):
        self.str_relocs.append((len(self.buf), text))
        self.buf.extend(b"\x00\x00\x00\x00")

    def emit_imag(self, blob_name):
        self.imag_relocs.append((len(self.buf), blob_name))
        self.buf.extend(b"\x00\x00\x00\x00")

    def add_imag_blob(self, blob_name, align, payload):
        self.imag_blobs.append((blob_name, align, payload))

    def emit_dict(self, label, entries):
        """Emit an NW4C DICT table for entries=[(name, target_label), ...]."""
        self.mark(label)
        nodes = build_patricia_nodes([name for name, _ in entries])
        target_by_name = dict(entries)
        dict_size = 12 + len(nodes) * 16
        self.emit("4sII", b"DICT", dict_size, len(entries))
        for ref_bit, left, right, name in nodes:
            self.emit("iHH", ref_bit, left, right)
            if name is None:
                self.emit("II", 0, 0)
            else:
                self.emit_str(name)
                self.emit_rel(target_by_name[name])

    def finalize(self):
        # Emit deduplicated null-terminated string table at the end of DATA.
        string_offsets = {}
        for _, text in self.str_relocs:
            if text not in string_offsets:
                string_offsets[text] = len(self.buf)
                self.buf.extend(text.encode("ascii") + b"\x00")

        # Align DATA end so IMAG header sits at 120 mod 128 -> (IMAG + 8) is 128-byte aligned.
        pad = (120 - (len(self.buf) % 128)) % 128
        self.buf.extend(b"\x00" * pad)

        data_size = len(self.buf) - 0x14
        imag_start = len(self.buf)
        assert (imag_start + 8) % 128 == 0
        self.emit("4sI", b"IMAG", 0)

        # Place IMAG blobs; textures enforce strict 128-byte alignment from file offset 0.
        blob_offsets = {}
        for blob_name, align, payload in self.imag_blobs:
            self.align(align)
            blob_offsets[blob_name] = len(self.buf)
            self.buf.extend(payload)
        self.align(16)

        imag_size = len(self.buf) - imag_start
        file_size = len(self.buf)

        # Patch CGFX, DATA, and IMAG sizes.
        struct.pack_into("<I", self.buf, 0x0C, file_size)
        struct.pack_into("<I", self.buf, 0x18, data_size)
        struct.pack_into("<I", self.buf, imag_start + 4, imag_size)

        # Patch all self-relative signed 32-bit offsets.
        for field_off, target in self.relocs:
            struct.pack_into("<i", self.buf, field_off, self.labels[target] - field_off)
        for field_off, text in self.str_relocs:
            struct.pack_into("<i", self.buf, field_off, string_offsets[text] - field_off)
        for field_off, blob_name in self.imag_relocs:
            struct.pack_into("<i", self.buf, field_off, blob_offsets[blob_name] - field_off)

        return bytes(self.buf)


def _crc32_u32(tag):
    return zlib.crc32(tag.encode("ascii")) & 0xFFFFFFFF


def _emit_mtob(b, label, name, tex_name, transparent=False):
    """Emit a 0x490-byte unlit textured MTOB matching CTR SDK PICA200 commands."""
    b.mark(label)
    mtob_start = b.pos()
    b.emit("I4sI", 0x08000000, b"MTOB", 0x06000100)
    b.emit_str(name)
    b.emit("II", 0, 0)  # user_data

    # flags=0 (unlit), texture_coordinates_config=0, translucency_kind (0 opaque, 1 translucent)
    b.emit("III", 0, 0, 1 if transparent else 0)

    # MaterialColor (+0x24..+0x103, 224 bytes): 11 float4s + 11 RGBA bytes + command_cache=0.
    colors_f = (
        (0.0, 0.0, 0.0, 0.0),  # emission
        (1.0, 1.0, 1.0, 1.0),  # ambient
        (1.0, 1.0, 1.0, 1.0),  # diffuse
        (1.0, 1.0, 1.0, 0.0),  # specular0
        (0.0, 0.0, 0.0, 0.0),  # specular1
        (0.0, 0.0, 0.0, 1.0),  # constant0
        (0.0, 0.0, 0.0, 1.0),  # constant1
        (0.0, 0.0, 0.0, 1.0),  # constant2
        (0.0, 0.0, 0.0, 1.0),  # constant3
        (0.0, 0.0, 0.0, 1.0),  # constant4
        (0.0, 0.0, 0.0, 1.0),  # constant5
    )
    colors_b = (
        (0, 0, 0, 0),
        (255, 255, 255, 0),
        (255, 255, 255, 255),
        (255, 255, 255, 0),
        (0, 0, 0, 0),
        (0, 0, 0, 255),
        (0, 0, 0, 255),
        (0, 0, 0, 255),
        (0, 0, 0, 255),
        (0, 0, 0, 255),
        (0, 0, 0, 255),
    )
    for rgba in colors_f:
        b.emit("4f", *rgba)
    for rgba in colors_b:
        b.emit("4B", *rgba)
    b.emit("I", 0)  # command_cache

    # Rasterization (+0x104..+0x117, 20 bytes): BackFace culling (PICA reg 0x0040 = 2).
    b.emit("IIfII", 0, 1, 0.0, 2, 0x00010040)

    # DepthOperation (+0x118..+0x12b, 20 bytes): test+write (3) for opaque, test-only (1) for blend.
    depth_flags = 1 if transparent else 3
    b.emit("5I", depth_flags, 0x00000041, 0x00010107, 0x03000000, 0x00080126)

    # BlendOperation (+0x12c..+0x157, 44 bytes): None (0) for opaque, SrcAlpha/InvSrcAlpha for blend.
    blend_mode = 1 if transparent else 0
    blend_factors = 0x76760000 if transparent else 0x01010000
    b.emit("I4f", blend_mode, 0.0, 0.0, 0.0, 1.0)
    b.emit("6I", 0x00E40100, 0x803F0100, blend_factors, 0x00000000, 0xFF000000, 0x00000000)

    # StencilOperation (+0x158..+0x167, 16 bytes): disabled.
    b.emit("4I", 0x00000000 if transparent else 0xFF000000, 0x000D0105, 0x00000000, 0x000F0106)

    # UsedTexCoords (+0x168) + 3 TextureCoordinators (+0x16c..+0x273, 3 * 0x58 bytes).
    b.emit("I", 1)
    for tc_idx in range(3):
        scale = 1.0 if tc_idx == 0 else 0.0
        b.emit("IIII", 0, 0, 0, 0)
        b.emit("2f1f2f", scale, scale, 0.0, 0.0, 0.0)
        b.emit("I", 0)
        # 3x4 identity texture transform matrix.
        b.emit("12f", 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0)

    texinfo_lbl = f"{label}_texinfo"
    shader_lbl = f"{label}_shader"
    frag_lbl = f"{label}_frag"

    # TextureMappers[3] + ProceduralTextureMapper (+0x274..+0x283).
    b.emit_rel(texinfo_lbl)
    b.emit("III", 0, 0, 0)
    # LinkedShader + FragmentShader pointers (+0x284..+0x28b).
    b.emit_rel(shader_lbl)
    b.emit_rel(frag_lbl)
    # ShaderProgramDescIndex, ShaderParamsCount, ShaderParamsPtr, LightSetIndex, FogIndex.
    b.emit("5I", 0, 0, 0, 0, 0)

    # Deterministic per-material state hashes + trailing material id word (+0x2a0..+0x2d7).
    state_tag = f"{name}:{tex_name}:{'t' if transparent else 'o'}"
    b.emit(
        "14I",
        _crc32_u32(state_tag + ":shading"),
        _crc32_u32(state_tag + ":shparam"),
        _crc32_u32(state_tag + ":texcoord"),
        _crc32_u32(state_tag + ":sampler"),
        0,  # texture_mappers_hash (computed at runtime)
        _crc32_u32(state_tag + ":matcol"),
        _crc32_u32(state_tag + ":rast"),
        _crc32_u32(state_tag + ":fraglight"),
        0,  # fragment_lighting_table_hash (computed at runtime)
        _crc32_u32(state_tag + ":lutparam"),
        _crc32_u32(state_tag + ":combiner"),
        _crc32_u32(state_tag + ":alphatest"),
        _crc32_u32(state_tag + ":fragop"),
        0,
    )

    # TexInfo (+0x2d8): texture reference + PICA200 linear ClampToEdge sampler (0x2206).
    reftxob_lbl = f"{label}_reftxob"
    sampler_lbl = f"{label}_sampler"
    b.mark(texinfo_lbl)
    assert b.pos() - mtob_start == 0x2D8
    b.emit("II", 0x80000000, 0)
    b.emit_rel(reftxob_lbl)
    b.emit_rel(sampler_lbl)
    # TexInfo command cache (15 u32s): linear mag/min + ClampToEdge S/T (0x00002206).
    b.emit(
        "15I",
        0x00000000, 0x0001008E, 0xFF000000, 0x809F0081,
        0x00000000, 0x00002206, 0x00000000, 0x00000000,
        0x00000000, 0x00000000, 0x00000000, 0x00000000,
        0x00000000, 0x00000000, 0x00000038,
    )

    # ReferenceTexture TXOB (+0x324, 32 bytes): runtime pointer slot stays 0 on disk.
    b.mark(reftxob_lbl)
    assert b.pos() - mtob_start == 0x324
    b.emit("I4sI", 0x20000004, b"TXOB", 0x05000000)
    b.emit_str(tex_name)
    b.emit("II", 0, 0)
    b.emit_str(tex_name)
    b.emit("I", 0)

    # TextureSampler (+0x344, 32 bytes).
    b.mark(sampler_lbl)
    assert b.pos() - mtob_start == 0x344
    b.emit("I", 0x80000000)
    b.emit_rel(texinfo_lbl)
    b.emit("4I1fI", 1, 0, 0, 0, 1.0, 0)

    # LinkedShader SHDR (+0x364, 32 bytes).
    b.mark(shader_lbl)
    assert b.pos() - mtob_start == 0x364
    b.emit("I4sI", 0x80000001, b"SHDR", 0x05000000)
    b.emit_str("DefaultShader")
    b.emit("II", 0, 0)
    b.emit_str("DefaultShader")
    b.emit("I", 0)

    # FragmentShader (+0x384): unlit TexEnv0 = PrimaryColor * Texture0, TexEnv1..5 = Previous.
    b.mark(frag_lbl)
    assert b.pos() - mtob_start == 0x384
    b.emit("4f", 0.0, 0.0, 0.0, 1.0)  # buffer_color
    b.emit("6I", 0, 0, 0, 0, 0, 0)  # bump + lighting + lut pointers
    b.emit("II", 0x000000CC, 0)  # texenv command cache flags
    assert b.pos() - mtob_start == 0x3B4
    # TexEnv0: PrimaryColor * Texture0.
    b.emit("7I", 0x0E300E30, 0x804F00C0, 0x00000000, 0x00010001, 0xFF000000, 0x00000000, 0x00000000)
    # TexEnv1..4: pass-through Previous (7 words each).
    for reg_hdr in (0x804F00C8, 0x804F00D0, 0x804F00D8, 0x804F00F0):
        b.emit("7I", 0x0E1F0E1F, reg_hdr, 0x00000000, 0x00000000, 0xFF000000, 0x00000000, 0x00000000)
    # TexEnv5: pass-through Previous (6 words before AlphaTest at +0x458).
    b.emit("6I", 0x0E1F0E1F, 0x804F00F8, 0x00000000, 0x00000000, 0xFF000000, 0x00000000)
    assert b.pos() - mtob_start == 0x458
    # AlphaTest + fragment tail PICA commands (+0x458..+0x48f).
    b.emit(
        "14I",
        0x00000010, 0x000F0104,
        0xFF000000, 0x000F00FD,
        0x00000000, 0x000200E0,
        0x00000400, 0x000201C3,
        0, 0, 0, 0, 0, 0,
    )
    assert b.pos() - mtob_start == 0x490


def _emit_mesh(b, label, shape_idx, mat_idx, owner_label):
    """Emit a 0x80-byte SOBJMesh linking shape_idx and mat_idx to owner CMDL."""
    b.mark(label)
    start = b.pos()
    b.emit("I4sI", 0x01000000, b"SOBJ", 0)
    b.emit_str("")
    b.emit("II", 0, 0)  # user_data
    b.emit("II", shape_idx, mat_idx)
    b.emit_rel(owner_label)
    b.emit("BBH", 1, 0, 0xFFFF)  # is_visible=1, render_priority=0, vis_node=0xFFFF
    b.emit("18I", *([0] * 18))
    b.emit_str("")  # mesh_node_name
    b.emit("3I", 0, 0, 0)
    assert b.pos() - start == 0x80


def _emit_shape(b, label, mesh_data):
    """Emit a 0x18c-byte SOBJShape with interleaved float3 pos + float2 uv vertices."""
    verts = mesh_data["vertices"]
    indices = mesh_data["indices"]
    if len(verts) > 255:
        raise ValueError(f"shape {label} exceeds 255 vertices ({len(verts)})")

    vbuf = bytearray()
    for x, y, z, u, v in verts:
        vbuf.extend(struct.pack("<5f", x, y, z, u, v))
    ibuf = bytes(indices)

    v_blob = f"{label}_verts"
    i_blob = f"{label}_idx"
    b.add_imag_blob(i_blob, 16, ibuf)
    b.add_imag_blob(v_blob, 16, bytes(vbuf))

    b.mark(label)
    start = b.pos()
    obb_lbl = f"{label}_obb"
    pset_list_lbl = f"{label}_pset_list"
    pset_lbl = f"{label}_pset"
    bones_lbl = f"{label}_bones"
    prim_list_lbl = f"{label}_prim_list"
    prim_lbl = f"{label}_prim"
    ist_list_lbl = f"{label}_ist_list"
    bobj_list_lbl = f"{label}_bobj_list"
    ist_lbl = f"{label}_ist"
    vattr_list_lbl = f"{label}_vattr_list"
    inter_lbl = f"{label}_inter"
    slist_lbl = f"{label}_slist"
    spos_lbl = f"{label}_spos"
    suv_lbl = f"{label}_suv"

    # SOBJShape header (+0x00..+0x43).
    b.emit("I4sI", 0x10000001, b"SOBJ", 0)
    b.emit_str("")
    b.emit("III", 0, 0, 0)
    b.emit_rel(obb_lbl)
    b.emit("3f", 0.0, 0.0, 0.0)  # position_offset
    b.emit("I", 1)
    b.emit_rel(pset_list_lbl)
    b.emit("II", 0, 1)  # base_address, vattr_cnt=1
    b.emit_rel(vattr_list_lbl)
    b.emit("I", 0)  # blend_shape

    # Pointer tables (+0x44..+0x4b).
    b.mark(pset_list_lbl)
    b.emit_rel(pset_lbl)
    b.mark(vattr_list_lbl)
    b.emit_rel(inter_lbl)

    # OrientedBoundingBox (+0x4c..+0x8b, 64 bytes).
    b.mark(obb_lbl)
    b.emit("I", 0x80000000)
    b.emit("3f", *mesh_data["bbox_center"])
    b.emit("9f", 1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0)
    b.emit("3f", *mesh_data["bbox_size"])

    # PrimitiveSet (+0x8c..+0xa7).
    b.mark(pset_lbl)
    b.emit("I", 1)
    b.emit_rel(bones_lbl)
    b.emit("II", 0, 1)  # skinning_mode=0 (rigid), primitives_cnt=1
    b.emit_rel(prim_list_lbl)
    b.mark(bones_lbl)
    b.emit("I", 0)  # bone index 0
    b.mark(prim_list_lbl)
    b.emit_rel(prim_lbl)

    # Primitive (+0xa8..+0xbf).
    b.mark(prim_lbl)
    b.emit("I", 1)
    b.emit_rel(ist_list_lbl)
    b.emit("I", 1)
    b.emit_rel(bobj_list_lbl)
    b.mark(ist_list_lbl)
    b.emit_rel(ist_lbl)
    b.mark(bobj_list_lbl)
    b.emit("I", 0)

    # IndexStream (+0xc0..+0xeb, 44 bytes): GL_UNSIGNED_BYTE triangles.
    b.mark(ist_lbl)
    b.emit("IBBH", 0x1401, 0, 1, 0)
    b.emit("I", len(ibuf))
    b.emit_imag(i_blob)
    b.emit("7I", 0, 0, 0, 0, 0, 0, 0)

    # InterleavedVertexStream (+0xec..+0x123): stride=20, 2 streams (Position + TexCoord0).
    b.mark(inter_lbl)
    b.emit("5I", 0x40000002, 0x15, 2, 0, 0)
    b.emit("I", len(vbuf))
    b.emit_imag(v_blob)
    b.emit("4I", 0, 0, 20, 2)
    b.emit_rel(slist_lbl)
    b.mark(slist_lbl)
    b.emit_rel(spos_lbl)
    b.emit_rel(suv_lbl)

    # VertexStream 0: Position (float3 @ offset 0).
    b.mark(spos_lbl)
    b.emit("10I", 0x40000001, 0, 0, 0, 0, 0, 0, 0, 0, 0x1406)
    b.emit("IfI", 3, 1.0, 0)

    # VertexStream 1: TexCoord0 (float2 @ offset 12).
    b.mark(suv_lbl)
    b.emit("10I", 0x40000001, 4, 0, 0, 0, 0, 0, 0, 0, 0x1406)
    b.emit("IfI", 2, 1.0, 12)
    assert b.pos() - start == 0x18C


def _emit_skeleton(b, label):
    """Emit a single-bone SOBJSkeleton with billboard_mode=0 for native HOME Menu rotation."""
    b.mark(label)
    bone_dict_lbl = f"{label}_dict"
    bone_lbl = f"{label}_bone0"
    b.emit("I4sI", 0x02000000, b"SOBJ", 0)
    b.emit_str("")
    b.emit("III", 0, 0, 1)  # user_data, bones_cnt=1
    b.emit_rel(bone_dict_lbl)
    b.emit_rel(bone_lbl)
    b.emit("II", 0, 2)  # scaling_rule=0, flags=2

    b.emit_dict(bone_dict_lbl, [("banner", bone_lbl)])

    # Bone 'banner' (0xe0 bytes): identity TRS, flags=0x19f, billboard_mode=0 (Off).
    b.mark(bone_lbl)
    bone_start = b.pos()
    b.emit_str("banner")
    # Flags: Identity(1)|RotateZero(2)|ScaleOne(4)|ScaleUniform(8)|TranslateZero(16)|LocalCalc(128)|WorldCalc(256) = 0x19f.
    b.emit("Iii", 0x0000019F, 0, -1)
    b.emit("4I", 0, 0, 0, 0)  # parent, child, prev_sibling, next_sibling
    b.emit("3f3f3f", 1.0, 1.0, 1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0)
    # Local, world, and inverse-bind 3x4 identity matrices.
    ident_3x4 = (1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0)
    b.emit("12f", *ident_3x4)
    b.emit("12f", *ident_3x4)
    b.emit("12f", *ident_3x4)
    # billboard_mode=0 (Off -> HOME Menu natively rotates the 3D banner), user_data=(0, 0).
    b.emit("3I", 0, 0, 0)
    assert b.pos() - bone_start == 0xE0


def _emit_txob(b, label, name, width, height, tex_format, swizzled_data):
    """Emit an ImageTexture TXOB with strictly 128-byte aligned IMAG pixel data."""
    blob_name = f"tex_{name}"
    b.add_imag_blob(blob_name, 128, swizzled_data)
    if tex_format == TEX_FORMAT_RGB8:
        gl_fmt, gl_type, bpp = GL_FORMAT_RGB, GL_TYPE_UNSIGNED_BYTE, 24
    elif tex_format == TEX_FORMAT_RGBA4:
        gl_fmt, gl_type, bpp = GL_FORMAT_RGBA, GL_TYPE_UNSIGNED_SHORT_4_4_4_4, 16
    else:
        raise ValueError(f"unsupported texture format {tex_format}")

    b.mark(label)
    start = b.pos()
    # TXOB header + PixelBasedTexture (height precedes width in CTR CGFX).
    b.emit("I4sI", 0x20000011, b"TXOB", 0x05000000)
    b.emit_str(name)
    b.emit("II", 0, 0)  # user_data
    b.emit("IIII", height, width, gl_fmt, gl_type)
    b.emit("IIII", 1, 0, 0, tex_format)  # mipmap_level_count=1, reserved, location_flag, hw_format
    # PixelBasedImage (inline pointer = +4 -> immediate struct right below).
    b.emit("I", 4)
    b.emit("III", height, width, len(swizzled_data))
    b.emit_imag(blob_name)
    b.emit("IIII", 0, bpp, 0, 0)  # dynamic_allocator, bpp, location_addr, memory_addr
    assert b.pos() - start == 0x5C


def build_cgfx(width, height, rgba_pixels):
    """Build a hardware-safe 3D rotating double-sided CGFX binary from banner RGBA pixels."""
    if (width, height) != (BANNER_WIDTH, BANNER_HEIGHT):
        rgba_pixels = scale_rgba(width, height, rgba_pixels, BANNER_WIDTH, BANNER_HEIGHT)
        width, height = BANNER_WIDTH, BANNER_HEIGHT

    alpha_mode, corner_radius_px = analyze_banner_alpha(width, height, rgba_pixels)
    if alpha_mode == "opaque":
        face_tex_fmt = TEX_FORMAT_RGB8
        face_transparent = False
        face_rgba = rgba_pixels
        mesh_radius_px = 0.0
    elif alpha_mode == "rounded":
        face_tex_fmt = TEX_FORMAT_RGB8
        face_transparent = False
        face_rgba = dilate_opaque_edges(width, height, rgba_pixels)
        mesh_radius_px = corner_radius_px
    else:
        face_tex_fmt = TEX_FORMAT_RGBA4
        face_transparent = True
        face_rgba = rgba_pixels
        mesh_radius_px = 0.0

    faces_mesh, rim_mesh = build_plaque_meshes(mesh_radius_px)
    base_rgb, accent_rgb = sample_border_palette(width, height, rgba_pixels)
    rim_w, rim_h, rim_rgba = build_rim_texture(base_rgb, accent_rgb, size=32)

    face_swizzled = swizzle_pica200(width, height, face_rgba, face_tex_fmt)
    rim_swizzled = swizzle_pica200(rim_w, rim_h, rim_rgba, TEX_FORMAT_RGB8)

    b = _CgfxBuilder()
    # CGFX file header (0x14 bytes).
    b.emit("4sHHIII", b"CGFX", 0xFEFF, 0x14, 0x05000000, 0, 2)

    # DATA section header (0x08 bytes) + 15 DICT slot descriptors (15 * 8 = 0x78 bytes).
    b.emit("4sI", b"DATA", 0)
    # Slot 0: Models ('COMMON').
    b.emit("I", 1)
    b.emit_rel("dict_models")
    # Slot 1: Textures ('COMMON1', 'COMMON2').
    b.emit("I", 2)
    b.emit_rel("dict_textures")
    # Slots 2..14: unused (13 slots).
    for _ in range(13):
        b.emit("II", 0, 0)

    # Top-level DICT tables.
    b.emit_dict("dict_models", [("COMMON", "cmdl_common")])
    b.emit_dict("dict_textures", [("COMMON1", "txob_faces"), ("COMMON2", "txob_rim")])

    # CMDLWithSkeleton 'COMMON' (0xe4 bytes).
    b.mark("cmdl_common")
    cmdl_start = b.pos()
    b.emit("I4sI", 0x40000092, b"CMDL", 0x07000000)
    b.emit_str("COMMON")
    b.emit("IIII", 0, 0, 1, 1)  # user_data(0,0), flags=1, is_branch_visible=1
    b.emit("IIII", 0, 0, 0, 0)  # children(0,0), anim_groups(0,0)
    b.emit("3f3f3f", 1.0, 1.0, 1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0)
    ident_3x4 = (1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0)
    b.emit("12f", *ident_3x4)
    b.emit("12f", *ident_3x4)
    # Meshes (2), Materials (2), Shapes (2), MeshNodeVisibilities (0).
    b.emit("I", 2)
    b.emit_rel("mesh_list")
    b.emit("I", 2)
    b.emit_rel("mat_dict")
    b.emit("I", 2)
    b.emit_rel("shape_list")
    b.emit("II", 0, 0)
    # is_visible=1, cull_mode=0, layer_id=0, skeleton pointer.
    b.emit("III", 1, 0, 0)
    b.emit_rel("skeleton")
    assert b.pos() - cmdl_start == 0xE4

    # Pointer lists and material dictionary for CMDL.
    b.mark("mesh_list")
    b.emit_rel("mesh_faces")
    b.emit_rel("mesh_rim")
    b.mark("shape_list")
    b.emit_rel("shape_faces")
    b.emit_rel("shape_rim")
    b.emit_dict("mat_dict", [("mt_faces", "mtob_faces"), ("mt_rim", "mtob_rim")])

    # Meshes, Materials, Shapes, Skeleton, and Textures.
    _emit_mesh(b, "mesh_faces", 0, 0, "cmdl_common")
    _emit_mesh(b, "mesh_rim", 1, 1, "cmdl_common")
    _emit_mtob(b, "mtob_faces", "mt_faces", "COMMON1", transparent=face_transparent)
    _emit_mtob(b, "mtob_rim", "mt_rim", "COMMON2", transparent=False)
    _emit_shape(b, "shape_faces", faces_mesh)
    _emit_shape(b, "shape_rim", rim_mesh)
    _emit_skeleton(b, "skeleton")
    _emit_txob(b, "txob_faces", "COMMON1", width, height, face_tex_fmt, face_swizzled)
    _emit_txob(b, "txob_rim", "COMMON2", rim_w, rim_h, TEX_FORMAT_RGB8, rim_swizzled)

    cgfx = b.finalize()
    if len(cgfx) > MAX_CGFX_BYTES:
        raise ValueError(f"generated CGFX ({len(cgfx)} bytes) exceeds 512 KiB HOME Menu limit")
    return cgfx


# ---------------------------------------------------------------------------
# Nintendo LZ11 compression and decompression (used inside CBMD containers).
# ---------------------------------------------------------------------------


def compress_lz11(raw):
    """Compress raw bytes into Nintendo 3DS LZ11 format."""
    n = len(raw)
    if n >= (1 << 24):
        raise ValueError("LZ11 input exceeds 16 MiB limit")
    out = bytearray(struct.pack("<I", 0x11 | (n << 8)))
    # Hash 3-byte prefixes to a bounded chain of recent positions for fast greedy matching.
    heads = {}
    pos = 0
    while pos < n:
        flag_pos = len(out)
        out.append(0)
        flags = 0
        for bit in range(7, -1, -1):
            if pos >= n:
                break
            best_len = 0
            best_disp = 0
            if pos + 3 <= n:
                key = raw[pos : pos + 3]
                candidates = heads.get(key)
                if candidates:
                    max_len = min(0x10110, n - pos)
                    min_pos = max(0, pos - 4096)
                    for cand in reversed(candidates):
                        if cand < min_pos:
                            break
                        if best_len >= 3 and raw[cand + best_len] != raw[pos + best_len]:
                            continue
                        mlen = 3
                        while mlen < max_len and raw[cand + mlen] == raw[pos + mlen]:
                            mlen += 1
                        if mlen > best_len:
                            best_len = mlen
                            best_disp = pos - cand
                            if best_len == max_len or best_len >= 64:
                                break
            if best_len >= 3:
                flags |= 1 << bit
                disp = best_disp - 1
                if best_len <= 0x10:
                    ln = best_len - 1
                    out.append((ln << 4) | (disp >> 8))
                    out.append(disp & 0xFF)
                elif best_len <= 0x110:
                    ln = best_len - 0x11
                    out.append(ln >> 4)
                    out.append(((ln & 0xF) << 4) | (disp >> 8))
                    out.append(disp & 0xFF)
                else:
                    ln = best_len - 0x111
                    out.append(0x10 | (ln >> 12))
                    out.append((ln >> 4) & 0xFF)
                    out.append(((ln & 0xF) << 4) | (disp >> 8))
                    out.append(disp & 0xFF)
                end_pos = pos + best_len
                step_limit = min(end_pos, n - 2)
                for p in range(pos, step_limit):
                    k = raw[p : p + 3]
                    lst = heads.get(k)
                    if lst is None:
                        heads[k] = [p]
                    else:
                        lst.append(p)
                        if len(lst) > 24:
                            del lst[:-16]
                pos = end_pos
            else:
                out.append(raw[pos])
                if pos + 3 <= n:
                    k = raw[pos : pos + 3]
                    lst = heads.get(k)
                    if lst is None:
                        heads[k] = [pos]
                    else:
                        lst.append(pos)
                        if len(lst) > 24:
                            del lst[:-16]
                pos += 1
        out[flag_pos] = flags
    return bytes(out)


def decompress_lz11(data):
    """Decompress Nintendo 3DS LZ11 stream."""
    if len(data) < 4 or data[0] != 0x11:
        raise ValueError("not a valid LZ11 stream")
    uncompressed_len = data[1] | (data[2] << 8) | (data[3] << 16)
    pos = 4
    if uncompressed_len == 0:
        if len(data) < 8:
            raise ValueError("truncated extended LZ11 header")
        uncompressed_len = struct.unpack_from("<I", data, 4)[0]
        pos = 8
    out = bytearray()
    while len(out) < uncompressed_len:
        if pos >= len(data):
            raise ValueError("truncated LZ11 flag byte")
        flags = data[pos]
        pos += 1
        for bit in range(7, -1, -1):
            if len(out) >= uncompressed_len:
                break
            if not (flags & (1 << bit)):
                out.append(data[pos])
                pos += 1
            else:
                b0 = data[pos]
                pos += 1
                ind = b0 >> 4
                if ind == 0:
                    b1, b2 = data[pos], data[pos + 1]
                    pos += 2
                    length = (((b0 & 0xF) << 4) | (b1 >> 4)) + 0x11
                    disp = (((b1 & 0xF) << 8) | b2) + 1
                elif ind == 1:
                    b1, b2, b3 = data[pos], data[pos + 1], data[pos + 2]
                    pos += 3
                    length = (((b0 & 0xF) << 12) | (b1 << 4) | (b2 >> 4)) + 0x111
                    disp = (((b2 & 0xF) << 8) | b3) + 1
                else:
                    b1 = data[pos]
                    pos += 1
                    length = ind + 1
                    disp = (((b0 & 0xF) << 8) | b1) + 1
                for _ in range(length):
                    out.append(out[-disp])
    return bytes(out[:uncompressed_len])


# ---------------------------------------------------------------------------
# WAV -> CWAV PCM16 encoder and CBMD container packager.
# ---------------------------------------------------------------------------


def build_cwav_from_wav(wav_path):
    """Encode a 16-bit PCM mono or stereo WAV file into a Nintendo 3DS CWAV clip."""
    with wave.open(str(wav_path), "rb") as handle:
        channels = handle.getnchannels()
        sampwidth = handle.getsampwidth()
        sample_rate = handle.getframerate()
        nframes = handle.getnframes()
        raw_frames = handle.readframes(nframes)
    if sampwidth != 2:
        raise ValueError(f"{wav_path}: only 16-bit PCM WAV files are supported")
    if channels not in (1, 2):
        raise ValueError(f"{wav_path}: only mono or stereo WAV files are supported")

    samples = struct.unpack(f"<{nframes * channels}h", raw_frames)
    ch_payloads = []
    for ch in range(channels):
        ch_bytes = struct.pack(f"<{nframes}h", *samples[ch::channels])
        # Pad each channel sample block to 4 bytes.
        rem = len(ch_bytes) % 4
        if rem:
            ch_bytes += b"\x00" * (4 - rem)
        ch_payloads.append(ch_bytes)

    # INFO block starts at 0x40; channel headers follow channel reference table.
    info = bytearray()
    info.extend(struct.pack("<4sI", b"INFO", 0))
    # encoding=1 (PCM16), loop=0, pad=0, sample_rate, loop_start=0, loop_end=nframes, pad=0, ch_cnt
    info.extend(struct.pack("<BBHIIII", 1, 0, 0, sample_rate, 0, nframes, 0))
    ch_cnt_off = len(info)
    info.extend(struct.pack("<I", channels))
    # Channel info reference table (8 bytes each), then 20-byte channel info structs.
    first_ch_info_rel = 4 + channels * 8
    for ch in range(channels):
        info.extend(struct.pack("<HHI", 0x7100, 0, first_ch_info_rel + ch * 20))
    # Sample data offsets inside DATA payload (DATA+0x08 is reference origin; samples start at +0x18).
    sample_cursor = 0x18
    for ch_bytes in ch_payloads:
        info.extend(struct.pack("<HHI", 0x1F00, 0, sample_cursor))
        info.extend(struct.pack("<HHii", 0x0000, 0, -1, 0))
        sample_cursor += len(ch_bytes)
    # Pad INFO block to a 32-byte multiple (matches 0x60 for stereo CWAV).
    rem = len(info) % 32
    if rem:
        info.extend(b"\x00" * (32 - rem))
    struct.pack_into("<I", info, 4, len(info))

    # DATA block: 8-byte header + 0x18 zero bytes + channel sample blocks.
    data_body = bytearray(0x18)
    for ch_bytes in ch_payloads:
        data_body.extend(ch_bytes)
    data_size = 8 + len(data_body)
    data_block = struct.pack("<4sI", b"DATA", data_size) + bytes(data_body)

    info_off = 0x40
    data_off = info_off + len(info)
    total_size = data_off + len(data_block)

    header = bytearray(0x40)
    struct.pack_into(
        "<4sHHIIHH",
        header,
        0,
        b"CWAV",
        0xFEFF,
        0x40,
        0x02010000,
        total_size,
        2,
        0,
    )
    struct.pack_into("<HHII", header, 0x14, 0x7000, 0, info_off, len(info))
    struct.pack_into("<HHII", header, 0x20, 0x7001, 0, data_off, len(data_block))
    return bytes(header) + bytes(info) + data_block


def build_cbmd(cgfx_bytes, cwav_bytes):
    """Wrap LZ11-compressed CGFX and CWAV audio into a Nintendo 3DS CBMD banner."""
    compressed_cgfx = compress_lz11(cgfx_bytes)
    cgfx_off = 0x88
    pad = (16 - ((cgfx_off + len(compressed_cgfx)) % 16)) % 16
    cwav_off = cgfx_off + len(compressed_cgfx) + pad
    header = bytearray(0x88)
    header[0:4] = b"CBMD"
    struct.pack_into("<I", header, 0x08, cgfx_off)
    struct.pack_into("<I", header, 0x84, cwav_off)
    return bytes(header) + compressed_cgfx + (b"\x00" * pad) + cwav_bytes


def write_atomic(path, payload):
    """Write payload to path atomically via a temporary sibling file."""
    target = Path(path)
    target.parent.mkdir(parents=True, exist_ok=True)
    tmp = Path(os.fspath(target) + ".tmp")
    try:
        with open(tmp, "wb") as handle:
            handle.write(payload)
        os.replace(tmp, target)
    except OSError:
        try:
            os.remove(tmp)
        except FileNotFoundError:
            pass
        raise


def generate_banner(image_path, audio_path, out_path, cgfx_out_path=None):
    """Generate a rotating 3D CBMD banner from PNG artwork and WAV audio."""
    width, height, rgba = read_png_rgba(image_path)
    cgfx = build_cgfx(width, height, rgba)
    cwav = build_cwav_from_wav(audio_path)
    cbmd = build_cbmd(cgfx, cwav)
    write_atomic(out_path, cbmd)
    if cgfx_out_path is not None:
        write_atomic(cgfx_out_path, cgfx)
    return len(cgfx), len(cwav), len(cbmd)


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Build a rotating double-sided 3D 3DS HOME Menu CBMD banner.",
    )
    parser.add_argument("--image", required=True, help="Path to 8-bit RGB/RGBA banner PNG")
    parser.add_argument("--audio", required=True, help="Path to 16-bit PCM mono/stereo WAV")
    parser.add_argument("--out", required=True, help="Output CBMD .bnr path")
    parser.add_argument("--cgfx-out", default=None, help="Optional raw CGFX output path")
    args = parser.parse_args(argv)

    cgfx_len, cwav_len, cbmd_len = generate_banner(
        args.image, args.audio, args.out, args.cgfx_out,
    )
    print(
        f"wrote {args.out}: CBMD {cbmd_len} B "
        f"(CGFX {cgfx_len} B raw, CWAV {cwav_len} B)"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
