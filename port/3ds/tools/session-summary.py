#!/usr/bin/env python3
"""Summarise the logs of one game session on one page, or put two side by side.

usage: session-summary.py [options] A [B]

A and B are log directories: a directory fetched from the console with
console-deploy.py fetch-logs (headless.log, headless.prev.log, measure.log),
or the folder of an emulator run (native.log, measure.log, usually below
build/3ds/emulator/NAME/jit). A directory without logs of its own is searched one level
down: jit first, otherwise the newest folder with logs (a fetch writes one
folder per date). A single log file is accepted as well. Every line is
[stamp] text; the lines of all files are merged by stamp and a line that
measure.log repeats from the others is counted once.

One directory gives the page: build id, memory grant and the SETUP verdict, the
thread cores, the texture cache state, the encoder benchmark lines, the load
totals, a table of the frame windows, the long frames, the memory lows, the
refusals, the failed conversions, the faults and the switches. Two directories
give the same page with the figures of both and the ratio B/A per figure; the
ratio exists where both figures are above zero. A common use is A from the
console and B from the emulator for one script and one build.

A kind of line that the log does not hold is printed as absent, never skipped:
the page says what it looked for. Lines are read by KEY=VALUE, so a key that a
build adds is picked up where the page names it and does no harm elsewhere. A
value of several parts (a/b/c) is split, a unit suffix (us, KiB) is dropped,
and a key repeated on one line is read as KEY, KEY#2, KEY#3. The stamp is
the game's clock in milliseconds; windows and times are measured from the
first line.

SETUP verdict: the SETUP page of the console colours the memory row green for
a full grant, yellow for a reduced one and red otherwise, and the thread row
green when every thread runs on core 2. The log does not carry colours, so the
verdict is derived from the same facts (memory grant line, thread lines). The
rows of the SETUP page itself reach the log only when the log chord writes the
pages (screen: SETUP: lines); they are printed when present.

A long frame is one of 500 ms or more (the slow= figure of a window); frames of
66 ms or more are the slow66 total of the pools line and the slow= of the
stream frames line. Faults are the failed errno= lines other than a missing
file (errno 2), which is counted as a warning, the start-up failures and a
thread that did not start. A negative errno is shown as a system result with
its level, summary, module and description. Refusals are the figures where the
game declined to allocate, draw or keep something (rejected, refused, degraded,
dropped, substituted, missing).

--windows N limits the window table to N rows (the first and the last ones,
the long frames below name the worst); 0 prints every window.
"""

import argparse
from collections import Counter
from pathlib import Path
import re
import sys

STAMP_LINE = re.compile(r"^\[(\d+)\] (.*)$")
PAIR = re.compile(r"(?:^|\s)([A-Za-z_][\w./#%-]*)=(\S*)")
NUMBER = re.compile(r"-?\d+(?:\.\d+)?")
FAILURE = re.compile(r"^(?P<operation>.+?) failed errno=(?P<errno>-?\d+) path=(?P<path>.*)$")
THREAD_EVENT = re.compile(r"^(?P<name>.+?) (?:on core (?P<core>\d+) priority (?P<priority>0x[0-9a-fA-F]+)"
                          r"(?:, (?P<reason>.*))?|not started(?:, (?P<why>.*))?)$")
THREAD_PERIODIC = re.compile(r"^(?P<name>\S+) core=(?P<core>-?\d+) busy=(?P<busy>\d+)us/s wakes=(?P<wakes>[\d.]+)/s")
TEXCACHE_TOTALS = re.compile(r"img hit=(\d+) fallback=(\d+); loose hit=(\d+) fallback=(\d+); "
                             r"textures cache=(\d+) \((\d+) KiB, (\d+) degraded\) decoded=(\d+) failed=(\d+)")

LOG_FILES = ("headless.prev.log", "headless.log")
EMULATOR_LOG = "native.log"
MEASURE_LOG = "measure.log"
ALL_LOGS = LOG_FILES + (EMULATOR_LOG, MEASURE_LOG)
RANGE_NAMES = ("<=34 ms", "<=50 ms", "<=66 ms", "<=100 ms", "<=200 ms", ">200 ms")
LOAD_KEYS = ("ms", "card", "reads", "opens", "cpu", "bg")
BENCH_KEYS = ("MB/s", "Mpx/s", "ms", "crc")
SLOWEST_FRAMES = 5
FAULT_ROWS = 8
MISSING_ROWS = 3
ABSENT = "absent"
SETUP_PREFIX = "SETUP:"
# SETUP verdict states from best to worst
VERDICTS = {"ok": "PASS", "warn": "WARN", "fail": "FAIL"}
WINDOW_LIMIT = 24
RESULT_LEVEL_NAMES = {
    0: "success", 1: "info", 25: "status", 26: "temporary", 27: "permanent",
    28: "usage", 29: "reinitialize", 30: "reset", 31: "fatal",
}
RESULT_SUMMARY_NAMES = {
    0: "success", 1: "nothing happened", 2: "would block", 3: "out of resource",
    4: "not found", 5: "invalid state", 6: "not supported", 7: "invalid argument",
    8: "wrong argument", 9: "canceled", 10: "status changed", 11: "internal",
}
RESULT_MODULE_NAMES = {1: "kernel", 6: "OS", 17: "FS"}


class SummaryError(Exception):
    pass


class Entry:
    """One log line, split into tag, detail and key=value pairs."""

    def __init__(self, stamp, text):
        self.stamp = stamp
        self.text = text
        self.tag, self.detail = split_tag(text)
        self.kv = {}
        self.name = ""
        self.tail = ""
        if self.tag is not None:
            self.kv, self.name, self.tail = parse_pairs(self.detail)

    def number(self, key, index=0):
        return first_number(self.kv.get(key), index)


def split_tag(text):
    # "TAG: detail"; a pair before the colon means no tag
    cut = text.find(": ")
    if cut <= 0:
        return (text[:-1], "") if text.endswith(":") and "=" not in text else (None, text)
    tag = text[:cut]
    if "=" in tag:
        return None, text
    return tag, text[cut + 2:]


def parse_pairs(detail):
    matches = list(PAIR.finditer(detail))
    if not matches:
        return {}, detail.strip(), ""
    pairs = {}
    for match in matches:
        key, count = match.group(1), 1
        while key in pairs:
            count += 1
            key = f"{match.group(1)}#{count}"
        pairs[key] = match.group(2)
    return pairs, detail[:matches[0].start()].strip(), detail[matches[-1].end():].strip()


def numbers(value):
    return [float(item) for item in NUMBER.findall(value or "")]


def first_number(value, index=0):
    found = numbers(value)
    return found[index] if len(found) > index else None


class Session:
    def __init__(self, source, files, entries, unparsed, note="", dumps=()):
        self.source = source
        self.files = files
        self.entries = entries
        self.unparsed = unparsed
        self.note = note
        self.dumps = list(dumps)
        self.by_tag = {}
        for entry in entries:
            self.by_tag.setdefault(entry.tag, []).append(entry)

    def of(self, tag):
        return self.by_tag.get(tag, [])

    def failures(self):
        found = []
        for entry in self.entries:
            match = FAILURE.match(entry.text)
            if match:
                found.append((entry, match))
        return found

    def first_stamp(self):
        return self.entries[0].stamp if self.entries else None


def find_logs(path):
    """Return (directory, file names, note) of the logs below path."""
    if path.is_file():
        return path.parent, [path.name], ""
    if not path.is_dir():
        raise SummaryError(f"{path}: no such directory")

    def names(directory):
        return [name for name in ALL_LOGS if (directory / name).is_file()]

    if names(path):
        return path, names(path), ""
    children = sorted(child for child in path.iterdir() if child.is_dir() and names(child))
    if not children:
        raise SummaryError(f"{path}: no log files (looked for {', '.join(ALL_LOGS)}, here and one level down)")
    chosen = next((child for child in children if child.name == "jit"), children[-1])
    note = ""
    if len(children) > 1:
        note = f"{chosen.name} chosen of {len(children)} folders with logs: {', '.join(c.name for c in children)}"
    return chosen, names(chosen), note


def read_lines(path):
    return path.read_bytes().decode("utf-8", errors="replace").split("\n")


def parse_lines(lines):
    parsed, unparsed = [], 0
    for line in lines:
        if not line.strip():
            continue
        match = STAMP_LINE.match(line)
        if match:
            parsed.append((int(match.group(1)), match.group(2).rstrip()))
        else:
            unparsed += 1
    return parsed, unparsed


def read_dump_page(path):
    lines = path.read_bytes().decode("utf-8", errors="replace").splitlines()
    process = next((line[len("process name "):] for line in lines if line.startswith("process name ")), "?")
    other = "other process: not this title" in lines
    if other:
        text = f"other process {process}"
    else:
        parts = []
        for prefix in ("exception ", "fault address ", "pc "):
            found = next((line for line in lines if line.startswith(prefix)), None)
            if found is not None:
                parts.append(found[len("exception "):] if prefix == "exception " else found)
        text = ", ".join(parts) or "not decoded"
    return {"name": path.name.removesuffix(".txt"), "text": text, "other": other}


def read_dump_pages(directory):
    return [read_dump_page(path) for path in sorted((directory / "dumps").glob("*.txt"))]


def dump_order(dump):
    digits = re.findall(r"\d+", dump["name"])
    return int(digits[-1]) if digits else -1, dump["name"]


def read_session(path):
    path = Path(path)
    directory, names, note = find_logs(path)
    main_names = [name for name in LOG_FILES if name in names]
    if not main_names and EMULATOR_LOG in names:
        main_names = [EMULATOR_LOG]
    if not main_names:
        main_names = [name for name in names if name != MEASURE_LOG]
    primary, unparsed = [], 0
    for name in main_names:
        lines, bad = parse_lines(read_lines(directory / name))
        primary.extend(lines)
        unparsed += bad
    extra = []
    if MEASURE_LOG in names and MEASURE_LOG not in main_names:
        lines, bad = parse_lines(read_lines(directory / MEASURE_LOG))
        unparsed += bad
        # A line the main log holds counts once
        seen = Counter(primary)
        for line in lines:
            if seen[line]:
                seen[line] -= 1
            else:
                extra.append(line)
    merged = sorted(primary + extra, key=lambda item: item[0])
    entries = [Entry(stamp, text) for stamp, text in merged]
    return Session(directory, names, entries, unparsed, note, read_dump_pages(directory))


class Row:
    """A labelled figure with its text and the number the ratio uses.

    - why set: the log holds no line of this kind
    """

    def __init__(self, label, text, value=None, why=""):
        self.label = label
        self.text = text
        self.value = value
        self.why = why

    @property
    def missing(self):
        return bool(self.why)

    def shown(self):
        return f"{self.text} ({self.why})" if self.why else self.text


class Section:
    def __init__(self, title):
        self.title = title
        self.rows = []
        self.table = None

    def add(self, label, text, value=None):
        self.rows.append(Row(label, text, value))
        return self

    def absent(self, label, looked_for):
        self.rows.append(Row(label, ABSENT, why=looked_for))
        return self


def number_text(value, places=None):
    if value is None:
        return "-"
    if places is None:
        places = 0 if value == round(value) else 1 if abs(value) >= 100 else 2
    return f"{value:,.{places}f}"


def ms_text(us, places=1):
    return "-" if us is None else f"{us / 1000:,.{places}f}"


def kib_text(value):
    return f"{value:,.0f} KiB"


def seconds_text(ms):
    return f"{ms / 1000:,.1f} s"


def ratio(a, b):
    if a is None or b is None or a <= 0 or b <= 0:
        return None
    return b / a


def ratio_text(value):
    if value is None:
        return ""
    return f"x{value:.0f}" if value >= 100 else f"x{value:.2f}"


def weighted_mean(pairs):
    weight = sum(w for w, _ in pairs)
    return sum(w * v for w, v in pairs) / weight if weight else None


class Window:
    def __init__(self, ordinal, entry, origin):
        self.ordinal = ordinal
        self.stamp = entry.stamp
        self.at = (entry.stamp - origin) / 1000.0
        self.label = entry.kv.get("label", "")
        self.n = entry.number("n") or 0
        self.frame = entry.number("frame", 0)
        self.frame_max = entry.number("frame", 1)
        self.fps = entry.number("fps")
        self.update = entry.number("update")
        self.render = entry.number("render")
        self.vsync = entry.number("vsync")
        self.gpu_wait = entry.number("gpuWait")
        self.gpu = entry.number("gpu")
        self.skin = entry.number("skin")
        self.draws = entry.number("draws", 0)
        self.tris = entry.number("tris")
        self.verts = entry.number("verts")
        self.slow = entry.number("slow") or 0
        # Frame-time tail percentiles and 30 Hz overrun counts from counters windows
        self.p50 = entry.number("pct", 0)
        self.p90 = entry.number("pct", 1)
        self.p99 = entry.number("pct", 2)
        self.over33 = entry.number("o33", 0)
        self.miss30 = entry.number("o33", 1)
        self.over33_pct = (100.0 * self.over33 / self.n) if (self.over33 is not None and self.n) else None
        self.miss30_pct = (100.0 * self.miss30 / self.n) if (self.miss30 is not None and self.n) else None
        self.heap_min = entry.number("heapMin")
        self.linear_min = entry.number("linMin")
        self.pos = entry.kv.get("pos", "")


def windows_of(session, tag):
    origin = session.first_stamp()
    return [Window(index + 1, entry, origin) for index, entry in enumerate(session.of(tag))]


def window_mean(windows, key):
    return weighted_mean([(w.n, getattr(w, key)) for w in windows if getattr(w, key) is not None and w.n])


UPDATE_STAGE_SPECS = (
    ("stream", "sum", ("rem", "load")),
    ("script", "second", ("scripts", "cmd")),
    ("pop", "sum", ("ped+", "ped-", "veh+", "veh-")),
    ("anim", "first", ("calls", "active")),
    ("ctlPed", "first", ()),
    ("ctlVeh", "first", ()),
    ("ctlObj", "first", ()),
    ("objLogic", "first", ()),
    ("coll", "first", ("1st", "rep", "stuck")),
    ("shift", "first", ()),
    ("world", "first", ()),
    ("cam", "first", ()),
    ("fx", "first", ()),
    ("fxMisc", "sum", ("fires", "skids", "coronas")),
    ("vis", "second", ("sec", "nodes", "add")),
    ("pre", "sum", ("peds", "veh", "other")),
)


class UpdateStageStat:
    def __init__(self, key, us, units, cost, part_labels, parts):
        self.key = key
        self.us = us
        self.units = units
        self.cost = cost
        self.part_labels = part_labels
        self.parts = parts


def summarise_update_stages(session, snap=False):
    time_entries = session.of("counters update snap" if snap else "counters update")
    count_entries = session.of("counters update counts snap" if snap else "counters update counts")
    if not time_entries and not count_entries:
        return []
    rows = []
    for key, unit_mode, part_labels in UPDATE_STAGE_SPECS:
        us = weighted_mean([(entry.number("n"), entry.number(key)) for entry in time_entries
                            if (entry.number("n") or 0) > 0 and entry.number(key) is not None])
        unit_pairs = []
        part_lists = [[] for _ in part_labels]
        for entry in count_entries:
            n = entry.number("n") or 0
            if n <= 0 or key not in entry.kv:
                continue
            vals = numbers(entry.kv[key])
            if not vals:
                continue
            if unit_mode == "sum":
                primary = sum(vals)
            elif unit_mode == "second":
                primary = vals[1] if len(vals) > 1 else vals[0]
            else:
                primary = vals[0]
            unit_pairs.append((n, primary))
            for idx in range(min(len(vals), len(part_labels))):
                part_lists[idx].append((n, vals[idx]))
        units = weighted_mean(unit_pairs)
        if us is None and units is None:
            continue
        parts = [weighted_mean(pairs) for pairs in part_lists]
        cost = (us / units) if (us is not None and units is not None and units > 0) else None
        rows.append(UpdateStageStat(key, us, units, cost, part_labels, parts))
    return rows


def lowest(values):
    values = [value for value in values if value is not None]
    return min(values) if values else None


def session_section(session, windows):
    section = Section("Session")
    section.add("log files", ", ".join(session.files))
    section.add("log lines", f"{len(session.entries):,}", float(len(session.entries)))
    if session.unparsed:
        section.add("lines without a stamp", f"{session.unparsed:,}", float(session.unparsed))
    if session.entries:
        span = session.entries[-1].stamp - session.entries[0].stamp
        section.add("span", seconds_text(span), span)
    else:
        section.add("span", "no lines")
    control = session.of("test switch")
    control = [entry for entry in control if entry.detail == "player control"]
    start = session.of("startup")
    if control:
        origin = start[0].stamp if start else session.first_stamp()
        delay = control[0].stamp - origin
        section.add("start to player control", seconds_text(delay), delay)
    else:
        section.absent("start to player control", "no test switch: player control line")
    exits = session.of("exit requested")
    if exits:
        section.add("exit", exits[-1].detail)
    else:
        own = [dump for dump in session.dumps if not dump["other"]]
        if own:
            newest = max(own, key=dump_order)
            section.add("exit", f"absent (no exit requested line); ended by a fault, {newest['name']}")
        else:
            section.absent("exit", "no exit requested line")
    rotated = session.of("log rotated")
    section.add("log rotations", str(len(rotated)), float(len(rotated)))
    return section


def thread_findings(session):
    """Per thread name: (core or None, text) from its start event."""
    found = {}
    for entry in session.of("thread"):
        match = THREAD_EVENT.match(entry.detail)
        if not match:
            continue
        name = match.group("name")
        if match.group("core") is None:
            found[name] = (None, "not started" + (f", {match.group('why')}" if match.group("why") else ""))
        else:
            text = f"core {match.group('core')} priority {match.group('priority')}"
            if match.group("reason"):
                text += f", {match.group('reason')}"
            found[name] = (int(match.group("core")), text)
    return found


def setup_verdict(session):
    """SETUP verdict as (memory, thread), each (state, text)."""
    grants = session.of("memory grant")
    if not grants:
        memory = (None, ABSENT + " (no memory grant line)")
    else:
        mode = grants[-1].kv.get("mode", "?")
        state = "ok" if mode == "full" else "warn" if mode == "reduced" else "fail"
        memory = (state, f"{state}: grant mode {mode}")
    threads = thread_findings(session)
    if not threads:
        thread = (None, ABSENT + " (no thread lines)")
    else:
        off = sorted(name for name, (core, _) in threads.items() if core != 2)
        if off:
            thread = ("warn", "warn: not on core 2: " + ", ".join(off))
        else:
            thread = ("ok", "ok: all " + str(len(threads)) + " on core 2")
    return memory, thread


def setup_rows(session):
    """Rows of the last SETUP page in the log as (label, value)."""
    last, current = None, []
    for entry in session.of("screen"):
        if entry.detail == "pages written":
            last, current = current, []
        elif entry.detail.startswith(SETUP_PREFIX):
            current.append(entry.detail[len(SETUP_PREFIX):].strip())
    parsed = []
    for row in last if last else current:
        if row:
            label, *value = re.split(r"\s{2,}", row, maxsplit=1)
            parsed.append((label, value[0] if value else ""))
    return parsed


def grant_section(session):
    section = Section("Build, memory grant and SETUP")
    builds = session.of("build")
    if builds:
        section.add("build", builds[0].detail)
    else:
        section.absent("build", "no build line")
    grants = session.of("memory grant")
    if grants:
        grant = grants[-1]
        mode = grant.kv.get("mode", "?")
        granted, limit = grant.number("granted"), grant.number("limit")
        section.add("memory grant", f"{mode}, {number_text(granted)} of {number_text(limit)} KiB", granted)
        for label, key in (("required", "required"), ("heap", "heap"), ("linear", "linear"),
                           ("texture pool", "texturePool"), ("streaming pool", "streaming"), ("forced", "forced")):
            value = grant.number(key)
            if value is not None:
                section.add(f"  {label}", kib_text(value), value)
    else:
        section.absent("memory grant", "no memory grant line")
    memory, thread = setup_verdict(session)
    section.add("SETUP memory", memory[1])
    section.add("SETUP thread", thread[1])
    states = [state for state, _ in (memory, thread) if state]
    section.add("SETUP result", VERDICTS[max(states, key=list(VERDICTS).index)] if states else ABSENT)
    rows = setup_rows(session)
    if rows:
        for label, value in rows:
            section.add(f"  page {label}", value)
    else:
        section.absent("SETUP page rows", "no screen: SETUP lines; the log chord was not used")
    return section


def thread_section(session):
    section = Section("Thread cores")
    found = thread_findings(session)
    # Per thread: busy us/s, wakes/s and the last core of the periodic lines
    periodic = {}
    order = list(found)
    for entry in session.of("threads"):
        for part in entry.detail.split("; "):
            match = THREAD_PERIODIC.match(part.strip())
            if not match:
                continue
            name = match.group("name")
            if name not in order:
                order.append(name)
            busy, wakes, _ = periodic.setdefault(name, ([], [], None))
            busy.append(float(match.group("busy")))
            wakes.append(float(match.group("wakes")))
            periodic[name] = (busy, wakes, int(match.group("core")))
    if not order:
        return section.absent("threads", "no thread or threads lines")
    for name in order:
        started = found[name][1] if name in found else None
        if name not in periodic:
            section.add(name, f"{started}; no threads line")
            continue
        busy, wakes, core = periodic[name]
        mean = sum(busy) / len(busy)
        text = (f"{started}; " if started else f"core {core}; ") + \
            f"busy {ms_text(mean)} ms/s mean, {ms_text(max(busy))} max; wakes {sum(wakes) / len(wakes):,.1f}/s"
        section.add(name, text, mean)
    return section


def texcache_section(session):
    section = Section("Texture cache")
    opened = session.of("texcache open")
    unavailable = session.of("texcache unavailable")
    if unavailable:
        section.add("state", f"unavailable: {unavailable[-1].detail}")
    elif opened:
        kv = opened[-1].kv
        section.add("state", f"open: {kv.get('sections', '?')} sections, {kv.get('slots', '?')} slots")
        section.add("  format", f"{kv.get('format', '?')}, conversion {kv.get('conversion', '?')}")
    else:
        section.absent("state", "no texcache open or unavailable line")
    image = session.of("texcache image")
    image_missing = session.of("texcache image unavailable")
    if image_missing:
        section.add("image", f"unavailable: {image_missing[-1].detail}")
    elif image:
        section.add("image", image[-1].detail)
    else:
        section.absent("image", "no texcache image line")
    directories = session.of("texcache directories")
    if directories:
        entry = directories[-1]
        section.add("directories", f"hit {number_text(entry.number('hit'))}, "
                                   f"fallback {number_text(entry.number('fallback'))}, "
                                   f"largest {number_text(entry.number('largest'))}", entry.number("hit"))
    else:
        section.absent("directories", "no texcache directories line")
    totals = [match for match in (TEXCACHE_TOTALS.search(entry.detail) for entry in session.of("texcache")) if match]
    if totals:
        last = [int(item) for item in totals[-1].groups()]
        for label, index in (("img hits", 0), ("img fallbacks", 1), ("loose hits", 2), ("loose fallbacks", 3),
                             ("textures from cache", 4), ("cache KiB", 5), ("cache degraded", 6), ("decoded", 7),
                             ("failed", 8)):
            section.add(f"  {label}", number_text(last[index]), float(last[index]))
    else:
        section.absent("totals", "no texcache totals line")
    section.add("fallback lines", str(len(session.of("texcache fallback"))), float(len(session.of("texcache fallback"))))
    rates = session.of("texcache rate")
    stages = [entry for entry in session.entries if entry.tag and entry.tag.startswith("texcache stage")]
    if rates:
        for index, entry in enumerate(rates):
            section.add(f"generator rate {index + 1}", " ".join(f"{k}={v}" for k, v in entry.kv.items()),
                        first_number(entry.kv.get("Mpx/s")))
    else:
        section.absent("generator rate", "no texcache rate line")
    if stages:
        for index, entry in enumerate(stages):
            section.add(f"generator stage {index + 1}", f"{entry.tag[len('texcache '):]}: {entry.detail}")
    else:
        section.absent("generator stages", "no texcache stage line")
    return section


def bench_section(session):
    section = Section("Encoder benchmark")
    lines = session.of("etc1 bench")
    if not lines:
        return section.absent("etc1 bench", "no etc1 bench line; the etc1-bench marker was not set")
    names = Counter()
    for entry in lines:
        name = entry.name.removesuffix(":") or "-"
        if entry.kv:
            parts = [f"{key}={entry.kv[key]}" for key in BENCH_KEYS if key in entry.kv]
            if not parts:
                parts = [f"{key}={value}" for key, value in list(entry.kv.items())[:4]]
            text = " ".join(parts + ([entry.tail] if entry.tail else []))
        else:
            text = entry.detail
        value = None
        for key in ("Mpx/s", "MB/s"):
            if key in entry.kv:
                value = first_number(entry.kv[key])
                break
        names[name] += 1
        label = f"bench {name}" + ("" if names[name] == 1 else f" #{names[name]}")
        section.add(label, text, value)
    return section


def load_section(session):
    section = Section("Load totals")
    entries = [entry for entry in session.entries
               if entry.tag and entry.tag.startswith(("startup ", "load ")) and entry.tag != "startup failed"]
    if not entries:
        return section.absent("load totals", "no startup stage or total line")
    counts = Counter()
    for entry in entries:
        label = f"{entry.tag.split(' ', 1)[1]} {entry.tail or entry.name or '-'}"
        counts[label] += 1
        if counts[label] > 1:
            label += f" #{counts[label]}"
        parts = [f"{key}={entry.kv[key]}" for key in LOAD_KEYS if key in entry.kv] or \
            [f"{key}={value}" for key, value in list(entry.kv.items())[:6]]
        section.add(label, " ".join(parts), entry.number("ms"))
    return section


def frame_section(session, windows, snaps, limit):
    section = Section("Frame windows")
    if not windows:
        section.absent("counters", "no counters line")
    else:
        frames = sum(w.n for w in windows)
        section.add("windows", str(len(windows)), float(len(windows)))
        section.add("frames", number_text(frames), float(frames))
        for label, key, field in (("frame ms mean", "frame", ""), ("update ms mean", "update", ""),
                                  ("render ms mean", "render", ""), ("vsync ms mean", "vsync", ""),
                                  ("gpu wait ms mean", "gpu_wait", "gpuWait"), ("gpu ms mean", "gpu", "gpu"),
                                  ("skin ms mean", "skin", "")):
            value = window_mean(windows, key)
            if value is not None:
                section.add(label, ms_text(value, 2), value)
            elif field:
                section.absent(label, f"no {field} field")
        fps = window_mean(windows, "fps")
        if fps is not None:
            section.add("fps mean", f"{fps:,.1f}", fps)
        for label, key in (("draws mean", "draws"), ("triangles mean", "tris"), ("vertices mean", "verts")):
            value = window_mean(windows, key)
            if value is not None:
                section.add(label, number_text(value), value)
    section.table = {
        "windows": windows,
        "snaps": snaps,
        "limit": limit,
        "update": summarise_update_stages(session, snap=False),
        "update_snaps": summarise_update_stages(session, snap=True),
    }
    return section


def long_frame_section(session, windows):
    section = Section("Long frames")
    if windows:
        slow = sum(w.slow for w in windows)
        section.add("frames of 500 ms or more", number_text(slow), slow)
    else:
        section.absent("counters", "no counters line")
    measured = [w for w in windows if w.frame_max is not None]
    if windows and not measured:
        section.absent("worst frame ms", "no counters line with frame")
    # Window 1 holds the start-up load
    for label, group in (("worst frame ms", measured),
                         ("worst frame ms after window 1", [w for w in measured if w.ordinal > 1])):
        if group:
            worst = max(group, key=lambda w: w.frame_max)
            section.add(label, f"{ms_text(worst.frame_max)} (window {worst.ordinal}, at {worst.at:,.0f} s)",
                        worst.frame_max)
    # Aggregate full-session and steady-state tail percentiles and VBlank misses
    for suffix, group in (("", windows), (" after window 1", [w for w in windows if w.ordinal > 1])):
        for key in ("p50", "p90", "p99"):
            have = [w for w in group if getattr(w, key) is not None and w.n]
            mean = window_mean(have, key)
            if mean is not None:
                worst = max(getattr(w, key) for w in have)
                section.add(f"tail {key} ms{suffix}", f"{ms_text(mean)} mean, {ms_text(worst)} worst", mean)
        for label, key in ((">33.3 ms", "over33"), (">34.0 ms (miss30)", "miss30")):
            have = [w for w in group if getattr(w, key) is not None and w.n]
            total_n = sum(w.n for w in have)
            if total_n:
                count = sum(getattr(w, key) for w in have)
                share = 100.0 * count / total_n
                section.add(f"frames {label}{suffix}", f"{share:,.2f} % ({number_text(count)} of {number_text(total_n)})",
                            share)
    pools = session.of("counters pools")
    totals = [entry.number("slow66") for entry in pools if entry.number("slow66") is not None]
    if totals:
        section.add("frames of 66 ms or more", number_text(max(totals)), max(totals))
    else:
        section.absent("frames of 66 ms or more", "no counters pools line with slow66")
    stream = session.of("stream frames")
    if stream:
        for label, key in (("p50 ms, worst window", "p50"), ("p95 ms, worst window", "p95"),
                           ("p99 ms, worst window", "p99")):
            values = [entry.number(key) for entry in stream if entry.number(key) is not None]
            if values:
                section.add(label, ms_text(max(values)), max(values))
        sums = [0.0] * len(RANGE_NAMES)
        for entry in stream:
            parts = numbers(entry.kv.get("ranges"))
            for index in range(min(len(parts), len(sums))):
                sums[index] += parts[index]
        total = sum(sums)
        if total:
            for name, count in zip(RANGE_NAMES, sums):
                share = 100.0 * count / total
                section.add(f"frames {name}", f"{share:,.2f} % ({number_text(count)})", share)
    else:
        section.absent("frame time spread", "no stream frames line")
    slow = session.of("stream slow")
    if slow:
        section.add("stream slow lines", str(len(slow)), float(len(slow)))
        origin = session.first_stamp()
        framed = [entry for entry in slow if entry.number("frame") is not None]
        ranked = sorted(framed, key=lambda entry: entry.number("frame"), reverse=True)[:SLOWEST_FRAMES]
        for index, entry in enumerate(ranked):
            keys = " ".join(f"{key}={entry.kv[key]}" for key in ("convert", "sync", "tex", "req") if key in entry.kv)
            section.add(f"  slowest {index + 1}", f"{entry.kv['frame']} ms at {seconds_text(entry.stamp - origin)}; {keys}",
                        entry.number("frame"))
    else:
        section.absent("stream slow", "no stream slow line")
    return section


def memory_section(session, windows):
    section = Section("Memory lows")
    for label, key in (("heap free low", "heap_min"), ("linear free low", "linear_min")):
        low = lowest(getattr(w, key) for w in windows)
        if low is None:
            section.absent(f"{label} (per window)", "no counters line with heapMin and linMin")
            continue
        at = next(w for w in windows if getattr(w, key) == low)
        section.add(f"{label} (per window)", f"{kib_text(low)} (window {at.ordinal}, at {at.at:,.0f} s)", low)

    def high_water(tag, key, label):
        values = [(entry.number(key, 0), entry.number(key, 1)) for entry in session.of(tag)
                  if entry.number(key, 0) is not None]
        if not values:
            section.absent(label, f"no {tag} line with {key}")
            return
        top = max(values, key=lambda pair: pair[0])
        text = kib_text(top[0] / 1024.0)
        if top[1]:
            text += f" of {kib_text(top[1] / 1024.0)}"
        section.add(label, text, top[0])

    def low_water(tag, key, label):
        values = [entry.number(key) for entry in session.of(tag) if entry.number(key) is not None]
        if not values:
            section.absent(label, f"no {tag} line with {key}")
            return
        section.add(label, kib_text(min(values) / 1024.0), min(values))

    high_water("memory heap", "heapHW", "heap high water")
    high_water("memory streaming", "residentHW", "streaming resident high water")
    high_water("memory renderer", "textureHW", "texture high water")
    high_water("memory decoder", "decoderHW", "decoder high water")
    high_water("memory workers", "stacksHW", "worker stacks high water")
    low_water("memory workers", "linearFree", "linear free low (snapshots)")
    low_water("memory workers", "vramFree", "vram free low (snapshots)")
    failed = [entry.number("failed") for entry in session.of("memory heap") if entry.number("failed") is not None]
    if failed:
        section.add("heap allocations failed", number_text(max(failed)), max(failed))
    return section


def refusal_section(session):
    section = Section("Refusals")

    def total(label, entries, key, how=max, text=number_text):
        values = [entry.number(key) for entry in entries if entry.number(key) is not None]
        if values:
            value = how(values)
            section.add(label, text(value), value)
        else:
            section.absent(label, f"no line with {key}")

    renderer = session.of("renderer")
    scene = [entry for entry in renderer if entry.name == "scene"]
    gx = [entry for entry in renderer if entry.name == "gx"]
    linear = [entry for entry in renderer if entry.name == "linear"]
    total("streaming rejected", session.of("memory streaming"), "rejected")
    total("decoder rejected", session.of("memory decoder"), "rejected")
    total("scene draws rejected", scene, "rejected", sum)
    total("linear rejected", linear, "rejected")
    total("im2d refused", linear, "im2dRefused")
    total("texture linear refused", linear, "texLinear")
    total("gx draws dropped", gx, "dropped")
    degraded = [(entry.number("degraded", 0), entry.number("degraded", 1)) for entry in session.of("memory renderer")
                if entry.number("degraded", 0) is not None]
    if degraded:
        top = max(degraded, key=lambda pair: pair[0])
        text = number_text(top[0]) + ("" if top[1] is None else f" ({kib_text(top[1] / 1024.0)})")
        section.add("textures degraded", text, top[0])
    else:
        section.absent("textures degraded", "no memory renderer line with degraded")
    events = session.of("texture degraded")
    section.add("texture degraded events", str(len(events)), float(len(events)))
    pools = session.of("counters pools")
    total("substituted textures", pools, "substituted")
    total("missing models", pools, "missing")
    removed = [(entry.number("removed", 0), entry.number("removed", 1)) for entry in pools
               if entry.number("removed", 0) is not None]
    if removed:
        top = max(removed, key=lambda pair: pair[0])
        text = number_text(top[0]) + ("" if top[1] is None else f" ({kib_text(top[1])})")
        section.add("removed for memory", text, top[0])
    else:
        section.absent("removed for memory", "no counters pools line with removed")
    skin = session.of("skin jobs")
    total("skin jobs missed", skin, "missed", sum)
    total("skin mismatches", skin, "mismatches")
    return section


def conversion_section(session):
    section = Section("Failed conversions")
    events = session.of("stream convert failed")
    if not events:
        return section.absent("failures", "no stream convert failed line")

    def add_resources(label, selected):
        count = len({entry.number("index") for entry in selected})
        section.add(label, number_text(count), float(count))

    totals = [entry.number("total") for entry in events]
    section.add("failures", number_text(max(totals)), max(totals))
    add_resources("resources named", events)
    models = [entry for entry in events if entry.number("kind") == 0]
    add_resources("models", models)
    add_resources("texture dictionaries", [entry for entry in events if entry.number("kind") == 4])
    other = [entry for entry in events if entry.number("kind") not in (0, 4)]
    if other:
        add_resources("other kinds", other)
    add_resources("dictionary not loaded", [entry for entry in models if entry.number("txdLoaded") == 0])
    counts = [entry.number("count") for entry in events]
    section.add("most failures of one resource", number_text(max(counts)), max(counts))
    # Group logged missing-resource events by resource kind and failure cause
    paths = Counter((entry.kv.get("kind", "?"), entry.kv["why"]) for entry in events if "why" in entry.kv)
    for (kind, why), count in sorted(paths.items(), key=lambda item: (-item[1], item[0])):
        section.add(f"  kind {kind} {why}", number_text(count), float(count))
    # Sum re-read model data sizes across all logged failure events
    reread = [entry.number("kib") for entry in models if entry.number("kib") is not None]
    if reread:
        section.add("model KiB read again", kib_text(sum(reread)), float(sum(reread)))
    return section


def result_text(errno):
    if errno >= 0:
        return f"errno={errno}"
    result = errno & 0xFFFFFFFF
    fields = []
    for label, value, names in (
            ("level", (result >> 27) & 0x1F, RESULT_LEVEL_NAMES),
            ("summary", (result >> 21) & 0x3F, RESULT_SUMMARY_NAMES),
            ("module", (result >> 10) & 0xFF, RESULT_MODULE_NAMES)):
        text = f"{label} {value}"
        if value in names:
            text += f" {names[value]}"
        fields.append(text)
    fields.append(f"description {result & 0x3FF}")
    return f"result 0x{result:08X} ({', '.join(fields)})"


def fault_section(session):
    section = Section("Faults")
    faults, warnings = Counter(), Counter()
    first_path = {}
    for entry, match in session.failures():
        operation, errno, path = match.group("operation"), int(match.group("errno")), match.group("path")
        key = (operation, errno)
        if operation == "file open" and errno == 2:
            warnings[path] += 1
            continue
        faults[key] += 1
        first_path.setdefault(key, path)
    other = [entry for entry in session.entries if entry.tag in ("startup failed", "memory grant halt")]
    unstarted = [name for name, (core, _) in thread_findings(session).items() if core is None]
    total = sum(faults.values()) + len(other) + len(unstarted)
    section.add("faults", str(total), float(total))
    for (operation, errno), count in faults.most_common(FAULT_ROWS):
        section.add(f"  {operation}", f"{count} x {result_text(errno)} path={first_path[(operation, errno)]}", float(count))
    if len(faults) > FAULT_ROWS:
        section.add("  more kinds", str(len(faults) - FAULT_ROWS))
    for entry in other:
        section.add(f"  {entry.tag}", entry.detail)
    for name in unstarted:
        section.add("  thread not started", name)
    suppressed = [entry for entry in session.entries if "failure detail limit reached" in entry.text]
    section.add("failure lines suppressed", "yes" if suppressed else "no")
    section.add("warnings (file open, errno 2)", str(sum(warnings.values())), float(sum(warnings.values())))
    for path, count in warnings.most_common(MISSING_ROWS):
        section.add(f"  missing {path}", f"{count} x", float(count))
    if len(warnings) > MISSING_ROWS:
        section.add("  more missing files", str(len(warnings) - MISSING_ROWS))
    if not (session.source / "dumps").is_dir():
        section.absent("fault dumps", "no dumps directory")
    else:
        section.add("fault dumps", str(len(session.dumps)), float(len(session.dumps)))
        for dump in session.dumps:
            section.add(f"  {dump['name']}", dump["text"])
    return section


def switch_section(session):
    section = Section("Switches")
    switches = [entry for entry in session.of("test switch") if entry.detail != "player control"]
    seen = Counter()
    for entry in switches:
        seen[entry.detail] += 1
    for detail in seen:
        section.add(f"test switch {detail}", "set" if seen[detail] == 1 else f"set {seen[detail]} times")
    for label, tag in (("draw distance", "draw distance"), ("vehicle lod", "vehicle lod")):
        found = session.of(tag)
        if found:
            section.add(label, found[-1].detail)
        else:
            section.absent(label, f"no {tag} line")
    off = [entry for entry in session.of("texcache unavailable") if "texcache-off" in entry.detail]
    if off:
        section.add("texcache-off", "set")
    if not switches:
        section.absent("test switches", "no test switch line besides player control")
    return section


def summarise(session, limit):
    windows = windows_of(session, "counters")
    snaps = windows_of(session, "counters snap")
    sections = [session_section(session, windows), grant_section(session), thread_section(session),
                texcache_section(session), bench_section(session), load_section(session),
                frame_section(session, windows, snaps, limit), long_frame_section(session, windows),
                memory_section(session, windows), refusal_section(session), conversion_section(session),
                fault_section(session), switch_section(session)]
    return sections


def grid(rows, right=()):
    widths = [max(len(row[column]) for row in rows) for column in range(len(rows[0]))]
    lines = []
    for row in rows:
        cells = [cell.rjust(width) if column in right else cell.ljust(width)
                 for column, (cell, width) in enumerate(zip(row, widths))]
        lines.append("  " + "  ".join(cells).rstrip())
    return lines


WINDOW_COLUMNS = (("#", lambda w: str(w.ordinal)), ("at s", lambda w: f"{w.at:,.0f}"),
                  ("n", lambda w: number_text(w.n)), ("frame", lambda w: ms_text(w.frame)),
                  ("max", lambda w: ms_text(w.frame_max)), ("fps", lambda w: number_text(w.fps, 1)),
                  ("update", lambda w: ms_text(w.update)), ("render", lambda w: ms_text(w.render)),
                  ("vsync", lambda w: ms_text(w.vsync)), ("gpuWait", lambda w: ms_text(w.gpu_wait)),
                  ("gpu", lambda w: ms_text(w.gpu)), ("draws", lambda w: number_text(w.draws)),
                  ("tris", lambda w: number_text(w.tris)), ("verts", lambda w: number_text(w.verts)),
                  ("slow", lambda w: number_text(w.slow)), ("p50", lambda w: ms_text(w.p50)),
                  ("p90", lambda w: ms_text(w.p90)), ("p99", lambda w: ms_text(w.p99)),
                  (">33%", lambda w: number_text(w.over33_pct, 1)),
                  ("heapMin", lambda w: number_text(w.heap_min)), ("linMin", lambda w: number_text(w.linear_min)),
                  ("pos", lambda w: w.pos))


def shown(windows, limit):
    """Windows to print; None marks the gap."""
    if limit <= 0 or len(windows) <= limit:
        return list(windows)
    head = (limit + 1) // 2
    return windows[:head] + [None] + windows[len(windows) - (limit - head):]


def not_shown(count):
    return f"{count} window{'' if count == 1 else 's'} not shown (--windows 0 prints all)"


def window_table(windows, limit, title="windows (ms per frame; heapMin and linMin in KiB)"):
    if not windows:
        return []
    rows = [[name for name, _ in WINDOW_COLUMNS]]
    gap = None
    for window in shown(windows, limit):
        if window is None:
            gap = len(rows)
            rows.append(None)
            continue
        cells = [column(window) for _, column in WINDOW_COLUMNS]
        if window.label:
            cells[0] = window.label
        rows.append(cells)
    body = [row for row in rows if row is not None]
    lines = grid(body, right=range(len(WINDOW_COLUMNS) - 1))
    if gap is not None:
        lines.insert(gap, f"  ... {not_shown(len(windows) - (len(body) - 1))}")
    return [f"  {title}"] + lines


def render_single(session, sections):
    out = [f"== {session.source} =="]
    if session.note:
        out.append(f"   {session.note}")
    for section in sections:
        out.append("")
        out.append(f"-- {section.title} --")
        rows = [[row.label, row.shown()] for row in section.rows]
        if rows:
            out.extend(grid(rows))
        if section.table:
            out.extend(window_table(section.table["windows"], section.table["limit"]))
            if section.table["snaps"]:
                out.extend(window_table(section.table["snaps"], 0, "snap windows"))
            if section.table.get("update"):
                out.extend(update_stage_table(section.table["update"]))
            if section.table.get("update_snaps"):
                out.extend(update_stage_table(
                    section.table["update_snaps"], "snap update stages (us per frame, units per frame, us per unit)"))
    return "\n".join(out) + "\n"


def merged_rows(first, second):
    labels = [row.label for row in first.rows]
    labels += [row.label for row in second.rows if row.label not in labels]
    left = {row.label: row for row in first.rows}
    right = {row.label: row for row in second.rows}
    merged = []
    for label in labels:
        one, other = left.get(label), right.get(label)
        # Absent kind with no partner row: cells already say so
        if (one is None and other.missing) or (other is None and one.missing):
            continue
        merged.append((label, one, other))
    return merged


def pair_window_table(a, b, limit):
    count = max(len(a), len(b))
    if not count:
        return []
    ordinals = list(range(count))
    if limit > 0 and count > limit:
        head = (limit + 1) // 2
        ordinals = ordinals[:head] + [None] + ordinals[count - (limit - head):]
    has_tail = any(w.p50 is not None or w.p90 is not None or w.p99 is not None or w.over33_pct is not None
                   for w in list(a) + list(b))
    header = ["#", "A frame", "B frame", "B/A", "A fps", "B fps", "A max", "B max", "A slow", "B slow",
              "A gpuWait", "B gpuWait", "A gpu", "B gpu"]
    if has_tail:
        header += ["A p50", "B p50", "A p90", "B p90", "A p99", "B p99", "A >33%", "B >33%"]
    rows = [header]
    gap = None
    for index in ordinals:
        if index is None:
            gap = len(rows)
            rows.append(None)
            continue
        wa = a[index] if index < len(a) else None
        wb = b[index] if index < len(b) else None
        row = [str(index + 1), ms_text(wa.frame) if wa else "-", ms_text(wb.frame) if wb else "-",
               ratio_text(ratio(wa.frame if wa else None, wb.frame if wb else None)),
               number_text(wa.fps, 1) if wa else "-", number_text(wb.fps, 1) if wb else "-",
               ms_text(wa.frame_max) if wa else "-", ms_text(wb.frame_max) if wb else "-",
               number_text(wa.slow) if wa else "-", number_text(wb.slow) if wb else "-",
               ms_text(wa.gpu_wait) if wa else "-", ms_text(wb.gpu_wait) if wb else "-",
               ms_text(wa.gpu) if wa else "-", ms_text(wb.gpu) if wb else "-"]
        if has_tail:
            row += [ms_text(wa.p50) if wa else "-", ms_text(wb.p50) if wb else "-",
                    ms_text(wa.p90) if wa else "-", ms_text(wb.p90) if wb else "-",
                    ms_text(wa.p99) if wa else "-", ms_text(wb.p99) if wb else "-",
                    number_text(wa.over33_pct, 1) if wa else "-", number_text(wb.over33_pct, 1) if wb else "-"]
        rows.append(row)
    body = [row for row in rows if row is not None]
    lines = grid(body, right=range(1, len(body[0])))
    if gap is not None:
        lines.insert(gap, f"  ... {not_shown(count - (len(body) - 1))}")
    return ["  windows by order (ms per frame; the n-th window of A beside the n-th of B)"] + lines


def format_update_parts(stat):
    items = []
    for label, value in zip(stat.part_labels, stat.parts):
        if value is not None:
            items.append(f"{label}={number_text(value)}")
    return " ".join(items)


def update_stage_table(stats, title="update stages (us per frame, units per frame, us per unit)"):
    if not stats:
        return []
    part_texts = [format_update_parts(stat) for stat in stats]
    has_parts = any(part_texts)
    header = ["stage", "us/frame", "units/frame", "us/unit"]
    if has_parts:
        header.append("parts")
    rows = [header]
    for stat, parts in zip(stats, part_texts):
        row = [stat.key, number_text(stat.us), number_text(stat.units), number_text(stat.cost)]
        if has_parts:
            row.append(parts)
        rows.append(row)
    return [f"  {title}"] + grid(rows, right=(1, 2, 3))


def pair_update_stage_table(a_stats, b_stats, title="update stages (mean per frame; B/A ratios)"):
    left = {stat.key: stat for stat in a_stats}
    right = {stat.key: stat for stat in b_stats}
    keys = [key for key, _, _ in UPDATE_STAGE_SPECS if key in left or key in right]
    if not keys:
        return []
    rows = [["stage", "A us", "B us", "us B/A", "A units", "B units", "u B/A", "A us/u", "B us/u", "us/u B/A"]]
    for key in keys:
        sa, sb = left.get(key), right.get(key)
        rows.append([
            key,
            number_text(sa.us if sa else None),
            number_text(sb.us if sb else None),
            ratio_text(ratio(sa.us if sa else None, sb.us if sb else None)),
            number_text(sa.units if sa else None),
            number_text(sb.units if sb else None),
            ratio_text(ratio(sa.units if sa else None, sb.units if sb else None)),
            number_text(sa.cost if sa else None),
            number_text(sb.cost if sb else None),
            ratio_text(ratio(sa.cost if sa else None, sb.cost if sb else None)),
        ])
    return [f"  {title}"] + grid(rows, right=range(1, len(rows[0])))


def section_of(sections, title):
    return next(section for section in sections if section.title == title)


def named(sections, title, label):
    return next((row.text for row in section_of(sections, title).rows if row.label == label), ABSENT)


def crc_of(text):
    match = re.search(r"crc=(\S+)", text)
    return match.group(1) if match else None


def pair_notes(a_session, b_session, a_sections, b_sections):
    notes = []
    builds = [named(s, "Build, memory grant and SETUP", "build") for s in (a_sections, b_sections)]
    if builds[0] != builds[1]:
        notes.append(f"builds differ: A is {builds[0]}, B is {builds[1]}; ratios mix build and platform")
    modes = [named(s, "Build, memory grant and SETUP", "memory grant").split(",")[0] for s in (a_sections, b_sections)]
    if modes[0] != modes[1]:
        notes.append(f"memory grant modes differ: A {modes[0]}, B {modes[1]}")
    crc_a, crc_b = ({row.label: crc_of(row.text) for row in section_of(s, "Encoder benchmark").rows
                     if crc_of(row.text)} for s in (a_sections, b_sections))
    for label, crc in crc_a.items():
        if label in crc_b and crc != crc_b[label]:
            notes.append(f"{label}: the crc differs (A {crc}, B {crc_b[label]})")
    return notes


def render_pair(a_session, b_session, a_sections, b_sections):
    out = [f"== A {a_session.source} ==", f"== B {b_session.source} =="]
    for session, name in ((a_session, "A"), (b_session, "B")):
        if session.note:
            out.append(f"   {name}: {session.note}")
    out.append("   ratio = B / A, shown where both figures are above zero")
    for first, second in zip(a_sections, b_sections):
        out.append("")
        out.append(f"-- {first.title} --")
        rows = [["", "A", "B", "B/A"]]
        for label, left, right in merged_rows(first, second):
            rows.append([label, left.text if left else ABSENT, right.text if right else ABSENT,
                         ratio_text(ratio(left.value if left else None, right.value if right else None))])
        out.extend(grid(rows))
        if first.table:
            out.extend(pair_window_table(first.table["windows"], second.table["windows"], first.table["limit"]))
            if first.table.get("update") or second.table.get("update"):
                out.extend(pair_update_stage_table(first.table.get("update", []), second.table.get("update", [])))
            if first.table.get("update_snaps") or second.table.get("update_snaps"):
                out.extend(pair_update_stage_table(
                    first.table.get("update_snaps", []), second.table.get("update_snaps", []),
                    "snap update stages (mean per frame; B/A ratios)"))
    notes = pair_notes(a_session, b_session, a_sections, b_sections)
    out.append("")
    out.append("-- Notes --")
    out.extend(f"  {note}" for note in notes) if notes else out.append("  none")
    return "\n".join(out) + "\n"


def main(argv=None, out=None):
    out = out or sys.stdout
    parser = argparse.ArgumentParser(description="Summarise a game session's logs on one page, or two side by side.")
    parser.add_argument("directories", nargs="+", metavar="DIR", help="log directory A, then optionally B")
    parser.add_argument("--windows", type=int, default=WINDOW_LIMIT, metavar="N",
                        help=f"rows of the window table to print, 0 for all (default {WINDOW_LIMIT})")
    options = parser.parse_args(argv)
    if len(options.directories) > 2:
        parser.error("give one directory, or two to compare")
    try:
        sessions = [read_session(path) for path in options.directories]
    except SummaryError as error:
        print(f"session-summary: {error}", file=sys.stderr)
        return 2
    summaries = [summarise(session, options.windows) for session in sessions]
    if len(sessions) == 1:
        out.write(render_single(sessions[0], summaries[0]))
    else:
        out.write(render_pair(sessions[0], sessions[1], summaries[0], summaries[1]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
