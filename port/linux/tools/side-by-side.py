#!/usr/bin/env python3
"""Frames of the same scene from the Windows build under wine and from the Linux port, and how they differ (#4464).

usage: side-by-side.py scenes
       side-by-side.py windows EXE --scene NAME [--out DIR] [--work DIR]
       side-by-side.py linux GTA_SA --scene NAME [--out DIR] [--renderer gles2|vulkan]
       side-by-side.py renderers GTA_SA [--scene NAME ...] [--out DIR]
       side-by-side.py compare A B [--out DIR] [--name NAME] [--ramp-a BRIGHTNESS] [--grid COLSxROWS]
       side-by-side.py all EXE GTA_SA [--scene NAME ...] [--out DIR] [--work DIR]
       side-by-side.py saves EXE GTA_SA [--scene NAME] [--out DIR] [--work DIR]
       side-by-side.py matrix EXE [--clang EXE] [--clang-o2 EXE] [--linux GTA_SA] [--gpu] [--only LABELS] [--scene ...]

Both builds need the scene hook, scene-hook.patch next to this script: it isn't in src/, so apply it to a scratch
worktree (`git apply port/linux/tools/scene-hook.patch`) and build there, the Windows exe with
`build.py --nonmatching --link7` (build/link7/gta_sa_nonmatching.exe: build.py's own non-matching link places no
function or data the original hasn't, and the hook has both) and the port with CMake. With $GTASA_SCENE set, the hook
skips every cutscene, and 100 frames after the new game's intro cutscene has been skipped loads the scene around a fixed camera, puts the player and
a car of fixed colours in it, and from then on holds the clock, the weather and the camera every frame, with no peds,
no traffic and no HUD; it writes "applied" then "ready" (200 frames and 15 s of game time later, so the colour filter's
extra brightness has settled whatever the frame rate: #4792) into $GTASA_SCENE_READY. A scene may name
an area (an interior's: the restaurant's 1, the Four Dragons' 10) and keep the HUD (grove-hud); the fx-* scenes are
grove-noon with one post effect forced ($GTASA_SCENE_FX, at the start of CPostEffects::Render). The "menu" scene sets
$GTASA_SCENE_MENU instead: no game is started, and the main menu is grabbed 300 frames after it first shows (the mouse
cursor is wherever each Xvfb's pointer is). The matching exes are never touched.

windows: the exe runs under wine (D3D9 by wined3d, on GL) with tools/playtest.py's recipe: a prefix of its own made
under --work (never ~/.wine), its user folders real ones, sound through ALSA's null device, the intro's logos and
movies skipped in a throwaway copy, on a private Xvfb (an explicit display from :200 up) of the game's 800x600 with
openbox for the focus. Return through the menu ("Start Game", "New Game") until the hook says applied, then the root
window is grabbed when it says ready: <out>/<scene>-windows.ppm.

linux: the port runs on a private Xvfb, windowed (800x600), in tools' bubblewrap sandbox (no /dev/input, no udev, no
network), ALSOFT_DRIVERS=null, with GTASA_PORT_PLAY (out of the menu at once) and a test pad file whose `screenshot`
line takes the back buffer when the hook says ready: <out>/<scene>-linux.ppm, as the game drew it, and the window as
X shows it (through PC's gamma ramp, which the port applies at the swap): <out>/<scene>-linux-window.ppm.

compare: per-region statistics of B against A (the mean of each channel, the mean absolute difference, the share of
pixels more than 24 levels apart, PSNR) over a grid and the whole frame, and <out>/<name>-pair.png: A, B and their
difference times 4 side by side. --ramp-a applies PC's gamma ramp at that brightness (the menu's 0-512, 256 the
default) to A first, as a D3D9 display shows a frame that wine on Xvfb leaves without it.

renderers: linux once with each render queue backend (GTASA_RENDERER gles2, then vulkan: #4685's start-up choice,
#4718) for each scene, <out>/<scene>-linux-gles2.ppm and -vulkan.ppm, compared (A GL, B Vulkan), then a table.

all: windows, linux and compare for each scene (every scene if none is named), then a table of the whole frames.

saves: each build saves the scene in slot 0 ($GTASA_SAVE_SLOT; the hook gives the player $4464 first), then each save
is loaded by both builds ($GTASA_LOAD_SLOT: the main menu loads it as its load screen does), and what each load
reports 100 frames into the game is listed: the player's position and area, the clock, the money.

matrix (#4689): each scene by each build and renderer against the cl 13 exe's D3D9 under wine (cl13-d3d9): the clang
exe's d3d9, opengl and vulkan under wine (clang-*, --clang; clang-o2-* for a second build's, --clang-o2: the renderer
by $GTASA_SCENE_RENDERER, its dialog OK'd by $GTASA_SCENE_NODIALOG, wine's Vulkan on lavapipe), the port's gles2 and
vulkan on Xvfb (linux-*: llvmpipe and lavapipe, /dev/dri hidden by the sandbox) and with --gpu on the machine's GPU
(linux-*-gpu: SDL's offscreen driver, /dev/dri alone in the sandbox, Vulkan on $GTASA_GPU_VK_DRIVER_FILES if set). A
frame already in --out is kept (--again takes it again). <out>/matrix.md: each frame's |A-B| of 8x8 means and PSNR
against cl13-d3d9, and each run's frame rate: the hook's "ready <frame> <fps>", the real rate (GetTickCount) over the
second half of the settling frames, the frame limiter off.

Needs Xvfb, openbox, xdotool, ImageMagick's import and convert, wine (wineWow64Packages), bwrap; the devenv and
`nix-shell nix/linux-port-shell.nix --arg withXvfb true` have them. The game's data in deps/game.
"""
import argparse
import importlib.util
import math
import os
import shutil
import signal
import subprocess
import sys
import tempfile
import time

MAGICK = ["magick"] if shutil.which("magick") else ["convert"]
BLOCK = 8

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))
sys.path.insert(0, os.path.join(ROOT, "tools"))


def load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


playtest = load("playtest", os.path.join(ROOT, "tools", "playtest.py"))

GAME = os.path.join(ROOT, "deps", "game")
WIDTH, HEIGHT = 800, 600
# Scenes: the camera, where it looks, the clock, the weather (CWeather's types: 0 EXTRASUNNY_LA, 1 SUNNY_LA,
# 4 CLOUDY_LA, 9 FOGGY_SF, 16 RAINY_LA ...), the player (position, heading in degrees), a car (model, position,
# heading, its two colours: 0 for none). All in Grove Street, where a new game's player is, so streaming has it.
SCENES = {
    "grove-noon": dict(camera=(2445, -1680, 22), look=(2490, -1660, 14), clock=(12, 0), weather=1,
                       ped=(2475, -1668, 13.5, 270), car=(411, 2482, -1662, 13.5, 90, 1, 1)),
    "grove-evening": dict(camera=(2445, -1680, 22), look=(2490, -1660, 14), clock=(19, 30), weather=1,
                          ped=(2475, -1668, 13.5, 270), car=(411, 2482, -1662, 13.5, 90, 1, 1)),
    "grove-night": dict(camera=(2445, -1680, 22), look=(2490, -1660, 14), clock=(23, 0), weather=1,
                        ped=(2475, -1668, 13.5, 270), car=(411, 2482, -1662, 13.5, 90, 1, 1)),
    "grove-fog": dict(camera=(2445, -1680, 22), look=(2490, -1660, 14), clock=(12, 0), weather=9,
                      ped=(2475, -1668, 13.5, 270), car=(411, 2482, -1662, 13.5, 90, 1, 1), movingfog=False),
    "car-close": dict(camera=(2474, -1656, 15.5), look=(2482, -1662, 13.8), clock=(12, 0), weather=1,
                      ped=(2470, -1672, 13.5, 0), car=(411, 2482, -1662, 13.5, 90, 3, 1)),
    "skyline": dict(camera=(2330, -1560, 60), look=(1550, -1300, 50), clock=(17, 0), weather=1,
                    ped=(2475, -1668, 13.5, 270), car=(0, 0, 0, 0, 0, 0, 0)),
    # CJ's real-time shadow and the car's (#4744): close, from above, the sun from the east, overhead and the west
    "shadow-morning": dict(camera=(2471, -1673, 17), look=(2477, -1665, 13.5), clock=(8, 0), weather=0,
                           ped=(2475, -1668, 13.5, 270), car=(411, 2482, -1662, 13.5, 90, 1, 1)),
    "shadow-noon": dict(camera=(2471, -1673, 17), look=(2477, -1665, 13.5), clock=(12, 0), weather=0,
                        ped=(2475, -1668, 13.5, 270), car=(411, 2482, -1662, 13.5, 90, 1, 1)),
    "shadow-evening": dict(camera=(2471, -1673, 17), look=(2477, -1665, 13.5), clock=(18, 0), weather=0,
                           ped=(2475, -1668, 13.5, 270), car=(411, 2482, -1662, 13.5, 90, 1, 1)),
    "menu": dict(menu=True),  # the main menu, before any game ($GTASA_SCENE_MENU)
    "grove-hud": dict(camera=(2445, -1680, 22), look=(2490, -1660, 14), clock=(12, 0), weather=1,
                      ped=(2475, -1668, 13.5, 270), car=(411, 2482, -1662, 13.5, 90, 1, 1), hud=True),
    "copcar-envmap": dict(camera=(2477.5, -1657.5, 14.8), look=(2482, -1662, 13.6), clock=(12, 0), weather=1,
                          ped=(2470, -1672, 13.5, 0), car=(596, 2482, -1662, 13.5, 90, 0, 1)),
    "casino-envmap": dict(camera=(2070, 1483, 20), look=(2135, 1483, 25), clock=(12, 0), weather=1,
                          ped=(2075, 1480, 11, 90), car=(0, 0, 0, 0, 0, 0, 0)),
    "flamingo-envmap": dict(camera=(2020, 1150, 25), look=(1940, 1177, 35), clock=(12, 0), weather=1,
                            ped=(2025, 1150, 11, 90), car=(0, 0, 0, 0, 0, 0, 0)),
    "restaurant-dual": dict(camera=(452, -18, 1001.5), look=(444, -8, 1001), clock=(12, 0), weather=1,
                            ped=(452, -16, 999.7, 0), car=(0, 0, 0, 0, 0, 0, 0), area=1),
    "fourdragons-env": dict(camera=(1956, 1001, 995), look=(1956, 993, 994), clock=(12, 0), weather=1,
                            ped=(1955, 984, 992.5, 0), car=(0, 0, 0, 0, 0, 0, 0), area=10),
    # a 24/7 (interior 6, gen_int1.ipl's X7_11S): its shelves, products, counter and shopkeeper are the interior
    # system's (InteriorManager_c, furnitur.dat), placed when the camera or CJ is inside the shop's 2D effect (#4927)
    "shop-247": dict(camera=(-26.7, -56.6, 1005.2), look=(-22, -47, 1003), clock=(12, 0), weather=1,
                     ped=(-26.7, -54.5, 1003.55, 0), car=(0, 0, 0, 0, 0, 0, 0), area=6),
    # shop-247-counter: from inside, back towards the door
    "shop-247-counter": dict(camera=(-21, -47, 1005.2), look=(-27, -56, 1003), clock=(12, 0), weather=1,
                             ped=(-23, -50, 1003.55, 180), car=(0, 0, 0, 0, 0, 0, 0), area=6),
    # the sea off Santa Maria Beach from 3 m under the surface, CJ swimming above (#4735): the camera's underwaterness
    # turns on the underwater ripple, its tint and the heat haze pass (CPostEffects::Render), and the water's fog
    "underwater": dict(camera=(835, -2080, -3), look=(835, -2105, -1), clock=(12, 0), weather=1,
                       ped=(835, -2095, 0, 180), car=(0, 0, 0, 0, 0, 0, 0)),
    # the rain's grain (CPostEffects::Render's m_bRainEnable branch) and streaks; the moving fog off, as in grove-fog
    "grove-rain": dict(camera=(2445, -1680, 22), look=(2490, -1660, 14), clock=(12, 0), weather=16,
                       ped=(2475, -1668, 13.5, 270), car=(411, 2482, -1662, 13.5, 90, 1, 1), movingfog=False),
}
# The post effects (#4453, #4735), each forced on grove-noon by $GTASA_SCENE_FX, which the hook applies at the start
# of CPostEffects::Render (set in CGame::Process alone they were reset before it): night and infrared vision (with
# their grain), the heat haze, the speed blur (SpeedFX at speed 1), the darkness filter, the grain alone, the water
# ripple and tint above water, radiosity ("trails"), the CCTV lines and CPostEffects::Fog
FX = ("night", "infrared", "heathaze", "speed", "darkness", "grain", "water", "radiosity", "cctv", "fog")
for _fx in FX:
    SCENES["fx-" + _fx] = dict(SCENES["grove-noon"], fx=_fx)
SETTLE_FRAMES = 200
APPLY_TIMEOUT = 300
READY_TIMEOUT = 600
KEY_INTERVAL = 8
# a run of any build, the original's too, can stall for good on a loading screen (CdStreamSync's lost wakeup, see
# docs/symptoms and tools/playtest.py's notes): such a run is tried again
TRIES = 3
# wine's Vulkan driver for the Windows runs: lavapipe (x86-64: wine's wow64 Vulkan is the host's), never a GPU
LAVAPIPE_X64 = "/run/opengl-driver/share/vulkan/icd.d/lvp_icd.x86_64.json"


def scene_spec(name):
    s = SCENES[name]
    if s.get("menu"):
        return ""
    values = [*s["camera"], *s["look"], *s["clock"], s["weather"], *s["ped"], *s["car"]]
    if s.get("area") or s.get("hud"):
        values += [s.get("area", 0), 1 if s.get("hud") else 0]
    return " ".join("%g" % v for v in values)


def record_rate(ready, out, scene, kind):
    """The hook's "ready <frame> <fps>": the frame rate kept in <out>/<scene>-<kind>.fps."""
    found = marker(ready)
    if len(found) >= 3 and found[0] == "ready":
        with open(os.path.join(out, f"{scene}-{kind}.fps"), "w") as f:
            f.write(found[2] + "\n")
        print(f"{kind} {scene}: {found[2]} fps")


def marker(path):
    try:
        with open(path) as f:
            return f.read().split()
    except OSError:
        return []


def wait_marker(path, word, timeout, process, poke=None):
    start = last = time.time()
    while time.time() - start < timeout:
        found = marker(path)
        if found and found[0] == word:
            return True
        if process.poll() is not None:
            return False
        if poke and time.time() - last >= KEY_INTERVAL:
            poke()
            last = time.time()
        time.sleep(0.5)
    return False


def x(env, *args):
    return subprocess.run(args, env=env, capture_output=True, text=True).stdout


SAVE_NAME = "GTASAsf%d.b"


def run_windows(exe, scene, out, work, save=False, load=None, renderer=None, label="windows"):
    for attempt in range(TRIES):
        result = run_windows_once(exe, scene, out, work, save, load, renderer, label)
        if result:
            return result
        print(f"windows {scene}: trying again ({attempt + 1} of {TRIES})")
    return None


def run_windows_once(exe, scene, out, work, save=False, load=None, renderer=None, label="windows"):
    """The Windows build under wine on a private Xvfb, grabbed once the hook says the scene is ready. save: slot 0 is
    saved after that and copied to <out>/<scene>-windows.b. load: that file is slot 0, the hook loads it from the
    main menu, and what it reports 100 frames into the game is returned instead of a frame. renderer: the clang exe's
    (d3d9, opengl, vulkan: $GTASA_SCENE_RENDERER, its dialog OK'd at once, no intro); the frame is
    <out>/<scene>-<label>.ppm, the hook's frame rate (.fps), the renderer's log and Vulkan's shader flag sets
    (-shaders.txt, for vkspirv.py --merge) beside it."""
    os.makedirs(out, exist_ok=True)
    os.makedirs(work, exist_ok=True)
    template = os.path.join(work, "wine-template")
    playtest.prepare_prefix(template)
    run = tempfile.mkdtemp(prefix=f"win-{scene}-", dir=work)
    prefix = os.path.join(run, "prefix")
    subprocess.run(["cp", "-a", "--reflink=auto", template, prefix], check=True)
    user = os.path.join(playtest.user_folder(prefix), "Documents", playtest.USER_FILES)
    shutil.rmtree(user, ignore_errors=True)
    env = playtest.environment(prefix)
    ready = os.path.join(run, "ready")
    env["GTASA_SCENE_READY"] = "Z:" + ready.replace("/", "\\")
    if renderer:
        env.update(GTASA_SCENE_RENDERER=renderer, GTASA_SCENE_NODIALOG="1", GTASA_SCENE_NOINTRO="1")
        for name, suffix in (("GTASA_PORT_LOG", "renderer.log"), ("GTASA_PORT_VULKAN_SHADER_LOG", "shaders.txt")):
            path = os.path.abspath(os.path.join(out, f"{scene}-{label}-{suffix}"))
            env[name] = "Z:" + path.replace("/", "\\")
    # wine's Vulkan on lavapipe, never one of the machine's GPUs; its GL is llvmpipe already (Xvfb)
    lavapipe = os.environ.get("GTASA_WINE_VK_DRIVER_FILES", LAVAPIPE_X64)
    if os.path.exists(lavapipe):
        env["VK_DRIVER_FILES"] = lavapipe
    # the game's 800x600, which a first start would otherwise leave for the desktop's size (Xvfb's, #5554)
    os.makedirs(user, exist_ok=True)
    with open(os.path.join(user, "settings.ini"), "w") as f:
        f.write(f"[GTA:San Andreas]\nVideoMode={WIDTH}x{HEIGHT}x32\n")
    if load:
        shutil.copyfile(load, os.path.join(user, SAVE_NAME % 1))
        env["GTASA_LOAD_SLOT"] = "0"
    elif SCENES[scene].get("menu"):
        env["GTASA_SCENE_MENU"] = "1"
    else:
        env["GTASA_SCENE"] = scene_spec(scene)
        env["GTASA_SCENE_FRAMES"] = str(SETTLE_FRAMES)
        if SCENES[scene].get("fx"):
            env["GTASA_SCENE_FX"] = SCENES[scene]["fx"]
        if SCENES[scene].get("movingfog") is False:  # lx33's toggle (#4711): its sprites are random in each build
            env["GTASA_NO_MOVINGFOG"] = "1"
        if save:
            env["GTASA_SAVE_SLOT"] = "0"
    copy = f"side-by-side-{scene}-{label}.exe"
    copy_path = os.path.join(GAME, copy)
    shutil.copyfile(exe, copy_path)
    if not renderer:  # the clang exe has no cl 13 main loop for playtest's patch: $GTASA_SCENE_NOINTRO instead
        playtest.skip_intro(copy_path)
    kind = label + "-load" if load else label
    shot = os.path.join(out, f"{scene}-{label}.ppm")
    helpers = playtest.start_display(env, run, f"{WIDTH}x{HEIGHT}x24")
    result = None
    try:
        with open(os.path.join(out, f"{scene}-{kind}.log"), "w") as log:
            game = subprocess.Popen(["wine", copy], cwd=GAME, env=env, stdout=log, stderr=log)

            def poke():
                playtest.focus(env)
                if not load and not SCENES[scene].get("menu"):  # through the menu: "Start Game", "New Game"
                    subprocess.run(["xdotool", "key", "--clearmodifiers", "Return"], env=env)

            time.sleep(10)
            if load:
                if wait_marker(ready, "loaded", APPLY_TIMEOUT, game, poke):
                    result = " ".join(marker(ready))
            # the menu scene's "applied" may come and go before the first look: its "ready" will do
            elif wait_marker(ready, "ready" if SCENES[scene].get("menu") else "applied", APPLY_TIMEOUT, game, poke):
                playtest.focus(env)
                if wait_marker(ready, "ready", READY_TIMEOUT, game):
                    subprocess.run(["import", "-window", "root", "-depth", "8", shot], env=env, check=True)
                    result = shot
                    record_rate(ready, out, scene, kind)
                    if save:
                        if wait_marker(ready, "saved", READY_TIMEOUT, game):
                            print(f"windows {scene}: {' '.join(marker(ready))}")
                            shutil.copyfile(os.path.join(user, SAVE_NAME % 1),
                                            os.path.join(out, f"{scene}-windows.b"))
                        else:
                            print(f"windows {scene}: not saved")
    finally:
        subprocess.run(["wineserver", "-k"], env=env)
        subprocess.run(["wineserver", "-w"], env=env)
        helpers[0].kill()
        playtest.stop_xvfb(helpers[1])
        os.remove(copy_path)
        shutil.rmtree(run, ignore_errors=True)
    print(f"{kind} {scene}: {result or 'nothing (see the log)'}")
    return result


def run_linux(game_path, scene, out, save=False, load=None, renderer=None, gpu=False):
    """The port on a private Xvfb in the sandbox: the back buffer through the test pad's screenshot line, and the
    window as X shows it. save and load as run_windows's (<out>/<scene>-linux.b). renderer: the render queue backend
    ($GTASA_RENDERER), named in the frames' files (<out>/<scene>-linux-<renderer>.ppm); the selection window is skipped
    either way ($GTASA_PORT_SELECT=skip). gpu: on the machine's GPU (#4689): SDL's offscreen driver, no Xvfb and no
    window shot, /dev/dri alone in the sandbox's /dev, Vulkan on $GTASA_GPU_VK_DRIVER_FILES if set (the frames
    <out>/<scene>-linux-<renderer>-gpu.ppm). Vulkan's shader flag sets go to <out>/<scene>-<kind>-shaders.txt."""
    os.makedirs(out, exist_ok=True)
    run = tempfile.mkdtemp(prefix=f"lx-{scene}-")
    ready = os.path.join(run, "ready")
    pad = os.path.join(run, "pad")
    user = os.path.join(run, "user")
    open(pad, "w").close()
    kind = "linux-load" if load else "linux"
    if renderer:
        kind += "-" + renderer
    if gpu:
        kind += "-gpu"
    shot = os.path.join(out, f"{scene}-{kind}.ppm")
    window_shot = os.path.join(out, f"{scene}-{kind}-window.ppm")
    if not load:
        for path in (shot, window_shot):
            if os.path.exists(path):
                os.remove(path)
    xvfb, display = (None, None) if gpu else playtest.start_xvfb(run, "1024x768x24")
    env = dict(os.environ, SDL_VIDEODRIVER="offscreen" if gpu else "x11", ALSOFT_DRIVERS="null", GTASA_PORT_TRACE="1",
               GTASA_PORT_WINDOWED="1", GTASA_USER_DIR=user, GTASA_PORT_TEST_PAD=pad, GTASA_SCENE_READY=ready,
               GTASA_PORT_SELECT="skip",
               GTASA_PORT_VULKAN_SHADER_LOG=os.path.abspath(os.path.join(out, f"{scene}-{kind}-shaders.txt")))
    if display:
        env["DISPLAY"] = display
    else:
        env.pop("DISPLAY", None)
        env["MESA_SHADER_CACHE_DIR"] = os.path.join(run, "mesa-cache")
        if os.environ.get("GTASA_GPU_VK_DRIVER_FILES"):
            env["VK_DRIVER_FILES"] = os.environ["GTASA_GPU_VK_DRIVER_FILES"]
    if renderer:
        env["GTASA_RENDERER"] = renderer
    env.pop("WAYLAND_DISPLAY", None)
    # the game's 800x600, which a first start would otherwise leave for the desktop's size (Xvfb's, #5554)
    os.makedirs(user, exist_ok=True)
    with open(os.path.join(user, "settings.ini"), "w") as f:
        f.write(f"[GTA:San Andreas]\nVideoMode={WIDTH}x{HEIGHT}x32\n")
    if load:
        shutil.copyfile(load, os.path.join(user, SAVE_NAME % 1))
        env["GTASA_LOAD_SLOT"] = "0"
    elif SCENES[scene].get("menu"):
        env["GTASA_SCENE_MENU"] = "1"
    else:
        env.update(GTASA_PORT_PLAY="1", GTASA_SCENE=scene_spec(scene), GTASA_SCENE_FRAMES=str(SETTLE_FRAMES))
        if SCENES[scene].get("fx"):
            env["GTASA_SCENE_FX"] = SCENES[scene]["fx"]
        if SCENES[scene].get("movingfog") is False:  # lx33's toggle (#4711): its sprites are random in each build
            env["GTASA_NO_MOVINGFOG"] = "1"
        if save:
            env["GTASA_SAVE_SLOT"] = "0"
    game_path = os.path.abspath(game_path)
    command = ["bwrap", "--unshare-net", "--dev-bind", "/", "/", "--dev", "/dev", "--tmpfs", "/run/udev"]
    if gpu:
        command += ["--dev-bind", "/dev/dri", "/dev/dri"]
    command += ["--die-with-parent", "--", game_path, "--data", GAME]
    result = None
    game = None
    try:
        with open(os.path.join(out, f"{scene}-{kind}.log"), "w") as log:
            game = subprocess.Popen(command, env=env, stdout=log, stderr=subprocess.STDOUT)
            if load:
                if wait_marker(ready, "loaded", APPLY_TIMEOUT, game):
                    result = " ".join(marker(ready))
            elif wait_marker(ready, "ready", APPLY_TIMEOUT + READY_TIMEOUT, game):
                with open(pad, "a") as f:
                    f.write(f"screenshot {shot}\n")
                for _ in range(120):
                    if os.path.exists(shot) or game.poll() is not None:
                        break
                    time.sleep(0.5)
                time.sleep(1)
                window = x(env, "xdotool", "search", "--name", "San Andreas").split() if display else []
                if window:
                    subprocess.run(["import", "-window", window[0], "-depth", "8", window_shot], env=env)
                if os.path.exists(shot):
                    result = shot
                    record_rate(ready, out, scene, kind)
                if save:
                    if wait_marker(ready, "saved", READY_TIMEOUT, game):
                        print(f"linux {scene}: {' '.join(marker(ready))}")
                        shutil.copyfile(os.path.join(user, SAVE_NAME % 1), os.path.join(out, f"{scene}-linux.b"))
                    else:
                        print(f"linux {scene}: not saved")
    finally:
        if game and game.poll() is None:
            game.send_signal(signal.SIGTERM)  # bwrap passes it on with --die-with-parent's sandbox ending
            try:
                game.wait(30)
            except subprocess.TimeoutExpired:
                game.kill()
                game.wait()
        if xvfb:
            playtest.stop_xvfb(xvfb)
        shutil.rmtree(run, ignore_errors=True)
    print(f"{kind} {scene}: {result or 'nothing (see the log)'}")
    return result


# ---- images: binary PPMs, others through ImageMagick ----

def read_image(path):
    if not path.endswith(".ppm"):
        data = subprocess.run(MAGICK + [path, "-depth", "8", "ppm:-"], capture_output=True, check=True).stdout
    else:
        with open(path, "rb") as f:
            data = f.read()
    fields = []
    i = 0
    while len(fields) < 4:
        while data[i:i + 1].isspace():
            i += 1
        if data[i:i + 1] == b"#":
            i = data.index(b"\n", i) + 1
            continue
        j = i
        while not data[j:j + 1].isspace():
            j += 1
        fields.append(data[i:j])
        i = j
    if fields[0] != b"P6" or fields[3] != b"255":
        sys.exit(f"{path}: not an 8-bit binary PPM")
    w, h = int(fields[1]), int(fields[2])
    pixels = data[i + 1:i + 1 + w * h * 3]
    return w, h, pixels


def crop(image, w, h):
    """The top left w x h of an image (the wine desktop is the game's mode; the port's window shot may be bigger)."""
    iw, ih, pixels = image
    if (iw, ih) == (w, h):
        return image
    if iw < w or ih < h:
        sys.exit(f"an image of {iw}x{ih} is smaller than {w}x{h}")
    rows = [pixels[y * iw * 3:(y * iw + w) * 3] for y in range(h)]
    return w, h, b"".join(rows)


def gamma_ramp(brightness):
    """CGamma::setGamma's ramp at the menu's brightness: pow((i + 1) / 256, 1.2 - 0.7 * brightness / 512)."""
    exponent = 1.0 - 0.7 * brightness / 512.0 + 0.2
    return bytes(min(255, int(math.pow((i + 1) / 256.0, exponent) * 65535) >> 8) for i in range(256))


def write_ppm(path, w, h, pixels):
    with open(path, "wb") as f:
        f.write(b"P6\n%d %d\n255\n" % (w, h))
        f.write(pixels)


def block_means(pixels, w, h):
    """Each BLOCK x BLOCK block's mean of each channel, as {(bx, by): (r, g, b)}: a low pass, so an edge a pixel to one
    side (rasterisation, texture filtering) weighs little and a shading difference over an area stays."""
    means = {}
    for by in range(h // BLOCK):
        sums = [[0, 0, 0] for _ in range(w // BLOCK)]
        for y in range(by * BLOCK, (by + 1) * BLOCK):
            row = pixels[y * w * 3:(y * w + (w // BLOCK) * BLOCK) * 3]
            for bx in range(w // BLOCK):
                chunk = row[bx * BLOCK * 3:(bx + 1) * BLOCK * 3]
                for c in range(3):
                    sums[bx][c] += sum(chunk[c::3])
        for bx in range(w // BLOCK):
            means[bx, by] = tuple(v / (BLOCK * BLOCK) for v in sums[bx])
    return means


def region_stats(a, b, w, x0, y0, x1, y1, blocks=None):
    sums_a = [0, 0, 0]
    sums_b = [0, 0, 0]
    absdiff = 0
    sq = 0
    far = 0
    n = 0
    for y in range(y0, y1):
        start = (y * w + x0) * 3
        end = (y * w + x1) * 3
        ra = a[start:end]
        rb = b[start:end]
        for c in range(3):
            ca = ra[c::3]
            cb = rb[c::3]
            sums_a[c] += sum(ca)
            sums_b[c] += sum(cb)
        diffs = [abs(p - q) for p, q in zip(ra, rb)]
        absdiff += sum(diffs)
        sq += sum(d * d for d in diffs)
        far += sum(1 for i in range(0, len(diffs), 3) if max(diffs[i], diffs[i + 1], diffs[i + 2]) > 24)
        n += x1 - x0
    mse = sq / (n * 3)
    low = []
    if blocks:
        ma, mb = blocks
        for (bx, by), va in ma.items():
            if x0 <= bx * BLOCK and (bx + 1) * BLOCK <= x1 and y0 <= by * BLOCK and (by + 1) * BLOCK <= y1:
                low.append(sum(abs(p - q) for p, q in zip(va, mb[bx, by])) / 3)
    return {
        "block": sum(low) / len(low) if low else 0.0,
        "mean_a": [s / n for s in sums_a],
        "mean_b": [s / n for s in sums_b],
        "mad": absdiff / (n * 3),
        "far": far / n,
        "psnr": 99.0 if mse == 0 else 10 * math.log10(255 * 255 / mse),
    }


def compare(path_a, path_b, out, name, ramp_a=None, grid=(4, 3)):
    wa, ha, a = read_image(path_a)
    w, h, b = read_image(path_b)
    _, _, a = crop((wa, ha, a), w, h)
    if ramp_a is not None:
        a = a.translate(gamma_ramp(ramp_a))
    os.makedirs(out, exist_ok=True)
    diff = bytes(min(255, abs(p - q) * 4) for p, q in zip(a, b))
    pair = os.path.join(out, f"{name}-pair.png")
    rows = []
    for y in range(h):
        s = y * w * 3
        rows.append(a[s:s + w * 3] + b[s:s + w * 3] + diff[s:s + w * 3])
    raw = os.path.join(out, f"{name}-pair.ppm")
    write_ppm(raw, w * 3, h, b"".join(rows))
    subprocess.run(MAGICK + [raw, pair], check=True)
    os.remove(raw)
    cols, nrows = grid
    print(f"{name}: A {path_a}{' (ramped %d)' % ramp_a if ramp_a is not None else ''}, B {path_b}, {w}x{h}")
    print("  region        mean A (R G B)     mean B (R G B)     |A-B|  >24    PSNR  |A-B| of %dx%d means" % (BLOCK, BLOCK))
    blocks = (block_means(a, w, h), block_means(b, w, h))
    results = {}
    cells = [("frame", 0, 0, w, h)]
    for r in range(nrows):
        for c in range(cols):
            cells.append((f"r{r}c{c}", c * w // cols, r * h // nrows, (c + 1) * w // cols, (r + 1) * h // nrows))
    for label, x0, y0, x1, y1 in cells:
        st = region_stats(a, b, w, x0, y0, x1, y1, blocks)
        results[label] = st
        print("  %-8s  %5.1f %5.1f %5.1f  %5.1f %5.1f %5.1f  %5.1f  %4.0f%%  %5.1f  %5.1f" % (
            label, *st["mean_a"], *st["mean_b"], st["mad"], st["far"] * 100, st["psnr"], st["block"]))
    print(f"  pair: {pair}")
    return results


# ---- matrix (#4689): every renderer of every build against the cl 13 exe's D3D9 ----

def ramped(label):
    """The clang exe's GL and Vulkan frames under wine carry PC's gamma ramp (RWMBR applies it at the swap, and the
    root window grab sees it) where wined3d's D3D9 leaves it to the X screen, which Xvfb ignores: they are compared
    with the ramp put on the reference (the menu's default brightness, 256)."""
    return label.startswith("clang-") and not label.endswith("-d3d9")


def matrix(args):
    """Each scene by each build and renderer against the reference (A: the cl 13 exe on wined3d's D3D9): the whole
    frames' |A-B| of 8x8 means and PSNR, and each run's frame rate, in <out>/matrix.md."""
    out, work = args.out, os.path.abspath(args.work)
    runs = [("cl13-d3d9", lambda sc: run_windows(os.path.abspath(args.reference), sc, out, work, label="cl13-d3d9"))]
    for name, exe in (("clang", args.clang), ("clang-o2", args.clang_o2)):
        for r in (args.clang_renderers.split(",") if exe else ()):
            runs.append((f"{name}-{r}", lambda sc, r=r, exe=exe, label=f"{name}-{r}": run_windows(
                os.path.abspath(exe), sc, out, work, renderer=r, label=label)))
    for r in (args.linux_renderers.split(",") if args.linux else ()):
        runs.append((f"linux-{r}", lambda sc, r=r: run_linux(args.linux, sc, out, renderer=r)))
        if args.gpu:
            runs.append((f"linux-{r}-gpu", lambda sc, r=r: run_linux(args.linux, sc, out, renderer=r, gpu=True)))
    only = set(args.only.split(",")) if args.only else None
    scenes = args.scene or list(SCENES)
    if not args.table_only:
        for scene in scenes:
            for label, run in runs:
                if only and label not in only:
                    continue
                if not args.again and os.path.exists(os.path.join(out, f"{scene}-{label}.ppm")):
                    continue
                run(scene)
    labels = [label for label, _ in runs]
    head = ["| scene | " + " | ".join(labels) + " |", "|---" * (len(labels) + 1) + "|"]
    lines, rates = list(head), list(head)
    for scene in scenes:
        ref = os.path.join(out, f"{scene}-cl13-d3d9.ppm")
        cells, fps = [], []
        for label in labels:
            frame = os.path.join(out, f"{scene}-{label}.ppm")
            rate = os.path.join(out, f"{scene}-{label}.fps")
            fps.append(open(rate).read().strip() if os.path.exists(rate) else "-")
            if not os.path.exists(frame) or not os.path.exists(ref):
                cells.append("no frame")
            elif label == "cl13-d3d9":
                cells.append("reference")
            else:
                st = compare(ref, frame, out, f"{scene}-{label}", 256 if ramped(label) else None)["frame"]
                cells.append("%.1f / %.1f" % (st["block"], st["psnr"]))
        lines.append(f"| {scene} | " + " | ".join(cells) + " |")
        rates.append(f"| {scene} | " + " | ".join(fps) + " |")
    text = ("|A-B| of 8x8 means / PSNR (dB) of the whole frame against cl13-d3d9 (clang-*-opengl and -vulkan: against "
            "cl13-d3d9 through PC's gamma ramp)\n\n" + "\n".join(lines) +
            "\n\nframes a second over frames %d-%d after applied\n\n" % (SETTLE_FRAMES // 2, SETTLE_FRAMES) +
            "\n".join(rates) + "\n")
    with open(os.path.join(out, "matrix.md"), "w") as f:
        f.write(text)
    print(text)
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)
    sub.add_parser("scenes")
    p = sub.add_parser("windows")
    p.add_argument("exe")
    p.add_argument("--scene", required=True, choices=SCENES)
    p.add_argument("--out", default="side-by-side")
    p.add_argument("--work", default="side-by-side/work")
    p = sub.add_parser("linux")
    p.add_argument("game")
    p.add_argument("--scene", required=True, choices=SCENES)
    p.add_argument("--out", default="side-by-side")
    p.add_argument("--renderer", choices=("gles2", "vulkan"))
    p = sub.add_parser("renderers")
    p.add_argument("game")
    p.add_argument("--scene", action="append", choices=SCENES)
    p.add_argument("--out", default="side-by-side")
    p = sub.add_parser("compare")
    p.add_argument("a")
    p.add_argument("b")
    p.add_argument("--out", default="side-by-side")
    p.add_argument("--name")
    p.add_argument("--ramp-a", type=int)
    p.add_argument("--grid", default="4x3")
    p = sub.add_parser("all")
    p.add_argument("exe")
    p.add_argument("game")
    p.add_argument("--scene", action="append", choices=SCENES)
    p.add_argument("--out", default="side-by-side")
    p.add_argument("--work", default="side-by-side/work")
    p = sub.add_parser("saves")
    p.add_argument("exe")
    p.add_argument("game")
    p.add_argument("--scene", default="grove-noon", choices=SCENES)
    p.add_argument("--out", default="side-by-side")
    p.add_argument("--work", default="side-by-side/work")
    p = sub.add_parser("matrix")
    p.add_argument("reference", help="the cl 13 exe with the hook (build/link7/gta_sa_nonmatching.exe)")
    p.add_argument("--clang", help="the clang exe with the hook (a Windows build of the hooked tree: tools/windows.py --arch x86)")
    p.add_argument("--clang-o2", help="a second Windows exe with the hook (another build of it)")
    p.add_argument("--clang-renderers", default="d3d9,opengl,vulkan")
    p.add_argument("--linux", help="the port with the hook")
    p.add_argument("--linux-renderers", default="gles2,vulkan")
    p.add_argument("--gpu", action="store_true", help="the port on the machine's GPU too (linux-*-gpu)")
    p.add_argument("--only", help="the runs to take now, by label (cl13-d3d9,clang-vulkan,linux-gles2-gpu ...)")
    p.add_argument("--again", action="store_true", help="take frames already in --out again")
    p.add_argument("--table-only", action="store_true", help="no runs: the table from the frames in --out")
    p.add_argument("--scene", action="append", choices=SCENES)
    p.add_argument("--out", default="side-by-side")
    p.add_argument("--work", default="side-by-side/work")
    args = parser.parse_args()

    # so a stopped run still ends its game, wine and Xvfb (the finally blocks)
    signal.signal(signal.SIGTERM, lambda *_: sys.exit("stopped"))
    if args.command == "scenes":
        for name in SCENES:
            fx = SCENES[name].get("fx")
            print(f"{name}: GTASA_SCENE='{scene_spec(name)}'" + (f" GTASA_SCENE_FX={fx}" if fx else ""))
        return 0
    if args.command != "compare" and not os.path.exists(os.path.join(GAME, "models", "gta3.img")):
        sys.exit("the game's data has to be in deps/game")
    if args.command == "matrix":
        return matrix(args)
    if args.command == "windows":
        return 0 if run_windows(os.path.abspath(args.exe), args.scene, args.out, os.path.abspath(args.work)) else 1
    if args.command == "linux":
        return 0 if run_linux(args.game, args.scene, args.out, renderer=args.renderer) else 1
    if args.command == "renderers":
        rows = []
        for scene in args.scene or list(SCENES):
            a = run_linux(args.game, scene, args.out, renderer="gles2")
            b = run_linux(args.game, scene, args.out, renderer="vulkan")
            st = compare(a, b, args.out, f"{scene}-renderers")["frame"] if a and b else None
            rows.append((scene, st))
        print("\n| scene | \\|A-B\\| | >24 | PSNR | \\|A-B\\| of %dx%d means |" % (BLOCK, BLOCK))
        print("|---|---|---|---|---|")
        for scene, st in rows:
            print("| %s | %.1f | %.0f%% | %.1f | %.1f |" % (scene, st["mad"], st["far"] * 100, st["psnr"], st["block"])
                  if st else f"| {scene} | no frames | | | |")
        return 0
    if args.command == "compare":
        cols, rows = (int(v) for v in args.grid.split("x"))
        name = args.name or os.path.splitext(os.path.basename(args.b))[0]
        compare(args.a, args.b, args.out, name, args.ramp_a, (cols, rows))
        return 0
    if args.command == "saves":
        exe = os.path.abspath(args.exe)
        work = os.path.abspath(args.work)
        run_windows(exe, args.scene, args.out, work, save=True)
        run_linux(args.game, args.scene, args.out, save=True)
        saves = {who: os.path.join(args.out, f"{args.scene}-{who}.b") for who in ("windows", "linux")}
        rows = []
        for who, path in saves.items():
            if not os.path.exists(path):
                rows.append((who, "-", "no save"))
                continue
            rows.append((who, "windows", run_windows(exe, args.scene, args.out, work, load=path) or "didn't load"))
            rows.append((who, "linux", run_linux(args.game, args.scene, args.out, load=path) or "didn't load"))
        if all(os.path.exists(p) for p in saves.values()):
            a, b = (open(p, "rb").read() for p in saves.values())
            print(f"saves: windows {len(a)} bytes, linux {len(b)} bytes, "
                  f"{sum(1 for p, q in zip(a, b) if p != q)} bytes differ")
        print(f"scene {args.scene}: {scene_spec(args.scene)}, money 4464")
        print("\n| saved by | loaded by | what the load reports |")
        print("|---|---|---|")
        for row in rows:
            print("| %s | %s | %s |" % row)
        return 0
    table = []
    for scene in args.scene or list(SCENES):
        a = run_windows(os.path.abspath(args.exe), scene, args.out, os.path.abspath(args.work))
        b = run_linux(args.game, scene, args.out)
        if a and b:
            st = compare(a, b, args.out, scene)["frame"]
            window = os.path.join(args.out, f"{scene}-linux-window.ppm")
            ramped = compare(a, window, args.out, f"{scene}-ramped", 256)["frame"] if os.path.exists(window) else None
            table.append((scene, st, ramped))
        else:
            table.append((scene, None, None))
    print("\n| scene | \\|A-B\\| | >24 | PSNR | \\|A-B\\| of %dx%d means | ramped: \\|A-B\\| of means |" % (BLOCK, BLOCK))
    print("|---|---|---|---|---|---|")
    for scene, st, ramped in table:
        if not st:
            print(f"| {scene} | no frames | | | | |")
            continue
        r = "%.1f" % ramped["block"] if ramped else ""
        print("| %s | %.1f | %.0f%% | %.1f | %.1f | %s |" % (scene, st["mad"], st["far"] * 100, st["psnr"], st["block"], r))
    return 0


if __name__ == "__main__":
    sys.exit(main())
