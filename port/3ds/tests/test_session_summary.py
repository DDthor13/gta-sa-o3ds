#!/usr/bin/env python3

import contextlib
import importlib.util
import io
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[3]
SPEC = importlib.util.spec_from_file_location("session_summary", ROOT / "port" / "3ds" / "tools" / "session-summary.py")
session_summary = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(session_summary)

# Samples cut from emulator runs of build 5ccd6f5e4, the last build whose output differs from the tip only by a
# test input line (test input: aside). Lines are kept as the game wrote them. The folders are laid out as an
# emulator run folder (NAME/jit/native.log, measure.log).
# - tour: scripted tour to player control and on, four windows, measure.log of the run
# - bench: run with the etc1-bench marker; the benchmark ends the sample, no texture cache line yet
# - nocache: run with the texcache-off marker, to the front end
# The pages directory holds the expected page of each sample, with the sample directory shown as <samples>.
SAMPLES = Path(__file__).resolve().parent / "session-samples"
TOUR = (SAMPLES / "tour" / "jit" / "native.log").read_text()
TOUR_MEASURE = (SAMPLES / "tour" / "jit" / "measure.log").read_text()
BENCH = (SAMPLES / "bench" / "jit" / "native.log").read_text()
NOCACHE = (SAMPLES / "nocache" / "jit" / "native.log").read_text()
UPDATE_PAGES = os.environ.get("SESSION_SUMMARY_UPDATE") == "1"

# Lines the local emulator runs do not carry, written as the sources format them
SETUP_PAGE = """[1000] screen: header: GTA SA 3DS  build 5ccd6f5e4
[1001] screen: SETUP: build         5ccd6f5e4 3dsx
[1002] screen: SETUP: memory        full, 117664 of 126976 KiB
[1003] screen: SETUP: heap   n/a
[1004] screen: SETUP: thread        mixer 2 reader 2 stream 2 skin 2
[1005] screen: SETUP: keys          Sel+Right page, Sel+Left log
[1006] screen: pages written
"""
SETUP_PAGE_OLD = """[500] screen: SETUP: stale         old
[501] screen: pages written
"""
STARTUP = """[2000] startup stage: 3 ms=1200 card=800 reads=40/512K/700 opens=12/90 fail=0 closes=12 cpu=300 bg=0 gta3.img
[2001] startup stage: 4 ms=2500 card=1900 reads=90/2048K/1700 opens=3/10 fail=0 closes=3 cpu=500 bg=100 models
[2002] startup total: -1 ms=9000 card=6000 reads=300/8192K/5000 opens=40/300 fail=0 closes=40 cpu=2000 bg=400 all
"""
RATE = """[3000] texcache rate: finished dictionaries=87 Mpx/s=1.20 cores=2
[3001] texcache stage: convert dictionaries=87 ms=800
"""
FAILURES = """[10] cd read failed errno=5 path=models\\gta3.img
[11] cd read failed errno=5 path=models\\gta3.img
[12] persistence flush failed errno=28 path=sdmc:/3ds/gtasa/user/GTASAsf1.b
[13] file open failed errno=2 path=gta3.ini
[14] file open failed errno=2 path=gta3.ini
[15] file open failed errno=13 path=sdmc:/3ds/gtasa/user/GTASAsf2.b
[16] startup failed: data directory
[17] failure detail limit reached; later unique failures suppressed
"""
CONVERSION_FAILURES = """[1] stream convert failed: index=10 kind=0 txd=90 txdLoaded=0 count=1 total=1
[2] stream convert failed: index=10 kind=0 txd=90 txdLoaded=0 count=2 total=2
[3] stream convert failed: index=10 kind=0 txd=90 txdLoaded=0 count=4 total=4
[4] stream convert failed: index=11 kind=0 txd=91 txdLoaded=1 count=1 total=5
[5] stream convert failed: index=20 kind=4 txd=-1 txdLoaded=0 count=1 total=6
[6] stream convert failed: index=30 kind=2 txd=-1 txdLoaded=0 count=1 total=7
"""
# Sample conversion failure lines including resource path and trace fields
CONVERSION_PATHS = """[1] stream convert failed: index=10 kind=0 txd=90 txdLoaded=0 why=txd ch=0 kib=12 txdAtRequest=none \
txdAtRead=ch1 txdNow=ch1 count=1 total=1
[2] stream convert failed: index=11 kind=0 txd=90 txdLoaded=0 why=txd ch=0 kib=20 txdAtRequest=none \
txdAtRead=ch1 txdNow=ch1 count=1 total=2
[3] stream convert failed: index=20020 kind=4 txd=-1 txdLoaded=0 why=unused ch=1 kib=64 parent=-1 \
poolFreeKiB=2048 count=1 total=3
[4] stream convert failed: index=20030 kind=4 txd=-1 txdLoaded=0 why=parent ch=1 kib=32 parent=7 \
poolFreeKiB=1024 count=1 total=4
"""
DUMP_PAGE = """== crash_dump_00000002.dmp (148 bytes) ==
exception data abort
process name gtasa
title id 000400000F8A5A00
fault address 0x000001DE (read)
pc 0x00001010 crash | game.c:10
"""
OTHER_DUMP_PAGE = """== crash_dump_00000003.dmp (148 bytes) ==
exception data abort
process name other
title id 0004000000012300
other process: not this title
"""


def window(n, frame, fps, slow=0, heap=10000, linear=20000, maximum=None, update=10000, at=0, pos="1,2,3", label="",
           gpu_wait=3, gpu=330, pct=None, o33=None):
    """A counters line with the figures a test sets, in the order the game writes them."""
    prefix = f"label={label} " if label else ""
    tag = "counters snap" if label else "counters"
    gpu_wait_field = f" gpuWait={gpu_wait}" if gpu_wait is not None else ""
    gpu_field = f" gpu={gpu}" if gpu is not None else ""
    tail_fields = ""
    if pct is not None:
        tail_fields += f" pct={pct[0]}/{pct[1]}/{pct[2]}"
    if o33 is not None:
        tail_fields += f" o33={o33[0]}/{o33[1]}"
    return (f"[{at}] {tag}: {prefix}n={n} frame={frame}/{maximum or frame} fps={fps} update={update} render=5000 end=300 "
            f"vsync=7000{gpu_wait_field} rest=100 skin=400 tex=10 screen=120 flush=80x1 blanket=62{gpu_field} "
            f"draws=700/30 prims=80000 tris=40000 verts=56000 gx=1/2 skinned=1/2 stream=1/2KiB/3us "
            f"log=1/2us/3us refresh=100 self=100 slow={slow} pos={pos} dist=1 path=2 heapMin={heap} linMin={linear}"
            f"{tail_fields}")


def logs(root, name, **files):
    """A directory with log files; a keyword names the file as headless_log, headless__log (the previous
    generation, headless.prev.log), native_log or measure_log."""
    directory = Path(root) / name
    directory.mkdir(parents=True, exist_ok=True)
    for key, text in files.items():
        (directory / key.replace("__", ".prev.").replace("_", ".")).write_text(text)
    return directory


def dump_page(directory, name="crash_dump_00000002.dmp", text=DUMP_PAGE):
    folder = Path(directory) / "dumps"
    folder.mkdir(exist_ok=True)
    (folder / (name + ".txt")).write_text(text)


def sections_of(path, limit=24):
    session = session_summary.read_session(path)
    return session, {section.title: {row.label: row for row in section.rows} for section in
                     session_summary.summarise(session, limit)}


def squeezed(page):
    """The lines of a page with every run of spaces made one."""
    return [" ".join(line.split()) for line in page.splitlines()]


def run_main(*arguments):
    out, err = io.StringIO(), io.StringIO()
    with contextlib.redirect_stderr(err):
        code = session_summary.main([str(item) for item in arguments], out)
    return code, out.getvalue(), err.getvalue()


class LineTests(unittest.TestCase):
    def test_a_line_splits_at_the_first_colon_and_space(self):
        self.assertEqual(session_summary.split_tag("counters: n=1 frame=2/3"), ("counters", "n=1 frame=2/3"))
        self.assertEqual(session_summary.split_tag("memory heap: texcache static=1"), ("memory heap", "texcache static=1"))
        self.assertEqual(session_summary.split_tag("test input: snap: grove.0 clock=12:04"),
                         ("test input", "snap: grove.0 clock=12:04"))

    def test_a_failure_line_and_a_line_with_a_pair_before_its_colon_have_no_tag(self):
        self.assertEqual(session_summary.split_tag("file open failed errno=2 path=sdmc:/3ds/x"),
                         (None, "file open failed errno=2 path=sdmc:/3ds/x"))
        self.assertEqual(session_summary.split_tag("a=1 b: c"), (None, "a=1 b: c"))

    def test_a_one_letter_tag_and_a_pair_before_a_final_colon(self):
        self.assertEqual(session_summary.split_tag("x: y=1"), ("x", "y=1"))
        self.assertEqual(session_summary.split_tag("a=b:"), (None, "a=b:"))
        self.assertEqual(session_summary.split_tag("abc:"), ("abc", ""))

    def test_a_key_may_start_with_an_underscore_and_hold_letters_digits_and_signs(self):
        pairs, _, _ = session_summary.parse_pairs("_x=1 a.b-c#d%=2 Mpx/s=3")
        self.assertEqual(pairs, {"_x": "1", "a.b-c#d%": "2", "Mpx/s": "3"})

    def test_a_line_that_starts_with_a_pair_has_no_name(self):
        pairs, name, tail = session_summary.parse_pairs("n=1 frame=2 x=3")
        self.assertEqual((name, tail, list(pairs)), ("", "", ["n", "frame", "x"]))

    def test_numbers_are_shown_whole_or_with_two_places_or_one_from_100(self):
        number_text = session_summary.number_text
        self.assertEqual([number_text(value) for value in (None, 5.0, 2.5, 99.5, 100.5, 1234.5, 7)],
                         ["-", "5", "2.50", "99.50", "100.5", "1,234.5", "7"])
        self.assertEqual((number_text(30.04, 1), number_text(7, 2), number_text(None, 2)), ("30.0", "7.00", "-"))

    def test_times_are_shown_in_ms_and_s(self):
        self.assertEqual((session_summary.ms_text(33254), session_summary.ms_text(33254, 2), session_summary.ms_text(None)),
                         ("33.3", "33.25", "-"))
        self.assertEqual(session_summary.seconds_text(1500), "1.5 s")
        self.assertEqual(session_summary.kib_text(1234.5), "1,234 KiB")

    def test_a_negative_errno_is_decoded_as_a_system_result(self):
        self.assertEqual(session_summary.result_text(-664779156),
                         "result 0xD860466C (level 27 permanent, summary 3 out of resource, module 17 FS, description 620)")

    def test_a_nonnegative_errno_keeps_its_text(self):
        self.assertEqual(session_summary.result_text(5), "errno=5")

    def test_unknown_system_result_fields_print_numbers_only(self):
        self.assertEqual(session_summary.result_text(-2122272761),
                         "result 0x8180B007 (level 16, summary 12, module 44, description 7)")

    def test_a_ratio_needs_two_figures_above_zero(self):
        ratio = session_summary.ratio
        self.assertEqual((ratio(2, 5), ratio(0, 5), ratio(5, 0), ratio(None, 1), ratio(1, None), ratio(-1, 2)),
                         (2.5, None, None, None, None, None))
        text = session_summary.ratio_text
        self.assertEqual([text(value) for value in (None, 0.5, 99.5, 100.0, 250.4)],
                         ["", "x0.50", "x99.50", "x100", "x250"])

    def test_means_are_weighted_and_lows_skip_missing_figures(self):
        self.assertEqual(session_summary.weighted_mean([(1, 10), (3, 20)]), 17.5)
        self.assertIsNone(session_summary.weighted_mean([]))
        self.assertIsNone(session_summary.weighted_mean([(0, 5)]))
        self.assertEqual(session_summary.lowest([None, 5, 3]), 3)
        self.assertIsNone(session_summary.lowest([None]))

    def test_a_grid_aligns_left_and_right(self):
        lines = session_summary.grid([["a", "bb", "c"], ["dddd", "e", "ff"]], right=(1,))
        self.assertEqual(lines, ["  a     bb  c", "  dddd   e  ff"])

    def test_a_line_that_starts_with_a_colon_has_no_tag(self):
        self.assertEqual(session_summary.split_tag(": x"), (None, ": x"))

    def test_a_tag_with_no_detail_has_an_empty_detail(self):
        self.assertEqual(session_summary.split_tag("texcache fallback:"), ("texcache fallback", ""))

    def test_pairs_are_read_by_key_and_the_words_before_the_first_key_name_the_line(self):
        pairs, name, tail = session_summary.parse_pairs("read dictionaries=87 bytes=17551240 ms=3311 MB/s=5.30 "
                                                        "decode ms=431 textures=141 Mpx=1.015")
        self.assertEqual(name, "read")
        self.assertEqual(tail, "")
        self.assertEqual(pairs["dictionaries"], "87")
        self.assertEqual(pairs["MB/s"], "5.30")
        self.assertEqual(pairs["ms"], "3311")
        self.assertEqual(pairs["ms#2"], "431")
        self.assertEqual(pairs["Mpx"], "1.015")

    def test_a_name_of_several_words_and_a_third_use_of_a_key(self):
        pairs, name, _ = session_summary.parse_pairs("fast worst near Mpx=1 ms=2 ms=3 ms=4")
        self.assertEqual(name, "fast worst near")
        self.assertEqual([pairs[key] for key in ("ms", "ms#2", "ms#3")], ["2", "3", "4"])

    def test_words_after_the_last_pair_are_the_tail(self):
        pairs, name, tail = session_summary.parse_pairs("-1 ms=9000 card=6000 all")
        self.assertEqual((name, tail), ("-1", "all"))
        self.assertEqual(pairs, {"ms": "9000", "card": "6000"})

    def test_a_detail_with_no_pair_is_the_name(self):
        self.assertEqual(session_summary.parse_pairs("vehicle specular"), ({}, "vehicle specular", ""))

    def test_values_of_several_parts_are_split_and_units_dropped(self):
        self.assertEqual(session_summary.numbers("319/29372KiB/5862339us"), [319.0, 29372.0, 5862339.0])
        self.assertEqual(session_summary.numbers("2489,-1667,13"), [2489.0, -1667.0, 13.0])
        self.assertEqual(session_summary.first_number("605080/29969970", 1), 29969970.0)
        self.assertIsNone(session_summary.first_number("605080", 1))
        self.assertIsNone(session_summary.first_number(None))
        self.assertIsNone(session_summary.first_number("-"))

    def test_an_entry_reads_its_pairs_only_when_it_has_a_tag(self):
        entry = session_summary.Entry(5, "counters: n=300 frame=33254/35547")
        self.assertEqual((entry.stamp, entry.tag, entry.number("n"), entry.number("frame", 1)), (5, "counters", 300, 35547))
        plain = session_summary.Entry(6, "file open failed errno=2 path=x")
        self.assertEqual((plain.tag, plain.kv), (None, {}))


class FindLogsTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)

    def test_a_directory_with_logs_is_used_as_it_is(self):
        directory = logs(self.root, "fetched", headless_log="[1] a: b=1\n", headless__log="[0] a: b=0\n",
                         measure_log="")
        found, names, note = session_summary.find_logs(directory)
        self.assertEqual((found, note), (directory, ""))
        self.assertEqual(names, ["headless.prev.log", "headless.log", "measure.log"])

    def test_a_run_folder_is_searched_one_level_down_for_jit(self):
        logs(self.root, "run/interpreter", native_log="[1] a: b=1\n")
        jit = logs(self.root, "run/jit", native_log="[1] a: b=1\n", measure_log="")
        found, names, note = session_summary.find_logs(self.root / "run")
        self.assertEqual((found, names), (jit, ["native.log", "measure.log"]))
        self.assertIn("jit chosen of 2", note)
        self.assertIn("interpreter", note)

    def test_jit_is_chosen_even_when_a_later_folder_exists(self):
        jit = logs(self.root, "run/jit", native_log="[1] a: b=1\n")
        logs(self.root, "run/zzz", native_log="[1] a: b=1\n")
        found, _, note = session_summary.find_logs(self.root / "run")
        self.assertEqual(found, jit)
        self.assertEqual(note, "jit chosen of 2 folders with logs: jit, zzz")

    def test_the_newest_dated_folder_of_a_fetch_is_used(self):
        logs(self.root, "fetch/20261209-101010", headless_log="[1] a: b=1\n")
        newest = logs(self.root, "fetch/20261210-090000-2", headless_log="[1] a: b=1\n")
        (self.root / "fetch" / "20261211-empty").mkdir()
        found, _, note = session_summary.find_logs(self.root / "fetch")
        self.assertEqual(found, newest)
        self.assertIn("20261210-090000-2 chosen of 2", note)

    def test_one_folder_with_logs_is_taken_without_a_note(self):
        only = logs(self.root, "fetch/20261209-101010", headless_log="[1] a: b=1\n")
        self.assertEqual(session_summary.find_logs(self.root / "fetch"), (only, ["headless.log"], ""))

    def test_a_directory_without_logs_is_an_error_that_names_what_was_sought(self):
        (self.root / "empty").mkdir()
        with self.assertRaises(session_summary.SummaryError) as caught:
            session_summary.find_logs(self.root / "empty")
        self.assertEqual(str(caught.exception), f"{self.root / 'empty'}: no log files (looked for headless.prev.log, "
                                                f"headless.log, native.log, measure.log, here and one level down)")

    def test_a_missing_path_is_an_error(self):
        with self.assertRaises(session_summary.SummaryError) as caught:
            session_summary.find_logs(self.root / "nothing")
        self.assertEqual(str(caught.exception), f"{self.root / 'nothing'}: no such directory")

    def test_a_single_file_is_a_session_of_its_own(self):
        directory = logs(self.root, "one", native_log="[1] build: abc 3dsx\n", measure_log="[2] a: b=1\n")
        found, names, _ = session_summary.find_logs(directory / "native.log")
        self.assertEqual((found, names), (directory, ["native.log"]))
        session = session_summary.read_session(directory / "native.log")
        self.assertEqual([entry.text for entry in session.entries], ["build: abc 3dsx"])


class ReadSessionTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)

    def texts(self, session):
        return [(entry.stamp, entry.text) for entry in session.entries]

    def test_the_previous_generation_comes_first(self):
        directory = logs(self.root, "d", headless_log="[30] c: x=3\n[40] d: x=4\n", headless__log="[10] a: x=1\n[20] b: x=2\n")
        session = session_summary.read_session(directory)
        self.assertEqual(self.texts(session), [(10, "a: x=1"), (20, "b: x=2"), (30, "c: x=3"), (40, "d: x=4")])
        self.assertEqual(session.files, ["headless.prev.log", "headless.log"])

    def test_a_current_log_alone_is_enough(self):
        directory = logs(self.root, "d", headless_log="[30] c: x=3\n")
        self.assertEqual(self.texts(session_summary.read_session(directory)), [(30, "c: x=3")])

    def test_the_emulator_log_is_the_main_log_and_the_headless_logs_win_when_both_exist(self):
        both = logs(self.root, "both", native_log="[1] a: x=1\n", headless_log="[2] b: x=2\n")
        self.assertEqual(self.texts(session_summary.read_session(both)), [(2, "b: x=2")])
        native = logs(self.root, "native", native_log="[1] a: x=1\n")
        self.assertEqual(self.texts(session_summary.read_session(native)), [(1, "a: x=1")])

    def test_a_measure_line_that_the_main_log_holds_counts_once(self):
        directory = logs(self.root, "d", native_log="[1] build: a 3dsx\n[2] x: y=1\n[3] test switch: player control\n",
                         measure_log="[1] build: a 3dsx\n[3] test switch: player control\n")
        self.assertEqual(self.texts(session_summary.read_session(directory)),
                         [(1, "build: a 3dsx"), (2, "x: y=1"), (3, "test switch: player control")])

    def test_a_measure_line_the_main_log_lost_is_added_in_stamp_order(self):
        directory = logs(self.root, "d", headless_log="[20] x: y=1\n", measure_log="[10] build: a 3dsx\n[15] snap: a\n")
        self.assertEqual(self.texts(session_summary.read_session(directory)),
                         [(10, "build: a 3dsx"), (15, "snap: a"), (20, "x: y=1")])

    def test_a_line_repeated_in_the_main_log_stays_repeated(self):
        directory = logs(self.root, "d", native_log="[5] x: y=1\n[5] x: y=1\n", measure_log="[5] x: y=1\n")
        self.assertEqual(len(session_summary.read_session(directory).entries), 2)

    def test_a_file_with_any_name_is_the_main_log(self):
        directory = logs(self.root, "d", other_log="[1] build: a 3dsx\n", measure_log="[9] x: y=1\n")
        session = session_summary.read_session(directory / "other.log")
        self.assertEqual((self.texts(session), session.files), ([(1, "build: a 3dsx")], ["other.log"]))

    def test_a_measure_log_named_as_a_file_is_the_whole_session(self):
        directory = logs(self.root, "d", native_log="[1] build: a 3dsx\n", measure_log="[9] x: y=1\n")
        session = session_summary.read_session(directory / "measure.log")
        self.assertEqual((self.texts(session), session.files), ([(9, "x: y=1")], ["measure.log"]))

    def test_a_line_twice_in_measure_log_and_once_in_the_main_log_leaves_one_more(self):
        directory = logs(self.root, "d", native_log="[5] x: y=1\n", measure_log="[5] x: y=1\n[5] x: y=1\n")
        self.assertEqual(len(session_summary.read_session(directory).entries), 2)

    def test_measure_log_alone_is_a_session(self):
        directory = logs(self.root, "d", measure_log="[1] build: a 3dsx\n")
        session = session_summary.read_session(directory)
        self.assertEqual(self.texts(session), [(1, "build: a 3dsx")])
        self.assertEqual(session.files, ["measure.log"])

    def test_lines_without_a_stamp_are_counted_and_blank_lines_are_not(self):
        directory = logs(self.root, "d", native_log="[1] a: x=1\n\nlost line\r\n[2] b: x=2\r\n[x] bad\n")
        session = session_summary.read_session(directory)
        self.assertEqual(self.texts(session), [(1, "a: x=1"), (2, "b: x=2")])
        self.assertEqual(session.unparsed, 2)

    def test_bytes_that_are_not_text_do_not_stop_the_read(self):
        directory = self.root / "d"
        directory.mkdir()
        (directory / "native.log").write_bytes(b"[1] a: x=1\n[2] b: \xff\xfe y=2\n")
        self.assertEqual(len(session_summary.read_session(directory).entries), 2)


class TourTests(unittest.TestCase):
    """The tour sample, as a run folder of the emulator."""

    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        cls.session, cls.sections = sections_of(SAMPLES / "tour" / "jit")

    @classmethod
    def tearDownClass(cls):
        cls.temp.cleanup()

    def row(self, title, label):
        return self.sections[title][label]

    def test_the_session_block(self):
        self.assertEqual(self.row("Session", "log files").text, "native.log, measure.log")
        self.assertEqual(self.row("Session", "log lines").value, len(TOUR.splitlines()) + 1)
        self.assertEqual(self.row("Session", "start to player control").text, "89.4 s")
        self.assertEqual(self.row("Session", "log rotations").value, 1)
        self.assertTrue(self.row("Session", "exit").missing)
        self.assertEqual(self.row("Session", "exit").shown(), "absent (no exit requested line)")

    def test_build_and_grant(self):
        title = "Build, memory grant and SETUP"
        self.assertEqual(self.row(title, "build").text, "5ccd6f5e4 3dsx")
        self.assertEqual(self.row(title, "memory grant").text, "full, 117,664 of 126,976 KiB")
        self.assertEqual(self.row(title, "memory grant").value, 117664)
        for label, kib in (("required", 70656), ("heap", 56224), ("linear", 61440), ("texture pool", 32768),
                           ("streaming pool", 20480), ("forced", 0)):
            self.assertEqual(self.row(title, f"  {label}").value, kib, label)

    def test_setup_verdict_follows_the_page_colours(self):
        title = "Build, memory grant and SETUP"
        self.assertEqual(self.row(title, "SETUP memory").text, "ok: grant mode full")
        self.assertEqual(self.row(title, "SETUP thread").text, "ok: all 4 on core 2")
        self.assertEqual(self.row(title, "SETUP result").text, "PASS")
        page = self.row(title, "SETUP page rows")
        self.assertEqual(page.shown(), "absent (no screen: SETUP lines; the log chord was not used)")

    def test_threads(self):
        title = "Thread cores"
        mixer = self.row(title, "mixer")
        self.assertEqual(mixer.text, "core 2 priority 0x2f; busy 126.2 ms/s mean, 155.8 max; wakes 58.2/s")
        self.assertEqual(mixer.value, 126162.0)
        self.assertEqual(self.row(title, "reader").text, "core 2 priority 0x2f; busy 193.0 ms/s mean, 307.1 max; wakes 12.4/s")
        self.assertEqual(self.row(title, "stream").text, "core 2 priority 0x31; busy 0.0 ms/s mean, 0.1 max; wakes 9.4/s")
        self.assertEqual(self.row(title, "skin").text, "core 2 priority 0x30; busy 63.0 ms/s mean, 110.4 max; wakes 78.0/s")

    def test_texture_cache(self):
        title = "Texture cache"
        self.assertEqual(self.row(title, "state").text, "open: 64 sections, 3654 slots")
        self.assertEqual(self.row(title, "  format").text, "2.0.0, conversion 2.0.0")
        self.assertEqual(self.row(title, "image").text, "image=5")
        self.assertEqual(self.row(title, "directories").text, "hit 3,589, fallback 0, largest 1,263")
        self.assertEqual(self.row(title, "  img hits").value, 3589)
        self.assertEqual(self.row(title, "  loose hits").value, 11)
        self.assertEqual(self.row(title, "  textures from cache").value, 4746)
        self.assertEqual(self.row(title, "  cache KiB").value, 73212)
        self.assertEqual(self.row(title, "  decoded").value, 53)
        self.assertEqual(self.row(title, "fallback lines").value, 0)
        self.assertEqual(self.row(title, "generator rate").text, "absent")
        self.assertEqual(self.row(title, "generator stages").shown(), "absent (no texcache stage line)")

    def test_no_benchmark_and_no_load_totals_are_reported_absent(self):
        bench = self.row("Encoder benchmark", "etc1 bench")
        self.assertEqual(bench.shown(), "absent (no etc1 bench line; the etc1-bench marker was not set)")
        load = self.row("Load totals", "load totals")
        self.assertEqual(load.shown(), "absent (no startup stage or total line)")

    def test_frame_windows(self):
        title = "Frame windows"
        self.assertEqual(self.row(title, "windows").value, 4)
        self.assertEqual(self.row(title, "frames").value, 985)
        self.assertEqual(self.row(title, "frame ms mean").text, "109.33")
        self.assertEqual(self.row(title, "update ms mean").text, "46.07")
        self.assertEqual(self.row(title, "fps mean").text, "25.6")
        windows = session_summary.windows_of(self.session, "counters")
        self.assertEqual([w.ordinal for w in windows], [1, 2, 3, 4])
        self.assertEqual([(w.n, w.frame, w.frame_max, w.slow, w.heap_min, w.linear_min) for w in windows],
                         [(125, 605080, 29969970, 6, 21650, 42979), (260, 46601, 2579799, 2, 16492, 31181),
                          (300, 33233, 36780, 0, 13982, 24921), (300, 33237, 43452, 0, 13286, 16260)])
        self.assertEqual(windows[0].pos, "2489,-1667,13")
        self.assertAlmostEqual(windows[0].at, (windows[0].stamp - self.session.first_stamp()) / 1000.0)

    def test_long_frames(self):
        title = "Long frames"
        self.assertEqual(self.row(title, "frames of 500 ms or more").value, 8)
        self.assertEqual(self.row(title, "worst frame ms").text.split(" (")[0], "29,970.0")
        self.assertTrue(self.row(title, "worst frame ms").text.endswith("(window 1, at 81 s)"))
        self.assertTrue(self.row(title, "worst frame ms after window 1").text.startswith("2,579.8 (window 2"))
        self.assertEqual(self.row(title, "frames of 66 ms or more").value, 13)
        self.assertEqual(self.row(title, "p99 ms, worst window").text, "402.0")
        self.assertEqual(self.row(title, "p50 ms, worst window").text, "34.0")
        self.assertEqual(self.row(title, "frames <=34 ms").text, "92.18 % (908)")
        self.assertEqual(self.row(title, "frames <=50 ms").text, "6.50 % (64)")
        self.assertEqual(self.row(title, "frames >200 ms").text, "0.91 % (9)")
        self.assertEqual(self.row(title, "stream slow lines").value, 4)
        self.assertTrue(self.row(title, "  slowest 1").text.startswith("2579.7 ms at "))
        self.assertEqual(self.row(title, "  slowest 4").value, 122.1)
        self.assertNotIn("  slowest 5", self.sections[title])

    def test_memory_lows(self):
        title = "Memory lows"
        self.assertEqual(self.row(title, "heap free low (per window)").text, "13,286 KiB (window 4, at 324 s)")
        self.assertEqual(self.row(title, "heap free low (per window)").value, 13286)
        self.assertEqual(self.row(title, "linear free low (per window)").text, "16,260 KiB (window 4, at 324 s)")
        self.assertEqual(self.row(title, "heap high water").text, "41,048 KiB of 49,152 KiB")
        self.assertEqual(self.row(title, "streaming resident high water").text, "17,386 KiB of 20,480 KiB")
        self.assertEqual(self.row(title, "texture high water").value, 27204096)
        self.assertEqual(self.row(title, "decoder high water").text, "311 KiB of 4,096 KiB")
        self.assertEqual(self.row(title, "worker stacks high water").text, "288 KiB of 512 KiB")
        self.assertEqual(self.row(title, "linear free low (snapshots)").value, 26046464)
        self.assertEqual(self.row(title, "heap allocations failed").value, 0)

    def test_refusals(self):
        title = "Refusals"
        for label in ("streaming rejected", "decoder rejected", "scene draws rejected", "linear rejected", "im2d refused",
                      "texture linear refused", "gx draws dropped", "texture degraded events", "skin jobs missed",
                      "skin mismatches"):
            self.assertEqual(self.row(title, label).value, 0, label)
        self.assertEqual(self.row(title, "textures degraded").text, "0 (0 KiB)")
        self.assertEqual(self.row(title, "missing models").value, 278)
        self.assertEqual(self.row(title, "substituted textures").value, 0)

    def test_faults_and_warnings_are_told_apart(self):
        title = "Faults"
        self.assertEqual(self.row(title, "faults").value, 1)
        self.assertEqual(self.row(title, "  audio ndspInit").text,
                         "1 x result 0xD880A7FA (level 27 permanent, summary 4 not found, module 41, description 1018) "
                         "path=ndsp")
        self.assertEqual(self.row(title, "warnings (file open, errno 2)").value, 5)
        self.assertEqual(self.row(title, "  missing sdmc:/3ds/gtasa/user\\GTASAsf2.b").text, "1 x")
        self.assertEqual(self.row(title, "  more missing files").text, "2")
        self.assertEqual(self.row(title, "failure lines suppressed").text, "no")

    def test_switches(self):
        title = "Switches"
        self.assertEqual(self.row(title, "test switch new game").text, "set")
        self.assertEqual(self.row(title, "test switch skipped cutscene: PROLOG1").text, "set")
        self.assertNotIn("test switch player control", self.sections[title])
        self.assertEqual(self.row(title, "draw distance").text, "1.000 default")
        self.assertEqual(self.row(title, "vehicle lod").text, "0.536 default")

    def test_the_page_names_every_part_and_the_table(self):
        code, page, error = run_main(self.session.source)
        self.assertEqual((code, error), (0, ""))
        for title in ("Session", "Build, memory grant and SETUP", "Thread cores", "Texture cache", "Encoder benchmark",
                      "Load totals", "Frame windows", "Long frames", "Memory lows", "Refusals", "Failed conversions",
                      "Faults", "Switches"):
            self.assertIn(f"-- {title} --", page)
        self.assertIn("windows (ms per frame; heapMin and linMin in KiB)", page)
        lines = page.splitlines()
        row = lines[next(n for n, line in enumerate(lines) if line.split()[:2] == ["#", "at"]) + 1].split()
        self.assertEqual(row[:7], ["1", "81", "125", "605.1", "29,970.0", "13.5", "263.2"])
        self.assertEqual(row[-3:], ["21,650", "42,979", "2489,-1667,13"])
        self.assertIn("absent (no etc1 bench line; the etc1-bench marker was not set)", page)


class BenchTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        cls.session, cls.sections = sections_of(SAMPLES / "bench" / "jit")

    @classmethod
    def tearDownClass(cls):
        cls.temp.cleanup()

    def test_the_benchmark_lines_are_rows_by_name(self):
        rows = self.sections["Encoder benchmark"]
        self.assertEqual(list(rows), ["bench calibration", "bench read", "bench fast none", "bench fast worst",
                                      "bench fast all", "bench fast worst near", "bench rg_etc1 low",
                                      "bench rg_etc1 medium", "bench done"])
        self.assertEqual(rows["bench read"].text, "MB/s=5.30 ms=3311")
        self.assertEqual(rows["bench read"].value, 5.30)
        self.assertEqual(rows["bench fast worst"].text, "Mpx/s=0.300 ms=3386 crc=ab43f08e")
        self.assertEqual(rows["bench fast worst"].value, 0.300)
        self.assertEqual(rows["bench fast worst near"].text, "Mpx/s=0.348 ms=2918 crc=fc68ab54")
        self.assertEqual(rows["bench rg_etc1 medium"].value, 0.006)
        self.assertEqual(rows["bench calibration"].text, "instructions=20000000 ticks=20068049")
        self.assertEqual(rows["bench done"].text, "ms=26235")
        self.assertIsNone(rows["bench done"].value)

    def test_the_marker_is_a_switch_and_the_run_has_no_cache_line(self):
        self.assertEqual(self.sections["Switches"]["test switch etc1 bench"].text, "set")
        state = self.sections["Texture cache"]["state"]
        self.assertEqual(state.shown(), "absent (no texcache open or unavailable line)")
        self.assertTrue(self.sections["Texture cache"]["totals"].missing)

    def test_a_repeated_line_name_gets_a_number(self):
        directory = logs(self.temp.name, "twice", native_log="[1] etc1 bench: fast worst Mpx=1 ms=2 Mpx/s=0.5 crc=a1\n"
                                                              "[2] etc1 bench: fast worst Mpx=1 ms=4 Mpx/s=0.25 crc=a1\n")
        _, sections = sections_of(directory)
        self.assertEqual(list(sections["Encoder benchmark"]), ["bench fast worst", "bench fast worst #2"])
        self.assertEqual(sections["Encoder benchmark"]["bench fast worst #2"].value, 0.25)

    def test_a_bench_that_found_no_sample_is_shown_as_it_was_written(self):
        directory = logs(self.temp.name, "nosample", native_log="[1] etc1 bench: no sample: blocks=0 of 0\n")
        _, sections = sections_of(directory)
        row = sections["Encoder benchmark"]["bench no sample"]
        self.assertEqual(row.text, "blocks=0 of 0")


class NoCacheTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        cls.session, cls.sections = sections_of(SAMPLES / "nocache" / "jit")

    @classmethod
    def tearDownClass(cls):
        cls.temp.cleanup()

    def test_the_cache_is_unavailable_and_says_why(self):
        rows = self.sections["Texture cache"]
        self.assertEqual(rows["state"].text, "unavailable: texcache-off switch; textures decode")
        self.assertNotIn("  format", rows)

    def test_the_kinds_that_need_a_cache_are_absent_and_the_totals_count_decoded_textures(self):
        rows = self.sections["Texture cache"]
        for label in ("image", "directories", "generator rate", "generator stages"):
            self.assertTrue(rows[label].missing, label)
        self.assertEqual(rows["fallback lines"].value, 0)
        self.assertEqual(rows["  textures from cache"].value, 0)
        self.assertEqual(rows["  img hits"].value, 0)
        self.assertEqual(rows["  decoded"].value, 114)

    def test_the_switch_is_named(self):
        self.assertEqual(self.sections["Switches"]["texcache-off"].text, "set")

    def test_a_run_to_the_front_end_has_no_windows(self):
        rows = self.sections["Frame windows"]
        self.assertEqual(rows["counters"].shown(), "absent (no counters line)")
        self.assertNotIn("windows", rows)
        self.assertEqual(self.sections["Long frames"]["counters"].shown(), "absent (no counters line)")
        self.assertTrue(self.sections["Memory lows"]["heap free low (per window)"].missing)
        self.assertTrue(self.sections["Memory lows"]["linear free low (per window)"].missing)

    def test_the_page_prints_no_table_for_no_windows(self):
        code, page, _ = run_main(self.session.source)
        self.assertEqual(code, 0)
        self.assertNotIn("windows (ms per frame", page)
        self.assertIn("unavailable: texcache-off switch; textures decode", page)


class SyntheticTests(unittest.TestCase):
    """Kinds the local runs do not hold; the lines are written as the sources format them."""

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)

    def sections(self, text, **files):
        _, sections = sections_of(logs(self.root, "run", headless_log=text, **files))
        return sections

    def test_setup_page_rows_of_the_last_write_are_printed(self):
        rows = self.sections(SETUP_PAGE_OLD + SETUP_PAGE)["Build, memory grant and SETUP"]
        self.assertEqual(rows["  page build"].text, "5ccd6f5e4 3dsx")
        self.assertEqual(rows["  page memory"].text, "full, 117664 of 126976 KiB")
        self.assertEqual(rows["  page heap"].text, "n/a")
        self.assertEqual(rows["  page keys"].text, "Sel+Right page, Sel+Left log")
        self.assertNotIn("SETUP page rows", rows)
        self.assertNotIn("  page stale", rows)
        self.assertEqual([label for label in rows if label.startswith("  page")],
                         ["  page build", "  page memory", "  page heap", "  page thread", "  page keys"])

    def test_setup_rows_before_any_write_marker_are_used_when_there_is_none(self):
        rows = self.sections(SETUP_PAGE_OLD.split("\n")[0] + "\n")["Build, memory grant and SETUP"]
        self.assertEqual(rows["  page stale"].text, "old")

    def grant(self, mode):
        return ("[1] memory grant: limit=126976 KiB used=9312 KiB granted=100000 KiB memtype=6 region=98304 KiB "
                f"mode={mode} required=70656 KiB heap=56224 KiB linear=61440 KiB forced=0 KiB texturePool=32768 KiB "
                "streaming=20480 KiB\n")

    def test_a_reduced_grant_warns_and_any_other_mode_fails(self):
        title = "Build, memory grant and SETUP"
        rows = self.sections(self.grant("reduced"))[title]
        self.assertEqual((rows["SETUP memory"].text, rows["SETUP result"].text), ("warn: grant mode reduced", "WARN"))
        rows = self.sections(self.grant("insufficient"))[title]
        self.assertEqual((rows["SETUP memory"].text, rows["SETUP result"].text),
                         ("fail: grant mode insufficient", "FAIL"))
        self.assertEqual(rows["memory grant"].text, "insufficient, 100,000 of 126,976 KiB")

    def test_the_result_is_absent_without_a_grant_or_a_thread(self):
        rows = self.sections("[1] build: abc 3dsx\n")["Build, memory grant and SETUP"]
        self.assertEqual(rows["SETUP result"].text, "absent")
        self.assertEqual(rows["memory grant"].shown(), "absent (no memory grant line)")
        self.assertEqual(rows["SETUP thread"].text, "absent (no thread lines)")

    def test_a_thread_off_core_2_warns_and_one_not_started_is_a_fault(self):
        text = (self.grant("full") + "[2] thread: mixer on core 2 priority 0x2f\n"
                "[3] thread: reader on core 0 priority 0x3f, core0-only test switch\n"
                "[4] thread: skin not started, core 2 refused\n")
        sections = self.sections(text)
        rows = sections["Build, memory grant and SETUP"]
        self.assertEqual(rows["SETUP thread"].text, "warn: not on core 2: reader, skin")
        self.assertEqual(rows["SETUP result"].text, "WARN")
        threads = sections["Thread cores"]
        self.assertEqual(threads["reader"].text, "core 0 priority 0x3f, core0-only test switch; no threads line")
        self.assertEqual(threads["skin"].text, "not started, core 2 refused; no threads line")
        faults = sections["Faults"]
        self.assertEqual(faults["faults"].value, 1)
        self.assertEqual(faults["  thread not started"].text, "skin")

    def test_load_totals_are_read_by_key(self):
        rows = self.sections(STARTUP)["Load totals"]
        self.assertEqual(list(rows), ["stage gta3.img", "stage models", "total all"])
        self.assertEqual(rows["stage gta3.img"].text, "ms=1200 card=800 reads=40/512K/700 opens=12/90 cpu=300 bg=0")
        self.assertEqual(rows["total all"].value, 9000)

    def test_a_key_the_load_lines_gain_does_no_harm(self):
        rows = self.sections("[1] startup total: -1 ms=5 newkey=7 all\n")["Load totals"]
        self.assertEqual(rows["total all"].text, "ms=5")
        rows = self.sections("[1] startup total: -1 newkey=7 other=8 all\n")["Load totals"]
        self.assertEqual(rows["total all"].text, "newkey=7 other=8")

    def test_the_start_up_line_and_a_failure_are_not_load_totals(self):
        rows = self.sections("[1] startup: native citro3d\n[2] startup failed: data directory\n")["Load totals"]
        self.assertEqual(list(rows), ["load totals"])

    def test_generator_lines_are_listed(self):
        rows = self.sections(RATE)["Texture cache"]
        self.assertEqual(rows["generator rate 1"].text, "dictionaries=87 Mpx/s=1.20 cores=2")
        self.assertEqual(rows["generator rate 1"].value, 1.2)
        self.assertEqual(rows["generator stage 1"].text, "stage: convert dictionaries=87 ms=800")
        self.assertNotIn("generator rate", rows)

    def test_texture_cache_state_unavailable_variants(self):
        rows = self.sections("[1] texcache unavailable: open failed errno=2\n[2] texcache image unavailable: no free "
                             "streaming image; IMG dictionaries decode\n")["Texture cache"]
        self.assertEqual(rows["state"].text, "unavailable: open failed errno=2")
        self.assertEqual(rows["image"].text, "unavailable: no free streaming image; IMG dictionaries decode")

    def test_faults_are_grouped_and_a_missing_file_is_a_warning(self):
        rows = self.sections(FAILURES)["Faults"]
        self.assertEqual(rows["faults"].value, 5)
        self.assertEqual(rows["  cd read"].text, "2 x errno=5 path=models\\gta3.img")
        self.assertEqual(rows["  persistence flush"].text, "1 x errno=28 path=sdmc:/3ds/gtasa/user/GTASAsf1.b")
        self.assertEqual(rows["  file open"].text, "1 x errno=13 path=sdmc:/3ds/gtasa/user/GTASAsf2.b")
        self.assertEqual(rows["  startup failed"].text, "data directory")
        self.assertEqual(rows["failure lines suppressed"].text, "yes")
        self.assertEqual(rows["warnings (file open, errno 2)"].value, 2)
        self.assertEqual(rows["  missing gta3.ini"].text, "2 x")

    def test_a_negative_errno_fault_is_grouped_and_decoded(self):
        rows = self.sections("[1] file open failed errno=-664779156 path=data\\script\\main.scm\n"
                             "[2] file open failed errno=-664779156 path=data\\script\\main.scm\n")["Faults"]
        self.assertEqual(rows["faults"].value, 2)
        self.assertTrue(rows["  file open"].text.startswith("2 x result 0xD860466C"))
        self.assertEqual(rows["  file open"].text,
                         "2 x result 0xD860466C (level 27 permanent, summary 3 out of resource, module 17 FS, "
                         "description 620) path=data\\script\\main.scm")

    def test_a_positive_errno_fault_keeps_its_text(self):
        rows = self.sections("[1] file open failed errno=5 path=data\\script\\main.scm\n")["Faults"]
        self.assertEqual(rows["  file open"].text, "1 x errno=5 path=data\\script\\main.scm")

    def test_only_the_first_fault_kinds_get_a_row(self):
        lines = "".join(f"[{n}] op{n} failed errno=5 path=p\n" for n in range(1, 13))
        rows = self.sections(lines)["Faults"]
        self.assertEqual(rows["faults"].value, 12)
        self.assertEqual(sum(1 for label in rows if label.startswith("  op")), 8)
        self.assertEqual(rows["  more kinds"].text, "4")

    def test_a_run_with_no_failure_has_zero_faults(self):
        rows = self.sections("[1] build: a 3dsx\n")["Faults"]
        self.assertEqual((rows["faults"].value, rows["warnings (file open, errno 2)"].value), (0, 0))

    def test_a_dump_of_this_title_marks_the_missing_exit_as_a_fault(self):
        directory = logs(self.root, "dump", headless_log="[1] startup: x\n")
        dump_page(directory)
        _, sections = sections_of(directory)
        self.assertEqual(sections["Session"]["exit"].text,
                         "absent (no exit requested line); ended by a fault, crash_dump_00000002.dmp")
        faults = sections["Faults"]
        self.assertEqual(faults["fault dumps"].value, 1)
        self.assertEqual(faults["  crash_dump_00000002.dmp"].text,
                         "data abort, fault address 0x000001DE (read), pc 0x00001010 crash | game.c:10")

    def test_an_exit_line_wins_over_a_dump_page(self):
        directory = logs(self.root, "exit", headless_log="[1] startup: x\n[2] exit requested: Home\n")
        dump_page(directory)
        _, sections = sections_of(directory)
        self.assertEqual(sections["Session"]["exit"].text, "Home")
        self.assertEqual(sections["Faults"]["fault dumps"].value, 1)

    def test_a_dump_of_another_process_does_not_mark_the_exit(self):
        directory = logs(self.root, "other", headless_log="[1] startup: x\n")
        dump_page(directory, "crash_dump_00000003.dmp", OTHER_DUMP_PAGE)
        _, sections = sections_of(directory)
        self.assertEqual(sections["Session"]["exit"].shown(), "absent (no exit requested line)")
        faults = sections["Faults"]
        self.assertEqual(faults["fault dumps"].value, 1)
        self.assertEqual(faults["  crash_dump_00000003.dmp"].text, "other process other")

    def test_a_folder_without_dumps_names_the_absent_directory(self):
        rows = self.sections("[1] startup: x\n")["Faults"]
        self.assertEqual(rows["fault dumps"].shown(), "absent (no dumps directory)")

    def test_lines_without_a_stamp_show_in_the_session_block_only_when_there_are_some(self):
        rows = self.sections("[1] startup: x\nlost\n[2] startup: y\n")["Session"]
        self.assertEqual((rows["lines without a stamp"].text, rows["lines without a stamp"].value), ("1", 1))
        self.assertNotIn("lines without a stamp", self.sections("[1] startup: x\n")["Session"])

    def test_no_test_switch_line_is_reported_absent_and_a_present_one_is_not(self):
        rows = self.sections("[1] build: a 3dsx\n")["Switches"]
        self.assertEqual(rows["test switches"].shown(), "absent (no test switch line besides player control)")
        rows = self.sections("[1] test switch: player control\n")["Switches"]
        self.assertTrue(rows["test switches"].missing)
        rows = self.sections("[1] test switch: flush explicit\n")["Switches"]
        self.assertNotIn("test switches", rows)
        self.assertEqual(rows["test switch flush explicit"].text, "set")

    def test_a_switch_set_twice_says_so(self):
        rows = self.sections("[1] test switch: flush explicit\n[2] test switch: flush explicit\n")["Switches"]
        self.assertEqual(rows["test switch flush explicit"].text, "set 2 times")

    def test_exit_reason_and_rotations(self):
        rows = self.sections("[1] startup: x\n[5] log rotated: worker=1us\n[9] exit requested: script end\n"
                             "[12] log rotated: worker=1us\n")["Session"]
        self.assertEqual(rows["exit"].text, "script end")
        self.assertEqual(rows["log rotations"].value, 2)
        self.assertEqual(rows["span"].text, "0.0 s")
        self.assertEqual(rows["start to player control"].shown(), "absent (no test switch: player control line)")

    def test_time_to_control_counts_from_the_start_line(self):
        rows = self.sections("[1000] build: a 3dsx\n[2000] startup: x\n[12500] test switch: player control\n")["Session"]
        self.assertEqual(rows["start to player control"].text, "10.5 s")
        self.assertEqual(rows["start to player control"].value, 10500)
        rows = self.sections("[1000] build: a 3dsx\n[12500] test switch: player control\n")["Session"]
        self.assertEqual(rows["start to player control"].text, "11.5 s")

    def test_refusals_are_summed_or_taken_at_their_highest(self):
        text = ("[1] memory streaming: texcache resident=1 residentHW=1/9 buffers=1 buffersHW=1/9 rejected=3\n"
                "[2] memory streaming: texcache resident=1 residentHW=1/9 buffers=1 buffersHW=1/9 rejected=7\n"
                "[3] memory decoder: texcache decoder=1 decoderHW=1/9 rejected=2 stack=1\n"
                "[4] renderer: scene draws=1 vertices=1 indices=1 white=0 rejected=4 offscreen=1 gx=1\n"
                "[5] renderer: scene draws=1 vertices=1 indices=1 white=0 rejected=5 offscreen=1 gx=1\n"
                "[6] renderer: linear largestMesh=1 largestTexture=1 frameMeshes=1 room=1 texLinear=6 rejected=8 "
                "im2dRefused=9\n"
                "[7] renderer: gx frames=1 last=1 peak=1/2 dropped=11\n"
                "[8] memory renderer: texcache texture=1 textureHW=1/9 queued=0 degraded=12/2048 vram=0\n"
                "[9] texture degraded: grass 64x64; total 12 textures, 2 KiB refused\n"
                "[10] counters pools: texture=1/2 queued=0 streaming=1/2 substituted=13 removed=14/4096 "
                "reloaded=1/1 reloadedTxd=1/1 missing=15 slow66=3\n"
                "[11] skin jobs: frames=1 jobs=1 inline=0 unused=0 missed=16 waitUs=0 mismatches=17\n"
                "[12] skin jobs: frames=1 jobs=1 inline=0 unused=0 missed=1 waitUs=0 mismatches=17\n")
        rows = self.sections(text)["Refusals"]
        expected = {"streaming rejected": 7, "decoder rejected": 2, "scene draws rejected": 9, "linear rejected": 8,
                    "im2d refused": 9, "texture linear refused": 6, "gx draws dropped": 11, "textures degraded": 12,
                    "texture degraded events": 1, "substituted textures": 13, "missing models": 15,
                    "removed for memory": 14, "skin jobs missed": 17, "skin mismatches": 17}
        self.assertEqual({label: rows[label].value for label in expected}, expected)
        self.assertEqual(rows["textures degraded"].text, "12 (2 KiB)")
        self.assertEqual(rows["removed for memory"].text, "14 (4,096 KiB)")

    def test_failed_conversions_count_distinct_resources_and_the_largest_counts(self):
        rows = self.sections(CONVERSION_FAILURES)["Failed conversions"]
        expected = {"failures": 7, "resources named": 4, "models": 2, "texture dictionaries": 1, "other kinds": 1,
                    "dictionary not loaded": 1, "most failures of one resource": 4}
        self.assertEqual(list(rows), list(expected))
        self.assertEqual({label: rows[label].value for label in expected}, expected)
        self.assertEqual({label: rows[label].text for label in expected},
                         {label: str(value) for label, value in expected.items()})

    def test_failed_conversions_split_by_path_and_sum_the_model_kib(self):
        rows = self.sections(CONVERSION_PATHS)["Failed conversions"]
        self.assertEqual(rows["  kind 0 txd"].value, 2)
        self.assertEqual(rows["  kind 4 unused"].value, 1)
        self.assertEqual(rows["  kind 4 parent"].value, 1)
        self.assertEqual(list(rows)[-4:], ["  kind 0 txd", "  kind 4 parent", "  kind 4 unused", "model KiB read again"])
        self.assertEqual(rows["model KiB read again"].text, "32 KiB")

    def test_failed_conversions_are_absent_without_their_log_line(self):
        rows = self.sections("[1] build: a 3dsx\n")["Failed conversions"]
        self.assertEqual(list(rows), ["failures"])
        self.assertEqual(rows["failures"].shown(), "absent (no stream convert failed line)")

    def test_the_frame_ranges_are_shares_of_all_the_frames(self):
        text = ("[1] stream frames: frames=100 p50=34000 p95=40000 p99=70000 ranges=90/5/3/2/0/0 slow=2\n"
                "[2] stream frames: frames=100 p50=34000 p95=36000 p99=90000 ranges=90/5/0/0/0/5 slow=5\n")
        rows = self.sections(text)["Long frames"]
        self.assertEqual(rows["frames <=34 ms"].value, 90.0)
        self.assertEqual(rows["frames <=50 ms"].text, "5.00 % (10)")
        self.assertEqual(rows["frames <=66 ms"].text, "1.50 % (3)")
        self.assertEqual(rows["frames <=100 ms"].value, 1.0)
        self.assertEqual(rows["frames >200 ms"].text, "2.50 % (5)")
        self.assertEqual(rows["p99 ms, worst window"].value, 90000)
        self.assertEqual(rows["p95 ms, worst window"].text, "40.0")
        self.assertEqual(rows["p50 ms, worst window"].value, 34000)

    def test_the_five_slowest_explained_frames_are_listed_with_their_cause(self):
        lines = "".join(f"[{1000 * n}] stream slow: frame={n * 100}.5 update=1 render=1 end=1 convert=2x{n}.0 "
                         f"max=1.0/txd inst=0x0.0 evict=0.0 sync={n}.0 tex={n}.5 req={n} oldest=0\n" for n in (3, 9, 1, 7, 5, 2, 8))
        rows = self.sections("[0] startup: x\n" + lines)["Long frames"]
        self.assertEqual([rows[f"  slowest {n}"].value for n in range(1, 6)], [900.5, 800.5, 700.5, 500.5, 300.5])
        self.assertEqual(rows["  slowest 1"].text, "900.5 ms at 9.0 s; convert=2x9.0 sync=9.0 tex=9.5 req=9")
        self.assertEqual(rows["stream slow lines"].value, 7)
        self.assertNotIn("  slowest 6", rows)

    def test_windows_are_weighted_by_their_frames(self):
        text = "\n".join([window(100, 30000, 33.3, at=1000), window(300, 50000, 20.0, at=2000)]) + "\n"
        rows = self.sections(text)["Frame windows"]
        self.assertEqual(rows["windows"].value, 2)
        self.assertEqual(rows["frames"].value, 400)
        self.assertEqual(rows["frame ms mean"].text, "45.00")
        self.assertAlmostEqual(rows["fps mean"].value, 23.325)

    def test_gpu_means_and_window_columns(self):
        text = "\n".join([window(100, 30000, 33.3, at=1000, gpu_wait=10000, gpu=20000),
                          window(300, 50000, 20.0, at=2000, gpu_wait=20000, gpu=40000)]) + "\n"
        rows = self.sections(text)["Frame windows"]
        self.assertEqual(rows["gpu wait ms mean"].text, "17.50")
        self.assertEqual(rows["gpu ms mean"].text, "35.00")
        directory = logs(self.root, "gpu", native_log=text)
        _, page, _ = run_main(directory)
        lines = page.splitlines()
        header = next(line for line in lines if line.split()[:2] == ["#", "at"])
        self.assertIn("vsync gpuWait gpu draws", " ".join(header.split()))
        table = lines[lines.index(header) + 1:lines.index(header) + 3]
        self.assertEqual([line.split()[8:11] for line in table],
                         [["7.0", "10.0", "20.0"], ["7.0", "20.0", "40.0"]])

    def test_windows_without_gpu_fields_have_absent_means_and_dashes(self):
        text = window(100, 30000, 33.3, at=1000, gpu_wait=None, gpu=None) + "\n"
        rows = self.sections(text)["Frame windows"]
        self.assertEqual(rows["gpu wait ms mean"].shown(), "absent (no gpuWait field)")
        self.assertEqual(rows["gpu ms mean"].shown(), "absent (no gpu field)")
        directory = logs(self.root, "no-gpu", native_log=text)
        _, page, _ = run_main(directory)
        lines = page.splitlines()
        header = next(line for line in lines if line.split()[:2] == ["#", "at"])
        self.assertEqual(lines[lines.index(header) + 1].split()[8:11], ["7.0", "-", "-"])

    def test_gpu_means_use_only_windows_with_each_field(self):
        text = "\n".join([window(100, 30000, 33.3, at=1000, gpu_wait=10000, gpu=20000),
                          window(200, 30000, 33.3, at=2000, gpu_wait=None, gpu=None),
                          window(300, 30000, 33.3, at=3000, gpu_wait=None, gpu=60000)]) + "\n"
        rows = self.sections(text)["Frame windows"]
        self.assertEqual(rows["gpu wait ms mean"].text, "10.00")
        self.assertEqual(rows["gpu ms mean"].text, "50.00")
        directory = logs(self.root, "some-gpu", native_log=text)
        _, page, _ = run_main(directory)
        lines = page.splitlines()
        header = next(line for line in lines if line.split()[:2] == ["#", "at"])
        table = lines[lines.index(header) + 1:lines.index(header) + 4]
        self.assertEqual([line.split()[8:11] for line in table],
                         [["7.0", "10.0", "20.0"], ["7.0", "-", "-"], ["7.0", "-", "60.0"]])

    def test_memory_lows_name_the_window(self):
        text = "\n".join([window(300, 33000, 30.0, heap=9000, linear=8000, at=11000),
                          window(300, 33000, 30.0, heap=5000, linear=9000, at=21000)]) + "\n"
        rows = self.sections("[1000] startup: x\n" + text)["Memory lows"]
        self.assertEqual(rows["heap free low (per window)"].text, "5,000 KiB (window 2, at 20 s)")
        self.assertEqual(rows["linear free low (per window)"].text, "8,000 KiB (window 1, at 10 s)")

    def test_a_snap_window_is_kept_apart_from_the_periodic_ones(self):
        text = "\n".join([window(300, 33000, 30.0, at=1000), window(150, 40000, 25.0, at=2000, label="grove.0")]) + "\n"
        directory = logs(self.root, "snap", native_log="[1] startup: x\n" + text)
        session = session_summary.read_session(directory)
        self.assertEqual(len(session_summary.windows_of(session, "counters")), 1)
        snaps = session_summary.windows_of(session, "counters snap")
        self.assertEqual([(w.label, w.n) for w in snaps], [("grove.0", 150)])
        code, page, _ = run_main(directory)
        self.assertIn("snap windows", page)
        self.assertIn("grove.0", page)

    def test_a_window_line_without_some_keys_does_not_stop_the_page(self):
        directory = logs(self.root, "thin", native_log="[1] counters: n=10 frame=33000/40000\n")
        code, page, _ = run_main(directory)
        self.assertEqual(code, 0)
        self.assertIn("33.0", page)

    def test_the_window_table_keeps_the_first_and_last_rows_and_says_how_many_are_left(self):
        text = "\n".join(window(300, 33000, 30.0, at=1000 * n) for n in range(1, 11)) + "\n"
        directory = logs(self.root, "ten", native_log="[500] startup: x\n" + text)
        code, page, _ = run_main("--windows", "4", directory)
        self.assertIn("... 6 windows not shown (--windows 0 prints all)", page)
        table = page[page.index("windows (ms per frame"):page.index("-- Long frames --")]
        rows = [line.split()[0] for line in table.splitlines()[2:] if line.strip() and not line.strip().startswith("...")]
        self.assertEqual(rows, ["1", "2", "9", "10"])
        code, page, _ = run_main("--windows", "0", directory)
        self.assertNotIn("not shown", page)
        table = page[page.index("windows (ms per frame"):page.index("-- Long frames --")]
        self.assertEqual(len([line for line in table.splitlines()[2:] if line.strip()]), 10)

    def test_one_window_left_out_is_not_plural(self):
        text = "\n".join(window(300, 33000, 30.0, at=1000 * n) for n in range(1, 6)) + "\n"
        directory = logs(self.root, "five", native_log="[500] startup: x\n" + text)
        _, page, _ = run_main("--windows", "4", directory)
        self.assertIn("... 1 window not shown", page)

    def test_frame_tail_percentiles_and_overruns_on_periodic_and_snap_windows(self):
        lines = [
            "[0] startup: x",
            window(100, 40000, 25.0, at=10000, maximum=120000, pct=(34000, 50000, 120000), o33=(50, 20)),
            window(300, 33300, 30.0, at=20000, maximum=38000, pct=(33500, 34000, 36000), o33=(30, 3)),
            window(150, 33400, 29.9, at=25000, maximum=42000, label="grove.0", pct=(33500, 34500, 42000), o33=(15, 6)),
            "[26000] stream frames: frames=400 p50=34000 p95=40000 p99=70000 ranges=360/20/10/5/3/2 slow=10",
        ]
        directory = logs(self.root, "tail", native_log="\n".join(lines) + "\n")
        session, sections = sections_of(directory)
        windows = session_summary.windows_of(session, "counters")
        snaps = session_summary.windows_of(session, "counters snap")

        self.assertEqual((windows[0].p50, windows[0].p90, windows[0].p99), (34000, 50000, 120000))
        self.assertEqual((windows[0].over33, windows[0].miss30), (50, 20))
        self.assertAlmostEqual(windows[0].over33_pct, 50.0)
        self.assertAlmostEqual(windows[0].miss30_pct, 20.0)
        self.assertEqual((snaps[0].p50, snaps[0].p90, snaps[0].p99), (33500, 34500, 42000))
        self.assertAlmostEqual(snaps[0].over33_pct, 10.0)
        self.assertAlmostEqual(snaps[0].miss30_pct, 4.0)

        long_rows = sections["Long frames"]
        # Full-session frame-weighted means across both windows
        self.assertEqual(long_rows["tail p50 ms"].text, "33.6 mean, 34.0 worst")
        self.assertEqual(long_rows["tail p90 ms"].text, "38.0 mean, 50.0 worst")
        self.assertEqual(long_rows["tail p99 ms"].text, "57.0 mean, 120.0 worst")
        self.assertEqual(long_rows["frames >33.3 ms"].text, "20.00 % (80 of 400)")
        self.assertEqual(long_rows["frames >34.0 ms (miss30)"].text, "5.75 % (23 of 400)")
        # Steady-state (after window 1): window 2 only
        self.assertEqual(long_rows["tail p50 ms after window 1"].text, "33.5 mean, 33.5 worst")
        self.assertEqual(long_rows["tail p90 ms after window 1"].text, "34.0 mean, 34.0 worst")
        self.assertEqual(long_rows["tail p99 ms after window 1"].text, "36.0 mean, 36.0 worst")
        self.assertEqual(long_rows["frames >33.3 ms after window 1"].text, "10.00 % (30 of 300)")
        self.assertEqual(long_rows["frames >34.0 ms (miss30) after window 1"].text, "1.00 % (3 of 300)")
        # Existing stream frames rows stay intact
        self.assertEqual(long_rows["p50 ms, worst window"].text, "34.0")
        self.assertEqual(long_rows["p99 ms, worst window"].text, "70.0")
        self.assertEqual(long_rows["frames <=34 ms"].text, "90.00 % (360)")

        code, page, error = run_main(directory)
        self.assertEqual((code, error), (0, ""))
        page_lines = page.splitlines()
        header = next(line for line in page_lines if line.split()[:2] == ["#", "at"])
        self.assertIn("slow p50 p90 p99 >33% heapMin", " ".join(header.split()))
        row1 = page_lines[page_lines.index(header) + 1].split()
        row2 = page_lines[page_lines.index(header) + 2].split()
        self.assertEqual(row1[-7:-3], ["34.0", "50.0", "120.0", "50.0"])
        self.assertEqual(row2[-7:-3], ["33.5", "34.0", "36.0", "10.0"])
        snap_start = page_lines.index("  snap windows")
        snap_row = page_lines[snap_start + 2].split()
        self.assertEqual(snap_row[0], "grove.0")
        self.assertEqual(snap_row[-7:-3], ["33.5", "34.5", "42.0", "10.0"])

    def test_windows_without_tail_fields_stay_backward_compatible(self):
        lines = [
            "[0] startup: x",
            window(100, 33200, 30.0, at=10000),
            window(0, 0, 0.0, at=20000, pct=(0, 0, 0), o33=(0, 0)),
        ]
        directory = logs(self.root, "old-tail", native_log="\n".join(lines) + "\n")
        session, sections = sections_of(directory)
        windows = session_summary.windows_of(session, "counters")
        self.assertIsNone(windows[0].p50)
        self.assertIsNone(windows[0].over33_pct)
        self.assertIsNone(windows[0].miss30_pct)
        # n=0 does not divide by zero
        self.assertIsNone(windows[1].over33_pct)
        self.assertIsNone(windows[1].miss30_pct)
        self.assertNotIn("tail p50 ms", sections["Long frames"])
        self.assertNotIn("frames >33.3 ms", sections["Long frames"])
        code, page, _ = run_main(directory)
        self.assertEqual(code, 0)
        page_lines = page.splitlines()
        header = next(line for line in page_lines if line.split()[:2] == ["#", "at"])
        row1 = page_lines[page_lines.index(header) + 1].split()
        self.assertEqual(row1[-7:-3], ["-", "-", "-", "-"])


class EdgeTests(unittest.TestCase):
    """Boundaries and missing keys, on lines written as the sources format them."""

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)

    def sections(self, text):
        _, sections = sections_of(logs(self.root, "run", headless_log=text))
        return sections

    def page(self, text, *options):
        code, page, error = run_main(*options, logs(self.root, "page", headless_log=text))
        self.assertEqual((code, error), (0, ""))
        return page

    def test_a_grant_or_a_cache_line_without_keys_shows_question_marks(self):
        rows = self.sections("[1] memory grant: \n[2] texcache open: \n")
        grant = rows["Build, memory grant and SETUP"]
        self.assertEqual(grant["memory grant"].text, "?, - of - KiB")
        self.assertEqual(grant["SETUP memory"].text, "fail: grant mode ?")
        self.assertEqual(grant["SETUP result"].text, "FAIL")
        cache = rows["Texture cache"]
        self.assertEqual(cache["state"].text, "open: ? sections, ? slots")
        self.assertEqual(cache["  format"].text, "?, conversion ?")

    def test_a_totals_line_cut_short_gives_no_totals_and_no_error(self):
        rows = self.sections("[1] texcache: img hit=1 fallback=0; loose hit=1 fallback=0; textures cache=1 (256 KiB, 0 "
                             "degraded) decoded=5 failed=\n")["Texture cache"]
        self.assertEqual(rows["totals"].shown(), "absent (no texcache totals line)")

    def test_the_setup_page_rows_are_split_at_two_spaces_and_blank_rows_dropped(self):
        rows = self.sections("[1] screen: SETUP: grant n/a\n[2] screen: SETUP: \n[3] screen: SETUP: thread   a  b  c\n"
                             "[4] screen: SETUP: x\n")["Build, memory grant and SETUP"]
        pages = {label: row.text for label, row in rows.items() if label.startswith("  page")}
        self.assertEqual(pages, {"  page grant n/a": "", "  page thread": "a  b  c", "  page x": ""})

    def test_a_thread_known_only_from_the_periodic_line_shows_its_last_core(self):
        rows = self.sections("[1] threads: mixer core=2 busy=1000us/s wakes=5.0/s; skin core=2 busy=3000us/s wakes=1.0/s\n"
                             "[2] threads: mixer core=0 busy=3000us/s wakes=7.0/s\n")["Thread cores"]
        self.assertEqual(rows["mixer"].text, "core 0; busy 2.0 ms/s mean, 3.0 max; wakes 6.0/s")
        self.assertEqual(rows["mixer"].value, 2000)
        self.assertEqual(rows["skin"].text, "core 2; busy 3.0 ms/s mean, 3.0 max; wakes 1.0/s")

    def test_the_setup_thread_verdict_names_a_single_thread_on_another_core(self):
        rows = self.sections("[1] thread: mixer on core 2 priority 0x2f\n[2] thread: skin on core 0 priority 0x3f\n")
        self.assertEqual(rows["Build, memory grant and SETUP"]["SETUP thread"].text, "warn: not on core 2: skin")

    def test_the_load_rows_are_named_by_kind_and_stage_and_numbered_when_repeated(self):
        rows = self.sections("[1] startup stage: 3 ms=5 card=1\n[2] startup stage: 3 ms=6 card=2\n"
                             "[3] startup stage: ms=7\n[4] load totals extra: 9 ms=8 all\n[5] load total: ms=9\n"
                             "[6] startup stage: 3 a=1 b=2 c=3 d=4 e=5 f=6 g=7 h=8\n")["Load totals"]
        self.assertEqual(list(rows), ["stage 3", "stage 3 #2", "stage -", "totals extra all", "total -", "stage 3 #3"])
        self.assertEqual(rows["stage 3 #3"].text, "a=1 b=2 c=3 d=4 e=5 f=6")
        self.assertEqual(rows["stage 3"].value, 5)
        self.assertIsNone(rows["stage 3 #3"].value)

    def test_a_bench_line_without_a_name_and_with_unknown_keys(self):
        rows = self.sections("[1] etc1 bench: ms=5\n[2] etc1 bench: ms=6\n[3] etc1 bench: new a=1 b=2 c=3 d=4 e=5 f=6\n"
                             "[4] etc1 bench: speed MB/s=2.5 Mpx/s=3.5 trailing words\n")["Encoder benchmark"]
        self.assertEqual(list(rows), ["bench -", "bench - #2", "bench new", "bench speed"])
        self.assertEqual(rows["bench -"].text, "ms=5")
        self.assertEqual(rows["bench new"].text, "a=1 b=2 c=3 d=4")
        self.assertEqual(rows["bench speed"].text, "MB/s=2.5 Mpx/s=3.5 trailing words")
        self.assertEqual(rows["bench speed"].value, 3.5)

    def test_windows_without_n_or_frame_do_not_enter_the_means(self):
        rows = self.sections("[1] counters: frame=33000/40000\n")
        frames = rows["Frame windows"]
        self.assertEqual((frames["windows"].value, frames["frames"].value), (1, 0))
        self.assertNotIn("frame ms mean", frames)
        self.assertEqual(rows["Long frames"]["worst frame ms"].text, "40.0 (window 1, at 0 s)")
        rows = self.sections("[1] counters: n=5 fps=30.0\n")["Long frames"]
        self.assertEqual(rows["frames of 500 ms or more"].value, 0)
        self.assertEqual(rows["worst frame ms"].shown(), "absent (no counters line with frame)")
        self.assertNotIn("worst frame ms after window 1", rows)

    def test_the_worst_frame_after_window_1_skips_a_first_window_without_frame_figures(self):
        text = "[1000] counters: n=5\n[2000] counters: n=5 frame=30000/90000\n[3000] counters: n=5 frame=30000/50000\n"
        rows = self.sections(text)["Long frames"]
        self.assertEqual(rows["worst frame ms"].text, "90.0 (window 2, at 1 s)")
        self.assertEqual(rows["worst frame ms after window 1"].text, "90.0 (window 2, at 1 s)")
        self.assertEqual(rows["worst frame ms"].value, 90000)

    def test_ranges_with_more_or_fewer_parts_than_six_are_read_as_far_as_both_go(self):
        rows = self.sections("[1] stream frames: frames=1 p50=1 ranges=1/2/3\n[2] stream frames: frames=1 p50=1 "
                             "ranges=1/2/3/4/5/6/7\n")["Long frames"]
        self.assertEqual([rows[f"frames {name}"].text for name in session_summary.RANGE_NAMES],
                         ["7.41 % (2)", "14.81 % (4)", "22.22 % (6)", "14.81 % (4)", "18.52 % (5)", "22.22 % (6)"])

    def test_stream_slow_lines_without_a_frame_are_counted_but_not_ranked(self):
        rows = self.sections("[0] startup: x\n[1000] stream slow: update=1\n[2000] stream slow: frame=5.0 sync=1\n")["Long frames"]
        self.assertEqual(rows["stream slow lines"].value, 2)
        self.assertEqual(rows["  slowest 1"].text, "5.0 ms at 2.0 s; sync=1")
        self.assertNotIn("  slowest 2", rows)

    def test_high_water_and_low_water_figures(self):
        rows = self.sections("[1] memory heap: s heapHW=2048\n[2] memory heap: s heapHW=4096/8192 failed=0\n"
                             "[3] memory heap: s heapHW=1024/8192 failed=3\n[4] memory heap: s failed=1\n"
                             "[5] memory workers: s linearFree=3072 vramFree=2048\n"
                             "[6] memory workers: s linearFree=5120\n")["Memory lows"]
        self.assertEqual(rows["heap high water"].text, "4 KiB of 8 KiB")
        self.assertEqual(rows["heap high water"].value, 4096)
        self.assertEqual((rows["heap allocations failed"].text, rows["heap allocations failed"].value), ("3", 3))
        self.assertEqual(rows["linear free low (snapshots)"].text, "3 KiB")
        self.assertEqual(rows["linear free low (snapshots)"].value, 3072)
        self.assertEqual(rows["vram free low (snapshots)"].value, 2048)
        capless = self.sections("[1] memory heap: s heapHW=2048\n")["Memory lows"]
        self.assertEqual(capless["heap high water"].text, "2 KiB")

    def test_degraded_and_removed_figures_take_the_highest_and_show_bytes_when_given(self):
        rows = self.sections("[1] memory renderer: s degraded=5/2097152\n[2] memory renderer: s degraded=12/1048576\n"
                             "[3] memory renderer: s degraded=7/1048576\n"
                             "[4] counters pools: removed=3/20 substituted=1\n[5] counters pools: removed=9/40 substituted=2\n"
                             "[6] counters pools: removed=4/50\n")["Refusals"]
        self.assertEqual(rows["textures degraded"].text, "12 (1,024 KiB)")
        self.assertEqual(rows["removed for memory"].text, "9 (40 KiB)")
        self.assertEqual(rows["substituted textures"].value, 2)
        bare = self.sections("[1] memory renderer: s degraded=5\n[2] counters pools: removed=2\n")["Refusals"]
        self.assertEqual((bare["textures degraded"].text, bare["removed for memory"].text), ("5", "2"))
        self.assertEqual((bare["textures degraded"].value, bare["removed for memory"].value), (5, 2))

    def test_the_number_of_fault_kinds_and_missing_files_shown(self):
        faults = "".join(f"[{n}] op{n} failed errno=5 path=p\n" for n in range(1, 9))
        rows = self.sections(faults)["Faults"]
        self.assertEqual((rows["faults"].value, "  more kinds" in rows), (8, False))
        rows = self.sections(faults + "[9] op9 failed errno=5 path=p\n")["Faults"]
        self.assertEqual((rows["faults"].value, rows["  more kinds"].text), (9, "1"))
        files = "".join(f"[{n}] file open failed errno=2 path=f{n}\n" for n in range(1, 4))
        rows = self.sections(files)["Faults"]
        self.assertEqual(("  more missing files" in rows, rows["warnings (file open, errno 2)"].value), (False, 3))
        rows = self.sections(files + "[4] file open failed errno=2 path=f4\n")["Faults"]
        self.assertEqual(rows["  more missing files"].text, "1")

    def test_a_grant_halt_and_a_start_up_failure_are_faults_and_a_fallback_line_is_counted(self):
        rows = self.sections("[1] memory grant halt: waiting for a button\n[2] startup failed: data directory\n"
                             "[3] texcache fallback: a b\n[4] texcache fallback: c d\n")
        faults = rows["Faults"]
        self.assertEqual(faults["faults"].value, 2)
        self.assertEqual(faults["  memory grant halt"].text, "waiting for a button")
        self.assertEqual(faults["  startup failed"].text, "data directory")
        self.assertEqual((rows["Texture cache"]["fallback lines"].text, rows["Texture cache"]["fallback lines"].value), ("2", 2))

    def test_the_default_window_limit_is_24(self):
        text = "".join(window(300, 33000, 30.0, at=1000 * n) + "\n" for n in range(1, 31))
        self.assertEqual(session_summary.WINDOW_LIMIT, 24)
        page = self.page("[500] startup: x\n" + text)
        self.assertIn("\n  ... 6 windows not shown (--windows 0 prints all)\n", page)

    def test_a_window_limit_equal_to_the_count_prints_all_and_one_prints_the_first(self):
        text = "[500] startup: x\n" + "".join(window(300, 33000, 30.0, at=1000 * n) + "\n" for n in range(1, 5))
        self.assertNotIn("not shown", self.page(text, "--windows", "4"))
        page = self.page(text, "--windows", "1")
        self.assertIn("... 3 windows not shown", page)
        table = page[page.index("windows (ms per frame"):page.index("-- Long frames --")]
        self.assertEqual([line.split()[0] for line in table.splitlines()[2:] if line.strip()][:2], ["1", "..."])

    def test_numeric_columns_of_the_window_table_end_in_one_place(self):
        text = "".join(window(300, 33000, 30.0, at=1000 * n, heap=heap, linear=linear) + "\n"
                       for n, heap, linear in ((1, 5, 123456), (2, 123456, 5)))
        page = self.page("[500] startup: x\n" + text)
        lines = page.splitlines()
        header = next(line for line in lines if line.split()[:2] == ["#", "at"])
        for name in ("#", "at s", "n", "frame", "fps", "slow", "heapMin", "linMin"):
            end = header.index(name) + len(name)
            for line in lines[lines.index(header) + 1:lines.index(header) + 3]:
                self.assertTrue(line[end - 1].isdigit() and (len(line) == end or line[end] == " "), (name, line))

    def test_snap_windows_have_their_label_in_the_first_column_and_all_rows_are_shown(self):
        snaps = "".join(window(150, 40000, 25.0, at=2000 + n, label=f"snap{n}") + "\n" for n in range(1, 3))
        page = self.page("[500] startup: x\n" + window(300, 33000, 30.0, at=1000) + "\n" + snaps, "--windows", "1")
        lines = page.splitlines()
        start = lines.index("  snap windows")
        self.assertEqual([line.split()[0] for line in lines[start + 2:start + 4]], ["snap1", "snap2"])
        self.assertEqual(lines[start + 1].split()[:2], ["#", "at"])

    def test_the_page_names_the_absent_rows_by_label_and_reason(self):
        lines = squeezed(self.page("[1] startup: x\n"))
        for expected in ("SETUP memory absent (no memory grant line)", "SETUP thread absent (no thread lines)",
                         "threads absent (no thread or threads lines)", "textures degraded absent (no memory renderer "
                         "line with degraded)", "heap high water absent (no memory heap line with heapHW)",
                         "vram free low (snapshots) absent (no memory workers line with vramFree)",
                         "stream slow absent (no stream slow line)"):
            self.assertIn(expected, lines)

    def test_a_file_run_as_a_script_prints_the_page_and_the_exit_status(self):
        tool = ROOT / "port" / "3ds" / "tools" / "session-summary.py"
        run = subprocess.run([sys.executable, str(tool), str(SAMPLES / "bench" / "jit")], capture_output=True, text=True)
        self.assertEqual((run.returncode, run.stderr), (0, ""))
        self.assertEqual(run.stdout.splitlines()[0], f"== {SAMPLES / 'bench' / 'jit'} ==")
        run = subprocess.run([sys.executable, str(tool), str(self.root / "missing")], capture_output=True, text=True)
        self.assertEqual((run.returncode, run.stdout, run.stderr),
                         (2, "", f"session-summary: {self.root / 'missing'}: no such directory\n"))


class PairTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        root = cls.temp.name
        cls.tour = SAMPLES / "tour" / "jit"
        cls.bench = SAMPLES / "bench" / "jit"
        cls.nocache = SAMPLES / "nocache" / "jit"
        # The tour as a console fetch: two generations of headless.log in a dated folder
        lines = TOUR.splitlines(keepends=True)
        cls.console = logs(root, "console/20261210-120000", headless__log="".join(lines[:40]),
                           headless_log="".join(lines[40:]), measure_log=TOUR_MEASURE)

    @classmethod
    def tearDownClass(cls):
        cls.temp.cleanup()

    def page(self, first, second, *options):
        code, page, error = run_main(*options, first, second)
        self.assertEqual((code, error), (0, ""))
        return page

    def table(self, page, title):
        start = page.index(f"-- {title} --")
        end = page.find("\n-- ", start + 1)
        return page[start:end if end >= 0 else len(page)]

    def cells(self, page, title, label):
        for line in self.table(page, title).splitlines():
            if line.strip().startswith(label.strip()):
                return [cell.strip() for cell in line.strip().split("  ") if cell.strip()]
        self.fail(f"{label!r} not in {title}")

    def test_the_same_run_twice_gives_a_ratio_of_one(self):
        page = self.page(self.tour, self.tour)
        self.assertEqual(self.cells(page, "Frame windows", "frame ms mean"), ["frame ms mean", "109.33", "109.33", "x1.00"])
        self.assertEqual(self.cells(page, "Build, memory grant and SETUP", "memory grant")[-1], "x1.00")
        self.assertIn("ratio = B / A", page)
        self.assertEqual(page.splitlines()[0], f"== A {session_summary.read_session(self.tour).source} ==")
        self.assertIn("-- Notes --\n  none", page)

    def test_a_ratio_is_b_over_a(self):
        a = logs(self.temp.name, "ratio-a", native_log=window(100, 40000, 25.0, at=1000) + "\n")
        b = logs(self.temp.name, "ratio-b", native_log=window(100, 20000, 50.0, at=1000) + "\n")
        page = self.page(a, b)
        self.assertEqual(self.cells(page, "Frame windows", "frame ms mean"), ["frame ms mean", "40.00", "20.00", "x0.50"])
        self.assertEqual(self.cells(page, "Frame windows", "fps mean"), ["fps mean", "25.0", "50.0", "x2.00"])
        self.assertEqual(self.cells(page, "Frame windows", "frames"), ["frames", "100", "100", "x1.00"])

    def test_gpu_means_and_columns_are_compared(self):
        a = logs(self.temp.name, "gpu-a",
                 native_log=window(100, 40000, 25.0, at=1000, gpu_wait=10000, gpu=20000) + "\n")
        b = logs(self.temp.name, "gpu-b",
                 native_log=window(100, 20000, 50.0, at=1000, gpu_wait=20000, gpu=60000) + "\n")
        page = self.page(a, b)
        self.assertEqual(self.cells(page, "Frame windows", "gpu wait ms mean"),
                         ["gpu wait ms mean", "10.00", "20.00", "x2.00"])
        self.assertEqual(self.cells(page, "Frame windows", "gpu ms mean"),
                         ["gpu ms mean", "20.00", "60.00", "x3.00"])
        lines = self.table(page, "Frame windows").splitlines()
        header = next(line for line in lines if line.split()[:3] == ["#", "A", "frame"])
        self.assertEqual(header.split()[-8:], ["A", "gpuWait", "B", "gpuWait", "A", "gpu", "B", "gpu"])
        row = lines[lines.index(header) + 1].split()
        self.assertEqual(row[-4:], ["10.0", "20.0", "20.0", "60.0"])

    def test_no_ratio_where_a_figure_is_zero_and_big_ratios_have_no_decimals(self):
        a = logs(self.temp.name, "zero-a", native_log=window(100, 1000, 25.0, slow=0, at=1000) + "\n")
        b = logs(self.temp.name, "zero-b", native_log=window(100, 250000, 25.0, slow=4, at=1000) + "\n")
        page = self.page(a, b)
        self.assertEqual(self.cells(page, "Long frames", "frames of 500 ms or more"), ["frames of 500 ms or more", "0", "4"])
        self.assertEqual(self.cells(page, "Frame windows", "frame ms mean")[-1], "x250")

    def test_a_kind_one_run_lacks_is_absent_in_its_column(self):
        page = self.page(self.tour, self.nocache)
        self.assertEqual(self.cells(page, "Frame windows", "windows"), ["windows", "4", "absent"])
        self.assertEqual(self.cells(page, "Texture cache", "state")[1:],
                         ["open: 64 sections, 3654 slots", "unavailable: texcache-off switch; textures decode"])
        self.assertEqual(self.cells(page, "Texture cache", "image")[:2], ["image", "image=5"])
        self.assertEqual(self.cells(page, "Texture cache", "image")[2], "absent")
        self.assertEqual(self.cells(page, "Switches", "texcache-off"), ["texcache-off", "absent", "set"])

    def test_failed_conversions_sit_side_by_side_with_an_absent_session(self):
        first = logs(self.temp.name, "conversion-a", native_log=CONVERSION_FAILURES)
        second = logs(self.temp.name, "conversion-b", native_log="[1] startup: x\n")
        page = self.page(first, second)
        self.assertEqual(self.cells(page, "Failed conversions", "failures"), ["failures", "7", "absent"])
        self.assertEqual(self.cells(page, "Failed conversions", "models"), ["models", "2", "absent"])
        self.assertEqual(self.cells(page, "Failed conversions", "other kinds"), ["other kinds", "1", "absent"])

    def test_dump_rows_sit_side_by_side_with_an_absent_directory(self):
        first = logs(self.temp.name, "dump-a", native_log="[1] startup: x\n")
        second = logs(self.temp.name, "dump-b", native_log="[1] startup: x\n")
        dump_page(first)
        page = self.page(first, second)
        self.assertEqual(self.cells(page, "Faults", "fault dumps")[:3], ["fault dumps", "1", "absent"])
        self.assertEqual(self.cells(page, "Faults", "crash_dump_00000002.dmp"),
                         ["crash_dump_00000002.dmp", "data abort, fault address 0x000001DE (read), "
                          "pc 0x00001010 crash | game.c:10", "absent"])
        self.assertEqual(self.cells(page, "Session", "exit")[:3],
                         ["exit", "absent (no exit requested line); ended by a fault, crash_dump_00000002.dmp", "absent"])

    def test_a_missing_kind_row_beside_no_row_is_not_repeated(self):
        page = self.page(self.tour, self.nocache)
        self.assertNotIn("(no counters line)", page)
        self.assertEqual(self.cells(page, "Memory lows", "heap free low (per window)")[2], "absent")

    def test_both_runs_lacking_a_kind_say_so_in_both_columns(self):
        page = self.page(self.tour, self.nocache)
        self.assertEqual(self.cells(page, "Encoder benchmark", "etc1 bench"), ["etc1 bench", "absent", "absent"])
        self.assertEqual(self.cells(page, "Load totals", "load totals"), ["load totals", "absent", "absent"])

    def test_the_benchmark_lines_are_compared_and_a_crc_difference_is_noted(self):
        other = BENCH.replace("crc=ab43f08e", "crc=00000000").replace("Mpx/s=0.300", "Mpx/s=0.600")
        second = logs(self.temp.name, "bench2", native_log=other)
        page = self.page(self.bench, second)
        self.assertEqual(self.cells(page, "Encoder benchmark", "bench fast worst"),
                         ["bench fast worst", "Mpx/s=0.300 ms=3386 crc=ab43f08e", "Mpx/s=0.600 ms=3386 crc=00000000", "x2.00"])
        self.assertEqual(self.cells(page, "Encoder benchmark", "bench fast none")[-1], "x1.00")
        self.assertIn("bench fast worst: the crc differs (A ab43f08e, B 00000000)", page)

    def test_a_note_names_differing_builds_and_grant_modes(self):
        other = BENCH.replace("5ccd6f5e4 3dsx", "abcdef012 cia").replace("mode=full", "mode=reduced")
        second = logs(self.temp.name, "build2", native_log=other)
        page = self.page(self.bench, second)
        self.assertIn("builds differ: A is 5ccd6f5e4 3dsx, B is abcdef012 cia; ratios mix build and platform", page)
        self.assertIn("memory grant modes differ: A full, B reduced", page)

    def test_a_console_fetch_and_an_emulator_run_side_by_side(self):
        page = self.page(self.console, self.tour)
        self.assertIn(f"== A {session_summary.read_session(self.console).source} ==", page)
        self.assertEqual(self.cells(page, "Session", "log files"),
                         ["log files", "headless.prev.log, headless.log, measure.log", "native.log, measure.log"])
        self.assertEqual(self.cells(page, "Frame windows", "windows"), ["windows", "4", "4", "x1.00"])
        self.assertEqual(self.cells(page, "Session", "start to player control")[1:], ["89.4 s", "89.4 s", "x1.00"])

    def test_the_directory_and_span_rows_carry_ratios_and_the_pair_notes_name_each_side(self):
        run = logs(self.temp.name, "note-a/jit", native_log="[1] build: a 3dsx\n")
        logs(self.temp.name, "note-a/interpreter", native_log="[1] build: a 3dsx\n")
        other = logs(self.temp.name, "note-b/jit", native_log="[1] build: a 3dsx\n")
        logs(self.temp.name, "note-b/interpreter", native_log="[1] build: a 3dsx\n")
        page = self.page(self.temp.name + "/note-a", self.temp.name + "/note-b")
        lines = page.splitlines()
        self.assertEqual(lines[:5], [f"== A {run} ==", f"== B {other} ==",
                                     "   A: jit chosen of 2 folders with logs: interpreter, jit",
                                     "   B: jit chosen of 2 folders with logs: interpreter, jit",
                                     "   ratio = B / A, shown where both figures are above zero"])

    def test_the_notes_are_whole_lines(self):
        other = BENCH.replace("5ccd6f5e4 3dsx", "abcdef012 cia").replace("mode=full", "mode=reduced")
        second = logs(self.temp.name, "notes2", native_log=other)
        lines = self.page(self.bench, second).splitlines()
        self.assertIn("  builds differ: A is 5ccd6f5e4 3dsx, B is abcdef012 cia; ratios mix build and platform", lines)
        self.assertIn("  memory grant modes differ: A full, B reduced", lines)
        self.assertEqual(lines[-3:], lines[-3:])
        self.assertEqual(lines[lines.index("-- Notes --") + 1:][:2],
                         ["  builds differ: A is 5ccd6f5e4 3dsx, B is abcdef012 cia; ratios mix build and platform",
                          "  memory grant modes differ: A full, B reduced"])

    def test_the_ratio_of_the_directory_totals_and_the_unlimited_pair_table(self):
        page = self.page(self.tour, self.tour)
        self.assertEqual(self.cells(page, "Texture cache", "directories")[-1], "x1.00")
        text = "\n".join(window(300, 33000, 30.0, at=1000 * n) for n in range(1, 11)) + "\n"
        a = logs(self.temp.name, "all-a", native_log=text)
        b = logs(self.temp.name, "all-b", native_log=text)
        all_rows = self.table(self.page(a, b, "--windows", "0"), "Frame windows")
        self.assertNotIn("not shown", all_rows)
        self.assertEqual(len([line for line in all_rows.splitlines() if line.strip()[:1].isdigit() and "x1.00" in line]), 10)
        exact = self.table(self.page(a, b, "--windows", "10"), "Frame windows")
        self.assertNotIn("not shown", exact)
        gap = self.page(a, b, "--windows", "4")
        self.assertIn("\n  ... 6 windows not shown (--windows 0 prints all)\n", gap)
        one = self.table(self.page(a, b, "--windows", "1"), "Frame windows")
        self.assertIn("\n  ... 9 windows not shown (--windows 0 prints all)\n", one)
        self.assertEqual(len([line for line in one.splitlines() if line.strip()[:1].isdigit() and "x1.00" in line]), 1)

    def test_the_pair_table_right_aligns_its_figures(self):
        a = logs(self.temp.name, "al-a", native_log=window(300, 33000, 30.0, maximum=1500000, slow=7, at=1000) + "\n")
        b = logs(self.temp.name, "al-b", native_log=window(300, 33000, 30.0, maximum=40000, slow=12345, at=1000) + "\n")
        lines = self.table(self.page(a, b), "Frame windows").splitlines()
        header = next(line for line in lines if line.split()[:3] == ["#", "A", "frame"])
        row = lines[lines.index(header) + 1]
        for name in ("A frame", "B frame", "B/A", "A fps", "B fps", "A max", "B max", "A slow", "B slow"):
            end = header.index(name) + len(name)
            self.assertTrue(row[end - 1] != " " and (len(row) == end or row[end] == " "), (name, row))

    def test_windows_are_set_side_by_side_by_order_with_dashes_for_a_missing_one(self):
        a = logs(self.temp.name, "w-a", native_log="\n".join(window(300, 40000, 25.0, at=1000 * n) for n in (1, 2, 3)) + "\n")
        b = logs(self.temp.name, "w-b", native_log="\n".join(window(300, 20000, 50.0, at=1000 * n) for n in (1, 2)) + "\n")
        page = self.page(a, b)
        table = self.table(page, "Frame windows")
        rows = [line.split() for line in table.splitlines() if line.strip()[:1] in "123"]
        self.assertEqual(rows[0], ["1", "40.0", "20.0", "x0.50", "25.0", "50.0", "40.0", "20.0", "0", "0",
                                   "0.0", "0.0", "0.3", "0.3"])
        self.assertEqual(rows[2], ["3", "40.0", "-", "25.0", "-", "40.0", "-", "0", "-", "0.0", "-", "0.3", "-"])

    def test_the_pair_table_keeps_the_first_and_last_windows_of_a_long_run(self):
        text = "\n".join(window(300, 33000, 30.0, at=1000 * n) for n in range(1, 11)) + "\n"
        a = logs(self.temp.name, "long-a", native_log=text)
        b = logs(self.temp.name, "long-b", native_log=text)
        page = self.page(a, b, "--windows", "4")
        table = self.table(page, "Frame windows")
        self.assertIn("... 6 windows not shown", table)
        numbered = [line.split()[0] for line in table.splitlines() if line.strip()[:1].isdigit() and "x1.00" in line]
        self.assertEqual(numbered, ["1", "2", "9", "10"])

    def test_directories_that_name_a_run_folder_choose_jit_and_say_so(self):
        run = logs(self.temp.name, "run-a/jit", native_log=TOUR)
        logs(self.temp.name, "run-a/interpreter", native_log=TOUR)
        page = self.page(self.temp.name + "/run-a", run)
        self.assertIn("A: jit chosen of 2 folders with logs: interpreter, jit", page)

    def test_frame_tail_columns_and_aggregates_are_compared_in_pair_view(self):
        a = logs(self.temp.name, "tail-a", native_log="\n".join([
            window(100, 40000, 25.0, at=1000, pct=(34000, 40000, 80000), o33=(40, 20)),
            window(200, 34000, 29.4, at=2000, pct=(34000, 36000, 40000), o33=(20, 10)),
        ]) + "\n")
        b = logs(self.temp.name, "tail-b", native_log="\n".join([
            window(100, 34000, 29.4, at=1000, pct=(34000, 36000, 40000), o33=(20, 10)),
            window(200, 33300, 30.0, at=2000, pct=(33500, 34000, 36000), o33=(10, 2)),
        ]) + "\n")
        page = self.page(a, b)
        lines = self.table(page, "Frame windows").splitlines()
        header = next(line for line in lines if line.split()[:3] == ["#", "A", "frame"])
        self.assertEqual(header.split()[-16:],
                         ["A", "p50", "B", "p50", "A", "p90", "B", "p90", "A", "p99", "B", "p99", "A", ">33%", "B", ">33%"])
        row1 = lines[lines.index(header) + 1].split()
        row2 = lines[lines.index(header) + 2].split()
        self.assertEqual(row1[-8:], ["34.0", "34.0", "40.0", "36.0", "80.0", "40.0", "40.0", "20.0"])
        self.assertEqual(row2[-8:], ["34.0", "33.5", "36.0", "34.0", "40.0", "36.0", "10.0", "5.0"])
        self.assertEqual(self.cells(page, "Long frames", "tail p99 ms after window 1"),
                         ["tail p99 ms after window 1", "40.0 mean, 40.0 worst", "36.0 mean, 36.0 worst", "x0.90"])
        self.assertEqual(self.cells(page, "Long frames", "frames >33.3 ms after window 1"),
                         ["frames >33.3 ms after window 1", "10.00 % (20 of 200)", "5.00 % (10 of 200)", "x0.50"])
        self.assertEqual(self.cells(page, "Long frames", "frames >34.0 ms (miss30) after window 1"),
                         ["frames >34.0 ms (miss30) after window 1", "5.00 % (10 of 200)", "1.00 % (2 of 200)", "x0.20"])

    def test_mixed_old_and_new_pair_shows_dashes_and_absent_for_missing_tail(self):
        old = logs(self.temp.name, "mix-old", native_log=window(100, 33300, 30.0, at=1000) + "\n")
        new = logs(self.temp.name, "mix-new",
                   native_log=window(100, 33300, 30.0, at=1000, pct=(33500, 34000, 35000), o33=(5, 1)) + "\n")
        page = self.page(old, new)
        lines = self.table(page, "Frame windows").splitlines()
        header = next(line for line in lines if line.split()[:3] == ["#", "A", "frame"])
        row1 = lines[lines.index(header) + 1].split()
        self.assertEqual(row1[-8:], ["-", "33.5", "-", "34.0", "-", "35.0", "-", "5.0"])
        self.assertEqual(self.cells(page, "Long frames", "tail p99 ms"),
                         ["tail p99 ms", "absent", "35.0 mean, 35.0 worst"])
        self.assertEqual(self.cells(page, "Long frames", "frames >34.0 ms (miss30)"),
                         ["frames >34.0 ms (miss30)", "absent", "1.00 % (1 of 100)"])


class UpdateStageTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)

    def write_run(self, name, body):
        return logs(self.temp.name, name, native_log=body)

    def stage_line(self, page, stage):
        for line in page.splitlines():
            parts = line.split()
            if parts and parts[0] == stage:
                return line
        self.fail(f"stage {stage!r} not found in:\n{page}")

    def test_parses_weighted_update_stages_and_renders_single_and_snap_tables(self):
        body = "\n".join([
            window(100, 33300, 30.0, at=1000),
            "[1000] counters update: n=100 update=10000 sum=9000 other=1000 stream=400 script=200 pop=100 cars=50 "
            "events=50 anim=300 ctlPed=1000 ctlVeh=600 ctlObj=200 objLogic=100 coll=800 shift=120 afterCol=80 "
            "world=400 cam=150 fx=250 fxMisc=180 plants=50 shadows=200 water=20 audio=100 vis=900 pre=1200",
            "[1000] counters update counts: n=100 ctlPed=10 ctlVeh=4 ctlObj=2 objLogic=5 anim=20/5 coll=8/2/0 "
            "shift=4 popCalls=1 carCalls=1 thrown=0 script=2/20 pre=4/2/14 fx=5 fxMisc=1.00/2.00/7.00 "
            "vis=10/90/30 cam=3 world=20 pop=0.50/0.50/0.50/0.50 stream=1.00/1.00",
            window(300, 33300, 30.0, at=2000),
            "[2000] counters update: n=300 update=12000 sum=11000 other=1000 stream=800 script=600 pop=200 cars=50 "
            "events=50 anim=500 ctlPed=1400 ctlVeh=1000 ctlObj=400 objLogic=300 coll=1600 shift=280 afterCol=80 "
            "world=800 cam=350 fx=450 fxMisc=340 plants=50 shadows=200 water=20 audio=100 vis=1700 pre=2000",
            "[2000] counters update counts: n=300 ctlPed=14 ctlVeh=8 ctlObj=4 objLogic=5 anim=40/15 coll=16/4/2 "
            "shift=8 popCalls=1 carCalls=1 thrown=0 script=6/60 pre=8/6/26 fx=15 fxMisc=3.00/6.00/11.00 "
            "vis=30/170/50 cam=7 world=60 pop=1.50/1.50/1.50/1.50 stream=1.00/5.00",
            "[3000] counters update snap: label=cut n=50 update=8000 sum=7000 other=1000 stream=300 script=150 pop=50 "
            "anim=200 ctlPed=500 ctlVeh=250 ctlObj=100 objLogic=50 coll=400 shift=50 world=300 cam=100 fx=120 "
            "fxMisc=90 vis=500 pre=600",
            "[3000] counters update counts snap: label=cut n=50 ctlPed=5 ctlVeh=5 ctlObj=2 objLogic=5 anim=10/2 "
            "coll=4/1/0 shift=2 popCalls=1 carCalls=1 thrown=0 script=1/15 pre=2/2/6 fx=4 fxMisc=0.50/0.50/2.00 "
            "vis=5/50/15 cam=2 world=15 pop=0.20/0.20/0.20/0.40 stream=0.50/1.00",
        ]) + "\n"
        directory = self.write_run("single", body)
        session = session_summary.read_session(directory)
        stats = {s.key: s for s in session_summary.summarise_update_stages(session, snap=False)}
        # Weighted means across n=100 and n=300: stream us=(400+3*800)/4=700, units=(2+3*6)/4=5 -> 140 us/unit
        self.assertAlmostEqual(stats["stream"].us, 700.0)
        self.assertAlmostEqual(stats["stream"].units, 5.0)
        self.assertAlmostEqual(stats["stream"].cost, 140.0)
        # script primary unit is commands: us=(200+3*600)/4=500, units=(20+3*60)/4=50 -> 10 us/unit
        self.assertAlmostEqual(stats["script"].us, 500.0)
        self.assertAlmostEqual(stats["script"].units, 50.0)
        self.assertAlmostEqual(stats["script"].cost, 10.0)
        # vis primary unit is nodes: us=1500, units=150 -> 10 us/unit
        self.assertAlmostEqual(stats["vis"].units, 150.0)
        self.assertAlmostEqual(stats["vis"].cost, 10.0)

        code, page, error = run_main(directory)
        self.assertEqual((code, error), (0, ""))
        self.assertIn("  update stages (us per frame, units per frame, us per unit)", page)
        self.assertIn("  snap update stages (us per frame, units per frame, us per unit)", page)
        self.assertEqual(self.stage_line(page, "stream").split()[:4], ["stream", "700", "5", "140"])
        self.assertIn("rem=1 load=4", self.stage_line(page, "stream"))
        self.assertEqual(self.stage_line(page, "script").split()[:4], ["script", "500", "50", "10"])
        self.assertIn("scripts=5 cmd=50", self.stage_line(page, "script"))
        self.assertEqual(self.stage_line(page, "pre").split()[:4], ["pre", "1,800", "35", "51.43"])
        self.assertEqual(self.stage_line(page, "vis").split()[:4], ["vis", "1,500", "150", "10"])
        self.assertIn("nodes=150", self.stage_line(page, "vis"))
        self.assertEqual(self.stage_line(page, "cam").split(), ["cam", "300", "6", "50"])
        self.assertEqual(self.stage_line(page, "world").split(), ["world", "700", "50", "14"])
        self.assertEqual(self.stage_line(page, "fxMisc").split()[:4], ["fxMisc", "300", "17.50", "17.14"])
        self.assertEqual(self.stage_line(page, "pop").split()[:4], ["pop", "175", "5", "35"])

    def test_zero_count_stages_show_dash_without_dividing_by_zero(self):
        body = "\n".join([
            window(100, 33300, 30.0, at=1000),
            "[1000] counters update: n=100 stream=50 script=100 pop=40 anim=0 ctlPed=200 ctlVeh=0 ctlObj=0 "
            "objLogic=0 coll=0 shift=0 world=80 cam=30 fx=90 fxMisc=10 vis=400 pre=300",
            "[1000] counters update counts: n=100 ctlPed=0 ctlVeh=0 ctlObj=0 objLogic=0 anim=0/0 coll=0/0/0 "
            "shift=0 popCalls=0 carCalls=0 thrown=0 script=0/0 pre=0/0/0 fx=0 fxMisc=0.00/0.00/0.00 "
            "vis=0/0/0 cam=0 world=0 pop=0.00/0.00/0.00/0.00 stream=0.00/0.00",
        ]) + "\n"
        directory = self.write_run("zeros", body)
        code, page, _ = run_main(directory)
        self.assertEqual(code, 0)
        self.assertEqual(self.stage_line(page, "ctlPed").split(), ["ctlPed", "200", "0", "-"])
        self.assertEqual(self.stage_line(page, "fx").split(), ["fx", "90", "0", "-"])
        self.assertEqual(self.stage_line(page, "script").split()[:4], ["script", "100", "0", "-"])

    def test_pair_view_shows_units_and_cost_per_unit_ratios(self):
        log_a = "\n".join([
            window(100, 33300, 30.0, at=1000),
            "[1000] counters update: n=100 stream=200 script=400 pop=100 anim=300 ctlPed=1000 ctlVeh=500 ctlObj=200 "
            "objLogic=100 coll=600 shift=100 world=400 cam=100 fx=200 fxMisc=100 vis=1000 pre=800",
            "[1000] counters update counts: n=100 ctlPed=10 ctlVeh=5 ctlObj=2 objLogic=5 anim=15/5 coll=6/1/0 "
            "shift=5 popCalls=1 carCalls=1 thrown=0 script=2/20 pre=4/2/14 fx=10 fxMisc=1.00/2.00/7.00 "
            "vis=10/100/20 cam=2 world=20 pop=1.00/0.00/1.00/0.00 stream=1.00/1.00",
            "[1500] counters update snap: label=tour n=50 ctlPed=500 vis=500",
            "[1500] counters update counts snap: label=tour n=50 ctlPed=5 vis=5/50/10",
        ]) + "\n"
        log_b = "\n".join([
            window(100, 25000, 40.0, at=1000),
            "[1000] counters update: n=100 stream=300 script=200 pop=100 anim=300 ctlPed=1000 ctlVeh=500 ctlObj=200 "
            "objLogic=100 coll=600 shift=100 world=400 cam=0 fx=100 fxMisc=50 vis=1000 pre=400",
            "[1000] counters update counts: n=100 ctlPed=20 ctlVeh=5 ctlObj=2 objLogic=5 anim=15/5 coll=6/1/0 "
            "shift=5 popCalls=1 carCalls=1 thrown=0 script=2/20 pre=4/2/14 fx=0 fxMisc=1.00/2.00/7.00 "
            "vis=10/200/20 cam=0 world=20 pop=1.00/0.00/1.00/0.00 stream=2.00/1.00",
            "[1500] counters update snap: label=tour n=50 ctlPed=500 vis=250",
            "[1500] counters update counts snap: label=tour n=50 ctlPed=10 vis=5/50/10",
        ]) + "\n"
        dir_a = self.write_run("pair-a", log_a)
        dir_b = self.write_run("pair-b", log_b)
        code, page, error = run_main(dir_a, dir_b)
        self.assertEqual((code, error), (0, ""))
        self.assertIn("  update stages (mean per frame; B/A ratios)", page)
        self.assertIn("  snap update stages (mean per frame; B/A ratios)", page)
        # ctlPed: A has 10 units @ 100 us/u, B has 20 units @ 50 us/u -> units x2.00, us/u x0.50
        self.assertEqual(self.stage_line(page, "ctlPed").split(),
                         ["ctlPed", "1,000", "1,000", "x1.00", "10", "20", "x2.00", "100", "50", "x0.50"])
        # vis: B scans x2.00 nodes in same 1000 us -> us/u halves from 10 to 5 (x0.50)
        self.assertEqual(self.stage_line(page, "vis").split(),
                         ["vis", "1,000", "1,000", "x1.00", "100", "200", "x2.00", "10", "5", "x0.50"])
        # fx: B has 0 units -> B us/u is '-', ratio omitted cleanly
        self.assertEqual(self.stage_line(page, "fx").split(),
                         ["fx", "200", "100", "x0.50", "10", "0", "20", "-"])
        # cam: both 0 in B -> A has 2 @ 50, B has 0 @ -
        self.assertEqual(self.stage_line(page, "cam").split(),
                         ["cam", "100", "0", "2", "0", "50", "-"])

    def test_backwards_compatibility_with_logs_missing_new_fields(self):
        legacy = "\n".join([
            window(100, 33300, 30.0, at=1000),
            "[1000] counters update: n=100 stream=400 script=200 pop=100 anim=300 ctlPed=1000 ctlVeh=500 ctlObj=200 "
            "objLogic=100 coll=600 shift=100 world=400 cam=100 fx=200 fxMisc=100 vis=1000 pre=800",
            "[1000] counters update counts: n=100 ctlPed=10 ctlVeh=5 ctlObj=2 objLogic=5 anim=15/5 coll=6/1/0 "
            "shift=5 popCalls=1 carCalls=1 thrown=3",
        ]) + "\n"
        modern = "\n".join([
            window(100, 33300, 30.0, at=1000),
            "[1000] counters update: n=100 stream=400 script=200 pop=100 anim=300 ctlPed=1000 ctlVeh=500 ctlObj=200 "
            "objLogic=100 coll=600 shift=100 world=400 cam=100 fx=200 fxMisc=100 vis=1000 pre=800",
            "[1000] counters update counts: n=100 ctlPed=20 ctlVeh=5 ctlObj=2 objLogic=5 anim=15/5 coll=6/1/0 "
            "shift=5 popCalls=1 carCalls=1 thrown=3 script=2/20 pre=4/2/14 fx=10 fxMisc=1.00/2.00/7.00 "
            "vis=10/100/20 cam=2 world=20 pop=1.00/0.00/1.00/0.00 stream=1.00/1.00",
        ]) + "\n"
        dir_old = self.write_run("legacy", legacy)
        dir_new = self.write_run("modern", modern)
        code, page_old, error = run_main(dir_old)
        self.assertEqual((code, error), (0, ""))
        self.assertEqual(self.stage_line(page_old, "ctlPed").split(), ["ctlPed", "1,000", "10", "100"])
        # popCalls must not be confused with pop counts; missing fields render dashes
        self.assertEqual(self.stage_line(page_old, "pop").split(), ["pop", "100", "-", "-"])
        self.assertEqual(self.stage_line(page_old, "vis").split(), ["vis", "1,000", "-", "-"])

        code, page_pair, error = run_main(dir_old, dir_new)
        self.assertEqual((code, error), (0, ""))
        self.assertEqual(self.stage_line(page_pair, "ctlPed").split(),
                         ["ctlPed", "1,000", "1,000", "x1.00", "10", "20", "x2.00", "100", "50", "x0.50"])
        self.assertEqual(self.stage_line(page_pair, "vis").split(),
                         ["vis", "1,000", "1,000", "x1.00", "-", "100", "-", "10"])

        # Logs without counters update emit no update stage table
        plain = self.write_run("plain", window(100, 33300, 30.0, at=1000) + "\n")
        _, page_plain, _ = run_main(plain)
        self.assertNotIn("update stages", page_plain)


class PageTests(unittest.TestCase):
    """The whole page of each sample against its expected text (SESSION_SUMMARY_UPDATE=1 rewrites the files)."""

    def check(self, name, *arguments):
        code, page, error = run_main(*arguments)
        self.assertEqual((code, error), (0, ""))
        text = page.replace(str(SAMPLES), "<samples>")
        target = SAMPLES / "pages" / name
        if UPDATE_PAGES:
            target.write_text(text)
        self.assertEqual(text, target.read_text())

    def test_the_page_of_the_tour(self):
        self.check("tour.txt", SAMPLES / "tour" / "jit")

    def test_the_page_of_the_tour_with_two_rows_of_the_window_table(self):
        self.check("tour-windows-2.txt", "--windows", "2", SAMPLES / "tour" / "jit")

    def test_the_page_of_the_benchmark_run(self):
        self.check("bench.txt", SAMPLES / "bench" / "jit")

    def test_the_page_of_the_run_without_a_cache(self):
        self.check("nocache.txt", SAMPLES / "nocache" / "jit")

    def test_the_pair_of_the_tour_and_the_run_without_a_cache(self):
        self.check("tour-vs-nocache.txt", SAMPLES / "tour" / "jit", SAMPLES / "nocache" / "jit")

    def test_the_pair_of_the_benchmark_run_and_the_tour_by_the_run_folder(self):
        self.check("bench-vs-tour.txt", SAMPLES / "bench", SAMPLES / "tour")


class CommandLineTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)

    def test_a_directory_without_logs_exits_2_with_the_reason_on_stderr(self):
        (Path(self.temp.name) / "empty").mkdir()
        code, out, error = run_main(Path(self.temp.name) / "empty")
        self.assertEqual((code, out), (2, ""))
        self.assertEqual(error, f"session-summary: {Path(self.temp.name) / 'empty'}: no log files (looked for "
                                f"headless.prev.log, headless.log, native.log, measure.log, here and one level down)\n")

    def test_a_missing_second_directory_prints_no_page(self):
        directory = logs(self.temp.name, "run", native_log="[1] build: a 3dsx\n")
        code, out, error = run_main(directory, Path(self.temp.name) / "missing")
        self.assertEqual((code, out), (2, ""))
        self.assertIn("no such directory", error)

    def test_three_directories_are_refused(self):
        error = io.StringIO()
        with self.assertRaises(SystemExit) as caught, contextlib.redirect_stderr(error):
            session_summary.main(["a", "b", "c"], io.StringIO())
        self.assertEqual(caught.exception.code, 2)
        self.assertIn("error: give one directory, or two to compare", error.getvalue())

    def test_no_directory_is_refused(self):
        with self.assertRaises(SystemExit) as caught, contextlib.redirect_stderr(io.StringIO()):
            session_summary.main([], io.StringIO())
        self.assertEqual(caught.exception.code, 2)

    def test_an_empty_log_gives_a_page_without_figures(self):
        directory = logs(self.temp.name, "empty-log", native_log="")
        code, page, _ = run_main(directory)
        self.assertEqual(code, 0)
        lines = squeezed(page)
        self.assertIn("span no lines", lines)
        self.assertIn("build absent (no build line)", lines)
        self.assertIn("faults 0", lines)

    def test_a_run_folder_page_names_the_folder_it_took(self):
        directory = logs(self.temp.name, "two/jit", native_log="[1] build: a 3dsx\n")
        logs(self.temp.name, "two/interpreter", native_log="[1] build: a 3dsx\n")
        _, page, _ = run_main(Path(self.temp.name) / "two")
        lines = page.splitlines()
        self.assertEqual(lines[0], f"== {directory} ==")
        self.assertEqual(lines[1], "   jit chosen of 2 folders with logs: interpreter, jit")

    def test_a_log_file_named_on_the_command_line_is_read_alone(self):
        directory = logs(self.temp.name, "alone", native_log="[1] build: abc 3dsx\n", measure_log="[2] draw distance: 1.000 default\n")
        code, page, _ = run_main(directory / "native.log")
        self.assertEqual(code, 0)
        lines = squeezed(page)
        self.assertIn("build abc 3dsx", lines)
        self.assertIn("draw distance absent (no draw distance line)", lines)

    def test_the_page_of_a_nearly_empty_log_names_every_part_as_absent(self):
        directory = logs(self.temp.name, "run", native_log="[1] startup: native citro3d\n")
        code, page, _ = run_main(directory)
        self.assertEqual(code, 0)
        for text in ("absent (no build line)", "absent (no memory grant line)", "absent (no thread or threads lines)",
                     "absent (no texcache open or unavailable line)", "absent (no etc1 bench line",
                     "absent (no startup stage or total line)", "absent (no counters line)",
                     "absent (no stream slow line", "absent (no counters line with heapMin and linMin)"):
            self.assertIn(text, page)


if __name__ == "__main__":
    unittest.main()
