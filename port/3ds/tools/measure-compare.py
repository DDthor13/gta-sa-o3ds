#!/usr/bin/env python3
"""Tabulate the measurement lines of one run, or compare two runs.

usage: measure-compare.py [options] A [B]

A and B are measure.log or native.log files of the game. One file gives a
table per snap label and a table of the periodic windows. Two files give the
figures of both, the ratio B/A per label and column, a summary per column and
a list of everything that did not match. A common use is A from the emulator
and B from the console for one script and one build.

Lines read (the column group names the line):
  counters snap / counters         -> counters.KEY   (snap per label / periodic window)
  counters render snap / render    -> render.KEY
  counters update [snap]           -> update.KEY
  counters update counts [snap]    -> counts.KEY
  counters vis [snap]              -> vis.KEY
  visibility snap / visibility     -> visibility.KEY
  visibility rest [snap]           -> rest.KEY
  vehicle bands [snap]             -> bands.KEY
  any other "TAG snap" line        -> TAG.KEY (spaces as _), per label
  counters pools, draw cost        -> pools.KEY, draw.KEY
  test input: snap                 -> clock, weather, far of the snap
  build, memory grant, draw distance, measure
                                   -> the header (below)
Every KEY=VALUE pair is read, so a column that one build does not write is
listed, not an error. A value of several parts (frame=AVG/MAX, draws=A/B,
flush=NxM, pos=X,Y,Z) gives KEY for its first part and KEY[2], KEY[3] for the
rest; a unit suffix (us, ns, KiB) is dropped. Names are those of the log; a
figure such as tris keeps the meaning the log gives it (strip primitives).

A measure.log starts with a header: the build line (id and form, 3dsx or cia),
the memory grant line (mode and bytes), the draw distance and a measure line
that names the line families the build writes (counters, update, render,
visparts as KEY=0|1). A native.log holds the same lines further on. The notes
say when two files differ in build, form, grant, draw distance or families, and
name a column that one file cannot contain because its build writes no such line.

A snap label can repeat; the n-th visit of a label in A is matched to the n-th
visit in B and shown as LABEL#N from the second visit on. Unmatched labels,
columns present in one file only, differing builds and differing scenes
(weather, draw distance, clock) are listed under Notes.

The ratio is B/A and exists where both figures are above zero. The summary
gives per column the number of ratios, their geometric mean, minimum, maximum
and geometric standard deviation, and the three labels furthest from the mean.
A snap line of a script that holds a clock or weather ends in want=HH:MM/W
(- for one it does not hold); a snap that differs from it is listed in the notes.
Time bases differ: the emulator's clock is emulated and the console's is real.
The tool compares the logged figures and claims nothing beyond them.

--csv prints one table as CSV instead of text (notes go to stderr); --table
chooses it. --columns takes comma separated patterns (* and ? match) over the
names above; --all takes every column.
"""

import argparse
import csv
import math
import re
import sys
from pathlib import Path

# Lines read: kind, column group, role
# - start: opens a snap or a window
# - snap: joins the snap of its label
# - attach: joins the last opened record
KINDS = (
    ("counters render snap", "render", "snap"),
    ("counters update counts snap", "counts", "snap"),
    ("counters update snap", "update", "snap"),
    ("counters vis snap", "vis", "snap"),
    ("counters vis", "vis", "attach"),
    ("counters update counts", "counts", "attach"),
    ("counters render", "render", "attach"),
    ("counters update", "update", "attach"),
    ("counters pools", "pools", "attach"),
    ("counters snap", "counters", "start-snap"),
    ("counters", "counters", "start-window"),
    ("draw cost", "draw", "attach"),
    ("visibility rest snap", "rest", "snap"),
    ("visibility rest", "rest", "attach"),
    ("visibility snap", "visibility", "snap"),
    ("visibility", "visibility", "attach"),
    ("vehicle bands snap", "bands", "snap"),
    ("vehicle bands", "bands", "attach"),
)
# Any other "<tag> snap: label=..." line is read as a snap group named by its tag
UNKNOWN_SNAP = re.compile(r"^([a-z][a-z ]*) snap: (.*)$")
# Column group to the family a build writes it under
GROUP_FAMILY = {"counters": "counters", "draw": "counters", "pools": "counters", "visibility": "visibility",
                "rest": "visrest", "bands": "bands", "update": "update", "counts": "update", "vis": "update",
                "render": "render"}
GRANT_KEYS = ("mode", "granted", "heap", "linear", "texturePool", "streaming")
CONTEXT_KIND = "test input: snap"
CONTEXT_COLUMNS = ("clock", "weather", "far")
DEFAULT_COLUMNS = ("counters.n", "counters.frame", "counters.update", "counters.render", "counters.vsync",
                   "counters.gpuWait", "counters.skin", "counters.draws", "counters.tris", "update.*", "render.*")
STAMP = re.compile(r"^\[\d+\] ")
NUMBER = re.compile(r"^(-?\d+(?:\.\d+)?)([A-Za-z]*)$")
PAIR = re.compile(r"(\S+?)=(\S+)")
CLOCK_TOLERANCE_MINUTES = 30
FURTHEST = 3


class Record:
    def __init__(self, label, occurrence):
        self.label = label
        self.occurrence = occurrence
        self.values = {}
        self.context = {}

    def name(self):
        return self.label if self.occurrence == 0 else f"{self.label}#{self.occurrence + 1}"


class Run:
    def __init__(self, path):
        self.path = str(path)
        self.build = None
        self.grant = None
        self.draw = None
        self.families = None
        self.snaps = {}
        self.windows = []
        self.snap_columns = []
        self.window_columns = []
        self.unattached = 0

    def snap(self, label, occurrence):
        key = (label, occurrence)
        if key not in self.snaps:
            self.snaps[key] = Record(label, occurrence)
        return self.snaps[key]


def parse_value(text):
    # Numbers of a value, else None
    match = NUMBER.match(text)
    if match:
        return [float(match.group(1))]
    values = []
    for part in re.split(r"(?<=\d)x(?=\d)|[/,]", text):
        match = NUMBER.match(part)
        if not match:
            return None
        values.append(float(match.group(1)))
    return values


def fill(record, group, text, columns, skip=("label",)):
    for key, value in PAIR.findall(text):
        if key in skip:
            continue
        numbers = parse_value(value)
        if numbers is None:
            continue
        for index, number in enumerate(numbers):
            name = f"{group}.{key}" if index == 0 else f"{group}.{key}[{index + 1}]"
            record.values[name] = number
            if name not in columns:
                columns.append(name)


def split_kind(body):
    for kind, group, role in KINDS:
        if body.startswith(kind + ": "):
            return kind, group, role, body[len(kind) + 2:]
    unknown = UNKNOWN_SNAP.match(body)
    if unknown:
        return unknown.group(1) + " snap", unknown.group(1).replace(" ", "_"), "snap", unknown.group(2)
    return None


def parse_run(path):
    run = Run(path)
    text = Path(path).read_text(encoding="utf-8", errors="replace")
    visits = {}
    current = None
    for line in text.splitlines():
        body = STAMP.sub("", line, count=1)
        if body.startswith("build: "):
            if run.build is None:
                run.build = body[len("build: "):].strip()
            continue
        if body.startswith("memory grant: "):
            if run.grant is None:
                run.grant = dict(PAIR.findall(body))
            continue
        if body.startswith("draw distance: "):
            if run.draw is None:
                run.draw = body[len("draw distance: "):].strip()
            continue
        if body.startswith("measure: "):
            if run.families is None:
                run.families = dict(PAIR.findall(body))
            continue
        if body.startswith(CONTEXT_KIND + ": "):
            fields = body[len(CONTEXT_KIND) + 2:].split()
            if not fields:
                continue
            count = visits.get((CONTEXT_KIND, fields[0]), 0)
            visits[(CONTEXT_KIND, fields[0])] = count + 1
            record = run.snap(fields[0], count)
            record.context = dict(PAIR.findall(" ".join(fields[1:])))
            continue
        parsed = split_kind(body)
        if parsed is None:
            continue
        kind, group, role, rest = parsed
        if role == "start-window":
            record = Record(str(len(run.windows) + 1), 0)
            run.windows.append(record)
            current = (record, run.window_columns)
            fill(record, group, rest, run.window_columns)
            continue
        if role in ("start-snap", "snap"):
            labels = [value for key, value in PAIR.findall(rest) if key == "label"]
            if not labels:
                run.unattached += 1
                continue
            count = visits.get((kind, labels[0]), 0)
            visits[(kind, labels[0])] = count + 1
            record = run.snap(labels[0], count)
            fill(record, group, rest, run.snap_columns)
            if role == "start-snap":
                current = (record, run.snap_columns)
            continue
        if current is None:
            run.unattached += 1
            continue
        fill(current[0], group, rest, current[1])
    return run


def number_text(value):
    if value is None:
        return "-"
    if value == int(value):
        return str(int(value))
    return ("%.3f" % value).rstrip("0").rstrip(".")


def ratio_text(value):
    # Three decimals, or an exponent below 0.01
    if value is None:
        return "-"
    return "%.3f" % value if value >= 0.01 else "%.2e" % value


def ratio(a, b):
    if a is None or b is None or a <= 0 or b <= 0:
        return None
    return b / a


def ordered_union(first, second):
    return list(first) + [name for name in second if name not in first]


def pattern_matches(pattern, name):
    # Only * and ? are wild
    # - the [2] of a part is literal
    return re.fullmatch("".join(".*" if c == "*" else "." if c == "?" else re.escape(c) for c in pattern), name) is not None


def select_columns(available, patterns):
    chosen = []
    unmatched = []
    for pattern in patterns:
        every = [name for name in available if pattern_matches(pattern, name)]
        if not every:
            unmatched.append(pattern)
        chosen.extend(name for name in every if name not in chosen)
    return chosen, unmatched


def clock_minutes(text):
    match = re.match(r"^(\d+):(\d+)$", text or "")
    return int(match.group(1)) * 60 + int(match.group(2)) if match else None


def build_commit(build):
    return build.split()[0] if build else None


def build_form(build):
    parts = build.split() if build else []
    return parts[1] if len(parts) > 1 else None


def grant_text(grant):
    return " ".join(f"{key}={grant[key]}" for key in GRANT_KEYS if key in grant)


def header_text(run):
    # One line about what the file says of its run
    parts = [f"build {run.build}" if run.build else "no build line"]
    if run.grant:
        parts.append("grant " + grant_text(run.grant))
    if run.draw:
        parts.append(f"draw distance {run.draw}")
    parts.append("families " + " ".join(f"{key}={value}" for key, value in run.families.items())
                 if run.families else "no measure line")
    return "; ".join(parts)


def header_notes(first, second):
    notes = []
    forms = (build_form(first.build), build_form(second.build))
    if None not in forms and forms[0] != forms[1]:
        notes.append(f"forms differ: A runs as {forms[0]}, B as {forms[1]}")
    if first.grant and second.grant:
        if {key: first.grant.get(key) for key in GRANT_KEYS} != {key: second.grant.get(key) for key in GRANT_KEYS}:
            notes.append(f"memory grant differs: A {grant_text(first.grant)}; B {grant_text(second.grant)}")
    elif first.grant or second.grant:
        notes.append("memory grant is named in one file only")
    if first.draw and second.draw and first.draw != second.draw:
        notes.append(f"draw distance differs: A {first.draw}, B {second.draw}")
    if first.families and second.families:
        different = [f"{key} A={first.families.get(key, '?')} B={second.families.get(key, '?')}"
                     for key in ordered_union(first.families, second.families)
                     if first.families.get(key) != second.families.get(key)]
        if different:
            notes.append("line families differ: " + ", ".join(different))
    return notes


def stated_notes(tag, run, width):
    # Snaps taken off the clock or weather the script holds (want=HH:MM/W)
    off = []
    for record in run.snaps.values():
        match = re.match(r"^(\d+:\d+|-)/(\d+|-)$", record.context.get("want", ""))
        if not match:
            continue
        wrong = []
        if match.group(1) != "-" and record.context.get("clock") != match.group(1):
            wrong.append("clock")
        if match.group(2) != "-" and record.context.get("weather", "").split("/") != [match.group(2)] * 2:
            wrong.append("weather")
        if wrong:
            off.append(f"{record.name()}({'/'.join(wrong)})")
    if not off:
        return []
    return wrap_list(f"{tag}: {len(off)} snaps off the clock or weather the script holds:", off, width)


def absence_reasons(tag, columns, other_tag, other):
    # Why the other file lacks the groups of these columns
    notes = []
    groups = []
    for name in columns:
        group = name.split(".", 1)[0]
        if group not in groups:
            groups.append(group)
    for group in groups:
        family = GROUP_FAMILY.get(group)
        if not family:
            continue
        if other.families is None:
            notes.append(f"  {group}.*: {other_tag} has no measure line, so it cannot say whether its build writes {family} lines")
        elif other.families.get(family) == "0":
            notes.append(f"  {group}.*: {other_tag} cannot contain them, its build writes no {family} lines ({family}=0)")
        elif family not in other.families:
            notes.append(f"  {group}.*: {other_tag}'s measure line does not name {family} lines")
        else:
            notes.append(f"  {group}.*: {other_tag} lists {family}={other.families.get(family, '?')} yet has none")
    return notes


def summarize(rows, columns):
    # rows: (name, {column: ratio})
    result = []
    for column in columns:
        points = [(row[1][column], row[0]) for row in rows if row[1].get(column) is not None]
        if not points:
            result.append({"column": column, "n": 0})
            continue
        logs = [math.log(value) for value, _ in points]
        mean = sum(logs) / len(logs)
        spread = math.sqrt(sum((value - mean) ** 2 for value in logs) / len(logs))
        far = sorted(points, key=lambda point: abs(math.log(point[0]) - mean), reverse=True)[:FURTHEST]
        result.append({"column": column, "n": len(points), "geomean": math.exp(mean),
                       "min": min(value for value, _ in points), "max": max(value for value, _ in points),
                       "gsd": math.exp(spread), "furthest": [(name, value) for value, name in far]})
    return result


def window_means(run, columns):
    # Means over windows, weighted by frames
    means = {}
    for column in columns:
        total = weight = 0.0
        for window in run.windows:
            if column in window.values:
                frames = window.values.get("counters.n", 1.0) or 1.0
                total += window.values[column] * frames
                weight += frames
        means[column] = total / weight if weight else None
    return means


def print_blocks(out, rows, columns, blocks, width, header):
    # blocks: (title, cell function)
    # - columns are chunked to fit the width
    if not rows or not columns:
        return
    label_width = max([len(header)] + [len(row) for row in rows])
    widths = {column: max([len(column)] + [len(function(row, column)) for _, function in blocks for row in rows])
              for column in columns}
    start = 0
    while start < len(columns):
        end = start
        used = label_width
        while end < len(columns) and (end == start or used + 1 + widths[columns[end]] <= width):
            used += 1 + widths[columns[end]]
            end += 1
        chunk = columns[start:end]
        for title, function in blocks:
            if title:
                out.write(title + "\n")
            out.write(header.ljust(label_width) + "".join(" " + column.rjust(widths[column]) for column in chunk) + "\n")
            for row in rows:
                out.write(row.ljust(label_width) + "".join(" " + function(row, column).rjust(widths[column])
                                                           for column in chunk) + "\n")
            out.write("\n")
        start = end


def describe(tag, run):
    return (f"{tag}: {run.path} ({len(run.snaps)} snaps, {len(run.windows)} windows)\n"
            f"   {header_text(run)}")


def wrap_list(prefix, names, width):
    lines = []
    line = prefix
    for index, name in enumerate(names):
        piece = name + ("," if index < len(names) - 1 else "")
        if len(line) + 1 + len(piece) > width and line.strip():
            lines.append(line)
            line = "    "
        line += (" " if not line.endswith(" ") else "") + piece
    lines.append(line)
    return lines


def compare_notes(first, second, patterns_missing, width):
    notes = []
    commits = (build_commit(first.build), build_commit(second.build))
    if None in commits:
        missing = [run.path for run, commit in zip((first, second), commits) if commit is None]
        notes.append("no build line in " + ", ".join(missing) + ": the builds cannot be compared")
    elif commits[0] != commits[1]:
        notes.append(f"builds differ: A is {first.build}, B is {second.build}; ratios mix build and platform")
    elif commits[0].endswith("+"):
        notes.append(f"both builds are {commits[0]}, with uncommitted changes: the code may differ")
    only_first = [record.name() for key, record in first.snaps.items() if key not in second.snaps]
    only_second = [record.name() for key, record in second.snaps.items() if key not in first.snaps]
    if only_first:
        notes += wrap_list(f"snaps only in A ({len(only_first)}):", only_first, width)
    if only_second:
        notes += wrap_list(f"snaps only in B ({len(only_second)}):", only_second, width)
    notes += header_notes(first, second)
    notes += stated_notes("A", first, width) + stated_notes("B", second, width)
    sides = (("A", first, "B", second), ("B", second, "A", first))
    for tag, run, other_tag, other in sides:
        extra = [name for name in run.snap_columns if name not in other.snap_columns]
        if extra:
            notes += wrap_list(f"snap columns only in {tag} ({len(extra)}):", extra, width)
            notes += absence_reasons(tag, extra, other_tag, other)
    for tag, run, other_tag, other in sides:
        extra = [name for name in run.window_columns if name not in other.window_columns]
        if extra:
            notes += wrap_list(f"window columns only in {tag} ({len(extra)}):", extra, width)
            notes += absence_reasons(tag, extra, other_tag, other)
    different = []
    for key, record in first.snaps.items():
        other = second.snaps.get(key)
        if other is None:
            continue
        a, b = record.context, other.context
        scene = [name for name in ("weather", "far") if name in a and name in b and a[name] != b[name]]
        times = (clock_minutes(a.get("clock")), clock_minutes(b.get("clock")))
        if None not in times:
            gap = abs(times[0] - times[1])
            if min(gap, 1440 - gap) > CLOCK_TOLERANCE_MINUTES:
                scene.append("clock")
        if scene:
            different.append(f"{record.name()}({'/'.join(scene)})")
    if different:
        notes += wrap_list(f"scene differs at {len(different)} snaps:", different, width)
    for pattern in patterns_missing:
        notes.append(f"no column matches {pattern}")
    return notes


def csv_rows(writer, header, rows):
    writer.writerow(header)
    for row in rows:
        writer.writerow(row)


def one_file_snaps(run, columns):
    keys = list(run.snaps)
    rows = [run.snaps[key] for key in keys]
    return rows, list(CONTEXT_COLUMNS) + columns


def cell_of(record, column):
    if column in CONTEXT_COLUMNS:
        return record.context.get(column, "-")
    return number_text(record.values.get(column))


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("first", metavar="A", type=Path)
    parser.add_argument("second", metavar="B", type=Path, nargs="?")
    parser.add_argument("--csv", action="store_true", help="print one table as CSV")
    parser.add_argument("--table", choices=("snaps", "windows", "summary"),
                        help="table to print (CSV: snaps, or windows without snaps, by default; summary needs two files)")
    parser.add_argument("--columns", help="comma separated column patterns (default: frame, update, render, waits, skin, "
                        "draws, tris and every update and render stage)")
    parser.add_argument("--all", action="store_true", help="every column")
    parser.add_argument("--width", type=int, default=140, help="text width in characters (default 140)")
    parser.add_argument("--ratios-only", action="store_true", help="two files: omit the figures of A and B in text")
    options = parser.parse_args(argv)

    try:
        runs = [parse_run(path) for path in (options.first, options.second) if path is not None]
    except OSError as error:
        print(f"measure-compare: {error}", file=sys.stderr)
        return 1
    for run in runs:
        if not run.snaps and not run.windows:
            print(f"measure-compare: no counters lines in {run.path}", file=sys.stderr)
            return 1
    two = len(runs) == 2
    if options.table == "summary" and not two:
        print("measure-compare: --table summary needs two files", file=sys.stderr)
        return 2

    explicit = bool(options.columns) and not options.all
    patterns = ["*"] if options.all else [p.strip() for p in options.columns.split(",") if p.strip()] if options.columns \
        else list(DEFAULT_COLUMNS)
    snap_available = ordered_union(runs[0].snap_columns, runs[1].snap_columns if two else [])
    window_available = ordered_union(runs[0].window_columns, runs[1].window_columns if two else [])
    snap_columns, missing_snap = select_columns(snap_available, patterns)
    window_columns, missing_window = select_columns(window_available, patterns)
    missing = [p for p in patterns if p in missing_snap and p in missing_window] if explicit else []

    out = sys.stdout
    notes = []
    first = runs[0]
    second = runs[1] if two else None
    if two:
        keys = ordered_union(list(first.snaps), list(second.snaps))
        pairs = [(key, first.snaps.get(key), second.snaps.get(key)) for key in keys]
        matched = [(first_record, second_record) for _, first_record, second_record in pairs
                   if first_record is not None and second_record is not None]
        rows = [(a.name(), {column: ratio(a.values.get(column), b.values.get(column)) for column in snap_columns})
                for a, b in matched]
        summary = summarize(rows, snap_columns)
        notes = compare_notes(first, second, missing, options.width)
    else:
        notes = stated_notes("file", first, options.width)
        if explicit and missing:
            notes += [f"no column matches {pattern}" for pattern in missing]

    table = options.table
    if options.csv:
        if table is None:
            table = "snaps" if first.snaps or (two and second.snaps) else "windows"
        writer = csv.writer(out, lineterminator="\n")
        if table == "snaps" and not two:
            records, columns = one_file_snaps(first, snap_columns)
            csv_rows(writer, ["label", "occurrence"] + columns,
                     [[record.label, record.occurrence + 1] + [cell_of(record, column) for column in columns]
                      for record in records])
        elif table == "snaps":
            lines = []
            for a, b in matched:
                for column in snap_columns:
                    value_a, value_b = a.values.get(column), b.values.get(column)
                    if value_a is None and value_b is None:
                        continue
                    lines.append([a.label, a.occurrence + 1, column, number_text(value_a), number_text(value_b),
                                  ratio_text(ratio(value_a, value_b))])
            csv_rows(writer, ["label", "occurrence", "column", "a", "b", "ratio"], lines)
        elif table == "summary":
            lines = []
            for entry in summary:
                if entry["n"] == 0:
                    lines.append([entry["column"], 0, "", "", "", "", "", "", ""])
                    continue
                names = [f"{name} x{ratio_text(value)}" for name, value in entry["furthest"]]
                names += [""] * (FURTHEST - len(names))
                lines.append([entry["column"], entry["n"], ratio_text(entry["geomean"]), ratio_text(entry["min"]),
                              ratio_text(entry["max"]), ratio_text(entry["gsd"])] + names)
            csv_rows(writer, ["column", "n", "geomean", "min", "max", "gsd", "furthest1", "furthest2", "furthest3"], lines)
        elif not two:
            csv_rows(writer, ["window"] + window_columns,
                     [[window.label] + [number_text(window.values.get(column)) for column in window_columns]
                      for window in first.windows])
        else:
            means = (window_means(first, window_columns), window_means(second, window_columns))
            lines = [[column, number_text(means[0][column]), number_text(means[1][column]),
                      ratio_text(ratio(means[0][column], means[1][column])),
                      sum(1 for w in first.windows if column in w.values),
                      sum(1 for w in second.windows if column in w.values)] for column in window_columns]
            csv_rows(writer, ["column", "a_mean", "b_mean", "ratio", "a_windows", "b_windows"], lines)
        for note in notes:
            print("note: " + note, file=sys.stderr)
        return 0

    # text
    out.write(describe("A" if two else "file", first) + "\n")
    if two:
        out.write(describe("B", second) + "\n")
        out.write("ratio = B / A. The figures are those the logs carry; the emulator's clock is emulated and the\n"
                  "console's is real, so the ratio claims nothing beyond them.\n")
    out.write("\n")
    show = (table,) if table else ("snaps", "windows", "summary")
    if "snaps" in show and (first.snaps or (two and second.snaps)):
        if not two:
            records, columns = one_file_snaps(first, snap_columns)
            by_name = {record.name(): record for record in records}
            out.write("== Snaps ==\n")
            print_blocks(out, list(by_name), columns, [("", lambda row, column: cell_of(by_name[row], column))],
                         options.width, "label")
        else:
            out.write("== Snaps: matched labels ==\n")
            by_name = {a.name(): (a, b) for a, b in matched}
            blocks = []
            if not options.ratios_only:
                blocks.append(("A", lambda row, column: number_text(by_name[row][0].values.get(column))))
                blocks.append(("B", lambda row, column: number_text(by_name[row][1].values.get(column))))
            blocks.append(("ratio B/A", lambda row, column: ratio_text(ratio(by_name[row][0].values.get(column),
                                                                             by_name[row][1].values.get(column)))))
            print_blocks(out, list(by_name), snap_columns, blocks, options.width, "label")
    if "summary" in show and two and matched:
        out.write("== Summary of the ratio B/A per column ==\n")
        header = ["column", "n", "geomean", "min", "max", "gsd", "furthest from the mean"]
        body = []
        for entry in summary:
            if entry["n"] == 0:
                body.append([entry["column"], "0", "-", "-", "-", "-", "-"])
                continue
            body.append([entry["column"], str(entry["n"]), ratio_text(entry["geomean"]), ratio_text(entry["min"]),
                         ratio_text(entry["max"]), ratio_text(entry["gsd"]),
                         " ".join(f"{name}(x{ratio_text(value)})" for name, value in entry["furthest"])])
        widths = [max(len(header[i]), max([len(row[i]) for row in body] or [0])) for i in range(6)]
        out.write(" ".join(header[i].ljust(widths[i]) if i == 0 else header[i].rjust(widths[i]) for i in range(6))
                  + " " + header[6] + "\n")
        for row in body:
            out.write(" ".join(row[i].ljust(widths[i]) if i == 0 else row[i].rjust(widths[i]) for i in range(6))
                      + " " + row[6] + "\n")
        means = [entry["geomean"] for entry in summary if entry["n"]]
        if means:
            ordered = sorted(means)
            out.write(f"\n{len(means)} columns with ratios: geometric mean per column from {ordered[0]:.3f} to "
                      f"{ordered[-1]:.3f}, median {ordered[len(ordered) // 2]:.3f}.\n")
        out.write("\n")
    if "windows" in show and (first.windows or (two and second.windows)):
        out.write("== Periodic windows ==\n")
        if not two:
            by_name = {window.label: window for window in first.windows}
            print_blocks(out, list(by_name), window_columns,
                         [("", lambda row, column: number_text(by_name[row].values.get(column)))], options.width, "window")
        else:
            means = (window_means(first, window_columns), window_means(second, window_columns))
            out.write("Means over the windows of each file, weighted by the frames of a window.\n")
            body = [[column, number_text(means[0][column]), number_text(means[1][column]),
                     ratio_text(ratio(means[0][column], means[1][column])),
                     str(sum(1 for w in first.windows if column in w.values)),
                     str(sum(1 for w in second.windows if column in w.values))] for column in window_columns]
            header = ["column", "A", "B", "B/A", "A windows", "B windows"]
            widths = [max(len(header[i]), max([len(row[i]) for row in body] or [0])) for i in range(6)]
            out.write(" ".join(header[i].ljust(widths[i]) if i == 0 else header[i].rjust(widths[i]) for i in range(6)) + "\n")
            for row in body:
                out.write(" ".join(row[i].ljust(widths[i]) if i == 0 else row[i].rjust(widths[i]) for i in range(6)) + "\n")
        out.write("\n")
    if notes:
        out.write("== Notes ==\n" + "\n".join(notes) + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
