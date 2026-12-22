#!/usr/bin/env python3
"""Check that flames are visible in the labelled pictures of a scripted run.

usage: flame-check.py [--snap LABEL ...] [--none LABEL ...] [--show LABEL ...]
                      [--min PERCENT] RUN | PICTURE [PICTURE ...]

RUN is the output directory of an emulator-run.py run with --capture-on at the
snap lines. Its log gives the snap labels in the order of captures/log-NN, and
the top.png of each is measured. PICTURE is a PNG of the top screen.

A flame pixel is bright, saturated orange to yellow: red at least 110, green
between 0.25 and 0.92 of red, blue at most 0.30 of red. The share of such
pixels is measured over the picture without the HUD corner at the upper right.

--snap names a snap that must show flames (default: every snap or picture),
--none a snap that must not, which guards the measure itself. --show names a
snap whose share is printed without a rule, for a view where the game itself
draws next to no flame. --min is the least share of flame pixels in percent
(default 4.0). In steady pictures of the firetest corridor fixture, starved
fires stay below 0.7 and sustained ones reach 8.8 or more, by night, by day and
indoors. Take pictures at least 5 seconds after ignition, since the first burst
shows even when later flames are lost.

The exit status is 0 when every named picture meets its rule, 1 when one does
not, 2 when a picture or a snap is missing.
"""

import argparse
import importlib.util
import re
import sys
from pathlib import Path

TOOLS = Path(__file__).resolve().parent
SPEC = importlib.util.spec_from_file_location("picture_compare", TOOLS / "picture-compare.py")
picture_compare = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(picture_compare)

SNAP_LINE = re.compile(r"\] test input: snap: (\S+) ")
DEFAULT_MIN = 4.0
# HUD corner of the top screen, as parts of its width and height
HUD_LEFT, HUD_BOTTOM = 0.78, 0.26


class FlameError(Exception):
    pass


def is_flame(red, green, blue):
    return red >= 110 and red * 0.25 <= green <= red * 0.92 and blue <= red * 0.30


# Percent of flame pixels outside the HUD corner
def flame_share(picture):
    width, height, rows = picture
    hud_left, hud_bottom = int(width * HUD_LEFT), int(height * HUD_BOTTOM)
    flames = pixels = 0
    for y, row in enumerate(rows):
        end = hud_left if y < hud_bottom else width
        pixels += end
        flames += sum(is_flame(*row[x * 3:x * 3 + 3]) for x in range(end))
    return 100.0 * flames / pixels if pixels else 0.0


# Snap label to top screen picture of one run
def run_pictures(run):
    logs = sorted(Path(run).rglob("native.log"))
    if len(logs) != 1:
        raise FlameError(f"{run}: expected one native.log, found {len(logs)}")
    labels = SNAP_LINE.findall(logs[0].read_text(errors="replace"))
    captures = logs[0].parent / "captures"
    pictures = {}
    for number, label in enumerate(labels, 1):
        path = captures / f"log-{number:02d}" / "top.png"
        if label in pictures:
            raise FlameError(f"{run}: snap {label} appears twice")
        pictures[label] = path
    return pictures


def collect(sources):
    if len(sources) == 1 and Path(sources[0]).is_dir():
        return run_pictures(sources[0])
    return {str(source): Path(source) for source in sources}


def check(pictures, required, forbidden, shown, least):
    failures = 0
    for label in required + forbidden + shown:
        if label not in pictures:
            raise FlameError(f"no snap {label}")
        path = pictures[label]
        if not path.is_file():
            raise FlameError(f"{label}: no picture {path}")
        share = flame_share(picture_compare.read_png(path))
        if label in shown:
            print(f"show {label}: {share:.2f}% flame pixels, not checked")
            continue
        good = share < least if label in forbidden else share >= least
        rule = "below" if label in forbidden else "at least"
        print(f"{'ok  ' if good else 'FAIL'} {label}: {share:.2f}% flame pixels, {rule} {least:.2f}% expected")
        failures += not good
    return failures


def main(arguments=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("sources", nargs="+")
    parser.add_argument("--snap", action="append", default=[])
    parser.add_argument("--none", action="append", default=[])
    parser.add_argument("--show", action="append", default=[])
    parser.add_argument("--min", type=float, default=DEFAULT_MIN)
    options = parser.parse_args(arguments)
    try:
        pictures = collect(options.sources)
        unruled = options.none + options.show
        required = options.snap or [label for label in pictures if label not in unruled]
        if not required and not unruled:
            raise FlameError("no snaps to check")
        failures = check(pictures, required, options.none, options.show, options.min)
    except (FlameError, picture_compare.CompareError, OSError) as error:
        print(f"flame-check: {error}", file=sys.stderr)
        return 2
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
