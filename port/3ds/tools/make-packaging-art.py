#!/usr/bin/env python3
"""Generate original West-Coast sunset artwork and jingle for New 3DS packaging.

Produces deterministic 8-bit RGBA PNG files (`icon.png` at 48x48 and
`banner.png` at 256x128) plus a 16-bit stereo PCM WAV jingle (`banner.wav`).
Uses only the Python standard library.
"""

import argparse
import math
import os
from pathlib import Path
import random
import struct
import sys
import zlib
import wave

SIGNATURE = b"\x89PNG\r\n\x1a\n"
ICON_SIZE = (48, 48)
BANNER_SIZE = (256, 128)
AUDIO_RATE = 22050
AUDIO_DURATION = 2.75
TARGET_PEAK_DB = -1.5

# Shared West-Coast twilight sunset palette.
SKY_TOP = (28, 14, 58)
SKY_UPPER = (92, 28, 86)
SKY_MID = (212, 68, 94)
SKY_HORIZON = (255, 174, 68)
SUN_TOP = (255, 248, 198)
SUN_MID = (255, 194, 82)
SUN_BOTTOM = (255, 96, 76)
HILL_FAR = (56, 24, 72)
HILL_NEAR = (22, 11, 38)
WATER_TOP = (38, 18, 56)
WATER_BOTTOM = (16, 8, 30)
SILHOUETTE = (13, 6, 24)
BADGE_BORDER = (18, 9, 32)
BADGE_HIGHLIGHT = (255, 196, 124)
TEXT_TOP = (255, 252, 242)
TEXT_BOTTOM = (255, 212, 140)
SUBTEXT_COLOR = (255, 196, 118)


def clamp(value, lo, hi):
    """Clamp numeric value into [lo, hi]."""
    if value < lo:
        return lo
    if value > hi:
        return hi
    return value


def lerp(a, b, t):
    """Linearly interpolate between scalars a and b."""
    return a + (b - a) * t


def smoothstep(edge0, edge1, x):
    """Evaluate cubic Hermite smoothstep, supporting decreasing edge ranges."""
    if edge0 == edge1:
        return 1.0 if x >= edge1 else 0.0
    t = clamp((x - edge0) / (edge1 - edge0), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def mix_rgb(a, b, t):
    """Blend two RGB tuples by scalar factor t in [0, 1]."""
    t = clamp(t, 0.0, 1.0)
    return (
        a[0] + (b[0] - a[0]) * t,
        a[1] + (b[1] - a[1]) * t,
        a[2] + (b[2] - a[2]) * t,
    )


def sample_gradient(stops, t):
    """Sample a sorted list of (pos, rgb) stops at normalized position t."""
    t = clamp(t, 0.0, 1.0)
    for index in range(len(stops) - 1):
        p0, c0 = stops[index]
        p1, c1 = stops[index + 1]
        if t <= p1:
            span = p1 - p0
            return mix_rgb(c0, c1, 0.0 if span <= 0.0 else (t - p0) / span)
    return stops[-1][1]


def rounded_rect_sdf(px, py, cx, cy, hw, hh, radius):
    """Signed distance to an axis-aligned rounded rectangle centered at (cx, cy)."""
    dx = abs(px - cx) - (hw - radius)
    dy = abs(py - cy) - (hh - radius)
    ox = max(dx, 0.0)
    oy = max(dy, 0.0)
    return math.hypot(ox, oy) + min(max(dx, dy), 0.0) - radius


def segment_dist_sq(px, py, x0, y0, x1, y1):
    """Squared Euclidean distance from point (px, py) to segment (x0, y0)-(x1, y1)."""
    vx = x1 - x0
    vy = y1 - y0
    wx = px - x0
    wy = py - y0
    denom = vx * vx + vy * vy
    if denom <= 1e-12:
        return wx * wx + wy * wy
    t = clamp((wx * vx + wy * vy) / denom, 0.0, 1.0)
    dx = wx - vx * t
    dy = wy - vy * t
    return dx * dx + dy * dy


def qbezier(p0, p1, p2, t):
    """Evaluate quadratic Bezier curve at parameter t in [0, 1]."""
    u = 1.0 - t
    return (
        u * u * p0[0] + 2.0 * u * t * p1[0] + t * t * p2[0],
        u * u * p0[1] + 2.0 * u * t * p1[1] + t * t * p2[1],
    )


def sample_arc(cx, cy, rx, ry, deg0, deg1, steps=10):
    """Sample an elliptical arc into polyline points."""
    pts = []
    for index in range(steps + 1):
        angle = math.radians(lerp(deg0, deg1, index / steps))
        pts.append((cx + rx * math.cos(angle), cy + ry * math.sin(angle)))
    return pts


def build_glyph_segments():
    """Return pre-sampled normalized line segments for the banner title glyphs."""
    raw = {
        "A": (0.84, [
            [(0.10, 1.00), (0.42, 0.00), (0.74, 1.00)],
            [(0.21, 0.65), (0.63, 0.65)],
        ]),
        "D": (0.82, [
            [(0.12, 1.00), (0.12, 0.00), (0.36, 0.00)],
            [(0.12, 1.00), (0.36, 1.00)],
            sample_arc(0.36, 0.50, 0.36, 0.50, -90.0, 90.0, 12),
        ]),
        "E": (0.74, [
            [(0.64, 0.00), (0.12, 0.00), (0.12, 1.00), (0.64, 1.00)],
            [(0.12, 0.49), (0.54, 0.49)],
        ]),
        "N": (0.84, [
            [(0.12, 1.00), (0.12, 0.00), (0.72, 1.00), (0.72, 0.00)],
        ]),
        "R": (0.82, [
            [(0.12, 1.00), (0.12, 0.00), (0.44, 0.00)],
            [(0.12, 0.52), (0.44, 0.52)],
            sample_arc(0.44, 0.26, 0.28, 0.26, -90.0, 90.0, 10),
            [(0.43, 0.52), (0.72, 1.00)],
        ]),
        "S": (0.78, [
            sample_arc(0.39, 0.24, 0.28, 0.24, -28.0, -245.0, 10)
            + sample_arc(0.39, 0.74, 0.29, 0.26, -110.0, 152.0, 12),
        ]),
        "W": (1.06, [
            [(0.07, 0.00), (0.28, 1.00), (0.53, 0.34), (0.78, 1.00), (0.99, 0.00)],
        ]),
        "3": (0.76, [
            sample_arc(0.38, 0.24, 0.27, 0.24, -148.0, 88.0, 10),
            [(0.28, 0.48), (0.40, 0.48)],
            sample_arc(0.38, 0.74, 0.28, 0.26, -88.0, 152.0, 10),
        ]),
        " ": (0.42, []),
    }
    compiled = {}
    for ch, (advance, polylines) in raw.items():
        segs = []
        for poly in polylines:
            for index in range(len(poly) - 1):
                segs.append((poly[index][0], poly[index][1], poly[index + 1][0], poly[index + 1][1]))
        compiled[ch] = (advance, segs)
    return compiled


GLYPHS = build_glyph_segments()


def layout_text(text, center_x, top_y, height, tracking, stroke_radius):
    """Build world-space glyph segment entries and bounding box for a string."""
    total_units = sum(GLYPHS[ch][0] for ch in text) + tracking * max(len(text) - 1, 0)
    cursor_x = center_x - 0.5 * total_units * height
    items = []
    pad = stroke_radius * 2.5
    min_x, min_y = float("inf"), float("inf")
    max_x, max_y = float("-inf"), float("-inf")
    for ch in text:
        advance, segs = GLYPHS[ch]
        if segs:
            world_segs = [
                (
                    cursor_x + x0 * height,
                    top_y + y0 * height,
                    cursor_x + x1 * height,
                    top_y + y1 * height,
                )
                for x0, y0, x1, y1 in segs
            ]
            gx0 = min(min(s[0], s[2]) for s in world_segs) - pad
            gy0 = min(min(s[1], s[3]) for s in world_segs) - pad
            gx1 = max(max(s[0], s[2]) for s in world_segs) + pad
            gy1 = max(max(s[1], s[3]) for s in world_segs) + pad
            items.append((gx0, gy0, gx1, gy1, world_segs))
            min_x = min(min_x, gx0)
            min_y = min(min_y, gy0)
            max_x = max(max_x, gx1)
            max_y = max(max_y, gy1)
        cursor_x += (advance + tracking) * height
    if not items:
        return (0.0, 0.0, 0.0, 0.0), []
    return (min_x, min_y, max_x, max_y), items


def text_sdf(px, py, bbox, items):
    """Compute unsigned Euclidean distance from (px, py) to laid-out text strokes."""
    if not (bbox[0] <= px <= bbox[2] and bbox[1] <= py <= bbox[3]):
        return 1e6
    best_sq = 1e12
    for gx0, gy0, gx1, gy1, segs in items:
        if gx0 <= px <= gx1 and gy0 <= py <= gy1:
            for x0, y0, x1, y1 in segs:
                d_sq = segment_dist_sq(px, py, x0, y0, x1, y1)
                if d_sq < best_sq:
                    best_sq = d_sq
    return math.sqrt(best_sq)


def build_palm(base, ctrl, crown, trunk_base_r, trunk_tip_r, fronds, trunk_steps=10,
               blade_mode=False):
    """Build tapered capsule segments and bounding box for a silhouette palm tree."""
    capsules = []
    # Trunk segments from base to crown.
    prev = base
    for step in range(1, trunk_steps + 1):
        t = step / trunk_steps
        curr = qbezier(base, ctrl, crown, t)
        r = lerp(trunk_base_r, trunk_tip_r, t)
        capsules.append((prev[0], prev[1], curr[0], curr[1], r))
        prev = curr

    # Fronds radiating from the crown as sleek blades or curved feathery leaves.
    for angle_deg, length, droop, leaf_scale, leaflet_count in fronds:
        rad = math.radians(angle_deg)
        ux = math.cos(rad)
        uy = math.sin(rad)
        p0 = crown
        p1 = (crown[0] + ux * length * 0.52, crown[1] + uy * length * 0.52 - length * 0.14)
        p2 = (crown[0] + ux * length, crown[1] + uy * length + droop)
        spine_steps = 8
        prev_pt = p0
        for index in range(1, spine_steps + 1):
            t = index / spine_steps
            pt = qbezier(p0, p1, p2, t)
            if blade_mode:
                # Tapered silhouette blade reads cleanly at small 48x48 icon sizes.
                arch_belly = math.sin(math.pi * (t ** 0.72))
                spine_r = trunk_tip_r * (0.45 + 1.15 * arch_belly) * leaf_scale * (1.0 - 0.65 * (t ** 2))
            else:
                spine_r = trunk_tip_r * (1.05 - 0.65 * t) * leaf_scale
            capsules.append((prev_pt[0], prev_pt[1], pt[0], pt[1], max(spine_r, 0.28)))
            prev_pt = pt

        if blade_mode or leaflet_count <= 0:
            continue

        # Curved feathery leaflets follow the frond tangent before drooping naturally.
        for li in range(leaflet_count):
            t = 0.14 + 0.80 * (li / max(leaflet_count - 1, 1))
            root_pt = qbezier(p0, p1, p2, t)
            pt_a = qbezier(p0, p1, p2, max(0.0, t - 0.04))
            pt_b = qbezier(p0, p1, p2, min(1.0, t + 0.04))
            tx = pt_b[0] - pt_a[0]
            ty = pt_b[1] - pt_a[1]
            t_len = math.hypot(tx, ty) or 1.0
            tx /= t_len
            ty /= t_len

            env = 0.45 + 0.55 * math.sin(math.pi * (t ** 0.85))
            leaf_len = length * 0.34 * env * leaf_scale
            d1x, d1y = tx * 0.72, ty * 0.62 + 0.54
            d1_norm = math.hypot(d1x, d1y) or 1.0
            mid_pt = (
                root_pt[0] + (d1x / d1_norm) * leaf_len * 0.52,
                root_pt[1] + (d1y / d1_norm) * leaf_len * 0.52,
            )
            d2x, d2y = tx * 0.36, ty * 0.20 + 0.94
            d2_norm = math.hypot(d2x, d2y) or 1.0
            tip_pt = (
                mid_pt[0] + (d2x / d2_norm) * leaf_len * 0.52,
                mid_pt[1] + (d2y / d2_norm) * leaf_len * 0.52,
            )
            base_r = max(trunk_tip_r * 0.44 * leaf_scale * (1.0 - 0.35 * t), 0.28)
            tip_r = max(base_r * 0.55, 0.22)
            capsules.append((root_pt[0], root_pt[1], mid_pt[0], mid_pt[1], base_r))
            capsules.append((mid_pt[0], mid_pt[1], tip_pt[0], tip_pt[1], tip_r))

    min_x = min(min(c[0], c[2]) - c[4] for c in capsules) - 1.5
    min_y = min(min(c[1], c[3]) - c[4] for c in capsules) - 1.5
    max_x = max(max(c[0], c[2]) + c[4] for c in capsules) + 1.5
    max_y = max(max(c[1], c[3]) + c[4] for c in capsules) + 1.5
    return (min_x, min_y, max_x, max_y), capsules


def palm_coverage(px, py, bbox, capsules):
    """Return signed distance to nearest palm capsule (negative inside silhouette)."""
    if not (bbox[0] <= px <= bbox[2] and bbox[1] <= py <= bbox[3]):
        return 1e6
    best = 1e6
    for x0, y0, x1, y1, r in capsules:
        # Quick AABB check avoids square roots on distant frond capsules.
        lo_x = min(x0, x1) - r - 1.5
        hi_x = max(x0, x1) + r + 1.5
        if px < lo_x or px > hi_x:
            continue
        lo_y = min(y0, y1) - r - 1.5
        hi_y = max(y0, y1) + r + 1.5
        if py < lo_y or py > hi_y:
            continue
        d = math.sqrt(segment_dist_sq(px, py, x0, y0, x1, y1)) - r
        if d < best:
            best = d
    return best


def sky_color(ny):
    """Evaluate West-Coast dusk gradient for normalized vertical coordinate ny."""
    stops = [
        (0.00, SKY_TOP),
        (0.30, SKY_UPPER),
        (0.62, SKY_MID),
        (1.00, SKY_HORIZON),
    ]
    return sample_gradient(stops, ny)


def retro_sun_color(px, py, cx, cy, radius, slits, bg_rgb):
    """Render retro gradient sun disc with soft halo and horizontal scan-slits."""
    dist = math.hypot(px - cx, py - cy)
    glow = math.exp(-((dist / (radius * 1.45)) ** 2) * 2.2) * 0.42
    color = mix_rgb(bg_rgb, (255, 160, 88), glow)
    if dist >= radius + 1.0:
        return color

    disc_alpha = smoothstep(radius + 0.9, radius - 0.6, dist)
    sun_t = clamp((py - (cy - radius)) / (2.0 * radius), 0.0, 1.0)
    sun_rgb = sample_gradient([(0.0, SUN_TOP), (0.52, SUN_MID), (1.0, SUN_BOTTOM)], sun_t)

    # Cut horizontal sunset slits across the lower half of the sun disc.
    slit_mask = 1.0
    rel_y = (py - cy) / radius
    for slit_y, half_h in slits:
        slit_dist = abs(rel_y - slit_y)
        slit_mask = min(slit_mask, smoothstep(half_h - 0.025, half_h + 0.025, slit_dist))
    return mix_rgb(color, sun_rgb, disc_alpha * slit_mask)


def apply_card_border(color, sd, ny, rim_width, hl_width, rim_strength=0.92, hl_max=0.68):
    """Draw a dark outer border and warm upper highlight inside a rounded card."""
    if sd > -rim_width:
        rim_t = smoothstep(-rim_width - 0.05, -rim_width * 0.28, sd)
        return mix_rgb(color, BADGE_BORDER, rim_t * rim_strength)
    inner_end = -(rim_width + hl_width)
    if sd > inner_end:
        half_hl = hl_width * 0.5
        mid = -rim_width - half_hl
        top_glow = clamp((1.0 - ny) * 1.35, 0.0, 1.0)
        hl_t = (1.0 - abs(sd - mid) / half_hl) * (0.24 + 0.44 * top_glow)
        return mix_rgb(color, BADGE_HIGHLIGHT, clamp(hl_t, 0.0, hl_max))
    return color


def store_accumulated_pixel(pixels, target, r_acc, g_acc, b_acc, a_acc, samples):
    """Unpremultiply accumulated RGBA coverage into an 8-bit pixel buffer slot."""
    a_byte = int(round(clamp((a_acc / samples) * 255.0, 0.0, 255.0)))
    if a_byte == 0:
        return
    # Unpremultiply RGB for clean PNG blending while keeping zero-alpha pixels zeroed.
    pixels[target] = int(round(clamp(r_acc / a_acc, 0.0, 255.0)))
    pixels[target + 1] = int(round(clamp(g_acc / a_acc, 0.0, 255.0)))
    pixels[target + 2] = int(round(clamp(b_acc / a_acc, 0.0, 255.0)))
    pixels[target + 3] = a_byte


def render_icon(size=ICON_SIZE[0]):
    """Render the 48x48 rounded-square West-Coast sunset and palm badge."""
    w = h = size
    cx = w * 0.5
    cy = h * 0.5
    half = w * 0.5 - 1.0
    corner_r = 9.0

    palm_bbox, palm_caps = build_palm(
        base=(36.2, 44.5),
        ctrl=(35.2, 29.0),
        crown=(31.0, 15.8),
        trunk_base_r=1.45,
        trunk_tip_r=0.78,
        fronds=[
            (-168.0, 14.5, 4.5, 1.08, 0),
            (-132.0, 13.0, 3.2, 1.00, 0),
            (-82.0, 11.2, 2.2, 0.94, 0),
            (-32.0, 12.2, 3.2, 1.00, 0),
            (10.0, 13.0, 4.4, 0.96, 0),
            (168.0, 12.2, 4.8, 0.90, 0),
        ],
        trunk_steps=8,
        blade_mode=True,
    )

    slits = [(0.08, 0.044), (0.29, 0.058), (0.52, 0.074)]
    sun_cx, sun_cy, sun_r = 21.2, 24.0, 12.6
    sub_n = 4
    inv_sub = 1.0 / sub_n
    pixels = bytearray(w * h * 4)

    for py_i in range(h):
        for px_i in range(w):
            r_acc = g_acc = b_acc = a_acc = 0.0
            for sy in range(sub_n):
                py = py_i + (sy + 0.5) * inv_sub
                for sx in range(sub_n):
                    px = px_i + (sx + 0.5) * inv_sub
                    sd_badge = rounded_rect_sdf(px, py, cx, cy, half, half, corner_r)
                    alpha = smoothstep(0.5, -0.5, sd_badge)
                    if alpha <= 0.0:
                        continue

                    ny = clamp((py - 1.0) / (h - 2.0), 0.0, 1.0)
                    color = sky_color(ny / 0.80 if ny < 0.80 else 1.0)
                    color = retro_sun_color(px, py, sun_cx, sun_cy, sun_r, slits, color)

                    # Layer distant coastal hills behind the foreground palm shoreline.
                    far_y = 32.2 + 2.3 * math.sin(px * 0.16 + 0.7) + 1.0 * math.cos(px * 0.31)
                    if py > far_y:
                        color = mix_rgb(color, HILL_FAR, smoothstep(far_y - 0.45, far_y + 0.55, py))

                    near_y = 37.6 - 2.4 * math.exp(-((px - 36.0) / 11.0) ** 2) + 0.8 * math.sin(px * 0.22)
                    if py > near_y:
                        color = mix_rgb(color, HILL_NEAR, smoothstep(near_y - 0.45, near_y + 0.55, py))

                    d_palm = palm_coverage(px, py, palm_bbox, palm_caps)
                    if d_palm < 0.7:
                        color = mix_rgb(color, SILHOUETTE, smoothstep(0.45, -0.45, d_palm))

                    color = apply_card_border(color, sd_badge, ny, 1.0, 0.8, 0.94, 0.65)
                    r_acc += color[0] * alpha
                    g_acc += color[1] * alpha
                    b_acc += color[2] * alpha
                    a_acc += alpha

            store_accumulated_pixel(pixels, (py_i * w + px_i) * 4, r_acc, g_acc, b_acc, a_acc, sub_n * sub_n)

    return w, h, pixels


def build_banner_skyline():
    """Generate deterministic coastal West-Coast skyline towers on left and right banks."""
    # Buildings flank the central ocean reflection column on both sides.
    buildings = [
        (16, 26, 70, False),
        (25, 36, 62, True),
        (35, 47, 52, True),
        (46, 56, 65, False),
        (55, 65, 72, False),
        (64, 72, 76, False),
        (184, 193, 75, False),
        (192, 203, 66, True),
        (202, 214, 54, True),
        (213, 224, 60, True),
        (223, 234, 68, False),
        (233, 244, 73, False),
    ]
    windows = []
    rng = random.Random(90125)
    for x0, x1, top_y, has_lights in buildings:
        if not has_lights:
            continue
        for wy in range(top_y + 4, 80, 4):
            for wx in range(x0 + 3, x1 - 2, 3):
                if rng.random() < 0.42:
                    windows.append((wx, wy))
    return buildings, windows


def build_banner_palms():
    """Build twin curved palm tree silhouettes framing both sides of the banner."""
    return [
        build_palm(
            base=(19.0, 122.0),
            ctrl=(26.0, 74.0),
            crown=(40.0, 33.0),
            trunk_base_r=2.8,
            trunk_tip_r=1.15,
            fronds=[
                (-162.0, 27.0, 8.0, 1.05, 8),
                (-130.0, 25.0, 6.0, 1.00, 7),
                (-92.0, 21.0, 4.0, 0.95, 6),
                (-48.0, 24.0, 5.5, 1.00, 7),
                (-14.0, 27.0, 8.0, 1.05, 8),
                (18.0, 23.0, 9.0, 0.95, 7),
                (172.0, 22.0, 8.5, 0.92, 6),
            ],
            trunk_steps=12,
        ),
        build_palm(
            base=(36.0, 122.0),
            ctrl=(31.0, 88.0),
            crown=(22.0, 57.0),
            trunk_base_r=1.8,
            trunk_tip_r=0.80,
            fronds=[
                (-158.0, 18.0, 5.0, 0.85, 6),
                (-115.0, 16.0, 4.0, 0.82, 5),
                (-55.0, 16.0, 4.0, 0.80, 5),
                (-12.0, 18.0, 5.5, 0.85, 6),
                (18.0, 15.0, 6.0, 0.78, 5),
            ],
            trunk_steps=9,
        ),
        build_palm(
            base=(237.0, 122.0),
            ctrl=(230.0, 72.0),
            crown=(215.0, 31.0),
            trunk_base_r=2.8,
            trunk_tip_r=1.15,
            fronds=[
                (-166.0, 27.0, 8.0, 1.05, 8),
                (-132.0, 24.0, 5.5, 1.00, 7),
                (-88.0, 21.0, 4.0, 0.95, 6),
                (-46.0, 25.0, 6.0, 1.00, 7),
                (-16.0, 27.0, 8.0, 1.05, 8),
                (162.0, 23.0, 9.0, 0.95, 7),
                (8.0, 22.0, 8.5, 0.92, 6),
            ],
            trunk_steps=12,
        ),
        build_palm(
            base=(220.0, 122.0),
            ctrl=(225.0, 87.0),
            crown=(234.0, 55.0),
            trunk_base_r=1.8,
            trunk_tip_r=0.80,
            fronds=[
                (-168.0, 18.0, 5.5, 0.85, 6),
                (-122.0, 16.0, 4.0, 0.80, 5),
                (-65.0, 16.0, 4.0, 0.82, 5),
                (-22.0, 18.0, 5.0, 0.85, 6),
                (164.0, 15.0, 6.0, 0.78, 5),
            ],
            trunk_steps=9,
        ),
    ]


def render_banner(width=BANNER_SIZE[0], height=BANNER_SIZE[1]):
    """Render the 256x128 panoramic West-Coast sunset banner with custom vector title."""
    w, h = width, height
    cx = w * 0.5
    cy = h * 0.5
    half_w = w * 0.5 - 1.5
    half_h = h * 0.5 - 1.5
    corner_r = 10.0

    horizon_y = 82.0
    sun_cx, sun_cy, sun_r = 128.0, 52.0, 32.5
    slits = [(0.08, 0.025), (0.24, 0.036), (0.41, 0.048), (0.58, 0.058)]

    # Place crisp pinpoint stars in open upper sky clear of palm crowns.
    stars = [
        (16, 15, 0.65), (62, 13, 0.80), (79, 21, 0.55), (96, 14, 0.50),
        (162, 14, 0.55), (179, 20, 0.72), (195, 13, 0.75), (240, 15, 0.65),
        (70, 29, 0.42), (187, 30, 0.42),
    ]

    buildings, windows = build_banner_skyline()
    palms = build_banner_palms()

    title_stroke_r = 1.15
    title_bbox, title_items = layout_text("SAN ANDREAS", cx, 87.5, 13.5, 0.24, title_stroke_r)
    sub_stroke_r = 0.62
    sub_bbox, sub_items = layout_text("NEW 3DS", cx, 108.5, 7.2, 0.38, sub_stroke_r)

    skyline_top = [horizon_y + 1.0] * w
    for bx0, bx1, top_y, _ in buildings:
        for xi in range(max(0, bx0), min(w, bx1)):
            if top_y < skyline_top[xi]:
                skyline_top[xi] = float(top_y)

    win_set = set(windows)
    sub_n = 3
    pixels = bytearray(w * h * 4)

    for py_i in range(h):
        for px_i in range(w):
            r_acc = g_acc = b_acc = a_acc = 0.0
            in_title_zone = (
                (title_bbox[0] - 2.0 <= px_i <= title_bbox[2] + 2.0 and
                 title_bbox[1] - 2.0 <= py_i <= title_bbox[3] + 2.0) or
                (sub_bbox[0] - 2.0 <= px_i <= sub_bbox[2] + 2.0 and
                 sub_bbox[1] - 2.0 <= py_i <= sub_bbox[3] + 2.0)
            )
            near_palm = any(
                b[0] - 1.5 <= px_i <= b[2] + 1.5 and b[1] - 1.5 <= py_i <= b[3] + 1.5
                for b, _ in palms
            )
            # Restrict 3x3 supersampling to edges, silhouettes, sun disc, and text zones.
            use_sub = sub_n if (
                in_title_zone or near_palm or px_i < 14 or px_i > w - 15 or
                py_i < 14 or py_i > h - 15 or abs(py_i - horizon_y) < 3 or
                py_i >= skyline_top[px_i] - 2.0 or
                math.hypot(px_i - sun_cx, py_i - sun_cy) < sun_r + 3.0
            ) else 1
            step_inv = 1.0 / use_sub

            for sy in range(use_sub):
                py = py_i + (sy + 0.5) * step_inv
                for sx in range(use_sub):
                    px = px_i + (sx + 0.5) * step_inv
                    sd_card = rounded_rect_sdf(px, py, cx, cy, half_w, half_h, corner_r)
                    alpha = smoothstep(0.65, -0.65, sd_card)
                    if alpha <= 0.0:
                        continue

                    if py < horizon_y:
                        ny = clamp((py - 2.0) / (horizon_y - 2.0), 0.0, 1.0)
                        color = sky_color(ny)
                        cloud_wave = math.sin(px * 0.045 + 0.6) * 2.5 + math.cos(px * 0.09) * 1.2
                        cloud_band = math.exp(-((py - (35.0 + cloud_wave)) / 3.2) ** 2)
                        color = mix_rgb(color, (255, 134, 118), cloud_band * 0.16)
                        if py < 38.0:
                            for star_x, star_y, star_b in stars:
                                sd_star = math.hypot(px - star_x, py - star_y)
                                if sd_star < 1.1:
                                    color = mix_rgb(color, (255, 240, 232), smoothstep(1.0, 0.0, sd_star) * star_b)
                        color = retro_sun_color(px, py, sun_cx, sun_cy, sun_r, slits, color)

                        hill_a = 72.5 - 12.0 * math.exp(-((px - 42.0) / 48.0) ** 2) - 10.5 * math.exp(-((px - 216.0) / 44.0) ** 2)
                        hill_a += 1.6 * math.sin(px * 0.07)
                        if py > hill_a:
                            color = mix_rgb(color, HILL_FAR, smoothstep(hill_a - 0.5, hill_a + 0.6, py))

                        top_col = skyline_top[px_i]
                        if py > top_col:
                            skyline_blend = smoothstep(top_col - 0.5, top_col + 0.5, py)
                            color = mix_rgb(color, HILL_NEAR, skyline_blend)
                            if (px_i, py_i) in win_set:
                                color = mix_rgb(color, (255, 210, 128), 0.72)
                    else:
                        wy = clamp((py - horizon_y) / (h - 2.0 - horizon_y), 0.0, 1.0)
                        color = mix_rgb(WATER_TOP, WATER_BOTTOM, wy ** 0.75)
                        haze = math.exp(-((py - horizon_y) / 2.2) ** 2)
                        color = mix_rgb(color, (255, 152, 92), haze * 0.42)
                        half_col = 28.0 - 11.0 * wy + 3.0 * math.sin(py * 0.8)
                        col_env = math.exp(-((px - sun_cx) / max(half_col, 4.0)) ** 2)
                        ripple = 0.5 + 0.5 * math.sin(py * 2.15 + math.sin(px * 0.14) * 1.4)
                        shimmer = col_env * (ripple ** 2.2) * (1.0 - 0.68 * wy)
                        color = mix_rgb(color, (255, 204, 110), clamp(shimmer * 0.85, 0.0, 0.88))

                    shore_y = 114.5 - 6.0 * ((px - cx) / half_w) ** 4
                    if py > shore_y:
                        color = mix_rgb(color, SILHOUETTE, smoothstep(shore_y - 0.6, shore_y + 0.6, py))

                    for p_bbox, p_caps in palms:
                        d_palm = palm_coverage(px, py, p_bbox, p_caps)
                        if d_palm < 0.8:
                            color = mix_rgb(color, SILHOUETTE, smoothstep(0.6, -0.5, d_palm))

                    if 111.5 <= py <= 112.9 and (68.0 <= px <= 89.0 or 167.0 <= px <= 188.0):
                        bar_alpha = smoothstep(0.75, 0.15, abs(py - 112.2))
                        bar_alpha *= smoothstep(0.0, 5.0, min(abs(px - 68.0), abs(px - 188.0)))
                        color = mix_rgb(color, SUBTEXT_COLOR, bar_alpha * 0.75)

                    d_sh = text_sdf(px - 0.8, py - 1.1, title_bbox, title_items)
                    if d_sh < title_stroke_r + 1.5:
                        sh_a = smoothstep(title_stroke_r + 1.4, title_stroke_r + 0.2, d_sh)
                        color = mix_rgb(color, (10, 4, 20), sh_a * 0.85)
                    d_t = text_sdf(px, py, title_bbox, title_items)
                    if d_t < title_stroke_r + 1.3:
                        outline_a = smoothstep(title_stroke_r + 1.2, title_stroke_r + 0.2, d_t)
                        color = mix_rgb(color, (20, 8, 34), outline_a * 0.92)
                        fill_a = smoothstep(title_stroke_r + 0.35, title_stroke_r - 0.35, d_t)
                        grad_t = clamp((py - 87.0) / 14.0, 0.0, 1.0)
                        color = mix_rgb(color, mix_rgb(TEXT_TOP, TEXT_BOTTOM, grad_t), fill_a)

                    d_sub = text_sdf(px, py, sub_bbox, sub_items)
                    if d_sub < sub_stroke_r + 1.1:
                        sub_out = smoothstep(sub_stroke_r + 1.0, sub_stroke_r + 0.15, d_sub)
                        color = mix_rgb(color, (14, 6, 24), sub_out * 0.88)
                        sub_fill = smoothstep(sub_stroke_r + 0.3, sub_stroke_r - 0.3, d_sub)
                        color = mix_rgb(color, SUBTEXT_COLOR, sub_fill)

                    ny_card = clamp((py - 2.0) / (h - 4.0), 0.0, 1.0)
                    color = apply_card_border(color, sd_card, ny_card, 1.6, 1.2, 0.92, 0.68)
                    r_acc += color[0] * alpha
                    g_acc += color[1] * alpha
                    b_acc += color[2] * alpha
                    a_acc += alpha

            store_accumulated_pixel(pixels, (py_i * w + px_i) * 4, r_acc, g_acc, b_acc, a_acc, use_sub * use_sub)

    return w, h, pixels


def midi_to_hz(midi):
    """Convert MIDI note number to frequency in Hz."""
    return 440.0 * (2.0 ** ((midi - 69.0) / 12.0))


def add_rhodes_chord(left, right, rate, start_s, duration_s, notes, gain):
    """Synthesize a warm electric-piano chord with gentle upward roll and tine attack."""
    total_frames = len(left)
    for idx, midi in enumerate(notes):
        freq = midi_to_hz(midi)
        note_start = start_s + idx * 0.011
        s0 = int(round(note_start * rate))
        s1 = min(total_frames, int(round((note_start + duration_s) * rate)))
        if s1 <= s0:
            continue
        pan = lerp(-0.34, 0.34, idx / max(len(notes) - 1, 1))
        g_l = gain * math.sqrt(0.5 * (1.0 - pan))
        g_r = gain * math.sqrt(0.5 * (1.0 + pan))
        two_pi_f = 2.0 * math.pi * freq
        for i in range(s0, s1):
            t = (i - s0) / rate
            attack = 1.0 - math.exp(-t / 0.004)
            body_env = attack * math.exp(-t / 0.72)
            tine_env = attack * math.exp(-t / 0.065)
            # Fundamental + warm 2nd harmonic + gentle Rhodes tine overtone.
            sample = (
                0.78 * math.sin(two_pi_f * t)
                + 0.16 * math.sin(2.0 * two_pi_f * t + 0.1)
                + 0.05 * math.sin(3.0 * two_pi_f * t)
            ) * body_env + 0.14 * math.sin(4.0 * two_pi_f * t) * tine_env
            left[i] += sample * g_l
            right[i] += sample * g_r


def add_bass_note(left, right, rate, start_s, duration_s, midi, gain):
    """Synthesize a punchy sub-bass pulse with speaker-audible warm harmonics."""
    total_frames = len(left)
    s0 = int(round(start_s * rate))
    s1 = min(total_frames, int(round((start_s + duration_s) * rate)))
    if s1 <= s0:
        return
    freq = midi_to_hz(midi)
    two_pi_f = 2.0 * math.pi * freq
    for i in range(s0, s1):
        t = (i - s0) / rate
        attack = 1.0 - math.exp(-t / 0.006)
        rel = smoothstep(duration_s, duration_s - 0.04, t) if duration_s > 0.05 else 1.0
        env = attack * rel * math.exp(-t / 0.55)
        # Blend fundamental with soft 2nd/3rd harmonics so small handheld speakers reproduce it clearly.
        val = (
            0.66 * math.sin(two_pi_f * t)
            + 0.26 * math.sin(2.0 * two_pi_f * t)
            + 0.08 * math.sin(3.0 * two_pi_f * t)
        ) * env * gain
        left[i] += val
        right[i] += val


def add_lead_melody(left, right, rate, events, gain):
    """Synthesize an original portamento West-Coast whistle synth melody."""
    total_frames = len(left)
    phase = 0.0
    # Delay buffer for gentle mono-compatible stereo chorus/ambience.
    delay_l = int(round(0.014 * rate))
    delay_r = int(round(0.021 * rate))
    mono_buf = [0.0] * total_frames

    for idx, (t0, t1, m_start, m_end, glide_s) in enumerate(events):
        s0 = max(0, int(round(t0 * rate)))
        s1 = min(total_frames, int(round(t1 * rate)))
        f_start = midi_to_hz(m_start)
        f_end = midi_to_hz(m_end)
        dur = max(t1 - t0, 1e-4)
        for i in range(s0, s1):
            t_abs = i / rate
            t = (i - s0) / rate
            u = clamp(t / max(glide_s, 1e-4), 0.0, 1.0)
            # Exponential pitch glide sounds natural across octaves.
            freq = f_start * ((f_end / f_start) ** (u * u * (3.0 - 2.0 * u)))
            vib_depth = 0.0055 * smoothstep(0.08, 0.24, t)
            freq *= 1.0 + vib_depth * math.sin(2.0 * math.pi * 5.6 * t_abs)
            phase += 2.0 * math.pi * freq / rate

            # Smooth sine + subtle warm triangle-like odd harmonics.
            osc = 0.88 * math.sin(phase) + 0.11 * math.sin(3.0 * phase) * 0.35 + 0.06 * math.sin(2.0 * phase)
            env_in = smoothstep(0.0, 0.020, t) if idx == 0 else 1.0
            env_out = smoothstep(dur, max(dur - 0.06, 0.0), t) if idx == len(events) - 1 else 1.0
            mono_buf[i] = osc * env_in * env_out * gain

    for i in range(total_frames):
        dry = mono_buf[i]
        wet_l = mono_buf[i - delay_l] if i >= delay_l else 0.0
        wet_r = mono_buf[i - delay_r] if i >= delay_r else 0.0
        left[i] += dry * 0.88 + wet_l * 0.20 - wet_r * 0.06
        right[i] += dry * 0.88 + wet_r * 0.20 - wet_l * 0.06


def add_percussion(left, right, rate, duration_s):
    """Add tight kick, soft crisp rim-clap, and airy closed hi-hat groove."""
    total_frames = len(left)
    rng = random.Random(199204)

    # Tight warm kick on beats 1, 3, and 3-and.
    for kick_t in (0.0, 1.250, 1.5625):
        s0 = int(round(kick_t * rate))
        s1 = min(total_frames, s0 + int(round(0.14 * rate)))
        phase = 0.0
        for i in range(s0, s1):
            t = (i - s0) / rate
            freq = 48.0 + 78.0 * math.exp(-t / 0.022)
            phase += 2.0 * math.pi * freq / rate
            env = (1.0 - math.exp(-t / 0.002)) * math.exp(-t / 0.055)
            val = math.sin(phase) * env * 0.38
            left[i] += val
            right[i] += val

    # Soft retro clap/rimshot on beats 2 and 4.
    for clap_t in (0.625, 1.875):
        s0 = int(round(clap_t * rate))
        s1 = min(total_frames, s0 + int(round(0.11 * rate)))
        prev = 0.0
        for i in range(s0, s1):
            t = (i - s0) / rate
            white = rng.uniform(-1.0, 1.0)
            hp = white - 0.72 * prev
            prev = white
            # Multi-tap micro-burst mimics classic 90s clap transient.
            tap = math.exp(-((t % 0.011) / 0.004)) if t < 0.032 else 1.0
            env = tap * math.exp(-t / 0.036)
            body = math.sin(2.0 * math.pi * 360.0 * t) * math.exp(-t / 0.018)
            val = (hp * 0.16 + body * 0.12) * env
            left[i] += val * 0.94
            right[i] += val * 1.06

    # Crisp subtle closed hi-hats on eighth notes.
    for step in range(8):
        hat_t = step * 0.3125
        if hat_t >= duration_s - 0.25:
            continue
        s0 = int(round(hat_t * rate))
        s1 = min(total_frames, s0 + int(round(0.045 * rate)))
        prev1 = 0.0
        prev2 = 0.0
        accent = 0.085 if step % 2 == 1 else 0.065
        for i in range(s0, s1):
            t = (i - s0) / rate
            noise = rng.uniform(-1.0, 1.0)
            hp = noise - 1.45 * prev1 + 0.55 * prev2
            prev2 = prev1
            prev1 = noise
            env = (1.0 - math.exp(-t / 0.001)) * math.exp(-t / 0.013)
            val = hp * env * accent
            left[i] += val * (0.9 if step % 2 else 1.1)
            right[i] += val * (1.1 if step % 2 else 0.9)


def synthesize_jingle(rate=AUDIO_RATE, duration=AUDIO_DURATION):
    """Synthesize a 16-bit stereo PCM West-Coast G-funk HOME Menu jingle."""
    frames_count = int(round(rate * duration))
    left = [0.0] * frames_count
    right = [0.0] * frames_count

    # Original Dm9 -> Gm7 -> A7sus4 -> Dm9 chord progression.
    chords = [
        (0.000, 1.240, (50, 57, 60, 64, 65), 0.26),   # Dm9
        (0.9375, 0.320, (50, 57, 60, 64, 65), 0.13),  # syncopated Dm9 ghost stab
        (1.250, 0.620, (55, 58, 62, 65), 0.25),       # Gm7
        (1.875, 0.340, (57, 62, 64, 67), 0.24),       # A7sus4
        (2.1875, 0.560, (50, 57, 60, 64, 65), 0.25),  # warm Dm9 resolution
    ]
    for start_s, dur_s, notes, gain in chords:
        add_rhodes_chord(left, right, rate, start_s, dur_s, notes, gain)

    # Sub-bass pocket groove.
    bass_notes = [
        (0.000, 0.820, 38, 0.42),   # D2
        (0.9375, 0.260, 36, 0.34),  # C2 pickup
        (1.250, 0.540, 43, 0.40),   # G2
        (1.875, 0.280, 45, 0.36),   # A2
        (2.1875, 0.550, 38, 0.38),  # D2 resolve
    ]
    for start_s, dur_s, midi, gain in bass_notes:
        add_bass_note(left, right, rate, start_s, dur_s, midi, gain)

    # Original ascending/resolving West-Coast whistle synth motif.
    lead_events = [
        (0.040, 0.520, 76, 81, 0.085),   # E5 -> A5 scoop
        (0.520, 0.900, 81, 79, 0.080),   # A5 -> G5
        (0.900, 1.250, 79, 76, 0.075),   # G5 -> E5
        (1.250, 1.560, 76, 77, 0.070),   # E5 -> F5
        (1.560, 1.875, 77, 79, 0.075),   # F5 -> G5
        (1.875, 2.1875, 79, 81, 0.080),  # G5 -> A5
        (2.1875, 2.750, 81, 76, 0.095),  # A5 -> E5 warm 9th sustain
    ]
    add_lead_melody(left, right, rate, lead_events, 0.26)
    add_percussion(left, right, rate, duration)

    # Smooth 15 ms fade-in and 350 ms cosine fade-out ending cleanly at zero.
    fade_in = int(round(0.015 * rate))
    fade_out = int(round(0.350 * rate))
    for i in range(frames_count):
        env = 1.0
        if i < fade_in:
            t_in = i / max(fade_in, 1)
            env *= 0.5 - 0.5 * math.cos(math.pi * t_in)
        rem = frames_count - 1 - i
        if rem < fade_out:
            t_out = rem / max(fade_out, 1)
            env *= 0.5 - 0.5 * math.cos(math.pi * t_out)
        # Soft saturation before scaling prevents harsh transients.
        left[i] = math.tanh(left[i] * 1.08) * env
        right[i] = math.tanh(right[i] * 1.08) * env

    # Strictly zero endpoints to guarantee click-free playback on 3DS HOME Menu.
    left[0] = right[0] = 0.0
    left[-1] = right[-1] = 0.0

    peak = max(max(abs(v) for v in left), max(abs(v) for v in right), 1e-9)
    target_linear = 10.0 ** (TARGET_PEAK_DB / 20.0)
    scale = (target_linear * 32767.0) / peak

    pcm = bytearray(frames_count * 4)
    sum_sq = 0.0
    peak_int = 0
    for i in range(frames_count):
        li = int(round(clamp(left[i] * scale, -32767.0, 32767.0)))
        ri = int(round(clamp(right[i] * scale, -32767.0, 32767.0)))
        struct.pack_into("<hh", pcm, i * 4, li, ri)
        sum_sq += (li / 32768.0) ** 2 + (ri / 32768.0) ** 2
        peak_int = max(peak_int, abs(li), abs(ri))

    rms_db = 10.0 * math.log10(max(sum_sq / (2.0 * frames_count), 1e-12))
    peak_db = 20.0 * math.log10(max(peak_int / 32767.0, 1e-12))
    metrics = {
        "rate": rate,
        "frames": frames_count,
        "duration": frames_count / rate,
        "peak_dbfs": peak_db,
        "rms_dbfs": rms_db,
    }
    return rate, bytes(pcm), metrics


def png_chunk(kind, contents):
    """Assemble one length-prefixed, CRC-checked PNG chunk."""
    checksum = zlib.crc32(kind + contents) & 0xFFFFFFFF
    return struct.pack(">I", len(contents)) + kind + contents + struct.pack(">I", checksum)


def write_atomic(path, writer):
    """Write output via a sibling temporary file so interrupted writes leave no artifact."""
    path_str = os.fspath(path)
    tmp = path_str + ".tmp"
    try:
        writer(tmp)
        os.replace(tmp, path_str)
    except BaseException:
        try:
            os.remove(tmp)
        except FileNotFoundError:
            pass
        raise


def write_png(path, width, height, pixels):
    """Write an 8-bit RGBA PNG atomically via a temporary file."""
    raw = bytearray()
    stride = width * 4
    for row in range(height):
        raw.append(0)
        raw.extend(pixels[row * stride:(row + 1) * stride])
    header = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    data = SIGNATURE + png_chunk(b"IHDR", header) + png_chunk(b"IDAT", zlib.compress(bytes(raw), 9)) + png_chunk(b"IEND", b"")

    def save(tmp):
        with open(tmp, "wb") as handle:
            handle.write(data)

    write_atomic(path, save)


def write_wav(path, rate, frames):
    """Write a 16-bit stereo PCM WAV atomically via a temporary file."""
    def save(tmp):
        with wave.open(tmp, "wb") as handle:
            handle.setnchannels(2)
            handle.setsampwidth(2)
            handle.setframerate(rate)
            handle.writeframes(frames)

    write_atomic(path, save)


def main(argv=None):
    """CLI entry point for generating icon.png, banner.png, and banner.wav."""
    default_dir = Path(__file__).resolve().parents[1] / "packaging"
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out-dir", type=Path, default=default_dir,
                        help="Output folder for icon.png, banner.png, and banner.wav")
    parser.add_argument("--icon", type=Path, help="Override path for icon.png")
    parser.add_argument("--banner", type=Path, help="Override path for banner.png")
    parser.add_argument("--sound", type=Path, help="Override path for banner.wav")
    parser.add_argument("--only", choices=("all", "icon", "banner", "sound"), default="all",
                        help="Generate only the selected asset (default: all)")
    options = parser.parse_args(argv)

    out_dir = options.out_dir
    out_dir.mkdir(parents=True, exist_ok=True)
    icon_path = options.icon or (out_dir / "icon.png")
    banner_path = options.banner or (out_dir / "banner.png")
    sound_path = options.sound or (out_dir / "banner.wav")

    if options.only in ("all", "icon"):
        w, h, px = render_icon()
        write_png(icon_path, w, h, px)
        print(f"make-packaging-art: wrote {icon_path} ({w}x{h} RGBA)")

    if options.only in ("all", "banner"):
        w, h, px = render_banner()
        write_png(banner_path, w, h, px)
        print(f"make-packaging-art: wrote {banner_path} ({w}x{h} RGBA)")

    if options.only in ("all", "sound"):
        rate, frames, metrics = synthesize_jingle()
        write_wav(sound_path, rate, frames)
        print(f"make-packaging-art: wrote {sound_path} ({metrics['duration']:.2f}s at {rate} Hz stereo, "
              f"peak {metrics['peak_dbfs']:.2f} dBFS, rms {metrics['rms_dbfs']:.2f} dBFS)")

    return 0


if __name__ == "__main__":
    sys.exit(main())
