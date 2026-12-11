#!/usr/bin/env python3
"""End to end: console-deploy.py against a host build of the console file server.

The server is the `host` example of its `server` crate, run on loopback with a
temporary directory as the SD card. Point CONSOLE_DEPLOY_TEST_SERVER at that
binary; without it the tests look for build/console-deploy-host/release/examples/host
under the repository and are skipped when no binary exists. Nothing here
touches a real console: every address is 127.0.0.1 on a port chosen at run time.
"""

import hashlib
import importlib.util
import json
import os
from pathlib import Path
import re
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[3]
SCRIPT = ROOT / "port" / "3ds" / "tools" / "console-deploy.py"
SERVER = Path(os.environ.get("CONSOLE_DEPLOY_TEST_SERVER")
              or ROOT / "build" / "console-deploy-host" / "release" / "examples" / "host")
SPEC = importlib.util.spec_from_file_location("test_console_deploy", Path(__file__).with_name("test_console_deploy.py"))
unit = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(unit)

MIB = 1 << 20
FIGURES = []


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


class HostServer:
    # The server starts with its PIN on.
    def __init__(self, env=None, card=None, pin=None):
        # task-8.30: a fixed PIN and a card kept for the next start
        self.directory = None if card else tempfile.TemporaryDirectory(prefix="console-deploy-card-")
        self.card = Path(card or self.directory.name)
        if pin:
            settings = self.card / "3ds" / "hub3d" / "settings.ini"
            settings.parent.mkdir(parents=True, exist_ok=True)
            settings.write_text(f"pin=on\npin_code={pin}\n")
        self.started = time.monotonic()
        self.process = subprocess.Popen([str(SERVER), str(self.card), "0"], stdout=subprocess.PIPE, text=True,
                                        env=dict(os.environ, **(env or {})))
        line = self.process.stdout.readline()
        match = re.match(r"http://127\.0\.0\.1:(\d+)/ PIN: (\d+)", line)
        if not match:
            self.stop()
            raise RuntimeError(f"the host server did not start with a PIN: {line!r}")
        self.port, self.pin = int(match.group(1)), match.group(2)
        self.url = f"http://127.0.0.1:{self.port}"

    def stop(self, keep_card=False):
        self.process.terminate()
        self.process.wait(timeout=10)
        self.process.stdout.close()
        if self.directory and not keep_card:
            self.directory.cleanup()

    def gtasa(self, *names):
        return self.card.joinpath("3ds", "gtasa", *names)


class Relay:
    # Forwards a port; cuts an upload or a COPY reply.
    def __init__(self, target_port, cut_after=None, on_cut=None, drop_copy_replies=0):
        self.target_port = target_port
        self.cut_after = cut_after
        # task-8.27: after a cut; COPY replies to drop
        self.on_cut = on_cut
        self.drop_copy_replies = drop_copy_replies
        self.dropped_copies = 0
        self.sent = 0
        self.cuts = 0
        self.lock = threading.Lock()
        # task-8.30: the server is away
        self.down = False
        self.listener = socket.socket()
        self.listener.bind(("127.0.0.1", 0))
        self.listener.listen(16)
        self.port = self.listener.getsockname()[1]
        threading.Thread(target=self.accept, daemon=True).start()

    def accept(self):
        while True:
            try:
                client, _ = self.listener.accept()
            except OSError:
                return
            if self.down:
                client.close()
                continue
            threading.Thread(target=self.serve, args=(client,), daemon=True).start()

    def serve(self, client):
        upstream = socket.create_connection(("127.0.0.1", self.target_port))
        request = {"copy": False}
        threading.Thread(target=self.forward, args=(client, upstream, True, request), daemon=True).start()
        threading.Thread(target=self.forward, args=(upstream, client, False, request), daemon=True).start()

    def forward(self, source, target, counted, request):
        try:
            while True:
                data = source.recv(65536)
                if not data:
                    break
                if counted and data.startswith(b"COPY "):
                    request["copy"] = True
                if not counted and request["copy"]:
                    with self.lock:
                        if self.drop_copy_replies:
                            # The copy is made; its answer never arrives
                            self.drop_copy_replies -= 1
                            self.dropped_copies += 1
                            break
                if counted:
                    with self.lock:
                        if self.cut_after is not None and self.sent + len(data) >= self.cut_after:
                            data = data[:max(self.cut_after - self.sent, 0)]
                            self.sent += len(data)
                            self.cut_after = None
                            self.cuts += 1
                            if self.on_cut:
                                threading.Timer(0.5, self.on_cut).start()
                            target.sendall(data)
                            break
                        self.sent += len(data)
                target.sendall(data)
        except OSError:
            pass
        finally:
            for end in (source, target):
                try:
                    end.close()
                except OSError:
                    pass

    def stop(self):
        self.listener.close()


@unittest.skipUnless(SERVER.is_file(), "no host build of the console file server; set CONSOLE_DEPLOY_TEST_SERVER")
class HostServerTests(unittest.TestCase):
    def setUp(self):
        self.server = HostServer()
        self.addCleanup(self.server.stop)
        self.temporary = tempfile.TemporaryDirectory(prefix="console-deploy-local-")
        self.addCleanup(self.temporary.cleanup)
        self.local = Path(self.temporary.name)
        # task-8.35: a run names no game file unless a test lists some
        self.game_files = self.local / "game-files.list"
        self.game_files.write_text("# no files\n")

    def deploy(self, *arguments, url=None, env=None, pin=True):
        environment = {"PATH": os.environ.get("PATH", ""), "CONSOLE_DEPLOY_URL": url or self.server.url,
                       "CONSOLE_DEPLOY_GAME_FILES": str(self.game_files)}
        if pin:
            environment["CONSOLE_DEPLOY_PIN"] = self.server.pin
        environment.update(env or {})
        done = subprocess.run([sys.executable, "-I", str(SCRIPT), *arguments], env=environment, text=True,
                              capture_output=True, timeout=600)
        return done.returncode, done.stdout, done.stderr

    def make_game(self, big=70 * MIB):
        game = self.local / "game"
        layout = {
            "data/gta.dat": os.urandom(2000), "data/maps/LA/la.ide": os.urandom(5000),
            "data/maps/name with space.dat": os.urandom(777), "data/empty.dat": b"",
            "anim/anim.img": os.urandom(3 * MIB), "models/gta3.img": os.urandom(MIB),
            "text/american.gxt": os.urandom(4096), "audio/CONFIG/BankLkup.dat": os.urandom(300),
        }
        for name, data in layout.items():
            path = game / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
        with open(game / "audio" / "streams.bin", "wb") as handle:
            for _ in range(big // MIB):
                handle.write(os.urandom(MIB))
        cache = self.local / "textures.cache"
        cache.write_bytes(os.urandom(5 * MIB))
        return game, cache

    def assert_mirrored(self, game, cache=None):
        for path in game.rglob("*"):
            if path.is_file():
                remote = self.server.gtasa(*path.relative_to(game).parts)
                self.assertTrue(remote.is_file(), remote)
                self.assertEqual(remote.stat().st_size, path.stat().st_size, remote)
                self.assertEqual(sha(remote), sha(path), remote)
        if cache is not None:
            self.assertEqual(sha(self.server.gtasa("texcache", "textures.cache")), sha(cache))
        leftovers = [path for path in self.server.gtasa().rglob(".*.part")]
        self.assertEqual(leftovers, [])

    def test_the_whole_flow(self):
        game, cache = self.make_game()
        big = game / "audio" / "streams.bin"
        self.assertGreater(big.stat().st_size, 64 * MIB)

        code, out, err = self.deploy("status")
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("transfers: idle", out)

        code, out, err = self.deploy("--dry-run", "sync-data", "--game-dir", str(game), "--cache", str(cache))
        self.assertEqual((code, err), (0, ""))
        self.assertIn("estimate:", out)
        self.assertFalse(self.server.gtasa().exists())

        code, out, err = self.deploy("sync-data", "--game-dir", str(game), "--cache", str(cache))
        self.assertEqual((code, err), (0, ""), out)
        self.assert_mirrored(game, cache)
        done = re.search(r"done: sent (\d+) files, ([\d,]+) bytes in .*\(([\d.]+) MB/s\)", out)
        self.assertIsNotNone(done, out)
        FIGURES.append(f"first push: {done.group(1)} files, {done.group(2)} bytes, {done.group(3)} MB/s on loopback")

        code, out, err = self.deploy("sync-data", "--game-dir", str(game), "--cache", str(cache))
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("sent 0 files, 0 bytes", out)
        self.assertNotIn("  send ", out)
        self.assertNotIn("  replace ", out)

        (game / "text" / "american.gxt").write_bytes(os.urandom(4096))
        (game / "models" / "gta3.img").write_bytes(os.urandom(MIB + 11))
        code, out, err = self.deploy("sync-data", "--game-dir", str(game), "--cache", str(cache))
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("sent 2 files", out)
        self.assert_mirrored(game, cache)

        stray = self.server.gtasa("data", "stray.dat")
        stray.write_bytes(b"left over")
        user_file = self.server.gtasa("user", "gta_sa.set")
        user_file.parent.mkdir(parents=True, exist_ok=True)
        user_file.write_bytes(b"settings")
        for extra in ([], ["--delete-extra"]):
            code, out, err = self.deploy("sync-data", "--game-dir", str(game), *extra)
            self.assertEqual((code, err), (0, ""), out)
            self.assertIn("extra    /3ds/gtasa/data/stray.dat", out)
            self.assertTrue(stray.exists())
        code, out, err = self.deploy("sync-data", "--game-dir", str(game), "--delete-extra", "--yes")
        self.assertEqual((code, err), (0, ""), out)
        self.assertFalse(stray.exists())
        self.assertTrue(user_file.exists())
        self.assert_mirrored(game, cache)

        flag, scale = self.server.gtasa("user", "flush-explicit"), self.server.gtasa("user", "draw-distance")
        self.assertEqual(self.deploy("switch", "set", "flush-explicit")[0], 0)
        self.assertEqual(self.deploy("switch", "set", "draw-distance", "0.7")[0], 0)
        self.assertEqual((flag.read_bytes(), scale.read_bytes()), (b"", b"0.7\n"))
        code, out, _ = self.deploy("switch", "list")
        self.assertIn("draw-distance: present, 4 bytes: 0.7", out)
        self.assertEqual(self.deploy("switch", "clear", "flush-explicit")[0], 0)
        self.assertEqual(self.deploy("switch", "clear", "draw-distance")[0], 0)
        self.assertFalse(flag.exists() or scale.exists())
        code, out, _ = self.deploy("switch", "clear", "draw-distance")
        self.assertIn("already absent", out)

        logs = {"headless.log": b"[1] startup: native headless\n", "headless.prev.log": b"[0] earlier\n",
                "colour.log": b"colour class: x\n"}
        for name, data in logs.items():
            self.server.gtasa("user", name).write_bytes(data)
        code, out, err = self.deploy("fetch-logs", "--out", str(self.local / "logs"))
        self.assertEqual((code, err), (0, ""), out)
        dated = [path for path in (self.local / "logs").iterdir()]
        self.assertEqual(len(dated), 1)
        self.assertRegex(dated[0].name, r"^\d{8}-\d{6}$")
        for name, data in logs.items():
            self.assertEqual((dated[0] / name).read_bytes(), data)

        three, cia = self.local / "gtasa.3dsx", self.local / "gtasa.cia"
        three.write_bytes(os.urandom(2 * MIB))
        cia.write_bytes(os.urandom(3 * MIB))
        arguments = ["push-build", "--put", str(three), "/3ds/gtasa/gtasa.3dsx", "--put", str(cia), "/cias/gtasa.cia"]
        code, out, err = self.deploy(*arguments)
        self.assertEqual((code, err), (0, ""), out)
        self.assertEqual(sha(self.server.card / "cias" / "gtasa.cia"), sha(cia))
        self.assertEqual(sha(self.server.gtasa("gtasa.3dsx")), sha(three))
        self.assertIn("sent 0 files", self.deploy(*arguments)[1])

    def cia(self, name="build.cia", **fields):
        path = self.local / name
        path.write_bytes(unit.make_cia(**fields))
        return path

    def test_every_switch_and_the_scripted_input_land_on_the_card(self):
        table = unit.console_deploy.SWITCHES
        markers = [name for name, (kind, _) in table.items() if kind == "marker"]
        for name in markers:
            self.assertEqual(self.deploy("switch", "set", name)[0], 0, name)
            self.assertEqual(self.server.gtasa("user", name).read_bytes(), b"", name)
        self.assertEqual(self.deploy("switch", "set", "memory-caps", "32", "24")[0], 0)
        self.assertEqual(self.server.gtasa("user", "memory-caps").read_bytes(), b"32 24\n")
        code, out, err = self.deploy("switch", "list")
        self.assertEqual((code, err), (0, ""), out)
        for name in markers:
            self.assertIn(f"{name}: present, 0 bytes", out)
        self.assertIn("memory-caps: present, 6 bytes: 32 24", out)
        for name in markers + ["memory-caps"]:
            self.assertEqual(self.deploy("switch", "clear", name)[0], 0, name)
        self.assertEqual([path.name for path in self.server.gtasa("user").iterdir()], [])
        for source in sorted((ROOT / "port" / "3ds" / "tools").glob("*.input")):
            code, out, err = self.deploy("script", "place", str(source), "--draw-distance", "0.8")
            # task-8.63: the probe script stays off the console
            if source.name == "fs-probe.input":
                self.assertEqual(code, 2, out)
                self.assertIn("'fsprobe'", err)
                continue
            self.assertEqual((code, err), (0, ""), out)
            self.assertEqual(sha(self.server.gtasa("user", "test-input")), sha(source), source.name)
            self.assertEqual(self.server.gtasa("user", "test-new-game").read_bytes(), b"")
            self.assertEqual(self.server.gtasa("user", "draw-distance").read_bytes(), b"0.8\n")
            self.assertIn("steps placed", out)
            code, out, _ = self.deploy("switch", "list")
            self.assertIn(f"test-input: present, {source.stat().st_size} bytes,", out)
            self.assertEqual(self.deploy("script", "remove")[0], 0)
            self.assertFalse(self.server.gtasa("user", "test-input").exists())
            self.assertFalse(self.server.gtasa("user", "test-new-game").exists())
            self.assertTrue(self.server.gtasa("user", "draw-distance").exists())
            self.assertEqual(self.deploy("switch", "clear", "draw-distance")[0], 0)
        leftovers = [path.name for path in self.server.gtasa("user").rglob("*")]
        self.assertEqual(leftovers, [])
        long, short = ROOT / "port" / "3ds" / "tools" / "places.input", ROOT / "port" / "3ds" / "tools" / "tour.input"
        self.assertGreater(long.stat().st_size, short.stat().st_size)
        for source in (long, short):
            self.assertEqual(self.deploy("script", "place", str(source))[0], 0)
            self.assertEqual(sha(self.server.gtasa("user", "test-input")), sha(source))
        self.assertEqual([path.name for path in self.server.gtasa("user").rglob(".*")], [])
        code, out, err = self.deploy("script", "place", str(self.local / "missing.input"))
        self.assertEqual(code, 2)

    def test_required_game_files_are_sent_checked_and_named_when_missing(self):
        # task-8.35: the root-level file of the list goes with the folders, a gap is named
        game, _ = self.make_game(big=MIB)
        (game / "stream.ini").write_bytes(b"stream\n" * 20)
        (game / "gta_sa.exe").write_bytes(os.urandom(500))
        self.game_files.write_text("required stream.ini\nrequired data/gta.dat\nrequired text/american.gxt\n"
                                   "optional gta3.ini\n")
        code, out, err = self.deploy("status")
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("WARNING: 3 of 3 required game files are missing", out)
        code, out, err = self.deploy("sync-data", "--game-dir", str(game))
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("all 3 required files are sent or on the card", out)
        self.assertEqual(self.server.gtasa("stream.ini").read_bytes(), b"stream\n" * 20)
        self.assertFalse(self.server.gtasa("gta_sa.exe").exists())
        code, out, err = self.deploy("status")
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("game files: all 3 required files are on the card", out)
        # a file lost from the card is named again, and a sync with it gone locally too is refused
        self.server.gtasa("stream.ini").unlink()
        (game / "stream.ini").unlink()
        code, out, err = self.deploy("status")
        self.assertIn("WARNING: 1 of 3 required game files are missing", out)
        self.assertIn("  stream.ini\n", out)
        code, out, err = self.deploy("sync-data", "--game-dir", str(game))
        self.assertEqual(code, 2, out)
        self.assertIn("neither in the game directory nor on the card", err)
        self.assertFalse(self.server.gtasa("stream.ini").exists())

    def test_backup_copies_stay_off_the_card_and_leftovers_go_only_with_yes(self):
        game, _ = self.make_game(big=MIB)
        backups = {"models/gta3.img.jpb": 300_000, "audio/streams/BEATS.jpb": 5000, "data/script/main.scm.jpb": 40,
                   "data/maps/la.ide.BAK": 9}
        for name, size in backups.items():
            path = game / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(os.urandom(size))
        code, out, err = self.deploy("--dry-run", "sync-data", "--game-dir", str(game))
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn(f"left out by name, not sent: {len(backups)} files, {sum(backups.values()):,} bytes", out)
        for name in backups:
            self.assertIn(f"/3ds/gtasa/{name}", out)
        code, out, err = self.deploy("sync-data", "--game-dir", str(game))
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("left out by name, not sent:", out)
        for path in game.rglob("*"):
            if path.is_file():
                remote = self.server.gtasa(*path.relative_to(game).parts)
                if path.relative_to(game).as_posix() in backups:
                    self.assertFalse(remote.exists(), remote)
                else:
                    self.assertEqual(sha(remote), sha(path), remote)
        # an earlier sync that sent them, and a part cut off mid-upload
        for name in backups:
            target = self.server.gtasa(*name.split("/"))
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes((game / name).read_bytes())
        part = self.server.gtasa("models", ".gta3.img.jpb.part")
        part.write_bytes(b"cut" * 100)
        for extra in ([], ["--delete-extra"]):
            code, out, err = self.deploy("sync-data", "--game-dir", str(game), *extra)
            self.assertEqual((code, err), (0, ""), out)
            self.assertIn("extra    /3ds/gtasa/models/gta3.img.jpb  (left out: matches *.jpb)", out)
            self.assertIn("extra    /3ds/gtasa/models/.gta3.img.jpb.part  (partial upload of gta3.img.jpb, left out: "
                          "matches *.jpb)", out)
            self.assertIn("extra    /3ds/gtasa/data/maps/la.ide.BAK  (left out: matches *.bak)", out)
            self.assertTrue(part.exists())
            for name in backups:
                self.assertTrue(self.server.gtasa(*name.split("/")).exists(), name)
        code, out, err = self.deploy("sync-data", "--game-dir", str(game), "--delete-extra", "--yes")
        self.assertEqual((code, err), (0, ""), out)
        self.assertFalse(part.exists())
        for name in backups:
            self.assertFalse(self.server.gtasa(*name.split("/")).exists(), name)
        self.assertEqual([path for path in self.server.gtasa().rglob("*.jpb*")], [])
        self.assertEqual(sha(self.server.gtasa("data", "gta.dat")), sha(game / "data" / "gta.dat"))
        code, out, err = self.deploy("--dry-run", "--compare", "sync-data", "--game-dir", str(game),
                                     "--no-default-excludes")
        self.assertIn("send    /3ds/gtasa/models/gta3.img.jpb", out)

    def test_install_launch_and_status_follow_the_servers_own_rules(self):
        title = f"{unit.console_deploy.TITLE_ID:016X}"
        code, out, err = self.deploy("status")
        self.assertIn(f"title {title}: not installed on sd", out)
        first = self.cia(version=0x400, size=600_000)
        code, out, err = self.deploy("install", "--put", str(first))
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("case: new: not installed yet", out)
        self.assertIn("install: done:", out)
        self.assertIn(f"listed: {title} on sd, version 1.0.0, 600,000 bytes; launchable: yes", out)
        self.assertEqual(sha(self.server.card / "cias" / "gtasa-3ds.cia"), sha(first))
        self.assertIn(f"title {title}: installed on sd, version 1.0.0", self.deploy("status")[1])
        # same package again: replaced, tagged install
        code, out, err = self.deploy("install")
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("case: reinstall: version 1.0.0 is installed and the package has the same version", out)
        self.assertIn("(install Installed", out)
        newer = self.cia("newer.cia", version=0x800, size=300_000)
        dry, out, _ = self.deploy("--dry-run", "--compare", "install", "--put", str(newer))
        self.assertEqual(dry, 0)
        self.assertIn("case     update: version 1.0.0 is installed, the package has 2.0.0", out)
        self.assertEqual(sha(self.server.card / "cias" / "gtasa-3ds.cia"), sha(first))
        code, out, err = self.deploy("install", "--put", str(newer))
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("case: update: version 1.0.0 is installed, the package has 2.0.0", out)
        self.assertIn("(update Installed", out)
        self.assertIn(f"listed: {title} on sd, version 2.0.0, 300,000 bytes", out)
        older = self.cia("older.cia", version=0x400, size=300_000)
        code, out, err = self.deploy("install", "--put", str(older))
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("case: downgrade: version 2.0.0 is installed, the package has 1.0.0", out)
        self.assertIn("(downgrade Installed", out)
        code, out, err = self.deploy("launch")
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn(f"the console accepted {title} on sd", out)
        # closing: a second launch is refused
        code, out, err = self.deploy("launch")
        self.assertEqual(code, 1)
        self.assertIn("409 already_closing", err)

    def test_a_cia_pushed_earlier_installs_from_the_card_after_its_header_is_read(self):
        built = self.cia(version=0xC21, size=200_000)
        code, out, err = self.deploy("push-build", "--put", str(built), "/cias/gtasa-3ds.cia")
        self.assertEqual((code, err), (0, ""), out)
        code, out, err = self.deploy("install")
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("(read from the header of /cias/gtasa-3ds.cia)", out)
        self.assertIn("version 3.2.1", out)
        self.assertIn("listed:", out)

    def test_a_slow_install_is_waited_for_and_its_progress_is_shown(self):
        slow = HostServer(env={"HOST_INSTALL_MS_PER_MB": "2500"})
        self.addCleanup(slow.stop)
        big = self.cia(size=1_500_000)
        code, out, err = self.deploy("install", "--put", str(big), url=slow.url, env={"CONSOLE_DEPLOY_PIN": slow.pin})
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("installing:", out)
        self.assertIn("install: done:", out)
        self.assertIn("listed:", out)

    def test_the_servers_refusals_come_back_with_their_codes(self):
        system = self.cia("system.cia", title=0x0004001000021000)
        code, out, err = self.deploy("install", "--put", str(system), "--path", "/cias/system.cia")
        self.assertEqual(code, 1)
        self.assertIn("403 system_not_installed", err)
        own = HostServer(env={"HOST_OWN_TITLE": f"{unit.console_deploy.TITLE_ID:016X}"})
        self.addCleanup(own.stop)
        code, out, err = self.deploy("install", "--put", str(self.cia()), url=own.url, env={"CONSOLE_DEPLOY_PIN": own.pin})
        self.assertEqual(code, 1)
        self.assertIn("409 running_app_replace", err)
        self.assertNotIn("sleeping", err)

    def test_launch_without_the_title_installed_sends_nothing(self):
        code, out, err = self.deploy("launch")
        self.assertEqual(code, 1)
        self.assertIn("is not installed on sd", err)
        self.assertIn("run install first", err)

    def test_a_package_that_is_not_a_cia_never_reaches_the_server(self):
        junk = self.local / "junk.cia"
        junk.write_bytes(b"junk" * 5000)
        code, out, err = self.deploy("push-build", "--put", str(junk), "/cias/gtasa-3ds.cia")
        self.assertEqual((code, err), (0, ""), out)
        code, out, err = self.deploy("install")
        self.assertEqual(code, 1)
        self.assertIn("not a CIA", err)
        self.assertIn("installs: 0 done, 0 failed", self.deploy("status")[1])

    def test_a_cut_connection_resumes_inside_the_run_without_resending(self):
        game, _ = self.make_game(big=24 * MIB)
        relay = Relay(self.server.port, cut_after=9 * MIB)
        self.addCleanup(relay.stop)
        code, out, err = self.deploy("sync-data", "--game-dir", str(game), url=f"http://127.0.0.1:{relay.port}")
        self.assertEqual((code, err), (0, ""), out)
        self.assertEqual(relay.cuts, 1)
        self.assertIn("the console holds", out)
        self.assert_mirrored(game)
        total = sum(path.stat().st_size for path in game.rglob("*") if path.is_file())
        self.assertLess(relay.sent, total + 2 * MIB, "bytes sent through the relay: the cut part was sent again")

    def test_max_rate_holds_the_send_rate_within_five_percent_of_the_bound(self):
        data = os.urandom(12_000_000)
        local = self.local / "payload.bin"
        local.write_bytes(data)
        module = unit.console_deploy
        bound = 4.0
        options = mock.Mock(timeout=30.0, retries=0, wait_idle=0, algo="sha256", verify="hash", max_rate=bound,
                            rate_floor=0.0)
        console = module.Console(module.Config(self.server.url, None, self.server.pin), options)
        with mock.patch.object(module, "say"):
            module.ensure_folder(console, "/3ds/gtasa")
        began = time.monotonic()
        console.upload("/3ds/gtasa/payload.bin", local, len(data), 0, False)
        rate = len(data) / (time.monotonic() - began) / 1e6
        FIGURES.append(f"max-rate {bound:g} MB/s bound held at {rate:.2f} MB/s on loopback")
        self.assertLessEqual(rate, bound * 1.05)
        self.assertGreaterEqual(rate, bound * 0.95)
        self.assertEqual(sha(self.server.gtasa("payload.bin")), sha(local))

    def test_the_command_line_bound_applies_to_a_sync(self):
        game, _ = self.make_game(big=12 * MIB)
        code, out, err = self.deploy("sync-data", "--game-dir", str(game), "--folder", "audio", "--max-rate", "6")
        self.assertEqual((code, err), (0, ""), out)
        match = re.search(r"streams\.bin  [\d,]+ bytes\n    done in .*? \(([\d.]+) MB/s\)", out)
        self.assertTrue(match, out)
        self.assertLessEqual(float(match.group(1)), 6 * 1.05)
        self.assertGreater(float(match.group(1)), 6 * 0.8)

    def test_the_log_is_saved_by_one_command(self):
        code, out, err = self.deploy("server-log", "--out", str(self.local / "logs"))
        self.assertEqual((code, err), (0, ""), out)
        text = (self.local / "logs" / "console-server.log").read_text(encoding="utf-8")
        self.assertTrue(text.startswith("# console server log: "), text[:80])

    def test_an_interrupted_run_resumes_in_the_next_run_after_checking_the_part(self):
        game, _ = self.make_game(big=24 * MIB)
        big = game / "audio" / "streams.bin"
        relay = Relay(self.server.port, cut_after=9 * MIB)
        self.addCleanup(relay.stop)
        relayed = f"http://127.0.0.1:{relay.port}"
        code, out, err = self.deploy("--retries", "0", "sync-data", "--game-dir", str(game), url=relayed)
        self.assertEqual(code, 1, out)
        part = self.server.gtasa("audio", ".streams.bin.part")
        self.assertTrue(part.is_file())
        held = part.stat().st_size
        self.assertTrue(0 < held < big.stat().st_size, held)
        self.assertFalse(self.server.gtasa("audio", "streams.bin").exists())
        before = relay.sent
        code, out, err = self.deploy("sync-data", "--game-dir", str(game), url=relayed)
        self.assertEqual((code, err), (0, ""), out)
        self.assertRegex(out, r"resuming at [\d,]+ of")
        self.assertEqual(sha(self.server.gtasa("audio", "streams.bin")), sha(big))
        self.assertFalse(part.exists())
        second = relay.sent - before
        remaining = sum(path.stat().st_size for path in game.rglob("*") if path.is_file()) - held
        self.assertLess(second, remaining + 2 * MIB)

    def test_send_file_resumes_a_cut_upload_in_the_next_run(self):
        # task-8.26: one file, the sync's sender
        data = self.local / "pack.bin"
        data.write_bytes(os.urandom(24 * MIB))
        relay = Relay(self.server.port, cut_after=9 * MIB)
        self.addCleanup(relay.stop)
        relayed = f"http://127.0.0.1:{relay.port}"
        code, out, _ = self.deploy("--retries", "0", "send-file", str(data), "/3ds/gtasa/extra/pack.bin", url=relayed)
        self.assertEqual(code, 1, out)
        part = self.server.gtasa("extra", ".pack.bin.part")
        self.assertTrue(0 < part.stat().st_size < data.stat().st_size)
        code, out, err = self.deploy("send-file", str(data), "/3ds/gtasa/extra/pack.bin", url=relayed)
        self.assertEqual((code, err), (0, ""), out)
        self.assertRegex(out, r"resuming at [\d,]+ of")
        self.assertEqual(sha(self.server.gtasa("extra", "pack.bin")), sha(data))
        self.assertFalse(part.exists())

    def test_send_file_refuses_a_path_outside_the_game_folder(self):
        data = self.local / "pack.bin"
        data.write_bytes(b"x")
        code, out, err = self.deploy("send-file", str(data), "/3ds/other/pack.bin")
        self.assertEqual(code, 2, out)
        self.assertIn("only paths below /3ds/gtasa/", err)
        self.assertFalse((self.server.card / "3ds" / "other").exists())

    @unittest.skipUnless(shutil.which("7zz") or shutil.which("7z"), "no 7z program")
    def test_the_packed_cache_arrives_as_an_archive_that_unpacks_to_the_cache(self):
        program = shutil.which("7zz") or shutil.which("7z")
        cache = self.local / "textures.cache"
        cache.write_bytes(os.urandom(200_000) + b"t" * 3_000_000)
        pack = self.local / "pack"
        code, out, err = self.deploy("sync-data", "--pack-cache", str(cache), "--pack-dir", str(pack))
        self.assertEqual((code, err), (0, ""), out)
        archive = self.server.gtasa("texcache", "textures.7z")
        self.assertEqual(sha(archive), sha(pack / "textures.7z"))
        self.assertFalse(self.server.gtasa("texcache", "textures.cache").exists())
        self.assertIn("unpack on the console: this tool does not start it and does not delete textures.7z", out)
        unpacked = self.local / "unpacked"
        subprocess.run([program, "x", "-y", f"-o{unpacked}", str(archive)], check=True, capture_output=True)
        self.assertEqual(sha(unpacked / "textures.cache"), sha(cache))
        code, out, _ = self.deploy("sync-data", "--pack-cache", str(cache), "--pack-dir", str(pack), "--delete-extra", "--yes")
        self.assertEqual(code, 0, out)
        self.assertIn("packed cache: reusing", out)
        self.assertTrue(archive.is_file())

    def pack(self, size=12 * MIB):
        data = self.local / "pack.bin"
        data.write_bytes(os.urandom(size))
        return data

    def left_over(self):
        return sorted(path.name for path in self.server.gtasa("extra").glob(".*"))

    def ranged_send(self, data, *extra, url=None):
        return self.deploy("--range-size", "4", "send-file", str(data), "/3ds/gtasa/extra/pack.bin", *extra, url=url)

    def test_a_lost_partial_file_is_copied_back_and_the_ranges_end_the_file(self):
        # task-8.27: the card loses the part
        data = self.pack()
        part = self.server.gtasa("extra", ".pack.bin.part")
        relay = Relay(self.server.port, cut_after=6_000_000, on_cut=lambda: part.unlink(missing_ok=True))
        self.addCleanup(relay.stop)
        code, out, err = self.ranged_send(data, url=f"http://127.0.0.1:{relay.port}")
        self.assertEqual((code, err), (0, ""), out)
        self.assertEqual(relay.cuts, 1)
        self.assertIn("the console lost the partial file: restoring it from the newest copy", out)
        self.assertIn("restore  the partial file from .pack.bin.ckA.part: 4,000,000 bytes", out)
        self.assertEqual(sha(self.server.gtasa("extra", "pack.bin")), sha(data))
        self.assertEqual(self.left_over(), [])

    def test_a_copy_whose_answer_is_lost_is_read_back_and_not_made_twice(self):
        data = self.pack()
        relay = Relay(self.server.port, drop_copy_replies=1)
        self.addCleanup(relay.stop)
        code, out, err = self.ranged_send(data, url=f"http://127.0.0.1:{relay.port}")
        self.assertEqual((code, err), (0, ""), out)
        self.assertEqual(relay.dropped_copies, 1)
        self.assertNotIn("did not arrive", out)
        self.assertEqual(out.count("keep     the first"), 2)
        self.assertEqual(sha(self.server.gtasa("extra", "pack.bin")), sha(data))
        self.assertEqual(self.left_over(), [])

    def test_a_run_that_ends_after_a_loss_leaves_a_copy_the_next_run_uses(self):
        data = self.pack()
        part = self.server.gtasa("extra", ".pack.bin.part")
        relay = Relay(self.server.port, cut_after=6_000_000, on_cut=lambda: part.unlink(missing_ok=True))
        self.addCleanup(relay.stop)
        code, out, _ = self.ranged_send(data, "--retries", "0", url=f"http://127.0.0.1:{relay.port}")
        self.assertEqual(code, 1, out)
        for _ in range(100):
            if not part.exists():
                break
            time.sleep(0.1)
        self.assertEqual(self.left_over(), [".pack.bin.ckA.part"])
        self.assertEqual(self.server.gtasa("extra", ".pack.bin.ckA.part").stat().st_size, 4_000_000)
        code, out, err = self.ranged_send(data)
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn(".pack.bin.ckA.part of 4,000,000 bytes, left by an earlier run, is a prefix of the file", out)
        self.assertIn("resuming at 4,000,000 of 12,582,912 bytes", out)
        self.assertEqual(sha(self.server.gtasa("extra", "pack.bin")), sha(data))
        self.assertEqual(self.left_over(), [])

    def test_a_copy_that_is_not_a_prefix_is_removed_by_the_next_run(self):
        data = self.pack()
        self.server.gtasa("extra").mkdir(parents=True)
        self.server.gtasa("extra", ".pack.bin.ckA.part").write_bytes(os.urandom(4_000_000))
        code, out, err = self.ranged_send(data)
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("removing .pack.bin.ckA.part of 4,000,000 bytes: not a prefix of pack.bin", out)
        self.assertEqual(sha(self.server.gtasa("extra", "pack.bin")), sha(data))
        self.assertEqual(self.left_over(), [])

    def test_a_leftover_copy_is_named_as_the_tools_own_and_removed_without_the_undo_space(self):
        game, _ = self.make_game(big=MIB)
        folder = self.server.gtasa("audio")
        folder.mkdir(parents=True, exist_ok=True)
        stray = folder / ".gone.bin.ckB.part"
        stray.write_bytes(b"x" * 1000)
        # An ordinary extra goes through the undo space
        other = folder / "other.bin"
        other.write_bytes(b"y" * 2000)
        code, out, err = self.deploy("sync-data", "--game-dir", str(game), "--delete-extra", "--yes")
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("checkpoint copy of gone.bin, made by this tool", out)
        self.assertFalse(stray.exists() or other.exists())
        kept = sorted(path.stat().st_size for path in self.server.card.joinpath("3ds", "hub3d", "undo").rglob("0"))
        self.assertEqual(kept, [2000])

    def test_a_part_of_another_file_is_not_resumed(self):
        game, _ = self.make_game(big=2 * MIB)
        part = self.server.gtasa("audio", ".streams.bin.part")
        part.parent.mkdir(parents=True)
        part.write_bytes(os.urandom(MIB))
        code, out, err = self.deploy("sync-data", "--game-dir", str(game), "--folder", "audio")
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("not a prefix", out)
        self.assertEqual(sha(self.server.gtasa("audio", "streams.bin")), sha(game / "audio" / "streams.bin"))

    def test_a_missing_or_wrong_pin_is_refused_once_and_the_right_one_works(self):
        code, out, err = self.deploy("switch", "list", pin=False)
        self.assertEqual(code, 1)
        self.assertIn("CONSOLE_DEPLOY_PIN", err)
        code, out, err = self.deploy("switch", "list", env={"CONSOLE_DEPLOY_PIN": "000000"})
        self.assertEqual(code, 1)
        self.assertIn("refused the PIN", err)
        self.assertNotIn("sleeping", err)
        code, out, err = self.deploy("status")
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("transfers: idle", out)

    def test_everything_works_through_a_connect_tunnel(self):
        proxy = unit.ConnectProxy()
        self.addCleanup(proxy.stop)
        game, cache = self.make_game(big=3 * MIB)
        env = {"CONSOLE_DEPLOY_PROXY": f"http://tunnel:key@127.0.0.1:{proxy.port}"}
        code, out, err = self.deploy("sync-data", "--game-dir", str(game), "--cache", str(cache), env=env)
        self.assertEqual((code, err), (0, ""), out)
        self.assert_mirrored(game, cache)
        self.assertTrue(proxy.seen[0].startswith(f"CONNECT 127.0.0.1:{self.server.port} HTTP/1.1"))
        self.assertNotIn("key", out + err)


@unittest.skipUnless(SERVER.is_file(), "no host build of the console file server; set CONSOLE_DEPLOY_TEST_SERVER")
class HostSessionTests(unittest.TestCase):
    # task-8.30: the server leaves for the game and comes back; a relay in front of it keeps the address
    PIN = "654321"
    OLD = b"[1000] startup: mode=old\n[1001] build: aaaaaaaaa cia\n[1200] exit requested: Home\n"
    NEW = (b"[5000] startup: mode=cia\n[5001] build: 5ccd6f5e4 cia\n[6000] test switch: player control\n"
           b"[9000] exit requested: Home\n")

    def setUp(self):
        self.server = HostServer(pin=self.PIN)
        self.servers = [self.server]
        self.relay = Relay(self.server.port)
        self.addCleanup(self.relay.stop)
        self.retired = []
        self.addCleanup(lambda: [server.stop() for server in self.servers[::-1]])
        self.addCleanup(lambda: [server.directory.cleanup() for server in self.retired])
        self.temporary = tempfile.TemporaryDirectory(prefix="console-deploy-local-")
        self.addCleanup(self.temporary.cleanup)
        self.local = Path(self.temporary.name)
        self.out = self.local / "logs"
        self.game_files = self.local / "game-files.list"
        self.game_files.write_text("# no files\n")
        self.environment = {"PATH": os.environ.get("PATH", ""), "CONSOLE_DEPLOY_URL": f"http://127.0.0.1:{self.relay.port}",
                            "CONSOLE_DEPLOY_PIN": self.PIN, "CONSOLE_DEPLOY_GAME_FILES": str(self.game_files)}
        self.deploy_run("install", "--put", str(self.write("build.cia", unit.make_cia(size=300_000))))
        self.user = self.server.card / "3ds" / "gtasa" / "user"
        self.user.mkdir(parents=True, exist_ok=True)
        (self.user / "headless.log").write_bytes(self.OLD)
        self.process = None
        self.lines = []

    def write(self, name, data):
        path = self.local / name
        path.write_bytes(data)
        return path

    def deploy_run(self, *arguments):
        done = subprocess.run([sys.executable, "-I", str(SCRIPT), *arguments], env=self.environment, text=True,
                              capture_output=True, timeout=120)
        self.assertEqual((done.returncode, done.stderr), (0, ""), done.stdout)
        return done.stdout

    def start(self, *arguments):
        self.process = subprocess.Popen([sys.executable, "-I", str(SCRIPT), "session", "--out", str(self.out),
                                         "--poll", "0.2", *arguments], env=self.environment, text=True,
                                        stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        self.addCleanup(self.stop_session, self.process)
        threading.Thread(target=lambda: [self.lines.append(line.rstrip("\n")) for line in self.process.stdout],
                         daemon=True).start()

    @staticmethod
    def stop_session(process):
        if process.poll() is None:
            process.kill()
        process.wait()
        process.stdout.close()
        process.stderr.close()

    def wait_for(self, text, seconds=60):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            if any(text in line for line in list(self.lines)):
                return
            if self.process.poll() is not None:
                time.sleep(0.2)
                if any(text in line for line in list(self.lines)):
                    return
                break
            time.sleep(0.05)
        self.fail(f"{text!r} did not appear in {self.lines}")

    def finish(self, seconds=90):
        code = self.process.wait(timeout=seconds)
        time.sleep(0.2)
        return code, "\n".join(self.lines), self.process.stderr.read()

    def age(self):
        # a server younger than the slack cannot be told from a new one
        time.sleep(max(0.0, 6.5 - (time.monotonic() - self.server.started)))

    def game_runs(self, text=None, measure=None, restart=True):
        # the title takes the console: the server goes, the game writes, the server comes back
        self.relay.down = True
        self.wait_for("the file server stopped answering")
        old = self.server
        old.stop(keep_card=True)
        self.servers.remove(old)
        # its card stays while the next server runs on it
        self.retired.append(old)
        if text is not None:
            with open(self.user / "headless.log", "ab") as handle:
                handle.write(text)
        if measure is not None:
            (self.user / "measure.log").write_bytes(measure)
        self.server = HostServer(card=old.card, pin=self.PIN)
        self.servers.append(self.server)
        self.relay.target_port = self.server.port
        self.relay.down = False

    def card_files(self):
        return sorted(path.name for path in self.user.iterdir() if path.is_file())

    def test_the_server_leaves_with_the_game_and_the_session_ends_with_the_summary(self):
        self.age()
        script = self.write("run.input", b"0 -\n10 A\n")
        (self.user / "core0-only").write_bytes(b"")
        self.start("--launch", "--set", "etc1-bench", "--set", "core0-only", "--script", str(script))
        self.wait_for("launch: the console accepted")
        self.game_runs(self.NEW, measure=b"[5001] build: 5ccd6f5e4 cia\n[6000] test input: script loaded: 2 steps\n")
        code, out, err = self.finish()
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("the file server left and came back", out)
        self.assertIn("it restarted", out)
        self.assertIn("core0-only: on the card already with this content; it stays", out)
        self.assertIn("session: new session in", out)
        self.assertIn("-- Session --", out)
        self.assertIn("build            5ccd6f5e4 cia", out)
        self.assertEqual(self.card_files(), ["core0-only", "headless.log", "measure.log"])
        dated = next(path for path in self.out.iterdir() if path.is_dir())
        self.assertEqual((dated / "session" / "headless.log").read_bytes(), self.NEW)
        self.assertEqual((dated / "headless.log").read_bytes(), self.OLD + self.NEW)

    def test_a_session_with_a_required_game_file_missing_is_refused_before_the_title_starts(self):
        # task-8.35: nothing is placed and the title is not started
        self.game_files.write_text("required stream.ini\n")
        script = self.write("run.input", b"0 -\n")
        before = self.card_files()
        self.start("--launch", "--set", "etc1-bench", "--script", str(script))
        code, out, err = self.finish()
        self.assertEqual(code, 1, out)
        self.assertIn("WARNING: 1 of 1 required game files are missing on the card", out)
        self.assertIn("\n  stream.ini", out)
        self.assertIn("nothing was changed", err)
        self.assertNotIn("launch: the console accepted", out)
        self.assertEqual(self.card_files(), before)

    def test_a_session_with_every_required_game_file_on_the_card_starts_the_title(self):
        self.game_files.write_text("required stream.ini\n")
        self.server.gtasa("stream.ini").write_bytes(b"x")
        self.age()
        self.start("--launch", "--set", "etc1-bench")
        self.wait_for("game files: all 1 required files are on the card")
        self.wait_for("launch: the console accepted")
        self.game_runs(self.NEW)
        code, out, err = self.finish()
        self.assertEqual((code, err), (0, ""), out)

    def test_the_session_summary_sits_beside_an_emulator_run(self):
        self.age()
        self.start("--launch", "--against", str(Path(__file__).with_name("session-samples") / "tour"))
        self.wait_for("launch: the console accepted")
        self.game_runs(self.NEW)
        code, out, err = self.finish()
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("B/A", out)

    def test_a_server_that_does_not_come_back_leaves_its_files_and_a_state_to_finish_from(self):
        self.age()
        self.start("--launch", "--set", "etc1-bench", "--return-wait", "3")
        self.wait_for("launch: the console accepted")
        self.relay.down = True
        code, out, err = self.finish()
        self.assertEqual(code, 1, out)
        self.assertIn("did not return within 3 s", out)
        self.assertEqual(self.card_files(), ["etc1-bench", "headless.log"])
        state = next(self.out.glob("session-*.json"))
        self.assertEqual(json.loads(state.read_text())["placed"], ["etc1-bench"])
        # the server is back, the game never ran: no new session, and the file goes
        self.relay.down = False
        self.start("--resume", str(state))
        code, out, err = self.finish()
        self.assertEqual(code, 1, out)
        self.assertIn("session: no new session", out)
        self.assertEqual(self.card_files(), ["headless.log"])

    def test_a_session_with_no_new_logs_is_reported_and_the_files_go(self):
        self.age()
        self.start("--launch", "--set", "etc1-bench")
        self.wait_for("launch: the console accepted")
        self.game_runs()
        code, out, err = self.finish()
        self.assertEqual(code, 1, out)
        self.assertIn("session: no new session: the logs on the card are the logs it held when the session began", out)
        self.assertNotIn("-- Session --", out)
        self.assertEqual(self.card_files(), ["headless.log"])
        self.assertEqual((self.user / "headless.log").read_bytes(), self.OLD)

    def test_a_server_that_never_leaves_means_the_title_did_not_start(self):
        self.start("--launch", "--set", "etc1-bench", "--leave-wait", "2")
        code, out, err = self.finish()
        self.assertEqual(code, 1, out)
        self.assertIn("the file server did not leave within 2 s: the title did not start", out)
        self.assertEqual(self.card_files(), ["headless.log"])

    def test_a_switch_that_was_there_before_stays_and_one_with_other_content_stops_the_session(self):
        (self.user / "draw-distance").write_bytes(b"0.5\n")
        self.start("--launch", "--set", "draw-distance", "0.8", "--set", "etc1-bench")
        code, out, err = self.finish()
        self.assertEqual(code, 1, out)
        self.assertIn("draw-distance is on the card with other content", err)
        self.assertEqual(self.card_files(), ["draw-distance", "headless.log"])
        self.assertEqual((self.user / "draw-distance").read_bytes(), b"0.5\n")
        (self.user / "draw-distance").write_bytes(b"0.8\n")
        self.age()
        self.start("--launch", "--set", "draw-distance", "0.8", "--set", "etc1-bench")
        self.wait_for("launch: the console accepted")
        self.game_runs(self.NEW)
        code, out, err = self.finish()
        self.assertEqual((code, err), (0, ""), out)
        self.assertEqual(self.card_files(), ["draw-distance", "headless.log"])
        self.assertEqual((self.user / "draw-distance").read_bytes(), b"0.8\n")

    def test_a_dry_run_changes_nothing_on_the_card(self):
        before = sorted(str(path.relative_to(self.server.card)) for path in self.server.card.rglob("*"))
        out = self.deploy_run("--dry-run", "--compare", "session", "--out", str(self.out), "--launch", "--set",
                              "etc1-bench")
        self.assertIn("plan: session", out)
        self.assertIn("the console was read, nothing was sent", out)
        self.assertEqual(sorted(str(path.relative_to(self.server.card)) for path in self.server.card.rglob("*")), before)
        self.assertFalse(self.out.exists())


def tearDownModule():
    for line in FIGURES:
        print(f"\nfunctional figure only, not the console rate: {line}")


if __name__ == "__main__":
    unittest.main()
