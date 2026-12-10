#!/usr/bin/env python3
"""Compare the scripted pictures of two builds, snap by snap.

usage: picture-compare.py --profile PROFILE --a BUILD --b BUILD --output DIR
                          [--a-sd NAME=HOSTFILE ...] [--b-sd NAME=HOSTFILE ...]
                          [--script FILE] [--hold SECONDS] [--timeout SECONDS]
                          [--a-run DIR] [--b-run DIR]

Runs one input script (default picture.input, next to this file) with the
repeatable switch on side A and side B at the same time, on two emulator slots,
and reports for every labelled snap:
  counters   the frames since the previous snap and the draw counters of the snap
             line (n, draws, prims, tris, verts, gx, skinned, pos, dist) and the
             visibility counts of its visibility line, equal or the keys that
             differ (key A>B)
  list       the render-list checksums listSum and listRuns of that line,
             equal, differing, or n/a where a build does not write them
  top        the top screen identical byte for byte, or the number of pixels
             that differ, how many by more than 8 and by more than 24 levels,
             and their bounding box
A snap whose top screens differ gets a picture DIR/diff-LABEL.png of 1200 x 240
pixels: side A, side B, and the pixels that differ in red over side A dimmed.
The report is also written as DIR/report.txt and DIR/report.json. The exit
status is 0 when every snap is equal in all three, 1 when one differs, 2 when a
run failed or a snap is missing.

BUILD is a build directory holding gtasa-3ds-link.elf and gtasa-3ds-link.3dsx,
or a .3dsx file with its .elf beside it. A side takes extra user-directory
files with --a-sd and --b-sd (NAME=HOSTFILE, NAME= for an empty marker), so one
build can be compared with itself under a switch: the same BUILD for both sides
and --b-sd grass-kept= . --a-run and --b-run use the output directory of an
earlier run of that side instead of running it again.

Each run is emulator-run.py with --repeatable --until-control --input-script,
--capture-on at the snap lines and --hold-until at the snap line of the last
snap of the script (the game writes it a few frozen frames after the counters
and visibility lines of that snap), so a run lasts the start-up, the script and the
first frames of the freeze of the last snap. A snap whose counters
line is not in a log is reported as missing. The
two runs queue for slots like any other run (--wait-lock), so a comparison
waits when other runs hold the slots; the report states each side's wait for a
slot and the time of the run apart from it.

Pictures compare between runs of one emulator build and settings. A repeatable
run of one build repeats its pictures (platform-inventory.md, Repeatable runs),
so a difference between two builds is the change between them.
"""

import argparse
import json
import re
import subprocess
import sys
import time
import zlib
import struct
from pathlib import Path

TOOLS = Path(__file__).resolve().parent
DEFAULT_SCRIPT = TOOLS / "picture.input"
RUNNER = TOOLS / "emulator-run.py"
SNAP_LINE = re.compile(r"\] test input: snap: (\S+) ")
FIELD = re.compile(r"(\w+)=(\S+)")
# keys of the snap line that a repeatable run repeats; times and rates are left out
# - n is the frames since the previous snap, game time of a repeatable run
COUNTER_KEYS = ("n", "draws", "prims", "tris", "verts", "gx", "skinned", "pos", "dist")
LIST_KEYS = ("listSum", "listRuns")
LEVELS = (8, 24)


class CompareError(Exception):
    pass


# PNG: the 8-bit RGB files the runner writes, other filters and RGBA read too
def read_png(path):
    data = Path(path).read_bytes()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise CompareError(f"{path}: not a PNG file")
    position = 8
    header = None
    parts = []
    while position < len(data):
        size, kind = struct.unpack(">I4s", data[position:position + 8])
        body = data[position + 8:position + 8 + size]
        position += 12 + size
        if kind == b"IHDR":
            header = struct.unpack(">IIBBBBB", body)
        elif kind == b"IDAT":
            parts.append(body)
    if header is None:
        raise CompareError(f"{path}: no header")
    width, height, depth, color, _, _, interlace = header
    if depth != 8 or color not in (2, 6) or interlace:
        raise CompareError(f"{path}: only 8-bit RGB and RGBA without interlacing are read")
    channels = 3 if color == 2 else 4
    stride = width * channels
    raw = zlib.decompress(b"".join(parts))
    rows = []
    previous = bytearray(stride)
    for y in range(height):
        base = y * (stride + 1)
        filter_type = raw[base]
        line = bytearray(raw[base + 1:base + 1 + stride])
        for x in range(stride):
            left = line[x - channels] if x >= channels else 0
            up = previous[x]
            upper_left = previous[x - channels] if x >= channels else 0
            if filter_type == 1:
                line[x] = (line[x] + left) & 255
            elif filter_type == 2:
                line[x] = (line[x] + up) & 255
            elif filter_type == 3:
                line[x] = (line[x] + (left + up) // 2) & 255
            elif filter_type == 4:
                estimate = left + up - upper_left
                distances = (abs(estimate - left), abs(estimate - up), abs(estimate - upper_left))
                predictor = (left, up, upper_left)[distances.index(min(distances))]
                line[x] = (line[x] + predictor) & 255
            elif filter_type != 0:
                raise CompareError(f"{path}: unknown filter {filter_type}")
        rows.append(bytes(line))
        previous = line
    if channels == 4:
        rows = [bytes(b for i, b in enumerate(row) if i % 4 != 3) for row in rows]
    return width, height, rows


def write_png(path, width, height, rows):
    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF)

    raw = b"".join(b"\0" + row for row in rows)
    Path(path).write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
                           + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


# Pixels that differ between two pictures of one size
def diff_pictures(a, b):
    width, height, rows_a = a
    if (width, height) != (b[0], b[1]):
        raise CompareError(f"picture sizes differ: {width}x{height} and {b[0]}x{b[1]}")
    rows_b = b[2]
    count = [0, 0, 0]
    box = None
    mask = []
    for y in range(height):
        row_a, row_b = rows_a[y], rows_b[y]
        marks = bytearray(width)
        if row_a != row_b:
            for x in range(width):
                o = x * 3
                level = max(abs(row_a[o] - row_b[o]), abs(row_a[o + 1] - row_b[o + 1]), abs(row_a[o + 2] - row_b[o + 2]))
                if level:
                    marks[x] = 1
                    count[0] += 1
                    count[1] += level > LEVELS[0]
                    count[2] += level > LEVELS[1]
                    box = (x, y, x, y) if box is None else (min(box[0], x), min(box[1], y), max(box[2], x),
                                                           max(box[3], y))
        mask.append(marks)
    return {"differ": count[0], "over8": count[1], "over24": count[2], "box": box, "mask": mask}


# A, B and the differing pixels in red over A dimmed, side by side
def side_by_side(path, a, b, diff):
    width, height = a[0], a[1]
    rows = []
    for y in range(height):
        shown = bytearray()
        for x in range(width):
            o = x * 3
            if diff["mask"][y][x]:
                shown += b"\xff\x00\x00"
            else:
                shown += bytes((a[2][y][o] // 3, a[2][y][o + 1] // 3, a[2][y][o + 2] // 3))
        rows.append(a[2][y] + b[2][y] + bytes(shown))
    write_png(path, width * 3, height, rows)


def parse_fields(line):
    return {key: value for key, value in FIELD.findall(line)}


# Snaps of a native.log in order: label, counters fields, visibility fields
# - a label seen again is LABEL#N from its second visit
def read_snaps(text):
    snaps = []
    seen = {}
    visits = {}
    for line in text.splitlines():
        if "] counters snap: label=" in line:
            fields = parse_fields(line.split("] counters snap:", 1)[1])
            visits.setdefault(fields["label"], []).append({"counters": fields, "visibility": {}})
        elif "] visibility snap: label=" in line:
            fields = parse_fields(line.split("] visibility snap:", 1)[1])
            entries = visits.get(fields["label"])
            if entries:
                entries[-1]["visibility"] = fields
        else:
            match = SNAP_LINE.search(line)
            if match:
                label = match.group(1)
                seen[label] = seen.get(label, 0) + 1
                name = label if seen[label] == 1 else f"{label}#{seen[label]}"
                snaps.append({"name": name, "label": label, "visit": seen[label]})
    for snap in snaps:
        entries = visits.get(snap["label"], [])
        entry = entries[snap["visit"] - 1] if snap["visit"] <= len(entries) else {"counters": {}, "visibility": {}}
        snap["counters"] = entry["counters"]
        snap["visibility"] = entry["visibility"]
    return snaps


def compare_fields(a, b, keys):
    return [f"{key} {a.get(key, '-')}>{b.get(key, '-')}" for key in keys if a.get(key) != b.get(key)]


def counter_differences(a, b):
    keys = [key for key in COUNTER_KEYS if key in a["counters"] or key in b["counters"]]
    found = compare_fields(a["counters"], b["counters"], keys)
    visibility = [key for key in dict.fromkeys(list(a["visibility"]) + list(b["visibility"]))
                  if key not in LIST_KEYS and key != "label"]
    return found + compare_fields(a["visibility"], b["visibility"], visibility)


def list_state(a, b):
    if not any(key in a["visibility"] or key in b["visibility"] for key in LIST_KEYS):
        return "n/a", []
    if not all(key in a["visibility"] for key in LIST_KEYS) or not all(key in b["visibility"] for key in LIST_KEYS):
        return "n/a", []
    found = compare_fields(a["visibility"], b["visibility"], LIST_KEYS)
    return ("differ" if found else "equal"), found


# The capture of each snap of one run, by order of the log lines the runner matched
def run_pictures(run_dir, count):
    directory = Path(run_dir) / "captures"
    return [directory / f"log-{index + 1:02d}" / "top.png" for index in range(count)]


def compare_runs(a_dir, b_dir, output=None):
    texts = []
    for run in (a_dir, b_dir):
        log = Path(run) / "jit" / "native.log"
        if not log.exists():
            raise CompareError(f"{log} does not exist")
        texts.append(log.read_text(encoding="utf-8", errors="replace"))
    snaps_a, snaps_b = read_snaps(texts[0]), read_snaps(texts[1])
    pictures_a = run_pictures(Path(a_dir) / "jit", len(snaps_a))
    pictures_b = run_pictures(Path(b_dir) / "jit", len(snaps_b))
    by_name_b = {snap["name"]: (snap, pictures_b[i]) for i, snap in enumerate(snaps_b)}
    results = []
    for index, snap_a in enumerate(snaps_a):
        name = snap_a["name"]
        entry = {"snap": name, "counters": None, "counter_diffs": [], "list": None, "list_diffs": [], "top": None,
                 "picture": None, "missing": None}
        if name not in by_name_b:
            entry["missing"] = "B"
            results.append(entry)
            continue
        snap_b, picture_b = by_name_b[name]
        # A snap whose counters line a log lacks is not equal to anything
        if not snap_a["counters"] or not snap_b["counters"]:
            entry["missing"] = "counters" + (" in A" if not snap_a["counters"] else "") + (
                " in B" if not snap_b["counters"] else "")
            results.append(entry)
            continue
        diffs = counter_differences(snap_a, snap_b)
        entry["counters"] = "equal" if not diffs else "differ"
        entry["counter_diffs"] = diffs
        entry["list"], entry["list_diffs"] = list_state(snap_a, snap_b)
        picture_a = pictures_a[index]
        if not picture_a.exists() or not picture_b.exists():
            entry["missing"] = "capture"
            results.append(entry)
            continue
        a, b = read_png(picture_a), read_png(picture_b)
        if a == b:
            entry["top"] = {"identical": True}
        else:
            diff = diff_pictures(a, b)
            entry["top"] = {"identical": False, "differ": diff["differ"], "over8": diff["over8"],
                            "over24": diff["over24"], "box": diff["box"]}
            if output is not None:
                path = Path(output) / f"diff-{name.replace('#', '-')}.png"
                side_by_side(path, a, b, diff)
                entry["picture"] = str(path)
        results.append(entry)
    names_a = {snap["name"] for snap in snaps_a}
    for snap in snaps_b:
        if snap["name"] not in names_a:
            results.append({"snap": snap["name"], "counters": None, "counter_diffs": [], "list": None,
                            "list_diffs": [], "top": None, "picture": None, "missing": "A"})
    return results


def top_text(entry):
    top = entry["top"]
    if entry["missing"]:
        return entry["missing"] if entry["missing"].startswith("counters") else f"missing in {entry['missing']}"
    if top["identical"]:
        return "identical"
    box = top["box"]
    return (f"{top['differ']} px differ ({top['over8']} over 8, {top['over24']} over 24), "
            f"box ({box[0]},{box[1]})-({box[2]},{box[3]})")


def snap_equal(entry):
    return (not entry["missing"] and entry["counters"] == "equal" and entry["list"] in ("equal", "n/a")
            and entry["top"]["identical"])


def format_report(results, header=()):
    lines = list(header)
    width = max([len(entry["snap"]) for entry in results] + [4])
    lines.append(f"{'snap':<{width}}  {'counters':<9} {'list':<7} top screen")
    for entry in results:
        counters = entry["counters"] or "-"
        listing = entry["list"] or "-"
        lines.append(f"{entry['snap']:<{width}}  {counters:<9} {listing:<7} {top_text(entry) if entry['top'] or entry['missing'] else '-'}")
        if entry["counter_diffs"]:
            lines.append(f"{'':<{width}}    counters: " + ", ".join(entry["counter_diffs"]))
        if entry["list_diffs"]:
            lines.append(f"{'':<{width}}    list: " + ", ".join(entry["list_diffs"]))
        if entry["picture"]:
            lines.append(f"{'':<{width}}    picture: {entry['picture']}")
    equal = sum(1 for entry in results if snap_equal(entry))
    identical = sum(1 for entry in results if entry["top"] and entry["top"]["identical"])
    lines.append(f"{len(results)} snaps: {equal} equal in all three, {identical} with identical top screens")
    return lines


def status_of(results):
    if not results or any(entry["missing"] for entry in results):
        return 2
    return 0 if all(snap_equal(entry) for entry in results) else 1


def script_last_snap(script):
    last = None
    for line in Path(script).read_text(encoding="utf-8").splitlines():
        words = line.split("#", 1)[0].split()
        if len(words) >= 3 and words[1] == "snap" and words[2] != "-":
            last = words[2]
        # task-8.31: a sweep's label snaps too
        elif len(words) >= 6 and words[1] == "sweep" and words[5] != "-":
            last = words[5]
    if last is None:
        raise CompareError(f"{script} has no labelled snap")
    return last


def build_files(build):
    path = Path(build)
    if path.suffix == ".3dsx":
        return path.with_suffix(".elf"), path
    return path / "gtasa-3ds-link.elf", path / "gtasa-3ds-link.3dsx"


def runner_command(options, side, build, sd_files, output, last_snap):
    elf, image = build_files(build)
    # command = [sys.executable, str(options.runner), "--repeatable", "--until-control", "--hold", str(options.hold),
    #            "--timeout", str(options.timeout), "--wait-lock", str(options.wait_lock), "--output", str(output),
    #            "--input-script", str(options.script), "--capture-on", r"test input: snap: \S+ ", "--hold-until",
    #            "visibility snap: label=" + re.escape(last_snap) + " ", "--elf", str(elf)]
    # task-8.31: the snap line now follows the counters
    command = [sys.executable, str(options.runner), "--repeatable", "--until-control", "--hold", str(options.hold),
               "--timeout", str(options.timeout), "--wait-lock", str(options.wait_lock), "--output", str(output),
               "--input-script", str(options.script), "--capture-on", r"test input: snap: \S+ ", "--hold-until",
               "test input: snap: " + re.escape(last_snap) + " ", "--elf", str(elf)]
    if options.profile:
        command += ["--profile", str(options.profile)]
    for item in sd_files:
        command += ["--sd-file", item]
    return command + [str(image)]


# Both runs at once; each side's wait for a slot and its run time
def run_sides(commands, outputs, poll=2.0):
    started = time.monotonic()
    runs = []
    for side, command in commands.items():
        log = open(outputs[side].parent / f"run-{side}.log", "w", encoding="utf-8")
        runs.append({"side": side, "log": log, "slot_at": None, "end": None,
                     "process": subprocess.Popen(command, stdout=log, stderr=subprocess.STDOUT, text=True)})
    while any(run["end"] is None for run in runs):
        for run in runs:
            if run["end"] is None:
                if run["slot_at"] is None and re.search(r"^slot \d+:", Path(run["log"].name).read_text(
                        encoding="utf-8", errors="replace"), re.M):
                    run["slot_at"] = time.monotonic() - started
                if run["process"].poll() is not None:
                    run["end"] = time.monotonic() - started
        time.sleep(poll)
    for run in runs:
        run["log"].close()
    return {run["side"]: {"status": run["process"].returncode, "slot_at": run["slot_at"], "end": run["end"],
                          "log": run["log"].name} for run in runs}


def minutes(seconds):
    return f"{int(seconds // 60)}m{int(seconds % 60):02d}s"


def parse_args(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--profile", type=Path, help="emulator profile, as for emulator-run.py")
    parser.add_argument("--a", type=Path, help="build directory or .3dsx of side A")
    parser.add_argument("--b", type=Path, help="build directory or .3dsx of side B")
    parser.add_argument("--a-sd", action="append", default=[], metavar="NAME=HOSTFILE",
                        help="extra user-directory file for side A")
    parser.add_argument("--b-sd", action="append", default=[], metavar="NAME=HOSTFILE",
                        help="extra user-directory file for side B")
    parser.add_argument("--a-run", type=Path, help="output directory of an earlier run of side A")
    parser.add_argument("--b-run", type=Path, help="output directory of an earlier run of side B")
    parser.add_argument("--script", type=Path, default=DEFAULT_SCRIPT)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--hold", type=float, default=900, help="longest wait after player control, seconds")
    parser.add_argument("--timeout", type=float, default=300, help="longest wait for player control, seconds")
    parser.add_argument("--wait-lock", type=float, default=1800, help="longest wait for a slot, seconds")
    parser.add_argument("--runner", type=Path, default=RUNNER)
    options = parser.parse_args(argv)
    for side in ("a", "b"):
        if getattr(options, f"{side}_run") is None and getattr(options, side) is None:
            parser.error(f"give --{side} or --{side}-run")
    return options


def main(argv=None):
    options = parse_args(argv)
    options.output.mkdir(parents=True, exist_ok=True)
    runs = {"A": options.a_run, "B": options.b_run}
    commands = {}
    outputs = {}
    try:
        last_snap = script_last_snap(options.script)
        for side, build, sd in (("A", options.a, options.a_sd), ("B", options.b, options.b_sd)):
            if runs[side] is None:
                outputs[side] = options.output / side.lower()
                commands[side] = runner_command(options, side, build, sd, outputs[side], last_snap)
            else:
                outputs[side] = runs[side]
        header = [f"script {options.script}, last snap {last_snap}"]
        times = {}
        if commands:
            begun = time.monotonic()
            times = run_sides(commands, outputs)
            elapsed = time.monotonic() - begun
            failed = [side for side, record in times.items() if record["status"] != 0]
            for side, record in times.items():
                wait = record["slot_at"] if record["slot_at"] is not None else record["end"]
                header.append(f"side {side}: slot after {minutes(wait)}, run {minutes(record['end'] - wait)}, "
                              f"exit {record['status']}, log {record['log']}")
            header.append(f"both runs: {minutes(elapsed)}")
            if failed:
                print("\n".join(header))
                print("run failed: " + ", ".join(failed), file=sys.stderr)
                return 2
        results = compare_runs(outputs["A"], outputs["B"], options.output)
    except CompareError as error:
        print(f"picture-compare: {error}", file=sys.stderr)
        return 2
    report = format_report(results, header)
    print("\n".join(report))
    (options.output / "report.txt").write_text("\n".join(report) + "\n", encoding="utf-8")
    (options.output / "report.json").write_text(json.dumps({"header": header, "snaps": results}, indent=2) + "\n",
                                                encoding="utf-8")
    return status_of(results)


if __name__ == "__main__":
    sys.exit(main())
