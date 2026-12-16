#!/usr/bin/env python3
"""Draws the pads' button glyphs (#5634) and writes them as the texture dictionary the game loads, models/padbtns.txd.

usage: pad-glyphs.py --txd PATH [--sheets DIR] [--mock PATH] [--diagram-mock PATH]

Every glyph is drawn here from shapes (circles, rounded rectangles, polygons) and a small stroke font of its own (the
letters and digits the pads' buttons carry, as lines and arcs), with no font file, logo or artwork from anywhere else:
the art is this project's. Each pad family has one 512 x 256 texture of 8 x 4 cells of 64 x 64 pixels, drawn 4 times
larger and scaled down for its edges, with a dark rim round each glyph so that it reads on light and dark backgrounds:

  xbox360   Xbox 360: coloured A/B/X/Y buttons, LB/RB, LT/RT, Back and Start (left and right triangles)
  xboxone   Xbox One and Series: dark buttons with coloured letters, LB/RB, LT/RT, View and Menu
  ps3       PlayStation 3: cross, circle, square and triangle in their colours, L1/R1, L2/R2, L3/R3, Select, Start
  ps4       PlayStation 4: as the PS3's, with Share, Options and the touchpad
  ps5       PlayStation 5: grey symbols, Create, Options and the touchpad
  switch    Switch Pro and a pair of Joy-Cons: A/B/X/Y letters, L/R, ZL/ZR, minus and plus
  joycon    one Joy-Con held sideways: its face buttons by place (a diamond with the pressed one lit), SL/SR
  generic   any other pad: the face buttons by place, the shoulders and triggers by their shapes, Back and Start

The cells, in the order src/Game/Renderer/PadGlyphs.h numbers them (PAD_GLYPH_...): the face buttons as SDL names them
(A, B, X, Y: bottom, right, left and top on an Xbox pad), the left and right shoulders and triggers, the sticks pressed,
Back and Start, the d-pad's up, down, left and right, the left stick and its up, down, left and right, the right stick
and its four, the touchpad, and the d-pad with up and down, left and right, or all four lit (#5680). A family without a button leaves its cell empty.

--txd writes the texture dictionary: PC's own format (RenderWare 3.6's, D3D9 textures, as models/*.txd are), each
texture A8R8G8B8 with its full chain of mip levels, so that the game's small menu text gets a clean glyph too. It's
committed as assets/models/padbtns.txd (assets/ is laid out as the game's folder), which the releases put in every
archive beside the data files: `python3 tools/pad-glyphs.py --txd assets/models/padbtns.txd` after changing a glyph. --sheets writes one labelled PNG
of each family's glyphs, and --mock a help box drawn with them, for review. Needs Pillow.

The same dictionary has the controller diagrams of the PlayStation 2 menu style's Controller page (#5680), four
512 x 512 textures drawn from shapes and the glyphs (below, "the controller diagrams"); --diagram-mock shows them.
"""
import argparse
import math
import os
import struct
import sys

from PIL import Image, ImageDraw, ImageFilter, ImageFont

CELL = 64  # a glyph's cell in the texture, in pixels
SS = 4  # drawn this many times larger, then scaled down
COLUMNS, ROWS = 8, 4
PAD = 3  # the transparent border kept round each glyph in its cell (linear filtering and the mips)

GLYPHS = [
    "FACE_A", "FACE_B", "FACE_X", "FACE_Y", "LSHOULDER", "RSHOULDER", "LTRIGGER", "RTRIGGER",
    "LSTICK_PRESS", "RSTICK_PRESS", "BACK", "START", "DPAD_UP", "DPAD_DOWN", "DPAD_LEFT", "DPAD_RIGHT",
    "LSTICK", "LSTICK_UP", "LSTICK_DOWN", "LSTICK_LEFT", "LSTICK_RIGHT", "RSTICK", "RSTICK_UP", "RSTICK_DOWN",
    "RSTICK_LEFT", "RSTICK_RIGHT", "TOUCHPAD",
    # the d-pad with more than one arm lit, for prompts that name a pair or all four (#5680: the PlayStation 2 menu
    # style's "~u~~d~ Move", "~<~~>~ Adjust"), where a glyph an arm would read as two or four alike crosses
    "DPAD_UPDOWN", "DPAD_LEFTRIGHT", "DPAD_ALL",
]
FAMILIES = ["xbox360", "xboxone", "ps3", "ps4", "ps5", "switch", "joycon", "generic"]
FAMILY_NAMES = {
    "xbox360": "Xbox 360", "xboxone": "Xbox One / Series", "ps3": "PlayStation 3", "ps4": "PlayStation 4",
    "ps5": "PlayStation 5", "switch": "Switch Pro / Joy-Con pair", "joycon": "Joy-Con (single)", "generic": "Generic",
}

# colours
BODY = (38, 38, 44, 255)  # a button's body
RIM = (196, 196, 206, 255)  # its outline
INK = (245, 245, 248, 255)  # labels on a dark body
DIM = (120, 120, 132, 255)  # what isn't pressed (the d-pad's other arms, the diamond's other buttons)
SHADOW = (0, 0, 0, 190)  # the rim round the whole glyph

# ---- the stroke font: each character a list of polylines in a box 1 high (y down), with its width ----


def arc(cx, cy, rx, ry, start, end, steps=24):
    """Points along an ellipse's arc, angles in degrees (0 right, 90 down: screen coordinates)."""
    return [(cx + rx * math.cos(math.radians(start + (end - start) * i / steps)),
             cy + ry * math.sin(math.radians(start + (end - start) * i / steps))) for i in range(steps + 1)]


FONT = {
    "A": (0.78, [[(0, 1), (0.39, 0), (0.78, 1)], [(0.15, 0.64), (0.63, 0.64)]]),
    "B": (0.66, [[(0.02, 0.5)] + [(0.02, 0), (0.36, 0)] + arc(0.36, 0.25, 0.24, 0.25, -90, 90) + [(0.02, 0.5)],
                 [(0.02, 0.5), (0.02, 1), (0.38, 1)] + arc(0.38, 0.75, 0.26, 0.25, 90, -90) + [(0.02, 0.5)]]),
    "X": (0.74, [[(0, 0), (0.74, 1)], [(0.74, 0), (0, 1)]]),
    "Y": (0.74, [[(0, 0), (0.37, 0.5), (0.74, 0)], [(0.37, 0.5), (0.37, 1)]]),
    "L": (0.58, [[(0.02, 0), (0.02, 1), (0.58, 1)]]),
    "R": (0.66, [[(0.02, 1), (0.02, 0), (0.36, 0)] + arc(0.36, 0.25, 0.26, 0.25, -90, 90) + [(0.02, 0.5)],
                 [(0.3, 0.5), (0.66, 1)]]),
    "T": (0.7, [[(0, 0), (0.7, 0)], [(0.35, 0), (0.35, 1)]]),
    "Z": (0.68, [[(0, 0), (0.68, 0), (0, 1), (0.68, 1)]]),
    "S": (0.66, [arc(0.33, 0.25, 0.31, 0.25, -15, -270) + arc(0.33, 0.75, 0.33, 0.25, -90, 165)]),
    "1": (0.42, [[(0.04, 0.2), (0.3, 0), (0.3, 1)]]),
    "2": (0.66, [arc(0.32, 0.29, 0.31, 0.29, 195, 365) + [(0.6, 0.45), (0.02, 1), (0.66, 1)]]),
    "3": (0.64, [arc(0.3, 0.26, 0.3, 0.26, -160, 90), arc(0.3, 0.74, 0.32, 0.26, -90, 160)]),
}


class Canvas:
    """One glyph's drawing, SS times larger than its cell: coordinates are the cell's 0-64."""

    def __init__(self):
        self.image = Image.new("RGBA", (CELL * SS, CELL * SS), (0, 0, 0, 0))
        self.draw = ImageDraw.Draw(self.image)

    @staticmethod
    def p(x, y):
        return (x * SS, y * SS)

    def circle(self, cx, cy, r, fill=BODY, outline=RIM, width=2.5):
        self.draw.ellipse([(cx - r) * SS, (cy - r) * SS, (cx + r) * SS, (cy + r) * SS], fill=fill,
                          outline=outline, width=int(width * SS) if outline else 0)

    def blend_ellipse(self, x0, y0, x1, y1, fill):
        """A translucent ellipse blended over what's drawn (ImageDraw alone would replace the pixels' alpha)."""
        layer = Image.new("RGBA", self.image.size, (0, 0, 0, 0))
        ImageDraw.Draw(layer).ellipse([x0 * SS, y0 * SS, x1 * SS, y1 * SS], fill=fill)
        self.image = Image.alpha_composite(self.image, layer)
        self.draw = ImageDraw.Draw(self.image)

    def rrect(self, x0, y0, x1, y1, radius, fill=BODY, outline=RIM, width=2.5):
        self.draw.rounded_rectangle([x0 * SS, y0 * SS, x1 * SS, y1 * SS], radius=radius * SS, fill=fill,
                                    outline=outline, width=int(width * SS) if outline else 0)

    def polygon(self, points, fill=INK, outline=None, width=2.5):
        pts = [self.p(x, y) for x, y in points]
        self.draw.polygon(pts, fill=fill)
        if outline:
            self.polyline(points + [points[0]], outline, width)

    def polyline(self, points, colour=INK, width=4.0):
        pts = [self.p(x, y) for x, y in points]
        w = width * SS
        self.draw.line(pts, fill=colour, width=int(w), joint="curve")
        for x, y in (pts[0], pts[-1]):  # round caps
            self.draw.ellipse([x - w / 2, y - w / 2, x + w / 2, y + w / 2], fill=colour)

    def text(self, label, cx, cy, height, colour=INK, width=None):
        """The stroke font's LABEL centred on (cx, cy), HEIGHT high."""
        width = width or max(2.6, height * 0.2)
        gap = 0.28
        total = sum(FONT[c][0] for c in label) + gap * (len(label) - 1)
        x = cx - total * height / 2
        top = cy - height / 2
        for c in label:
            w, strokes = FONT[c]
            for stroke in strokes:
                self.polyline([(x + px * height, top + py * height) for px, py in stroke], colour, width)
            x += (w + gap) * height

    def triangle(self, cx, cy, size, direction, colour=INK):
        """A filled triangle pointing DIRECTION (up, down, left, right), SIZE across."""
        h = size / 2
        points = {
            "up": [(cx, cy - h), (cx + h, cy + h * 0.75), (cx - h, cy + h * 0.75)],
            "down": [(cx, cy + h), (cx - h, cy - h * 0.75), (cx + h, cy - h * 0.75)],
            "left": [(cx - h, cy), (cx + h * 0.75, cy - h), (cx + h * 0.75, cy + h)],
            "right": [(cx + h, cy), (cx - h * 0.75, cy + h), (cx - h * 0.75, cy - h)],
        }[direction]
        self.polygon(points, colour)

    def finish(self):
        """Scaled down to the cell, with the dark rim round everything drawn."""
        small = self.image.resize((CELL, CELL), Image.LANCZOS)
        alpha = small.getchannel("A")
        grown = alpha.filter(ImageFilter.MaxFilter(3)).filter(ImageFilter.GaussianBlur(0.6))
        rim = Image.new("RGBA", small.size, SHADOW[:3] + (0,))
        rim.putalpha(grown.point(lambda a: a * SHADOW[3] // 255))
        return Image.alpha_composite(rim, small)


# ---- the shapes every family shares ----


def face_letter(c, letter, body, ink, rim=RIM):
    c.circle(32, 32, 26, fill=body, outline=rim, width=2.5)
    c.text(letter, 32, 32, 25, ink, width=5)


def face_diamond(c, which, rim=RIM):
    """A face button by its place: a diamond of four, the one meant lit (south, east, west, north)."""
    c.circle(32, 32, 27, fill=BODY, outline=rim, width=2.5)
    places = {"south": (32, 45), "east": (45, 32), "west": (19, 32), "north": (32, 19)}
    for place, (x, y) in places.items():
        if place == which:
            c.circle(x, y, 7.5, fill=INK, outline=None)
        else:
            c.circle(x, y, 6, fill=None, outline=DIM, width=2.2)


def shoulder(c, label, rim=RIM):
    c.rrect(3, 15, 61, 49, 13, outline=rim)
    c.text(label, 32, 32, 18, width=4)


def trigger(c, label, rim=RIM):
    # a trigger: taller than wide, its top a half ellipse, its bottom corners slightly rounded
    outline = ([(11, 26)] + arc(32, 26, 21, 22, 180, 360) + [(53, 56)] + arc(49, 56, 4, 4, 0, 90, 6) +
               arc(15, 56, 4, 4, 90, 180, 6))
    c.polygon(outline, BODY, rim, 2.5)
    c.text(label, 32, 37, 17, width=4)


def stick(c, label, cx=32, cy=32, r=22, label_height=17):
    c.circle(cx, cy, r, outline=RIM)
    c.circle(cx, cy, r - 6, fill=None, outline=(90, 90, 100, 255), width=1.8)
    c.text(label, cx, cy, label_height, width=3.6)


def stick_press(c, label):
    stick(c, label, cy=37, r=21, label_height=15 if len(label) > 1 else 17)
    c.triangle(32, 7, 12, "down")


def stick_direction(c, label, direction):
    offsets = {"up": (0, 4), "down": (0, -4), "left": (4, 0), "right": (-4, 0)}
    dx, dy = offsets[direction]
    stick(c, label, 32 + dx, 32 + dy, 19, 14 if len(label) > 1 else 16)
    arrows = {"up": (32, 6), "down": (32, 58), "left": (6, 32), "right": (58, 32)}
    x, y = arrows[direction]
    c.triangle(x, y, 13, direction)


def dpad(c, direction):
    arm = 10  # half an arm's width
    c.polygon([(32 - arm, 4), (32 + arm, 4), (32 + arm, 32 - arm), (60, 32 - arm), (60, 32 + arm), (32 + arm, 32 + arm),
               (32 + arm, 60), (32 - arm, 60), (32 - arm, 32 + arm), (4, 32 + arm), (4, 32 - arm), (32 - arm, 32 - arm)],
              fill=BODY, outline=RIM, width=2.5)
    arms = {"up": (32, 15), "down": (32, 49), "left": (15, 32), "right": (49, 32)}
    lit = {"updown": ("up", "down"), "leftright": ("left", "right"), "all": tuple(arms)}.get(direction, (direction,))
    if len(lit) > 1:
        # the pairs and all four (#5680): the pad's own dark d-pad with its arrows lit white, as the face buttons are a
        # dark body with a bright mark. Lit arms drawn as white blocks, as one arm's are, made a mostly white cross that
        # read as a white square at menu size (the user, 2026-12-14: "button prompts still look white")
        for d, (x, y) in arms.items():
            c.triangle(x, y, 14 if d in lit else 8, d, INK if d in lit else DIM)
        return
    for d, (x, y) in arms.items():
        if d in lit:
            c.rrect(x - 9, y - 9, x + 9, y + 9, 3, fill=INK, outline=None)
            c.triangle(x, y, 10, d, BODY)
        else:
            c.triangle(x, y, 8, d, DIM)


def pill(c, x0, y0, x1, y1):
    c.rrect(x0, y0, x1, y1, min(x1 - x0, y1 - y0) / 2, outline=RIM)


def menu_lines(c, cx, cy, w, gap=6.5, width=3.2):
    for i in (-1, 0, 1):
        c.polyline([(cx - w / 2, cy + i * gap), (cx + w / 2, cy + i * gap)], INK, width)


def touchpad(c):
    c.rrect(3, 14, 61, 50, 7, outline=RIM)
    c.polyline([(10, 22), (54, 22)], (90, 90, 100, 255), 1.6)
    c.circle(38, 36, 5, fill=INK, outline=None)


# ---- the families ----

XBOX = {"A": (108, 192, 74), "B": (229, 56, 59), "X": (59, 143, 229), "Y": (242, 193, 46)}
PLAYSTATION = {"cross": (124, 164, 226), "circle": (232, 104, 104), "square": (222, 140, 200),
               "triangle": (64, 198, 166)}
PS5_SYMBOL = (214, 214, 222)


def ps_symbol(c, symbol, colour):
    c.circle(32, 32, 26, fill=BODY, outline=RIM)
    ink = colour + (255,)
    if symbol == "cross":
        c.polyline([(22, 22), (42, 42)], ink, 4.6)
        c.polyline([(42, 22), (22, 42)], ink, 4.6)
    elif symbol == "circle":
        c.circle(32, 32, 11.5, fill=None, outline=ink, width=4.4)
    elif symbol == "square":
        c.rrect(21.5, 21.5, 42.5, 42.5, 1.5, fill=None, outline=ink, width=4.4)
    else:
        c.polyline([(32, 19.5), (44.5, 40.5), (19.5, 40.5), (32, 19.5)], ink, 4.4)


def draw_family(family, glyph):
    """The glyph's drawing for FAMILY, or None where it has no such button."""
    c = Canvas()
    ps = family in ("ps3", "ps4", "ps5")
    switch = family in ("switch", "joycon")
    if glyph.startswith("FACE_"):
        letter = glyph[-1]
        if family == "xboxone":
            face_letter(c, letter, BODY, XBOX[letter] + (255,))
        elif family == "xbox360":
            colour = XBOX[letter]
            c.circle(32, 32, 26, fill=colour + (255,), outline=(232, 232, 236, 255), width=2.5)
            # a soft highlight across the top: the 360's glossy buttons. Blended over the button on a layer of its own:
            # ImageDraw writes a fill's alpha into the pixels rather than blending it, so drawn straight onto the
            # button a translucent fill would cut a see-through hole in it
            c.blend_ellipse(17, 9, 47, 25, (255, 255, 255, 55))
            c.text(letter, 32, 33, 24, (255, 255, 255, 255), width=5)
        elif ps:
            symbol = {"A": "cross", "B": "circle", "X": "square", "Y": "triangle"}[letter]
            ps_symbol(c, symbol, PS5_SYMBOL if family == "ps5" else PLAYSTATION[symbol])
        elif family == "switch":
            face_letter(c, letter, (24, 24, 26, 255), INK)
        else:
            face_diamond(c, {"A": "south", "B": "east", "X": "west", "Y": "north"}[letter])
    elif glyph in ("LSHOULDER", "RSHOULDER"):
        side = glyph[0]
        labels = {"xbox360": "B", "xboxone": "B", "ps3": "1", "ps4": "1", "ps5": "1", "switch": "", "generic": ""}
        if family == "joycon":
            shoulder(c, "S" + side)
        else:
            shoulder(c, side + labels[family])
    elif glyph in ("LTRIGGER", "RTRIGGER"):
        side = glyph[0]
        if family.startswith("xbox"):
            trigger(c, side + "T")
        elif ps:
            trigger(c, side + "2")
        elif switch:
            trigger(c, "Z" + side)
        else:
            trigger(c, side)
    elif glyph in ("LSTICK_PRESS", "RSTICK_PRESS"):
        stick_press(c, glyph[0] + ("3" if ps else ""))
    elif glyph in ("LSTICK", "RSTICK"):
        stick(c, glyph[0])
    elif glyph.startswith(("LSTICK_", "RSTICK_")):
        stick_direction(c, glyph[0], glyph.split("_")[1].lower())
    elif glyph.startswith("DPAD_"):
        dpad(c, glyph.split("_")[1].lower())
    elif glyph in ("BACK", "START"):
        back = glyph == "BACK"
        if family == "xboxone":
            c.circle(32, 32, 22)
            if back:  # View: two overlapping windows
                c.rrect(19, 21, 37, 35, 2.5, fill=None, outline=INK, width=2.8)
                c.rrect(27, 29, 45, 43, 2.5, fill=BODY, outline=INK, width=2.8)
            else:  # Menu: three lines
                menu_lines(c, 32, 32, 20)
        elif family == "xbox360":
            c.circle(32, 32, 22, fill=(200, 200, 206, 255), outline=(240, 240, 244, 255))
            c.triangle(32 if back else 33, 32, 20, "left" if back else "right", (40, 40, 46, 255))
        elif family == "ps3":
            if back:  # Select: a flat bar
                pill(c, 10, 24, 54, 40)
            else:  # Start: a triangle pointing right
                c.polygon([(14, 12), (52, 32), (14, 52)], BODY, RIM, 2.5)
        elif family in ("ps4", "ps5"):
            pill(c, 6, 12, 22, 52)
            if not back:
                menu_lines(c, 43, 32, 22)
            elif family == "ps4":  # Share: an arrow up out of a tray
                c.polyline([(31, 36), (31, 47), (55, 47), (55, 36)], INK, 3.2)
                c.polyline([(43, 41), (43, 16)], INK, 3.2)
                c.triangle(43, 16, 13, "up")
            else:  # Create: three short rays
                for angle in (-140, -90, -40):
                    a = math.radians(angle)
                    c.polyline([(43 + 9 * math.cos(a), 46 + 9 * math.sin(a)),
                                (43 + 27 * math.cos(a), 46 + 27 * math.sin(a))], INK, 4.0)
        elif switch:
            c.circle(32, 32, 20)
            c.polyline([(22, 32), (42, 32)], INK, 4.6)
            if not back:
                c.polyline([(32, 22), (32, 42)], INK, 4.6)
        else:
            pill(c, 6, 18, 58, 46)
            c.triangle(32, 32, 16, "left" if back else "right")
    elif glyph == "TOUCHPAD":
        if family not in ("ps4", "ps5"):
            return None
        touchpad(c)
    return c.finish()


def family_texture(family):
    texture = Image.new("RGBA", (CELL * COLUMNS, CELL * ROWS), (0, 0, 0, 0))
    for index, glyph in enumerate(GLYPHS):
        image = draw_family(family, glyph)
        if image is None:
            continue
        # PAD pixels kept clear round the glyph: drawn at the cell's size less them
        inner = image.resize((CELL - 2 * PAD, CELL - 2 * PAD), Image.LANCZOS)
        # Lanczos rings a little round hard edges: a solid body comes out at 252-254 next to them. Solid is solid
        inner.putalpha(inner.getchannel("A").point(lambda a: 255 if a >= 248 else a))
        texture.paste(inner, ((index % COLUMNS) * CELL + PAD, (index // COLUMNS) * CELL + PAD))
    return texture


# ---- the controller diagrams (#5680): the PlayStation 2 menu style's Controller page ----
#
# The PS2's controller page has a picture of its pad with the actions written round it. That picture is the PS2's
# only, so the page draws one of these instead: a pad drawn from shapes, its buttons the family's own glyphs (above),
# and a callout line from each of the page's texts to its button. One for each kind of pad, the one in use chosen by
# its family (PortPadFamily): "diag_playstation" (the PS3/4/5's: d-pad above the left stick, the sticks side by side),
# "diag_xbox" and "diag_switch" (the left stick above the d-pad), "diag_generic" (the face buttons by place).
#
# The texture is 512 x 512 and the game draws it over the PS2's picture's box, 256 x 256 at (192, 150) on the menus'
# 640 x 448 layout (Frontend_PS2.cpp's PS2PrintController), so 2 texture pixels a layout pixel. The callouts end at its
# left and right edges level with the page's texts: the PS2's places (its PrintController's), each text's middle 7
# below its top.

DIAGRAM_SIZE = 512
DIAGRAMS = {"playstation": "ps4", "xbox": "xboxone", "switch": "switch", "generic": "generic"}
DIAGRAM_BODY = (46, 48, 56, 255)
DIAGRAM_RIM = (150, 152, 164, 255)
DIAGRAM_LINE = (205, 205, 214, 255)

# the texts on each side, top to bottom as the PS2 has them (their layout y), and the button each one names
DIAGRAM_LEFT = [(193, "LTRIGGER"), (204, "LSHOULDER"), (228, "DPAD_RIGHT"), (244, "DPAD_UP"), (259, "DPAD_LEFT"),
                (274, "DPAD_DOWN"), (288, "LSTICK"), (300, "LSTICK_PRESS"), (319, "BACK")]
DIAGRAM_RIGHT = [(193, "RTRIGGER"), (204, "RSHOULDER"), (228, "FACE_X"), (244, "FACE_Y"), (259, "FACE_B"),
                 (274, "FACE_A"), (288, "RSTICK"), (300, "RSTICK_PRESS"), (319, "START")]


def diagram_layout(kind):
    """Where each of the pad's parts is, in the texture's pixels."""
    sticks_low = kind == "playstation" or kind == "generic"
    dpad = (160, 220) if sticks_low else (206, 296)
    lstick = (204, 296) if sticks_low else (156, 218)
    face = (352, 220)
    return {
        "dpad": dpad, "lstick": lstick, "rstick": (306, 296), "face": face,
        "LTRIGGER": (156, 112), "RTRIGGER": (356, 112), "LSHOULDER": (156, 146), "RSHOULDER": (356, 146),
        "BACK": (222, 188), "START": (290, 188),
    }


def diagram_target(layout, button):
    """The point a callout ends at: on its button."""
    fx, fy = layout["face"]
    dx, dy = layout["dpad"]
    return {
        "FACE_A": (fx, fy + 30), "FACE_B": (fx + 30, fy), "FACE_X": (fx - 30, fy), "FACE_Y": (fx, fy - 30),
        "DPAD_UP": (dx, dy - 22), "DPAD_DOWN": (dx, dy + 22), "DPAD_LEFT": (dx - 22, dy), "DPAD_RIGHT": (dx + 22, dy),
        "LSTICK": (layout["lstick"][0] - 18, layout["lstick"][1] - 10),
        "LSTICK_PRESS": (layout["lstick"][0] - 6, layout["lstick"][1] + 18),
        "RSTICK": (layout["rstick"][0] + 18, layout["rstick"][1] - 10),
        "RSTICK_PRESS": (layout["rstick"][0] + 6, layout["rstick"][1] + 18),
    }.get(button, layout.get(button))


def paste_glyph(image, texture, glyph, cx, cy, size):
    index = GLYPHS.index(glyph)
    cell = texture.crop(((index % COLUMNS) * CELL, (index // COLUMNS) * CELL,
                         (index % COLUMNS + 1) * CELL, (index // COLUMNS + 1) * CELL))
    cell = cell.resize((size, size), Image.LANCZOS)
    image.alpha_composite(cell, (int(cx - size / 2), int(cy - size / 2)))


def diagram(kind, texture):
    """The pad of KIND, its buttons from the glyph TEXTURE, with the callouts."""
    big = Image.new("RGBA", (DIAGRAM_SIZE * 2, DIAGRAM_SIZE * 2), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)
    S = 2  # drawn twice as large, then scaled down

    def r(*v):
        return [x * S for x in v]

    layout = diagram_layout(kind)
    # the body: the shoulders' block, the middle and the two grips
    for x0, x1 in ((112, 200), (312, 400)):
        d.rounded_rectangle(r(x0, 128, x1, 168), radius=16 * S, fill=DIAGRAM_BODY, outline=DIAGRAM_RIM, width=3 * S)
    d.ellipse(r(90, 190, 218, 396), fill=DIAGRAM_BODY, outline=DIAGRAM_RIM, width=3 * S)
    d.ellipse(r(294, 190, 422, 396), fill=DIAGRAM_BODY, outline=DIAGRAM_RIM, width=3 * S)
    d.rounded_rectangle(r(96, 150, 416, 300), radius=64 * S, fill=DIAGRAM_BODY, outline=DIAGRAM_RIM, width=3 * S)
    # the grips' inner edges, drawn again over the middle's fill
    d.rounded_rectangle(r(99, 153, 413, 297), radius=61 * S, fill=DIAGRAM_BODY)
    d.ellipse(r(93, 193, 215, 393), fill=DIAGRAM_BODY)
    d.ellipse(r(297, 193, 419, 393), fill=DIAGRAM_BODY)
    # the sticks' and buttons' wells
    for name in ("lstick", "rstick"):
        x, y = layout[name]
        d.ellipse(r(x - 30, y - 30, x + 30, y + 30), fill=(30, 31, 37, 255), outline=DIAGRAM_RIM, width=2 * S)
    x, y = layout["dpad"]
    d.ellipse(r(x - 40, y - 40, x + 40, y + 40), fill=(36, 37, 44, 255))
    x, y = layout["face"]
    d.ellipse(r(x - 52, y - 52, x + 52, y + 52), fill=(36, 37, 44, 255))
    image = big.resize((DIAGRAM_SIZE, DIAGRAM_SIZE), Image.LANCZOS)

    # the buttons: the family's glyphs
    for button in ("LTRIGGER", "RTRIGGER", "LSHOULDER", "RSHOULDER", "BACK", "START"):
        paste_glyph(image, texture, button, *layout[button], 34 if button in ("BACK", "START") else 46)
    fx, fy = layout["face"]
    for button, (ox, oy) in (("FACE_Y", (0, -30)), ("FACE_X", (-30, 0)), ("FACE_B", (30, 0)), ("FACE_A", (0, 30))):
        paste_glyph(image, texture, button, fx + ox, fy + oy, 44)
    # the d-pad: one cross with an arrow on each arm (its glyphs are a whole cross each, one arm lit)
    dx, dy = layout["dpad"]
    pad = Image.new("RGBA", big.size, (0, 0, 0, 0))
    pdraw = ImageDraw.Draw(pad)
    for box in ((dx - 12, dy - 36, dx + 12, dy + 36), (dx - 36, dy - 12, dx + 36, dy + 12)):
        pdraw.rounded_rectangle(r(*box), radius=5 * S, fill=BODY, outline=RIM, width=2 * S)
    pdraw.rectangle(r(dx - 10, dy - 10, dx + 10, dy + 10), fill=BODY)
    for ax, ay, pts in ((0, -24, ((0, -7), (7, 5), (-7, 5))), (0, 24, ((0, 7), (-7, -5), (7, -5))),
                        (-24, 0, ((-7, 0), (5, -7), (5, 7))), (24, 0, ((7, 0), (-5, 7), (-5, -7)))):
        pdraw.polygon([((dx + ax + px) * S, (dy + ay + py) * S) for px, py in pts], fill=INK)
    image.alpha_composite(pad.resize(image.size, Image.LANCZOS))
    paste_glyph(image, texture, "LSTICK", *layout["lstick"], 54)
    paste_glyph(image, texture, "RSTICK", *layout["rstick"], 54)

    # the callouts: from the edge level with the text, along and then to the button, with a dot on it
    lines = Image.new("RGBA", big.size, (0, 0, 0, 0))
    ld = ImageDraw.Draw(lines)
    for side, texts in (("left", DIAGRAM_LEFT), ("right", DIAGRAM_RIGHT)):
        for y_layout, button in texts:
            y = (y_layout + 7 - 150) * 2
            tx, ty = diagram_target(layout, button)
            edge, elbow = (2, 44) if side == "left" else (DIAGRAM_SIZE - 2, DIAGRAM_SIZE - 44)
            ld.line(r(edge, y, elbow, y, tx, ty), fill=DIAGRAM_LINE, width=2 * S, joint="curve")
            ld.ellipse(r(tx - 3, ty - 3, tx + 3, ty + 3), fill=DIAGRAM_LINE)
    image.alpha_composite(lines.resize(image.size, Image.LANCZOS))
    return image


def diagram_mock(diagrams, path):
    """Each diagram as the Controller page shows it: on black, at the game's size on a 1280 x 960 screen, with
    placeholder texts where the page writes the actions."""
    font = label_font(16)
    scale = 2  # 640 x 448 layout -> 1280 x 896
    out = Image.new("RGBA", (1280 * 2 + 20, 896 * 2 + 20), (20, 20, 24, 255))
    for i, kind in enumerate(DIAGRAMS):
        ox, oy = (i % 2) * (1280 + 20), (i // 2) * (896 + 20)
        panel = Image.new("RGBA", (1280, 896), (0, 0, 0, 255))
        pd = ImageDraw.Draw(panel)
        panel.alpha_composite(diagrams[kind], (192 * scale, 150 * scale))
        for side, texts in (("left", DIAGRAM_LEFT), ("right", DIAGRAM_RIGHT)):
            for y_layout, button in texts:
                label = button.lower().replace("_", " ")
                if side == "left":
                    w = pd.textlength(label, font=font)
                    pd.text((182 * scale - w, y_layout * scale + 4), label, fill=(170, 170, 170), font=font)
                else:
                    pd.text((458 * scale, y_layout * scale + 4), label, fill=(170, 170, 170), font=font)
        pd.text((40, 30), "diag_%s (mock-up: the game writes the PS2's action texts here)" % kind,
                fill=(255, 255, 255), font=label_font(24))
        out.alpha_composite(panel, (ox, oy))
    out.convert("RGB").save(path)


# ---- RenderWare 3.6's texture dictionary (PC, D3D9) ----

RW_VERSION = 0x1803FFFF  # 3.6.0.3, build 0xffff, as PC's own .txd files have it
RW_STRUCT, RW_EXTENSION, RW_TEXTURENATIVE, RW_TEXDICTIONARY = 0x01, 0x03, 0x15, 0x16
PLATFORM_D3D9 = 9
DEVICE_D3D9 = 2
RASTER_8888, RASTER_MIPMAP = 0x0500, 0x8000
D3DFMT_A8R8G8B8 = 21
FILTER_LINEARMIPLINEAR = 6
ADDRESS_CLAMP = 3


def chunk(kind, payload):
    return struct.pack("<III", kind, len(payload), RW_VERSION) + payload


def mip_chain(image):
    levels = [image]
    while image.width > 1 or image.height > 1:
        image = image.resize((max(1, image.width // 2), max(1, image.height // 2)), Image.BOX)
        levels.append(image)
    return levels


def bgra(image):
    r, g, b, a = image.split()
    return Image.merge("RGBA", (b, g, r, a)).tobytes()


def texture_native(name, image):
    levels = mip_chain(image)
    header = struct.pack("<II32s32sIIHHBBBB", PLATFORM_D3D9,
                         FILTER_LINEARMIPLINEAR | ADDRESS_CLAMP << 8 | ADDRESS_CLAMP << 12,
                         name.encode(), b"", RASTER_8888 | RASTER_MIPMAP, D3DFMT_A8R8G8B8, image.width, image.height,
                         32, len(levels), 4, 1)  # depth, levels, rwRASTERTYPETEXTURE, flags: has alpha
    pixels = b"".join(struct.pack("<I", level.width * level.height * 4) + bgra(level) for level in levels)
    return chunk(RW_TEXTURENATIVE, chunk(RW_STRUCT, header + pixels) + chunk(RW_EXTENSION, b""))


def write_txd(path, textures):
    body = chunk(RW_STRUCT, struct.pack("<HH", len(textures), DEVICE_D3D9))
    body += b"".join(texture_native(name, image) for name, image in textures)
    body += chunk(RW_EXTENSION, b"")
    with open(path, "wb") as out:
        out.write(chunk(RW_TEXDICTIONARY, body))


# ---- the review images ----


def label_font(size):
    try:
        return ImageFont.load_default(size)
    except TypeError:  # Pillow before 10.1
        return ImageFont.load_default()


def sheet(family, texture, scale=2):
    """The family's glyphs, each at twice its size over its name, on a mid grey and a light strip."""
    cell = CELL * scale
    columns = 9
    rows = (len(GLYPHS) + columns - 1) // columns
    width, height = columns * (cell + 16) + 16, rows * (cell + 36) + 60
    out = Image.new("RGBA", (width, height), (70, 72, 80, 255))
    draw = ImageDraw.Draw(out)
    draw.text((16, 14), f"{FAMILY_NAMES[family]}  (texture \"{family}\", our own art: tools/pad-glyphs.py)",
              fill=(255, 255, 255), font=label_font(22))
    for index, glyph in enumerate(GLYPHS):
        x = 16 + (index % columns) * (cell + 16)
        y = 52 + (index // columns) * (cell + 36)
        source = texture.crop(((index % COLUMNS) * CELL, (index // COLUMNS) * CELL,
                               (index % COLUMNS + 1) * CELL, (index // COLUMNS + 1) * CELL))
        # the left half on the help box's black, the right on white: both have to read
        backing = Image.new("RGBA", (cell, cell), (12, 12, 14, 255))
        ImageDraw.Draw(backing).rectangle([cell // 2, 0, cell, cell], fill=(236, 236, 230, 255))
        backing.alpha_composite(source.resize((cell, cell), Image.LANCZOS))
        out.alpha_composite(backing, (x, y))
        draw.text((x, y + cell + 4), glyph.lower(), fill=(230, 230, 235), font=label_font(13))
    return out


def mock(textures, path):
    """A help box as the game draws one (black, 0.5 alpha, white text), with each family's glyph for the car's key,
    and PC's text as it is (the keyboard) at the top."""
    font = label_font(26)
    rows = [("Keyboard (PC's, unchanged)", None)] + [(FAMILY_NAMES[f], f) for f in FAMILIES]
    out = Image.new("RGBA", (1000, 80 + 74 * len(rows)), (88, 112, 136, 255))
    draw = ImageDraw.Draw(out)
    draw.text((20, 16), "Mock-up: HELP21 \"Press ~k~~VEHICLE_ENTER_EXIT~ to jump on the bike.\"", fill=(255, 255, 255),
              font=label_font(22))
    glyph = GLYPHS.index("FACE_Y")  # PC's default for VEHICLE_ENTER_EXIT on a pad: JOY4, SDL's Y (the top button)
    for i, (name, family) in enumerate(rows):
        y = 60 + i * 74
        draw.text((20, y + 20), name, fill=(255, 255, 255), font=label_font(18))
        box = Image.new("RGBA", (660, 60), (0, 0, 0, 0))
        boxdraw = ImageDraw.Draw(box)
        boxdraw.rectangle([0, 0, 659, 59], fill=(0, 0, 0, 160))
        x = 16
        boxdraw.text((x, 15), "Press ", fill=(255, 255, 255), font=font)
        x += int(boxdraw.textlength("Press ", font=font))
        if family is None:
            key = "ENTER"
            boxdraw.text((x, 15), key, fill=(255, 255, 255), font=font)
            x += int(boxdraw.textlength(key + " ", font=font))
        else:
            cell = textures[family].crop(((glyph % COLUMNS) * CELL, (glyph // COLUMNS) * CELL,
                                          (glyph % COLUMNS + 1) * CELL, (glyph // COLUMNS + 1) * CELL))
            box.alpha_composite(cell.resize((38, 38), Image.LANCZOS), (x, 12))
            x += 38 + int(boxdraw.textlength(" ", font=font))
        boxdraw.text((x, 15), "to jump on the bike.", fill=(255, 255, 255), font=font)
        out.alpha_composite(box, (320, y))
    out.convert("RGB").save(path)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--txd", help="the texture dictionary to write (assets/models/padbtns.txd)")
    parser.add_argument("--sheets", help="a folder for one labelled PNG of each family's glyphs")
    parser.add_argument("--mock", help="a PNG of a help box drawn with them")
    parser.add_argument("--diagram-mock", help="a PNG of the controller diagrams (#5680) as the Controller page draws them")
    args = parser.parse_args()
    if not (args.txd or args.sheets or args.mock or args.diagram_mock):
        parser.error("nothing to write: give --txd, --sheets or --mock")
    textures = {family: family_texture(family) for family in FAMILIES}
    diagrams = {kind: diagram(kind, textures[family]) for kind, family in DIAGRAMS.items()}
    if args.txd:
        write_txd(args.txd, [(family, textures[family]) for family in FAMILIES] +
                  [("diag_" + kind, diagrams[kind]) for kind in DIAGRAMS])
        print(f"{args.txd}: {len(FAMILIES)} textures, {os.path.getsize(args.txd)} bytes")
    if args.sheets:
        os.makedirs(args.sheets, exist_ok=True)
        for family in FAMILIES:
            path = os.path.join(args.sheets, f"{family}.png")
            sheet(family, textures[family]).convert("RGB").save(path)
            textures[family].save(os.path.join(args.sheets, f"{family}-texture.png"))
            print(path)
    if args.mock:
        mock(textures, args.mock)
        print(args.mock)
    if args.diagram_mock:
        diagram_mock(diagrams, args.diagram_mock)
        print(args.diagram_mock)
    return 0


if __name__ == "__main__":
    sys.exit(main())
