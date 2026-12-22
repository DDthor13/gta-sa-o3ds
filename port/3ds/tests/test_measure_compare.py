#!/usr/bin/env python3

import contextlib
import importlib.util
import io
import math
from pathlib import Path
import re
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[3]
SPEC = importlib.util.spec_from_file_location("measure_compare", ROOT / "port" / "3ds" / "tools" / "measure-compare.py")
measure_compare = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(measure_compare)

# Emulator run of places.input: one window, three snaps
EXCERPT = """[4005846352663] startup: native citro3d
[4005846352684] build: 819684127+ 3dsx
[4005846457106] counters: n=300 frame=33273/55034 fps=30.0 update=9691 render=17275 end=301 vsync=5872 gpuWait=3 rest=129 skin=4033 tex=39 screen=124 flush=328x5 blanket=63 gpu=335 draws=765/27 prims=89105 tris=42016 verts=56004 gx=224660/333568 skinned=3/4096 stream=26/1560KiB/326389us log=7/1262us/277us refresh=2128 self=699 slow=0 pos=2267,-1171,26 dist=95 path=0 heapMin=14772 linMin=27330
[4005846457106] draw cost: nodes=291 timed=5475/14162 node=44128 lights=968 matrix=3868 other=23882 lookup=1166 state=1653 unif=2168 submit=969 changes=1029 tex=570 comb=51 cull=30 blend=95 alpha=109 depth=10 sten=1 buf=152 prog=6 uniforms=2284 cmds=16.3 regs=23.5 words=40.7 direct=765 hand=7
[4005846457106] visibility: considered=586 tested=308 offscreen=136 occluded=72 occluders=2 smallCut=2 submitted=96 small=0 repeats=0 pairs=1 pairTris=89 culled=488/765 detail=286/50194/19228 far=148/10602/4353 vehicle=182/16434/8756 char=7/7114/5003 rest=140/4363
[4005846457107] counters pools: texture=25697/32768 queued=0 streaming=17004/20480 substituted=0
[4005846457107] counters update: n=300 update=9691 sum=9087 other=604 stream=249 script=215 pop=50 cars=89 events=5 anim=389 ctlPed=646 ctlVeh=311 ctlObj=41 objLogic=8 coll=912 shift=3 afterCol=78 world=116 cam=154 fx=152 fxMisc=234 plants=694 shadows=714 water=25 audio=883 vis=1661 pre=1445 switches=148 tick=1312ns ovh=194
[4005846457107] counters update counts: n=300 ctlPed=17 ctlVeh=12 ctlObj=8 objLogic=4 anim=38/17 coll=38/0/0 shift=0 popCalls=1 carCalls=6
[4005846521246] test input: snap: grove.0 clock=12:04 weather=1/1 far=800
[4005846521247] counters snap: label=grove.0 n=148 frame=33229/36125 fps=30.0 update=9806 render=14269 end=299 vsync=8693 gpuWait=3 rest=157 skin=2512 tex=44 screen=153 flush=229x3 blanket=62 gpu=332 draws=627/36 prims=73315 tris=32002 verts=47255 gx=194257/247424 skinned=1/2179 stream=45/3920KiB/791273us log=2/376us/128us refresh=2289 self=598 slow=0 pos=970,-1108,24 dist=1279 path=31 heapMin=11906 linMin=18613
[4005846521248] draw cost: nodes=275 timed=2545/5632 node=32549 lights=885 matrix=3829 other=16715 lookup=1188 state=1593 unif=1268 submit=974 changes=889 tex=514 comb=10 cull=32 blend=67 alpha=77 depth=11 sten=1 buf=168 prog=6 uniforms=1990 cmds=14.5 regs=18.7 words=33.4 direct=627 hand=7
[4005846521248] visibility snap: label=grove.0 considered=876 tested=360 offscreen=124 occluded=100 occluders=5 smallCut=0 submitted=136 small=0 repeats=0 pairs=2 pairTris=449 culled=481/627 detail=230/34311/12293 far=232/21911/8203 vehicle=35/7832/4480 char=5/4998/2887 rest=123/3778
[4005846521248] counters pools: texture=31730/32768 queued=0 streaming=19952/20480 substituted=0
[4005846529325] test input: snap: grove.90 clock=12:05 weather=1/1 far=800
[4005846529326] counters snap: label=grove.90 n=112 frame=44786/65415 fps=22.3 update=13162 render=31133 end=299 vsync=4 gpuWait=3 rest=183 skin=8087 tex=22 screen=180 flush=545x8 blanket=62 gpu=332 draws=1603/35 prims=131658 tris=71437 verts=94371 gx=408985/443552 skinned=7/8437 stream=6/400KiB/81579us log=2/376us/128us refresh=2473 self=1391 slow=0 pos=970,-1108,24 dist=1279 path=31 heapMin=11525 linMin=18414
[4005846529327] draw cost: nodes=1020 timed=7146/11077 node=26317 lights=563 matrix=4082 other=13780 lookup=1107 state=1469 unif=1551 submit=961 changes=1532 tex=808 comb=32 cull=50 blend=139 alpha=153 depth=11 sten=1 buf=329 prog=6 uniforms=7446 cmds=13.9 regs=17.6 words=32.0 direct=1603 hand=7
[4005846529327] visibility snap: label=grove.90 considered=681 tested=361 offscreen=138 occluded=0 occluders=0 smallCut=0 submitted=223 small=0 repeats=0 pairs=2 pairTris=600 culled=1274/1603 detail=359/49351/17725 far=328/31661/12372 vehicle=146/15716/8644 char=14/11660/9549 rest=755/22866
[4005846529327] counters pools: texture=31367/32768 queued=0 streaming=20024/20480 substituted=0
[4005846593109] test input: snap: market.0 clock=12:05 weather=1/1 far=800
[4005846593110] counters snap: label=market.0 n=149 frame=33391/35226 fps=29.9 update=7239 render=7259 end=379 vsync=18396 gpuWait=3 rest=113 skin=0 tex=11 screen=109 flush=67x1 blanket=62 gpu=249 draws=426/6 prims=45350 tris=18496 verts=29512 gx=115926/117232 skinned=0/0 stream=2/262KiB/51304us log=2/375us/126us refresh=989 self=474 slow=0 pos=872,-1160,26 dist=1372 path=32 heapMin=11538 linMin=23371
[4005846593110] draw cost: nodes=143 timed=1331/3928 node=29101 lights=1281 matrix=3740 other=9079 lookup=1208 state=1606 unif=1285 submit=982 changes=595 tex=391 comb=7 cull=13 blend=17 alpha=18 depth=6 sten=1 buf=136 prog=6 uniforms=1081 cmds=14.9 regs=20.0 words=35.1 direct=426 hand=6
[4005846593110] visibility snap: label=market.0 considered=591 tested=252 offscreen=85 occluded=30 occluders=5 smallCut=1 submitted=136 small=0 repeats=0 pairs=2 pairTris=52 culled=403/426 detail=103/17410/7069 far=319/27149/10698 vehicle=0/0/0 char=0/0/0 rest=4/556
[4005846593111] counters pools: texture=26229/32768 queued=0 streaming=20444/20480 substituted=0
"""

CLEAN = EXCERPT.replace("819684127+", "819684127")

# Header lines of a scripted run: start-up lines of the emulator run and the measure line
GRANT_LINE = ("memory grant: limit=126976 KiB used=9060 KiB granted=117916 KiB memtype=6 region=98304 KiB mode=full "
              "required=69632 KiB heap=56476 KiB linear=61440 KiB forced=0 KiB texturePool=32768 KiB streaming=20480 KiB")
FAMILIES_LINE = "measure: counters=1 visibility=1 visrest=1 bands=1 update=1 render=1 visparts=0"
REST_LINE = "detail=5/200 grass=40/320 plants=1200/30 batches=44 transform=900 submit=1500"
BANDS_LINE = "b0=1.2/30/6000/2400 b20=0.4/10/2000/900 b53=0.0/0/0/0 b99=0.0/0/0/0 b212=0.0/0/0/0"
LATER_LINE = "alpha=3 beta=4/5"
VIS_LINE = ("n=148 rest=900 prep=12 occluders=30 near=210 far=160 lod=44 create=8/2 decide=60/90 screen=30/40 occluded=12/20 "
            "add=44/80 request=10/12 sectors=14/6 nodes=300/120 decisions=90/40 lodList=3 timed=40 every=0 switch=900ns")

# Render stage line, from the format in counters_3ds.cpp
RENDER_STAGES = ("other", "sky", "lists", "detail", "far", "veh", "char", "skin", "alpha", "water", "shadows", "grass",
                 "coronas", "fx", "effects", "post", "hud", "radar", "text", "end")


def stamped(lines, start=4005846600000):
    return "".join(f"[{start + index}] {line}\n" for index, line in enumerate(lines))


def render_line(label, factor=1):
    # Stage figures differ per column
    stages = " ".join(f"{name}={(index + 1) * 10 * factor}" for index, name in enumerate(RENDER_STAGES))
    prefix = f"label={label} " if label else ""
    kind = "counters render snap" if label else "counters render"
    return (f"{kind}: {prefix}n=148 render={18000 * factor} sum={17000 * factor} {stages} switches=40 tick=1312ns ovh=52 "
            f"ents=30/20/10/5 skins=4")


def scale(text, kind, key, factor):
    # Scales the first number of KEY on KIND lines
    def change(line):
        if not re.match(r"^\[\d+\] " + re.escape(kind) + ": ", line):
            return line
        return re.sub(r"(\b" + key + r"=)(\d+)", lambda m: m.group(1) + str(int(int(m.group(2)) * factor)), line, count=1)

    return "".join(change(line) + "\n" for line in text.splitlines())


def drop_kind(text, kind):
    return "".join(line + "\n" for line in text.splitlines() if not re.match(r"^\[\d+\] " + re.escape(kind) + ": ", line))


class MeasureTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="measure-compare-")
        self.addCleanup(self.temporary.cleanup)
        self.directory = Path(self.temporary.name)

    def write(self, name, text):
        path = self.directory / name
        path.write_text(text, encoding="utf-8")
        return path

    def has(self, needle, text):
        self.assertTrue(needle in text, f"missing: {needle}")

    def lacks(self, needle, text):
        self.assertFalse(needle in text, f"present: {needle}")

    def run_tool(self, *arguments):
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            try:
                code = measure_compare.main([str(argument) for argument in arguments])
            except SystemExit as stop:
                code = stop.code
        return code, out.getvalue(), err.getvalue()


class ParseTests(MeasureTests):
    def test_values_with_parts_and_units_are_numbers(self):
        parse = measure_compare.parse_value
        self.assertEqual(parse("30.0"), [30.0])
        self.assertEqual(parse("33229/36125"), [33229.0, 36125.0])
        self.assertEqual(parse("354x5"), [354.0, 5.0])
        self.assertEqual(parse("7/504KiB/102298us"), [7.0, 504.0, 102298.0])
        self.assertEqual(parse("2267,-1171,26"), [2267.0, -1171.0, 26.0])
        self.assertEqual(parse("1312ns"), [1312.0])
        self.assertEqual(parse("-1"), [-1.0])
        self.assertIsNone(parse("12:04"))
        self.assertIsNone(parse("ff1b0520"))
        self.assertIsNone(parse("Home"))

    def test_the_excerpt_gives_every_figure_under_the_name_of_the_log(self):
        path = self.write("excerpt.log", EXCERPT)
        run = measure_compare.parse_run(path)
        self.assertEqual(run.build, "819684127+ 3dsx")
        self.assertEqual([record.name() for record in run.snaps.values()], ["grove.0", "grove.90", "market.0"])
        grove = run.snaps[("grove.0", 0)]
        self.assertEqual(grove.values["counters.n"], 148)
        self.assertEqual(grove.values["counters.frame"], 33229)
        self.assertEqual(grove.values["counters.frame[2]"], 36125)
        self.assertEqual(grove.values["counters.update"], 9806)
        self.assertEqual(grove.values["counters.render"], 14269)
        self.assertEqual(grove.values["counters.fps"], 30.0)
        self.assertEqual(grove.values["visibility.considered"], 876)
        self.assertIn("visibility.detail[3]", grove.values)
        self.assertEqual(grove.context, {"clock": "12:04", "weather": "1/1", "far": "800"})
        # Unlabelled lines after the snap line belong to the snap
        self.assertEqual(grove.values["draw.nodes"], 275)
        self.assertEqual(grove.values["pools.texture"], 31730)
        self.assertNotIn("counters.label", grove.values)
        self.assertNotIn("counters.pos[4]", grove.values)

    def test_the_periodic_window_collects_its_lines(self):
        run = measure_compare.parse_run(self.write("excerpt.log", EXCERPT))
        self.assertEqual(len(run.windows), 1)
        window = run.windows[0]
        self.assertEqual(window.values["counters.n"], 300)
        self.assertEqual(window.values["counters.frame"], 33273)
        self.assertEqual(window.values["update.stream"], 249)
        self.assertEqual(window.values["update.tick"], 1312)
        self.assertEqual(window.values["counts.ctlPed"], 17)
        self.assertEqual(window.values["counts.anim"], 38)
        self.assertEqual(window.values["counts.anim[2]"], 17)
        self.assertEqual(window.values["visibility.considered"], 586)
        self.assertEqual(window.values["pools.texture"], 25697)
        self.assertEqual(window.values["draw.nodes"], 291)
        self.assertNotIn("update.stream", run.snap_columns)
        self.assertIn("update.stream", run.window_columns)

    def test_a_measure_log_has_no_windows_and_no_build(self):
        text = "".join(line + "\n" for line in EXCERPT.splitlines()
                       if re.match(r"^\[\d+\] (counters snap|visibility snap|test input: snap): ", line))
        run = measure_compare.parse_run(self.write("measure.log", text))
        self.assertEqual(len(run.snaps), 3)
        self.assertEqual(run.windows, [])
        self.assertIsNone(run.build)
        self.assertNotIn("draw.nodes", run.snap_columns)

    def test_a_line_without_a_stamp_is_read_and_other_lines_are_ignored(self):
        run = measure_compare.parse_run(self.write("plain.log", "counters snap: label=a n=1 frame=5/6\nstream kind: n=3\n"
                                                              "memory heap: free=5\nnot a log line\n"))
        self.assertEqual(run.snaps[("a", 0)].values, {"counters.n": 1, "counters.frame": 5, "counters.frame[2]": 6})
        self.assertEqual(run.windows, [])

    def test_a_repeated_label_keeps_its_visits_in_order(self):
        text = EXCERPT + scale(EXCERPT, "counters snap", "update", 2).replace("clock=12:04", "clock=15:00")
        run = measure_compare.parse_run(self.write("laps.log", text))
        self.assertEqual(run.snaps[("grove.0", 0)].context["clock"], "12:04")
        self.assertEqual(run.snaps[("grove.0", 1)].context["clock"], "15:00")
        names = [record.name() for record in run.snaps.values()]
        self.assertEqual(names, ["grove.0", "grove.90", "market.0", "grove.0#2", "grove.90#2", "market.0#2"])
        self.assertEqual(run.snaps[("grove.0", 0)].values["counters.update"], 9806)
        self.assertEqual(run.snaps[("grove.0", 1)].values["counters.update"], 19612)
        # Each kind counts its own visits
        self.assertEqual(run.snaps[("grove.90", 1)].values["visibility.considered"], 681)

    def test_a_render_snap_line_adds_its_stage_columns(self):
        text = EXCERPT + stamped([render_line("grove.0", 1), render_line("market.0", 2)])
        run = measure_compare.parse_run(self.write("render.log", text))
        grove = run.snaps[("grove.0", 0)]
        self.assertEqual(grove.values["render.sky"], 20)
        self.assertEqual(grove.values["render.end"], 200)
        self.assertEqual(grove.values["render.ents"], 30)
        self.assertEqual(grove.values["render.ents[4]"], 5)
        self.assertEqual(run.snaps[("market.0", 0)].values["render.sky"], 40)
        self.assertNotIn("render.sky", run.snaps[("grove.90", 0)].values)
        # The periodic render line joins the window
        marker = "counters update counts: "
        lines = EXCERPT.splitlines(keepends=True)
        at = next(index for index, line in enumerate(lines) if marker in line)
        lines.insert(at + 1, stamped([render_line(None, 1)]))
        windowed = measure_compare.parse_run(self.write("render2.log", "".join(lines)))
        self.assertEqual(windowed.windows[0].values["render.sky"], 20)


def header_of(build="819684127 3dsx", grant=GRANT_LINE, draw="draw distance: 1.000 default", families=FAMILIES_LINE):
    return stamped(["startup: native citro3d"] + ([f"build: {build}"] if build else []) + ([grant] if grant else [])
                   + ([families] if families else []) + ([draw] if draw else []))


def update_snap_lines(label, factor=1):
    # Update stage lines of a snap, from the periodic lines of the excerpt, with the label
    lines = []
    for line in EXCERPT.splitlines():
        match = re.match(r"^\[\d+\] (counters update counts|counters update): (.*)$", line)
        if match:
            rest = match.group(2)
            if factor != 1:
                rest = re.sub(r"\bupdate=(\d+)", lambda m: "update=%d" % (int(m.group(1)) * factor), rest, count=1)
            lines.append(f"{match.group(1)} snap: label={label} {rest}")
    lines.append(f"counters vis snap: label={label} {VIS_LINE}")
    return lines


class OneFileTests(MeasureTests):
    def test_the_snap_table_has_a_row_per_label_and_the_log_names(self):
        path = self.write("excerpt.log", EXCERPT)
        code, out, err = self.run_tool(path, "--width", "1000")
        self.assertEqual((code, err), (0, ""))
        lines = out.splitlines()
        self.assertTrue("(3 snaps, 1 windows)" in lines[0])
        self.assertTrue("build 819684127+ 3dsx" in lines[1])
        self.assertTrue("no measure line" in lines[1])
        header = next(line for line in lines if line.startswith("label "))
        for name in ("clock", "weather", "far", "counters.n", "counters.frame", "counters.update", "counters.render",
                     "counters.vsync", "counters.gpuWait", "counters.skin", "counters.draws", "counters.tris"):
            self.assertIn(name, header.split())
        row = next(line for line in lines if line.startswith("grove.0 "))
        self.assertEqual(row.split()[:5], ["grove.0", "12:04", "1/1", "800", "148"])
        self.assertIn("9806", row.split())
        self.assertTrue(any(line.startswith("market.0 ") for line in lines))
        self.assertIn("== Periodic windows ==", lines)
        window = next(line for line in lines if line.startswith("1 "))
        self.assertIn("33273", window.split())

    def test_the_window_table_names_the_update_stages(self):
        code, out, _ = self.run_tool(self.write("excerpt.log", EXCERPT), "--table", "windows", "--width", "1000")
        self.assertEqual(code, 0)
        header = next(line for line in out.splitlines() if line.startswith("window "))
        for name in ("update.stream", "update.script", "update.coll", "update.audio", "update.switches"):
            self.assertIn(name, header.split())

    def test_columns_option_takes_patterns_and_all_takes_everything(self):
        path = self.write("excerpt.log", EXCERPT)
        code, out, err = self.run_tool(path, "--table", "snaps", "--columns", "visibility.considered,counters.frame[2],nothing.*",
                                       "--width", "400")
        self.assertEqual(code, 0)
        header = next(line for line in out.splitlines() if line.startswith("label "))
        self.assertEqual(header.split(), ["label", "clock", "weather", "far", "visibility.considered", "counters.frame[2]"])
        self.has("no column matches nothing.*", out)
        code, out, _ = self.run_tool(path, "--table", "snaps", "--all", "--width", "100000")
        header = next(line for line in out.splitlines() if line.startswith("label ")).split()
        for name in ("draw.nodes", "pools.texture", "visibility.detail[3]", "counters.heapMin", "counters.pos[3]"):
            self.assertIn(name, header)

    def test_a_narrow_width_breaks_the_columns_into_blocks(self):
        code, out, _ = self.run_tool(self.write("excerpt.log", EXCERPT), "--table", "snaps", "--width", "60")
        self.assertEqual(code, 0)
        blocks = [line for line in out.splitlines() if line.startswith("label ")]
        self.assertGreater(len(blocks), 2)
        self.assertTrue(all(len(line) <= 60 for line in out.splitlines() if line.startswith(("label", "grove", "market"))))
        self.assertEqual(sum(1 for line in out.splitlines() if line.startswith("market.0 ")), len(blocks))

    def test_csv_of_one_file_has_a_row_per_snap(self):
        code, out, err = self.run_tool(self.write("excerpt.log", EXCERPT), "--csv")
        self.assertEqual((code, err), (0, ""))
        rows = [line.split(",") for line in out.splitlines()]
        self.assertEqual(rows[0][:7], ["label", "occurrence", "clock", "weather", "far", "counters.n", "counters.frame"])
        self.assertEqual([row[0] for row in rows[1:]], ["grove.0", "grove.90", "market.0"])
        self.assertEqual(rows[1][1:5], ["1", "12:04", "1/1", "800"])
        self.assertTrue(all(len(row) == len(rows[0]) for row in rows))

    def test_csv_of_windows_has_a_row_per_window(self):
        code, out, _ = self.run_tool(self.write("excerpt.log", EXCERPT), "--csv", "--table", "windows")
        self.assertEqual(code, 0)
        rows = [line.split(",") for line in out.splitlines()]
        self.assertEqual(rows[0][:3], ["window", "counters.n", "counters.frame"])
        self.assertEqual(rows[1][:3], ["1", "300", "33273"])
        self.assertEqual(len(rows), 2)

    def test_a_file_without_counters_lines_or_a_missing_file_fails(self):
        code, out, err = self.run_tool(self.write("none.log", "[1] startup: native\n"))
        self.assertEqual(code, 1)
        self.has("no counters lines", err)
        code, out, err = self.run_tool(self.directory / "missing.log")
        self.assertEqual(code, 1)
        self.has("measure-compare:", err)

    def test_summary_needs_two_files(self):
        code, _, err = self.run_tool(self.write("excerpt.log", EXCERPT), "--table", "summary")
        self.assertEqual(code, 2)
        self.has("needs two files", err)

    def test_the_help_states_the_time_base_and_the_ratio_direction(self):
        text = measure_compare.__doc__
        self.has("the emulator's clock is emulated and the console's is real", text)
        self.has("claims nothing beyond them", text)
        self.has("The ratio is B/A", text)
        self.has("strip primitives", text)


class TwoFileTests(MeasureTests):
    def pair_raw(self, second_text, first_text):
        return self.write("a.log", first_text), self.write("b.log", second_text)

    def pair(self, second_text, first_text=CLEAN):
        return self.pair_raw(second_text.replace("819684127+", "819684127"), first_text)

    def test_ratios_summary_and_furthest_labels(self):
        b = scale(scale(EXCERPT, "counters snap", "update", 2), "counters snap", "render", 0.5)
        b = scale(b, "counters snap", "skin", 0)
        # one label far from the rest
        b = "".join(scale(line + "\n", "counters snap", "update", 2) if "label=market.0 " in line else line + "\n"
                    for line in b.splitlines())
        first, second = self.pair(b)
        code, out, err = self.run_tool(first, second)
        self.assertEqual((code, err), (0, ""))
        self.has("ratio = B / A", out)
        self.has("the emulator's clock is emulated and the", out)
        ratio_block = out[out.index("ratio B/A"):]
        grove = next(line for line in ratio_block.splitlines() if line.startswith("grove.0 "))
        self.assertIn("2.000", grove.split())
        self.assertIn("0.500", grove.split())
        # Both files' figures are shown unless asked otherwise
        self.has("\nA\n", out)
        self.has("\nB\n", out)
        summary = out[out.index("== Summary"):]
        update = next(line for line in summary.splitlines() if line.startswith("counters.update "))
        fields = update.split()
        self.assertEqual(fields[1], "3")
        self.assertAlmostEqual(float(fields[2]), math.exp((math.log(2) * 2 + math.log(4)) / 3), places=3)
        self.assertEqual(fields[3:5], ["2.000", "4.000"])
        self.assertEqual(fields[6:], ["market.0(x4.000)", "grove.0(x2.000)", "grove.90(x2.000)"])
        render = next(line for line in summary.splitlines() if line.startswith("counters.render "))
        self.assertEqual(render.split()[2:5], ["0.500", "0.500", "0.500"])
        self.assertEqual(render.split()[5], "1.000")
        frame = next(line for line in summary.splitlines() if line.startswith("counters.frame "))
        self.assertEqual(frame.split()[2:5], ["1.000", "1.000", "1.000"])
        self.has("columns with ratios: geometric mean per column from", summary)

    def test_the_n_th_visit_is_matched_to_the_n_th_visit(self):
        a = EXCERPT + scale(EXCERPT, "counters snap", "update", 3)
        b = scale(EXCERPT, "counters snap", "update", 2) + scale(EXCERPT, "counters snap", "update", 9)
        first, second = self.pair(b, a)
        code, out, _ = self.run_tool(first, second, "--csv")
        rows = [line.split(",") for line in out.splitlines()]
        update = {(row[0], row[1]): row for row in rows if row[2] == "counters.update"}
        self.assertEqual(update[("grove.0", "1")][3:], ["9806", "19612", "2.000"])
        # Second visit: 3 x 9806 against 9 x 9806
        self.assertEqual(update[("grove.0", "2")][5], "3.000")

    def test_labels_and_columns_in_one_file_only_are_listed(self):
        b = drop_kind(EXCERPT, "counters pools")
        b = "".join(line + "\n" for line in b.splitlines() if "label=market.0 " not in line and "snap: market.0 " not in line)
        b += stamped(["test input: snap: castle.0 clock=12:00 weather=1/1 far=800",
                      "counters snap: label=castle.0 n=100 frame=40000/50000 update=9000 render=20000",
                      render_line("grove.0")])
        first, second = self.pair(b)
        code, out, _ = self.run_tool(first, second)
        self.assertEqual(code, 0)
        notes = out[out.index("== Notes =="):]
        self.has("snaps only in A (1): market.0", notes)
        self.has("snaps only in B (1): castle.0", notes)
        self.has("render.sky", notes)
        self.has("snap columns only in B", notes)
        self.has("snap columns only in A", notes)
        # The matched labels are still compared
        table = out[:out.index("== Notes ==")]
        self.assertFalse(any(line.startswith("market.0 ") for line in table.splitlines()))
        self.assertTrue(any(line.startswith("grove.0 ") for line in table.splitlines()))

    def test_columns_of_one_file_only_are_not_compared(self):
        b = EXCERPT + stamped([render_line("grove.0")])
        first, second = self.pair(b)
        code, out, _ = self.run_tool(first, second, "--table", "snaps", "--width", "1000")
        blocks = out.split("\nB\n")
        self.assertEqual(len(blocks), 2)
        first_block, rest = blocks[0], blocks[1]
        header = next(line for line in rest.splitlines() if line.startswith("label ")).split()
        column = header.index("render.sky")
        grove_a = next(line for line in first_block.splitlines() if line.startswith("grove.0 ")).split()
        grove_b = next(line for line in rest.splitlines() if line.startswith("grove.0 ")).split()
        grove_ratio = next(line for line in rest.split("ratio B/A")[1].splitlines() if line.startswith("grove.0 ")).split()
        self.assertEqual(grove_a[column], "-")
        self.assertEqual(grove_b[column], "20")
        self.assertEqual(grove_ratio[column], "-")

    def test_window_columns_of_one_file_only_are_listed(self):
        first, second = self.pair(drop_kind(CLEAN, "counters update"))
        _, out, _ = self.run_tool(first, second)
        notes = out[out.index("== Notes =="):]
        self.has("window columns only in A (", notes)
        self.has("update.stream", notes)
        self.lacks("window columns only in B", notes)

    def test_a_numeric_label_is_not_a_column(self):
        text = "counters snap: label=7 n=3 frame=5/6\nvisibility snap: label=7 considered=2\n"
        run = measure_compare.parse_run(self.write("numeric.log", text))
        self.assertEqual(sorted(run.snaps[("7", 0)].values), ["counters.frame", "counters.frame[2]", "counters.n",
                                                             "visibility.considered"])

    def test_differing_builds_are_reported_not_guessed(self):
        b = EXCERPT.replace("819684127+ 3dsx", "4c30d70de cia")
        first, second = self.pair_raw(b, EXCERPT)
        _, out, _ = self.run_tool(first, second)
        self.has("builds differ: A is 819684127+ 3dsx, B is 4c30d70de cia", out)
        first, second = self.pair_raw(EXCERPT.replace("3dsx", "cia"), EXCERPT)
        _, out, _ = self.run_tool(first, second)
        self.has("both builds are 819684127+, with uncommitted changes", out)
        self.lacks("builds differ", out)
        clean = EXCERPT.replace("819684127+", "819684127")
        first, second = self.pair_raw(clean.replace("3dsx", "cia"), clean)
        _, out, _ = self.run_tool(first, second)
        self.lacks("builds differ", out)
        self.lacks("uncommitted", out)
        self.lacks("cannot be compared", out)

    def test_a_file_without_a_build_line_is_reported(self):
        measure = "".join(line + "\n" for line in EXCERPT.splitlines()
                          if re.match(r"^\[\d+\] (counters snap|visibility snap|test input: snap): ", line))
        first, second = self.pair(measure)
        _, out, _ = self.run_tool(first, second)
        self.has(f"no build line in {second}: the builds cannot be compared", out)

    def test_a_different_scene_is_reported(self):
        b = EXCERPT.replace("snap: grove.0 clock=12:04 weather=1/1 far=800", "snap: grove.0 clock=12:04 weather=2/2 far=800")
        b = b.replace("snap: market.0 clock=12:05 weather=1/1 far=800", "snap: market.0 clock=18:05 weather=1/1 far=800")
        b = b.replace("snap: grove.90 clock=12:05 weather=1/1 far=800", "snap: grove.90 clock=12:35 weather=1/1 far=450")
        first, second = self.pair(b)
        _, out, _ = self.run_tool(first, second)
        self.has("scene differs at 3 snaps: grove.0(weather), grove.90(far), market.0(clock)", out)
        # Midnight lies between 23:50 and 00:10
        late = CLEAN.replace("snap: grove.0 clock=12:04", "snap: grove.0 clock=23:50")
        first, second = self.pair(late.replace("snap: grove.0 clock=23:50", "snap: grove.0 clock=00:10"), late)
        _, out, _ = self.run_tool(first, second)
        self.lacks("scene differs", out)
        # A clock within half an hour is the same scene
        close = EXCERPT.replace("snap: grove.0 clock=12:04", "snap: grove.0 clock=12:34")
        first, second = self.pair(close)
        _, out, _ = self.run_tool(first, second)
        self.lacks("scene differs", out)

    def test_a_zero_figure_has_no_ratio(self):
        # market.0 skin is 0 in the excerpt
        first, second = self.pair(EXCERPT)
        code, out, _ = self.run_tool(first, second, "--csv")
        rows = [line.split(",") for line in out.splitlines()]
        zero = [row for row in rows if row[:3] == ["market.0", "1", "counters.skin"]][0]
        self.assertEqual(zero[3:], ["0", "0", "-"])
        _, out, _ = self.run_tool(first, second, "--table", "summary")
        skin = next(line for line in out.splitlines() if line.startswith("counters.skin "))
        self.assertEqual(skin.split()[1], "2")

    def test_csv_of_two_files_is_long_and_has_both_values_and_the_ratio(self):
        b = scale(EXCERPT, "counters snap", "update", 2)
        first, second = self.pair(b)
        code, out, err = self.run_tool(first, second, "--csv", "--columns", "counters.update,counters.render")
        self.assertEqual((code, err), (0, ""))
        rows = [line.split(",") for line in out.splitlines()]
        self.assertEqual(rows[0], ["label", "occurrence", "column", "a", "b", "ratio"])
        self.assertEqual(len(rows), 1 + 3 * 2)
        self.assertEqual(rows[1], ["grove.0", "1", "counters.update", "9806", "19612", "2.000"])
        self.assertEqual(rows[2], ["grove.0", "1", "counters.render", "14269", "14269", "1.000"])

    def test_csv_of_the_summary_and_notes_on_stderr(self):
        b = scale(EXCERPT, "counters snap", "update", 2).replace("819684127+", "4c30d70de")
        first, second = self.pair_raw(b, EXCERPT)
        code, out, err = self.run_tool(first, second, "--csv", "--table", "summary", "--columns", "counters.update")
        self.assertEqual(code, 0)
        rows = [line.split(",") for line in out.splitlines()]
        self.assertEqual(rows[0], ["column", "n", "geomean", "min", "max", "gsd", "furthest1", "furthest2", "furthest3"])
        self.assertEqual(rows[1][:6], ["counters.update", "3", "2.000", "2.000", "2.000", "1.000"])
        self.assertTrue(err.startswith("note: builds differ"))
        self.lacks("note", out)

    def test_a_tiny_ratio_keeps_its_digits(self):
        a = "counters snap: label=a n=1 frame=5000/6000 vsync=5000\n"
        b = "counters snap: label=a n=1 frame=5000/6000 vsync=1\n"
        first, second = self.pair(b, a)
        _, out, _ = self.run_tool(first, second, "--csv", "--columns", "counters.vsync")
        self.assertEqual(out.splitlines()[1], "a,1,counters.vsync,5000,1,2.00e-04")
        _, out, _ = self.run_tool(first, second, "--table", "summary", "--columns", "counters.vsync")
        line = next(row for row in out.splitlines() if row.startswith("counters.vsync "))
        self.assertEqual(line.split()[2:5], ["2.00e-04", "2.00e-04", "2.00e-04"])

    def test_ratios_only_drops_the_figures(self):
        first, second = self.pair(scale(EXCERPT, "counters snap", "update", 2))
        _, out, _ = self.run_tool(first, second, "--table", "snaps", "--ratios-only")
        self.has("ratio B/A", out)
        self.lacks("\nA\n", out)
        self.lacks("\nB\n", out)

    def test_windows_of_two_files_are_compared_by_weighted_means(self):
        extra = stamped(["counters: n=100 frame=40000/50000 update=20000 render=10000 end=300"])
        a = EXCERPT + extra
        b = scale(EXCERPT, "counters", "update", 2) + stamped(["counters: n=100 frame=40000/50000 update=40000 render=10000"])
        first, second = self.pair(b, a)
        code, out, _ = self.run_tool(first, second, "--table", "windows", "--columns", "counters.update,counters.n,update.stream")
        self.assertEqual(code, 0)
        row = next(line for line in out.splitlines() if line.startswith("counters.update "))
        # Weighted: (9691 x 300 + 20000 x 100) / 400
        self.assertEqual(row.split()[1:4], ["12268.25", "24536.5", "2.000"])
        self.assertEqual(row.split()[4:], ["2", "2"])
        stream = next(line for line in out.splitlines() if line.startswith("update.stream "))
        self.assertEqual(stream.split()[1:4], ["249", "249", "1.000"])
        self.assertEqual(stream.split()[4:], ["1", "1"])
        code, out, _ = self.run_tool(first, second, "--csv", "--table", "windows", "--columns", "counters.update")
        rows = [line.split(",") for line in out.splitlines()]
        self.assertEqual(rows[0], ["column", "a_mean", "b_mean", "ratio", "a_windows", "b_windows"])
        self.assertEqual(rows[1], ["counters.update", "12268.25", "24536.5", "2.000", "2", "2"])


class HeaderTests(MeasureTests):
    def test_the_header_names_build_grant_draw_distance_and_families(self):
        run = measure_compare.parse_run(self.write("measure.log", header_of() + EXCERPT.split("\n", 2)[2]))
        self.assertEqual(run.build, "819684127 3dsx")
        self.assertEqual(run.grant["mode"], "full")
        self.assertEqual(run.grant["granted"], "117916")
        self.assertEqual(run.draw, "1.000 default")
        self.assertEqual(run.families, {"counters": "1", "visibility": "1", "visrest": "1", "bands": "1", "update": "1",
                                        "render": "1", "visparts": "0"})
        self.assertEqual(measure_compare.build_form(run.build), "3dsx")
        self.assertEqual(measure_compare.build_commit(run.build), "819684127")

    def test_the_first_header_line_wins_and_a_file_without_one_is_named(self):
        text = header_of() + header_of(build="other cia", draw="draw distance: 0.500 x",
                                       grant=GRANT_LINE.replace("mode=full", "mode=reduced"),
                                       families=FAMILIES_LINE.replace("update=1 render=1", "update=0 render=0"))
        run = measure_compare.parse_run(self.write("twice.log", text + EXCERPT))
        self.assertEqual((run.build, run.draw), ("819684127 3dsx", "1.000 default"))
        self.assertEqual(run.grant["mode"], "full")
        self.assertEqual(run.families["update"], "1")
        bare = measure_compare.parse_run(self.write("bare.log", CLEAN.split("\n", 2)[2]))
        self.assertEqual((bare.build, bare.grant, bare.draw, bare.families), (None, None, None, None))
        _, out, _ = self.run_tool(self.write("bare2.log", CLEAN.split("\n", 2)[2]))
        self.has("no build line; no measure line", out)

    def test_the_text_header_shows_every_field(self):
        path = self.write("measure.log", header_of() + EXCERPT.split("\n", 2)[2])
        _, out, _ = self.run_tool(path)
        line = out.splitlines()[1]
        self.has("build 819684127 3dsx", line)
        self.has("grant mode=full granted=117916 heap=56476 linear=61440 texturePool=32768 streaming=20480", line)
        self.has("draw distance 1.000 default", line)
        self.has("families counters=1 visibility=1 visrest=1 bands=1 update=1 render=1 visparts=0", line)

    def test_snap_lines_of_update_counts_and_vis_join_their_snap(self):
        text = header_of() + EXCERPT.split("\n", 2)[2] + stamped(update_snap_lines("grove.0") + update_snap_lines("market.0", 2))
        run = measure_compare.parse_run(self.write("measure.log", text))
        grove = run.snaps[("grove.0", 0)]
        self.assertEqual(grove.values["update.stream"], 249)
        self.assertEqual(grove.values["update.update"], 9691)
        self.assertEqual(grove.values["counts.ctlPed"], 17)
        self.assertEqual(grove.values["vis.rest"], 900)
        self.assertEqual(grove.values["vis.create"], 8)
        self.assertEqual(grove.values["vis.create[2]"], 2)
        self.assertEqual(grove.values["vis.switch"], 900)
        self.assertEqual(run.snaps[("market.0", 0)].values["update.update"], 19382)
        self.assertNotIn("update.stream", run.snaps[("grove.90", 0)].values)
        # They are snap columns, not window columns
        self.assertIn("vis.rest", run.snap_columns)
        self.assertNotIn("vis.rest", run.window_columns)

    def test_a_periodic_vis_line_joins_its_window(self):
        lines = EXCERPT.splitlines(keepends=True)
        at = next(index for index, line in enumerate(lines) if "counters update counts: " in line)
        lines.insert(at + 1, stamped([f"counters vis: {VIS_LINE}"]))
        run = measure_compare.parse_run(self.write("window.log", "".join(lines)))
        self.assertEqual(run.windows[0].values["vis.rest"], 900)
        self.assertNotIn("vis.rest", run.snap_columns)

    def test_forms_grant_draw_distance_and_families_that_differ_are_reported(self):
        a = header_of() + EXCERPT.split("\n", 2)[2]
        other_grant = GRANT_LINE.replace("mode=full", "mode=reduced").replace("granted=117916", "granted=99000")
        b = header_of(build="819684127 cia", grant=other_grant, draw="draw distance: 0.500 file",
                      families=FAMILIES_LINE.replace("render=1 visparts=0", "render=0 visparts=1")) + EXCERPT.split("\n", 2)[2]
        first, second = self.write("a.log", a), self.write("b.log", b)
        _, out, _ = self.run_tool(first, second)
        notes = out[out.index("== Notes =="):]
        self.has("forms differ: A runs as 3dsx, B as cia", notes)
        self.has("memory grant differs: A mode=full granted=117916", notes)
        self.has("B mode=reduced granted=99000", notes)
        self.has("draw distance differs: A 1.000 default, B 0.500 file", notes)
        self.has("line families differ: render A=1 B=0, visparts A=0 B=1", notes)
        self.lacks("builds differ", notes)

    def test_a_grant_named_in_one_file_only_is_reported(self):
        a = header_of() + EXCERPT.split("\n", 2)[2]
        b = header_of(grant=None) + EXCERPT.split("\n", 2)[2]
        _, out, _ = self.run_tool(self.write("a.log", a), self.write("b.log", b))
        self.has("memory grant is named in one file only", out)

    def test_equal_headers_raise_no_notes(self):
        a = header_of() + EXCERPT.split("\n", 2)[2]
        _, out, _ = self.run_tool(self.write("a.log", a), self.write("b.log", a))
        self.lacks("== Notes ==", out)

    def test_a_column_the_other_build_cannot_write_says_so(self):
        render = stamped([render_line("grove.0")])
        a = header_of() + EXCERPT.split("\n", 2)[2] + render
        b = header_of(families=FAMILIES_LINE.replace("render=1", "render=0")) + EXCERPT.split("\n", 2)[2]
        _, out, _ = self.run_tool(self.write("a.log", a), self.write("b.log", b))
        notes = out[out.index("== Notes =="):]
        self.has("snap columns only in A", notes)
        self.has("render.*: B cannot contain them, its build writes no render lines (render=0)", notes)
        # The reverse direction: B has the lines, A cannot contain them
        _, out, _ = self.run_tool(self.write("c.log", b), self.write("d.log", a))
        notes = out[out.index("== Notes =="):]
        self.has("snap columns only in B", notes)
        self.has("render.*: A cannot contain them, its build writes no render lines (render=0)", notes)

    def test_a_missing_column_that_the_header_lists_is_reported_and_no_header_is_named(self):
        render = stamped([render_line("grove.0")])
        a = header_of() + EXCERPT.split("\n", 2)[2] + render
        b = header_of() + EXCERPT.split("\n", 2)[2]
        _, out, _ = self.run_tool(self.write("a.log", a), self.write("b.log", b))
        self.has("render.*: B lists render=1 yet has none", out)
        bare = EXCERPT.split("\n", 2)[2]
        _, out, _ = self.run_tool(self.write("c.log", a), self.write("d.log", bare))
        self.has("render.*: B has no measure line, so it cannot say whether its build writes render lines", out)


class SnapFamilyTests(MeasureTests):
    def snap_lines(self, label):
        return stamped([f"visibility rest snap: label={label} {REST_LINE}", f"vehicle bands snap: label={label} {BANDS_LINE}",
                        f"later thing snap: label={label} {LATER_LINE}"])

    def test_rest_bands_and_an_unknown_family_join_their_snap(self):
        text = header_of() + EXCERPT.split("\n", 2)[2] + self.snap_lines("grove.0")
        run = measure_compare.parse_run(self.write("measure.log", text))
        values = run.snaps[("grove.0", 0)].values
        self.assertEqual(values["rest.grass"], 40)
        self.assertEqual(values["rest.grass[2]"], 320)
        self.assertEqual(values["rest.plants[2]"], 30)
        self.assertEqual(values["rest.batches"], 44)
        self.assertEqual(values["rest.submit"], 1500)
        self.assertEqual(values["bands.b0"], 1.2)
        self.assertEqual(values["bands.b0[4]"], 2400)
        self.assertEqual(values["later_thing.alpha"], 3)
        self.assertEqual(values["later_thing.beta[2]"], 5)
        for name in ("rest.grass", "bands.b212[2]", "later_thing.beta"):
            self.assertIn(name, run.snap_columns)
        self.assertEqual(run.windows[0].values.get("rest.grass"), None)
        self.assertNotIn("rest.grass", run.snaps[("grove.90", 0)].values)

    def test_a_frame_stage_snap_line_joins_its_snap_under_its_tag(self):
        # The line as counters_3ds.cpp writes it: stages, counts of several parts and waits by stage
        line = ("counters render frame snap: label=grove.0 n=148 begin=120 vramtex=6400 rtshadow=350 setup=60 skinq=20 "
                "tail=150 bottom=80 vram=16/32/2100 promoted=4 evicted=2 redraws=57 wait=900/151 gpuidle=4100 "
                "wait.begin=3/148 wait.vramtex=897/3")
        text = header_of() + EXCERPT.split("\n", 2)[2] + stamped([line])
        run = measure_compare.parse_run(self.write("measure.log", text))
        values = run.snaps[("grove.0", 0)].values
        self.assertEqual(values["counters_render_frame.vramtex"], 6400)
        self.assertEqual(values["counters_render_frame.bottom"], 80)
        self.assertEqual(values["counters_render_frame.vram[3]"], 2100)
        self.assertEqual(values["counters_render_frame.wait[2]"], 151)
        self.assertEqual(values["counters_render_frame.gpuidle"], 4100)
        self.assertEqual(values["counters_render_frame.wait.vramtex"], 897)
        self.assertNotIn("counters_render_frame.vramtex", run.snaps[("grove.90", 0)].values)

    def test_the_context_line_is_not_an_unknown_family(self):
        run = measure_compare.parse_run(self.write("measure.log", EXCERPT))
        self.assertFalse(any(name.startswith("test_input") for name in run.snap_columns))
        self.assertEqual(run.snaps[("grove.0", 0)].context["clock"], "12:04")

    def test_periodic_rest_and_bands_lines_join_their_window(self):
        lines = EXCERPT.splitlines(keepends=True)
        at = next(index for index, line in enumerate(lines) if "counters update counts: " in line)
        lines.insert(at + 1, stamped([f"visibility rest: {REST_LINE}", f"vehicle bands: {BANDS_LINE}"]))
        run = measure_compare.parse_run(self.write("window.log", "".join(lines)))
        self.assertEqual(run.windows[0].values["rest.grass"], 40)
        self.assertEqual(run.windows[0].values["bands.b20"], 0.4)
        self.assertNotIn("rest.grass", run.snap_columns)

    def test_a_missing_family_is_explained_by_the_other_header(self):
        a = header_of() + EXCERPT.split("\n", 2)[2] + self.snap_lines("grove.0")
        none = "measure: counters=1 visibility=1 visrest=0 bands=0 update=1 render=1 visparts=0"
        b = header_of(families=none) + EXCERPT.split("\n", 2)[2]
        _, out, _ = self.run_tool(self.write("a.log", a), self.write("b.log", b))
        notes = out[out.index("== Notes =="):]
        self.has("rest.*: B cannot contain them, its build writes no visrest lines (visrest=0)", notes)
        self.has("bands.*: B cannot contain them, its build writes no bands lines (bands=0)", notes)
        self.lacks("later_thing.*:", notes)

    def test_a_file_without_visibility_lines_is_explained_by_its_header(self):
        a = header_of() + EXCERPT.split("\n", 2)[2]
        b = header_of(families=FAMILIES_LINE.replace("visibility=1", "visibility=0")) + drop_kind(
            EXCERPT.split("\n", 2)[2], "visibility snap")
        _, out, _ = self.run_tool(self.write("a.log", a), self.write("b.log", b))
        self.has("visibility.*: B cannot contain them, its build writes no visibility lines (visibility=0)", out)

    def test_a_header_without_the_family_key_says_it_does_not_name_it(self):
        a = header_of() + EXCERPT.split("\n", 2)[2] + self.snap_lines("grove.0")
        old = "measure: counters=1 update=1 render=1 visparts=0"
        b = header_of(families=old) + EXCERPT.split("\n", 2)[2]
        _, out, _ = self.run_tool(self.write("a.log", a), self.write("b.log", b))
        self.has("rest.*: B's measure line does not name visrest lines", out)
        self.has("line families differ: visibility A=1 B=?, visrest A=1 B=?, bands A=1 B=?", out)


class StatedTests(MeasureTests):
    def with_want(self, text, wants):
        # Appends want=... to the snap lines of the labels given
        for label, want in wants.items():
            text = re.sub(r"(test input: snap: " + re.escape(label) + r" clock=\S+ weather=\S+ far=\S+)", r"\1 want=" + want,
                          text)
        return text

    def test_snaps_on_the_held_clock_and_weather_raise_no_note(self):
        text = self.with_want(CLEAN, {"grove.0": "12:04/1", "grove.90": "12:05/1", "market.0": "-/-"})
        _, out, _ = self.run_tool(self.write("on.log", text))
        self.lacks("off the clock or weather", out)
        run = measure_compare.parse_run(self.write("on2.log", text))
        self.assertEqual(run.snaps[("grove.0", 0)].context["want"], "12:04/1")

    def test_snaps_off_the_held_values_are_listed_in_one_file_and_in_two(self):
        text = self.with_want(CLEAN, {"grove.0": "12:00/1", "grove.90": "12:05/2", "market.0": "11:00/3"})
        _, out, _ = self.run_tool(self.write("off.log", text))
        notes = out[out.index("== Notes =="):]
        self.has("file: 3 snaps off the clock or weather the script holds: grove.0(clock), grove.90(weather), "
                 "market.0(clock/weather)", notes)
        first, second = self.write("a.log", CLEAN), self.write("b.log", text)
        _, out, _ = self.run_tool(first, second)
        self.has("B: 3 snaps off the clock or weather the script holds", out)
        self.lacks("A: 3 snaps off", out)
        _, out, _ = self.run_tool(second, first)
        self.has("A: 3 snaps off the clock or weather the script holds", out)
        self.lacks("B: 3 snaps off", out)

    def test_a_part_the_script_does_not_hold_is_not_checked(self):
        text = self.with_want(CLEAN, {"grove.0": "12:00/-", "grove.90": "-/2", "market.0": "-/-"})
        _, out, _ = self.run_tool(self.write("part.log", text))
        notes = out[out.index("== Notes =="):] if "== Notes ==" in out else ""
        self.has("grove.0(clock)", notes)
        self.has("grove.90(weather)", notes)
        self.lacks("market.0", notes)
        self.lacks("grove.0(clock/weather)", notes)

    def test_a_weather_that_moves_between_two_types_is_off(self):
        text = CLEAN.replace("snap: grove.0 clock=12:04 weather=1/1", "snap: grove.0 clock=12:04 weather=1/2")
        text = self.with_want(text, {"grove.0": "12:04/1"})
        _, out, _ = self.run_tool(self.write("move.log", text))
        self.has("grove.0(weather)", out)


if __name__ == "__main__":
    unittest.main()
