#!/usr/bin/env python3

import base64
import contextlib
import hashlib
import http.server
import importlib.util
import io
import json
import os
from pathlib import Path
import posixpath
import socket
import socketserver
import tempfile
import threading
import unittest
from unittest import mock
import urllib.parse
import zlib

ROOT = Path(__file__).resolve().parents[3]
SPEC = importlib.util.spec_from_file_location("console_deploy", ROOT / "port" / "3ds" / "tools" / "console-deploy.py")
console_deploy = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(console_deploy)


class FakeHandler(http.server.BaseHTTPRequestHandler):
    # Mimics the file server's routes; faults injectable.
    protocol_version = "HTTP/1.1"

    def log_message(self, *_):
        pass

    def reply(self, status, body=b"", headers=None):
        if isinstance(body, (dict, list)):
            body = json.dumps(body).encode()
        self.send_response(status)
        self.send_header("Content-Length", str(len(body)))
        for name, value in (headers or {}).items():
            self.send_header(name, value)
        self.end_headers()
        self.wfile.write(body)

    def fault(self, status, code, message="refused", headers=None):
        self.reply(status, {"code": code, "error": message, "fix": "Fix it"}, headers)

    def handle_any(self):
        state = self.server.state
        parts = urllib.parse.urlsplit(self.path)
        path = urllib.parse.unquote(parts.path)
        query = {key: values[0] for key, values in urllib.parse.parse_qs(parts.query).items()}
        with state.lock:
            state.requests.append((self.command, path, query))
            state.headers.append(dict(self.headers))
        if not self.authorized(state):
            return
        queued = state.injected.get(self.command)
        if queued:
            status, code = queued.pop(0)
            self.discard_body()
            return self.fault(status, code)
        if path.startswith("/:api/"):
            return self.api(state, path[len("/:api/"):], query)
        {"GET": self.get, "PUT": self.put, "MKCOL": self.mkcol, "DELETE": self.delete}[self.command](state, path)

    do_GET = do_PUT = do_MKCOL = do_DELETE = handle_any

    def authorized(self, state):
        if state.pin is None:
            return True
        given = self.headers.get("Authorization", "")
        if given.startswith("Basic ") and base64.b64decode(given[6:]).split(b":", 1)[1].decode() == state.pin:
            return True
        self.discard_body()
        state.wrong_pins += 1
        self.fault(401, "unauthorized", "PIN needed", {"WWW-Authenticate": 'Basic realm="x"'})
        return False

    def discard_body(self):
        left = int(self.headers.get("Content-Length") or 0)
        while left > 0:
            chunk = self.rfile.read(min(65536, left))
            if not chunk:
                return
            left -= len(chunk)

    def api(self, state, name, query):
        fs = state.files
        if name == "info":
            return self.reply(200, {"name": "fake", "version": "1.0", "model": "Host", "firmware": "test", "uptime": 5,
                                    "wifi": 3, "ip": "address-not-shown", "battery": None, "charging": False,
                                    "sd": {"free": state.free, "total": 2 * state.free},
                                    "installs": {"ok": 0, "failed": 0, "queued": 0}})
        if name == "transfers":
            return self.reply(200, state.transfers.pop(0) if state.transfers else [])
        if name == "tree":
            return self.tree(state, query)
        if name == "hash":
            path = query["path"]
            if path not in fs:
                return self.fault(404, "not_found", "not found")
            data = bytes(fs[path])
            body = {"path": path, "size": len(data)}
            algo = query.get("algo")
            if algo in (None, "crc32"):
                body["crc32"] = f"{zlib.crc32(data) & 0xFFFFFFFF:08x}"
            if algo in (None, "sha256"):
                body["sha256"] = hashlib.sha256(data).hexdigest()
            if state.corrupt_hash.get(path, 0) > 0:
                state.corrupt_hash[path] -= 1
                body = {key: ("0" * len(value) if isinstance(value, str) and key != "path" else value)
                        for key, value in body.items()}
            return self.reply(200, body)
        if name == "part":
            return self.part(state, query)
        self.fault(404, "unknown_endpoint", "unknown")

    def tree(self, state, query):
        path, depth = query["path"], int(query.get("depth", 32))
        if path not in state.files and path not in state.dirs:
            return self.fault(404, "not_found", "not found")
        lines = []

        def walk(current, left):
            lines.append({"path": current, "dir": True} if current in state.dirs
                         else {"path": current, "size": len(state.files[current])})
            if current in state.dirs and left > 0:
                names = [item for item in list(state.dirs) + list(state.files)
                         if item != current and posixpath.dirname(item) == current]
                for item in sorted(names):
                    walk(item, left - 1)

        walk(path, depth)
        self.reply(200, "".join(json.dumps(line) + "\n" for line in lines).encode())

    def part(self, state, query):
        part = console_deploy.part_name(query["path"])
        if self.command == "DELETE":
            state.files.pop(part, None)
            return self.reply(204)
        held = len(state.files.get(part, b""))
        if held and held >= int(query.get("size", 0)):
            del state.files[part]
            held = 0
        self.reply(200, {"received": held})

    def get(self, state, path):
        if path not in state.files:
            return self.fault(404, "not_found", "not found")
        self.reply(200, bytes(state.files[path]))

    def mkcol(self, state, path):
        if path in state.dirs or path in state.files:
            return self.reply(405, b"already exists")
        if posixpath.dirname(path) not in state.dirs:
            return self.reply(409, b"parent missing")
        state.dirs.add(path)
        self.reply(201)

    def delete(self, state, path):
        if path in state.dirs:
            for item in [item for item in list(state.dirs) + list(state.files) if item.startswith(path + "/")]:
                state.dirs.discard(item)
                state.files.pop(item, None)
            state.dirs.discard(path)
            return self.reply(204)
        if state.files.pop(path, None) is None:
            return self.fault(404, "not_found", "not found")
        self.reply(204)

    def put(self, state, path):
        length = int(self.headers.get("Content-Length") or 0)
        if posixpath.dirname(path) not in state.dirs:
            self.discard_body()
            return self.reply(409, b"parent missing")
        if self.headers.get("If-None-Match") == "*" and path in state.files:
            if not state.discard_refused_bodies:
                self.close_connection = True
            else:
                self.discard_body()
            return self.fault(412, "destination_exists", "destination exists")
        span = self.headers.get("Content-Range")
        part = console_deploy.part_name(path)
        start, total = 0, length
        if span:
            first, rest = span[len("bytes "):].split("-")
            last, total = rest.split("/")
            start, total = int(first), int(total)
            if start == 0:
                state.files[part] = bytearray()
            elif len(state.files.get(part, b"")) != start:
                self.discard_body()
                return self.fault(416, "resume_mismatch", "cannot resume")
        else:
            state.files[part] = bytearray()
        received = 0
        while received < length:
            chunk = self.rfile.read(min(65536, length - received))
            if not chunk:
                break
            state.files[part] += chunk
            received += len(chunk)
            if state.drop_after is not None and len(state.files[part]) >= state.drop_after:
                state.drop_after = None
                self.close_connection = True
                self.connection.shutdown(socket.SHUT_RDWR)
                return
        existed = path in state.files
        state.files[path] = state.files.pop(part)
        state.puts.append((path, start, length))
        self.reply(204 if existed else 201)


class FakeConsole:
    def __init__(self, pin=None):
        self.lock = threading.Lock()
        self.dirs = {"/", "/3ds"}
        self.files = {}
        self.requests = []
        self.headers = []
        self.puts = []
        self.transfers = []
        self.injected = {}
        self.corrupt_hash = {}
        self.pin = pin
        self.wrong_pins = 0
        self.free = 100 * 2**30
        self.drop_after = None
        self.discard_refused_bodies = True
        self.server = socketserver.ThreadingMixIn
        self.server = type("Server", (socketserver.ThreadingMixIn, http.server.HTTPServer), {"daemon_threads": True})(
            ("127.0.0.1", 0), FakeHandler)
        self.server.state = self
        self.thread = threading.Thread(target=self.server.serve_forever, kwargs={"poll_interval": 0.02}, daemon=True)
        self.thread.start()
        self.url = f"http://127.0.0.1:{self.server.server_address[1]}"

    def stop(self):
        self.server.shutdown()
        self.server.server_close()

    def methods(self):
        return [method for method, _, _ in self.requests]

    def count(self, method, prefix=""):
        return sum(1 for item, path, _ in self.requests if item == method and path.startswith(prefix))


class ConnectProxy:
    # Tunnels CONNECT only, like a corporate proxy.
    def __init__(self, status=200):
        self.status = status
        self.seen = []
        self.listener = socket.socket()
        self.listener.bind(("127.0.0.1", 0))
        self.listener.listen(8)
        self.port = self.listener.getsockname()[1]
        threading.Thread(target=self.accept, daemon=True).start()

    def accept(self):
        while True:
            try:
                client, _ = self.listener.accept()
            except OSError:
                return
            threading.Thread(target=self.serve, args=(client,), daemon=True).start()

    def serve(self, client):
        head = b""
        while b"\r\n\r\n" not in head:
            data = client.recv(4096)
            if not data:
                return
            head += data
        lines = head.decode().split("\r\n")
        self.seen.append(lines[0])
        fields = {line.split(":", 1)[0].lower(): line.split(":", 1)[1].strip() for line in lines[1:] if ":" in line}
        self.seen.append(fields.get("proxy-authorization", ""))
        if self.status != 200:
            client.sendall(f"HTTP/1.1 {self.status} Denied\r\nContent-Length: 0\r\n\r\n".encode())
            client.close()
            return
        host, port = lines[0].split()[1].rsplit(":", 1)
        upstream = socket.create_connection((host, int(port)))
        client.sendall(b"HTTP/1.1 200 Connection established\r\n\r\n")
        for source, target in ((client, upstream), (upstream, client)):
            threading.Thread(target=self.pipe, args=(source, target), daemon=True).start()

    @staticmethod
    def pipe(source, target):
        try:
            while True:
                data = source.recv(65536)
                if not data:
                    break
                target.sendall(data)
        except OSError:
            pass
        finally:
            for end in (source, target):
                with contextlib.suppress(OSError):
                    end.close()

    def stop(self):
        self.listener.close()


def run(*arguments, environ=None):
    out, err = io.StringIO(), io.StringIO()
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
        try:
            code = console_deploy.main(list(arguments), {} if environ is None else environ)
        except SystemExit as stop:
            code = stop.code
    return code, out.getvalue(), err.getvalue()


def sha(data):
    return hashlib.sha256(data).hexdigest()


class DeployCase(unittest.TestCase):
    def setUp(self):
        self.console = FakeConsole()
        self.addCleanup(self.console.stop)
        self.temporary = tempfile.TemporaryDirectory(prefix="console-deploy-")
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.sleeps = []
        patcher = mock.patch.object(console_deploy, "pause", self.sleeps.append)
        patcher.start()
        self.addCleanup(patcher.stop)

    def deploy(self, *arguments, pin=None, console=None):
        environ = {"CONSOLE_DEPLOY_URL": (console or self.console).url}
        if pin:
            environ["CONSOLE_DEPLOY_PIN"] = pin
        return run(*arguments, environ=environ)

    def make_game(self, files=None):
        game = self.root / "game"
        files = files or {
            "data/gta.dat": b"gta" * 10, "data/maps/LA/la.ide": b"ide" * 5, "data/maps/name with space.dat": b"x" * 7,
            "anim/anim.img": os.urandom(300_000), "text/american.gxt": b"t" * 99, "models/gta3.img": b"m" * 1000,
            "audio/CONFIG/a.dat": b"c" * 4, "audio/streams/s.bin": b"s" * 2048,
        }
        for name, data in files.items():
            path = game / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
        return game

    def remote_of(self, game):
        found = {}
        for path in sorted(game.rglob("*")):
            if path.is_file():
                found["/3ds/gtasa/" + path.relative_to(game).as_posix()] = path.read_bytes()
        return found

    def mirrored(self, game):
        return {path: bytes(data) for path, data in self.console.files.items() if "/." not in path} == self.remote_of(game)


class ConfigTests(DeployCase):
    def test_no_address_refuses_and_contacts_nothing(self):
        with mock.patch("http.client.HTTPConnection", side_effect=AssertionError("contacted")):
            for command in (["status"], ["fetch-logs", "--out", self.temporary.name], ["switch", "list"],
                            ["sync-data", "--cache", __file__]):
                code, out, err = run(*command, environ={})
                self.assertEqual(code, 2, command)
                self.assertIn("CONSOLE_DEPLOY_URL", err)
                self.assertIn("no default address", err)

    def test_the_address_comes_from_the_environment_and_an_argument_wins(self):
        other = FakeConsole()
        self.addCleanup(other.stop)
        code, out, _ = run("status", environ={"CONSOLE_DEPLOY_URL": other.url})
        self.assertEqual(code, 0)
        self.assertEqual(other.count("GET", "/:api/info"), 1)
        code, _, _ = run("--url", self.console.url, "status", environ={"CONSOLE_DEPLOY_URL": other.url})
        self.assertEqual(code, 0)
        self.assertEqual(self.console.count("GET", "/:api/info"), 1)
        self.assertEqual(other.count("GET", "/:api/info"), 1)

    def test_global_options_work_before_and_after_the_command(self):
        for arguments in (["--url", self.console.url, "--timeout", "7", "status"],
                          ["status", "--url", self.console.url, "--timeout", "7"]):
            self.assertEqual(run(*arguments)[0], 0)

    def test_bad_addresses_are_refused(self):
        for url in ("https://console", "http://", "http://host/path", "ftp://x", "http://host:notaport"):
            code, _, err = run("--url", url, "status", environ={})
            self.assertEqual(code, 2, url)
            self.assertIn("refused", err)

    def test_the_proxy_credentials_become_a_header_only(self):
        config = console_deploy.Config("http://console:80", "http://user:p%40ss@127.0.0.1:3128")
        self.assertEqual((config.proxy_host, config.proxy_port), ("127.0.0.1", 3128))
        self.assertEqual(config.proxy_headers["Proxy-Authorization"], "Basic " + base64.b64encode(b"user:p@ss").decode())
        self.assertEqual((config.host, config.port), ("console", 80))

    def test_a_pin_is_sent_as_the_basic_password_and_only_when_set(self):
        self.deploy("status")
        self.assertNotIn("Authorization", self.console.headers[0])
        pinned = FakeConsole(pin="4321")
        self.addCleanup(pinned.stop)
        self.assertEqual(self.deploy("status", pin="4321", console=pinned)[0], 0)
        given = pinned.headers[0]["Authorization"]
        self.assertEqual(base64.b64decode(given[6:]).split(b":", 1)[1], b"4321")

    def test_a_missing_or_wrong_pin_stops_at_once_without_a_retry(self):
        pinned = FakeConsole(pin="4321")
        self.addCleanup(pinned.stop)
        code, _, err = self.deploy("switch", "list", console=pinned)
        self.assertEqual((code, pinned.wrong_pins), (1, 1))
        self.assertIn("CONSOLE_DEPLOY_PIN", err)
        code, _, err = self.deploy("switch", "list", pin="0000", console=pinned)
        self.assertEqual((code, pinned.wrong_pins), (1, 2))
        self.assertIn("refused the PIN", err)
        self.assertEqual(self.sleeps, [])

    def test_the_rate_must_be_positive_and_compare_needs_a_dry_run(self):
        self.assertEqual(run("--rate", "0", "status", environ={})[0], 2)
        self.assertEqual(run("--compare", "status", environ={})[0], 2)


class NameTests(unittest.TestCase):
    def test_names_the_card_refuses(self):
        for bad in ("", "a:b", "what?", "tab\there", "dot.", "space ", "x" * 256, "q\"uote", "a|b", "star*"):
            self.assertIsNotNone(console_deploy.name_problem(bad), repr(bad))
        for good in ("anim.img", "name with space.dat", "日本", "a.b.c", "UPPER", ".part-name"):
            self.assertIsNone(console_deploy.name_problem(good), repr(good))

    def test_junk_is_recognised(self):
        self.assertTrue(console_deploy.is_junk("._anim.img"))
        self.assertTrue(console_deploy.is_junk(".DS_Store"))
        self.assertFalse(console_deploy.is_junk("anim.img"))

    def test_the_part_name_is_the_servers(self):
        self.assertEqual(console_deploy.part_name("/3ds/gtasa/a b.img"), "/3ds/gtasa/.a b.img.part")


class LocalInventoryTests(DeployCase):
    def test_junk_and_links_and_names(self):
        game = self.make_game()
        (game / "data" / ".DS_Store").write_bytes(b"x")
        (game / "data" / "._gta.dat").write_bytes(b"x")
        real = self.root / "real-text"
        shutil_tree = real
        shutil_tree.mkdir()
        (real / "american.gxt").write_bytes(b"linked")
        (game / "text").rename(self.root / "moved-text")
        os.symlink(real, game / "text")
        files = console_deploy.collect_local(game, None, list(console_deploy.GAME_FOLDERS))
        names = {item.remote for item in files}
        self.assertIn("/3ds/gtasa/text/american.gxt", names)
        self.assertIn("/3ds/gtasa/data/maps/name with space.dat", names)
        self.assertFalse([name for name in names if ".DS_Store" in name or "/._" in name])

    def test_a_missing_folder_is_refused_before_anything_else(self):
        game = self.make_game({"data/gta.dat": b"x"})
        code, _, err = run("--dry-run", "sync-data", "--game-dir", str(game))
        self.assertEqual(code, 2)
        self.assertIn("lacks", err)

    def test_bad_names_and_case_collisions_are_listed(self):
        game = self.make_game()
        (game / "data" / "bad?.dat").write_bytes(b"x")
        code, _, err = run("--dry-run", "sync-data", "--game-dir", str(game))
        self.assertEqual(code, 2)
        self.assertIn("bad?.dat", err)
        twins = [console_deploy.LocalFile("/3ds/gtasa/data/gta.dat", Path("a"), 1),
                 console_deploy.LocalFile("/3ds/gtasa/data/GTA.DAT", Path("b"), 1)]
        with self.assertRaisesRegex(console_deploy.ConfigError, "differs only in case"):
            console_deploy.check_names(twins)

    def test_a_file_over_the_card_limit_is_refused(self):
        big = self.root / "big.3dsx"
        with open(big, "wb") as handle:
            handle.truncate(console_deploy.FAT_FILE_MAX + 1)
        code, _, err = run("--dry-run", "push-build", "--put", str(big), "/3ds/big.3dsx")
        self.assertEqual(code, 2)
        self.assertIn("4 GiB", err)


class PlanTests(unittest.TestCase):
    def files(self):
        return [console_deploy.LocalFile("/3ds/gtasa/data/a.dat", Path("a"), 10),
                console_deploy.LocalFile("/3ds/gtasa/data/sub/b.dat", Path("b"), 20),
                console_deploy.LocalFile("/3ds/gtasa/anim/c.img", Path("c"), 30)]

    def actions(self, remote, verify="hash", roots=("/3ds/gtasa/data", "/3ds/gtasa/anim")):
        return [(step.action, step.remote) for step in console_deploy.build_plan(self.files(), remote, roots, verify)]

    def test_an_empty_console_gets_folders_parents_first_and_every_file(self):
        steps = self.actions({})
        self.assertEqual([item for item in steps if item[0] == "mkdir"], [
            ("mkdir", "/3ds"), ("mkdir", "/3ds/gtasa"), ("mkdir", "/3ds/gtasa/anim"), ("mkdir", "/3ds/gtasa/data"),
            ("mkdir", "/3ds/gtasa/data/sub")])
        self.assertEqual([item for item in steps if item[0] == "send"][0], ("send", "/3ds/gtasa/data/a.dat"))
        self.assertEqual(len([item for item in steps if item[0] == "send"]), 3)

    def test_same_size_is_checked_other_size_replaced_and_absent_sent(self):
        remote = {"/3ds": None, "/3ds/gtasa": None, "/3ds/gtasa/data": None, "/3ds/gtasa/anim": None,
                  "/3ds/gtasa/data/sub": None, "/3ds/gtasa/data/a.dat": 10, "/3ds/gtasa/data/sub/b.dat": 99}
        steps = self.actions(remote)
        self.assertEqual(steps, [("check", "/3ds/gtasa/data/a.dat"), ("replace", "/3ds/gtasa/data/sub/b.dat"),
                                 ("send", "/3ds/gtasa/anim/c.img")])
        self.assertEqual(self.actions(remote, "size")[0], ("skip", "/3ds/gtasa/data/a.dat"))

    def test_extras_are_found_inside_the_managed_folders_only_and_topmost(self):
        remote = {"/3ds": None, "/3ds/gtasa": None, "/3ds/gtasa/data": None, "/3ds/gtasa/anim": None,
                  "/3ds/gtasa/data/sub": None, "/3ds/gtasa/data/a.dat": 10, "/3ds/gtasa/data/sub/b.dat": 20,
                  "/3ds/gtasa/anim/c.img": 30, "/3ds/gtasa/data/old": None, "/3ds/gtasa/data/old/x": 1,
                  "/3ds/gtasa/data/extra.dat": 5, "/3ds/gtasa/user": None, "/3ds/gtasa/user/headless.log": 9,
                  "/3ds/gtasa/gtasa.3dsx": 100}
        extras = [step.remote for step in console_deploy.build_plan(self.files(), remote, ["/3ds/gtasa/data"], "hash")
                  if step.action == "extra"]
        self.assertEqual(extras, ["/3ds/gtasa/data/extra.dat", "/3ds/gtasa/data/old"])

    def test_a_part_of_a_wanted_file_is_not_an_extra_and_is_noted(self):
        remote = {"/3ds": None, "/3ds/gtasa": None, "/3ds/gtasa/data": None, "/3ds/gtasa/anim": None,
                  "/3ds/gtasa/data/sub": None, "/3ds/gtasa/data/.a.dat.part": 4}
        steps = console_deploy.build_plan(self.files(), remote, ["/3ds/gtasa/data"], "hash")
        self.assertFalse([step for step in steps if step.action == "extra"])
        self.assertEqual([step.held for step in steps if step.remote == "/3ds/gtasa/data/a.dat"], [4])

    def test_a_file_where_a_folder_belongs_is_an_error(self):
        with self.assertRaises(console_deploy.DeployError):
            console_deploy.build_plan(self.files(), {"/3ds": 5}, [], "hash")
        with self.assertRaises(console_deploy.DeployError):
            console_deploy.build_plan(self.files(), {"/3ds/gtasa/data/a.dat": None}, [], "hash")

    def test_the_duration_follows_the_rate(self):
        steps = [console_deploy.Step("send", "/x", 3_000_000_000)]
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            console_deploy.print_plan("t", steps, 1.5)
        self.assertIn("3,000,000,000 bytes (2.79 GiB)", out.getvalue())
        self.assertIn("estimate: 33 min 20 s at 1.5 MB/s", out.getvalue())
        self.assertEqual(console_deploy.format_duration(4980), "1 h 23 min")
        self.assertEqual(console_deploy.format_duration(42), "42 s")


class DryRunTests(DeployCase):
    def test_offline_dry_run_needs_no_address_and_opens_no_connection(self):
        game = self.make_game()
        big = self.root / "textures.cache"
        with open(big, "wb") as handle:
            handle.truncate(3_000_000_000)
        total = sum(len(data) for data in self.remote_of(game).values()) + 3_000_000_000
        with mock.patch("http.client.HTTPConnection", side_effect=AssertionError("contacted")):
            code, out, err = run("--dry-run", "--rate", "2", "sync-data", "--game-dir", str(game), "--cache", str(big))
        self.assertEqual((code, err), (0, ""))
        self.assertIn(f"{total:,} bytes", out)
        self.assertIn("/3ds/gtasa/texcache/textures.cache  3,000,000,000 bytes", out)
        self.assertIn("estimate: 25 min 2 s at 2 MB/s" if total == 3_000_002_446 else "at 2 MB/s", out)
        self.assertIn("was not contacted", out)
        self.assertEqual(self.console.requests, [])

    def test_every_command_has_a_dry_run_that_sends_nothing(self):
        build = self.root / "g.3dsx"
        build.write_bytes(b"3dsx")
        for arguments in (["status"], ["switch", "set", "flush-explicit"], ["switch", "clear", "draw-distance"],
                          ["switch", "list"], ["fetch-logs", "--out", str(self.root / "out")],
                          ["push-build", "--put", str(build), "/3ds/gtasa/g.3dsx"]):
            code, out, err = self.deploy("--dry-run", *arguments)
            self.assertEqual((code, err), (0, ""), arguments)
            self.assertIn("plan", out)
        self.assertEqual(self.console.requests, [])
        self.assertFalse((self.root / "out").exists())

    def test_compare_reads_listings_and_sends_nothing(self):
        game = self.make_game()
        self.assertEqual(self.deploy("sync-data", "--game-dir", str(game))[0], 0)
        (game / "data" / "gta.dat").write_bytes(b"changed length")
        before = len(self.console.requests)
        code, out, _ = self.deploy("--dry-run", "--compare", "sync-data", "--game-dir", str(game))
        self.assertEqual(code, 0)
        self.assertIn("replace ", out)
        self.assertIn("check", out)
        self.assertNotIn("was not contacted", out)
        used = {method for method, _, _ in self.console.requests[before:]}
        self.assertEqual(used, {"GET"})


class SyncTests(DeployCase):
    def test_the_first_sync_mirrors_the_game_folders_and_verifies_by_hash(self):
        game = self.make_game()
        code, out, err = self.deploy("sync-data", "--game-dir", str(game))
        self.assertEqual((code, err), (0, ""))
        self.assertTrue(self.mirrored(game), out)
        self.assertEqual(self.console.count("GET", "/:api/hash"), len(self.remote_of(game)))
        self.assertIn(f"sent {len(self.remote_of(game))} files", out)
        self.assertEqual(self.console.count("DELETE"), 0)

    def test_a_second_sync_sends_nothing(self):
        game = self.make_game()
        self.deploy("sync-data", "--game-dir", str(game))
        puts = len(self.console.puts)
        code, out, _ = self.deploy("sync-data", "--game-dir", str(game))
        self.assertEqual(code, 0)
        self.assertEqual(len(self.console.puts), puts)
        self.assertIn("sent 0 files", out)
        self.assertEqual(self.console.count("PUT"), puts)

    def test_same_size_but_other_bytes_is_replaced(self):
        game = self.make_game()
        self.deploy("sync-data", "--game-dir", str(game))
        (game / "text" / "american.gxt").write_bytes(b"u" * 99)
        code, out, _ = self.deploy("sync-data", "--game-dir", str(game))
        self.assertEqual(code, 0)
        self.assertIn("differs  /3ds/gtasa/text/american.gxt", out)
        self.assertEqual(self.console.files["/3ds/gtasa/text/american.gxt"], bytearray(b"u" * 99))

    def test_size_mode_skips_by_size_and_asks_for_no_hash(self):
        game = self.make_game()
        self.deploy("--verify", "size", "sync-data", "--game-dir", str(game))
        self.assertEqual(self.console.count("GET", "/:api/hash"), 0)
        self.assertTrue(self.mirrored(game))
        puts = self.console.count("PUT")
        self.deploy("--verify", "size", "sync-data", "--game-dir", str(game))
        self.assertEqual((self.console.count("PUT"), self.console.count("GET", "/:api/hash")), (puts, 0))

    def test_nothing_is_deleted_by_default(self):
        game = self.make_game()
        self.deploy("sync-data", "--game-dir", str(game))
        self.console.files["/3ds/gtasa/data/stale.dat"] = bytearray(b"old")
        self.console.dirs.add("/3ds/gtasa/audio/oldfolder")
        self.console.files["/3ds/gtasa/audio/oldfolder/x"] = bytearray(b"x")
        code, out, _ = self.deploy("sync-data", "--game-dir", str(game))
        self.assertEqual(code, 0)
        self.assertIn("extra    /3ds/gtasa/data/stale.dat", out)
        self.assertIn("kept: nothing on the console is deleted", out)
        self.assertEqual(self.console.count("DELETE"), 0)
        self.assertIn("/3ds/gtasa/data/stale.dat", self.console.files)

    def test_delete_extra_lists_and_needs_yes(self):
        game = self.make_game()
        self.deploy("sync-data", "--game-dir", str(game))
        self.console.files["/3ds/gtasa/data/stale.dat"] = bytearray(b"old")
        code, out, _ = self.deploy("sync-data", "--game-dir", str(game), "--delete-extra")
        self.assertEqual(code, 0)
        self.assertIn("extra    /3ds/gtasa/data/stale.dat", out)
        self.assertIn("needs --yes", out)
        self.assertEqual(self.console.count("DELETE"), 0)

    def test_delete_extra_with_yes_removes_only_extras_in_managed_folders(self):
        game = self.make_game()
        self.deploy("sync-data", "--game-dir", str(game))
        self.console.files["/3ds/gtasa/data/stale.dat"] = bytearray(b"old")
        self.console.files["/3ds/gtasa/user/gta_sa.set"] = bytearray(b"saves")
        self.console.files["/3ds/gtasa/gtasa.3dsx"] = bytearray(b"build")
        self.console.dirs.add("/3ds/gtasa/user")
        code, out, _ = self.deploy("sync-data", "--game-dir", str(game), "--delete-extra", "--yes")
        self.assertEqual(code, 0)
        deleted = [path for method, path, _ in self.console.requests if method == "DELETE"]
        self.assertEqual(deleted, ["/3ds/gtasa/data/stale.dat"])
        self.assertIn("/3ds/gtasa/user/gta_sa.set", self.console.files)
        self.assertIn("/3ds/gtasa/gtasa.3dsx", self.console.files)

    def test_a_delete_outside_the_managed_folders_is_refused_in_code(self):
        step = console_deploy.Step("extra", "/3ds/gtasa/user/gta_sa.set")
        with self.assertRaises(console_deploy.DeployError), contextlib.redirect_stdout(io.StringIO()):
            console_deploy.remove_extras(mock.Mock(), [step], True, True, ["/3ds/gtasa/data"])

    def test_a_folder_subset_touches_only_that_folder(self):
        game = self.make_game()
        code, _, _ = self.deploy("sync-data", "--game-dir", str(game), "--folder", "text")
        self.assertEqual(code, 0)
        self.assertEqual(sorted(path for path in self.console.files if "/." not in path), ["/3ds/gtasa/text/american.gxt"])

    def test_the_cache_goes_to_texcache_and_a_card_without_room_refuses(self):
        cache = self.root / "textures.cache"
        cache.write_bytes(os.urandom(5000))
        self.assertEqual(self.deploy("sync-data", "--cache", str(cache))[0], 0)
        self.assertEqual(bytes(self.console.files["/3ds/gtasa/texcache/textures.cache"]), cache.read_bytes())
        self.console.free = 100
        cache.write_bytes(os.urandom(6000))
        code, _, err = self.deploy("sync-data", "--cache", str(cache))
        self.assertEqual(code, 1)
        self.assertIn("bytes free", err)

    def test_a_hash_mismatch_after_sending_sends_again_then_fails(self):
        game = self.make_game({"data/gta.dat": b"abc" * 100, "text/t": b"t", "anim/a": b"a", "audio/a": b"a",
                               "models/m": b"m"})
        self.console.corrupt_hash["/3ds/gtasa/data/gta.dat"] = 1
        code, out, _ = self.deploy("sync-data", "--game-dir", str(game))
        self.assertEqual(code, 0)
        self.assertIn("differs: sending", out)
        self.console.corrupt_hash["/3ds/gtasa/models/m"] = 99
        (game / "models" / "m").write_bytes(b"n")
        code, _, err = self.deploy("sync-data", "--game-dir", str(game))
        self.assertEqual(code, 1)
        self.assertIn("still differs after a second send", err)


class ResumeTests(DeployCase):
    def setUp(self):
        super().setUp()
        self.data = os.urandom(2_000_000)
        self.game = self.make_game({"data/big.bin": self.data, "text/t": b"t", "anim/a": b"a", "audio/a": b"a",
                                    "models/m": b"m"})

    def test_a_dropped_connection_continues_from_the_bytes_the_console_holds(self):
        self.console.drop_after = 700_000
        code, out, _ = self.deploy("sync-data", "--game-dir", str(self.game))
        self.assertEqual(code, 0, out)
        self.assertEqual(bytes(self.console.files["/3ds/gtasa/data/big.bin"]), self.data)
        starts = [(start, length) for path, start, length in self.console.puts if path.endswith("big.bin")]
        self.assertEqual(len(starts), 1)
        self.assertGreaterEqual(starts[0][0], 700_000)
        self.assertEqual(starts[0][0] + starts[0][1], len(self.data))
        self.assertIn("the console holds", out)
        self.assertEqual(self.sleeps[:1], [2.0])

    def test_a_part_left_by_an_earlier_run_resumes_when_it_is_a_prefix(self):
        self.console.dirs |= {"/3ds/gtasa", "/3ds/gtasa/data"}
        self.console.files["/3ds/gtasa/data/.big.bin.part"] = bytearray(self.data[:900_000])
        code, out, _ = self.deploy("sync-data", "--game-dir", str(self.game), "--folder", "data")
        self.assertEqual(code, 0, out)
        self.assertIn("resuming at 900,000", out)
        self.assertEqual(bytes(self.console.files["/3ds/gtasa/data/big.bin"]), self.data)
        self.assertEqual([item for item in self.console.puts if item[0].endswith("big.bin")],
                         [("/3ds/gtasa/data/big.bin", 900_000, len(self.data) - 900_000)])

    def test_a_part_that_is_not_a_prefix_is_discarded_and_the_file_sent_whole(self):
        self.console.dirs |= {"/3ds/gtasa", "/3ds/gtasa/data"}
        self.console.files["/3ds/gtasa/data/.big.bin.part"] = bytearray(b"other file " * 5000)
        code, out, _ = self.deploy("sync-data", "--game-dir", str(self.game), "--folder", "data")
        self.assertEqual(code, 0, out)
        self.assertIn("not a prefix", out)
        self.assertEqual(self.console.count("DELETE", "/:api/part"), 1)
        self.assertEqual([item for item in self.console.puts if item[0].endswith("big.bin")],
                         [("/3ds/gtasa/data/big.bin", 0, len(self.data))])

    def test_the_part_listing_marks_a_dry_run_line(self):
        self.console.dirs |= {"/3ds/gtasa", "/3ds/gtasa/data"}
        self.console.files["/3ds/gtasa/data/.big.bin.part"] = bytearray(self.data[:10])
        _, out, _ = self.deploy("--dry-run", "--compare", "sync-data", "--game-dir", str(self.game), "--folder", "data")
        self.assertIn("a part of 10 bytes is on the console", out)

    def test_a_file_that_appears_meanwhile_is_compared_not_overwritten(self):
        console = console_deploy.Console(console_deploy.Config(self.console.url), mock.Mock(
            timeout=5.0, retries=2, wait_idle=0, algo="sha256", verify="hash"))
        self.console.dirs |= {"/3ds/gtasa", "/3ds/gtasa/data"}
        self.console.files["/3ds/gtasa/data/big.bin"] = bytearray(self.data)
        self.console.discard_refused_bodies = False
        sender = console_deploy.Sender(console, mock.Mock(algo="sha256", verify="hash"))
        step = console_deploy.Step("send", "/3ds/gtasa/data/big.bin", len(self.data), self.game / "data" / "big.bin")
        with contextlib.redirect_stdout(io.StringIO()):
            sender.deliver(step)
        self.assertEqual((sender.skipped, sender.sent_files, self.console.puts), (1, 0, []))


class RetryTests(DeployCase):
    def test_a_server_error_is_retried_with_a_growing_wait(self):
        self.console.injected["GET"] = [(500, "error"), (500, "error")]
        code, out, _ = self.deploy("switch", "list")
        self.assertEqual(code, 0)
        self.assertEqual(self.sleeps, [2.0, 4.0])

    def test_retries_run_out(self):
        self.console.injected["GET"] = [(500, "error")] * 20
        code, _, err = self.deploy("--retries", "2", "switch", "list")
        self.assertEqual(code, 1)
        self.assertEqual(self.sleeps, [2.0, 4.0])
        self.assertEqual(self.console.count("GET", "/:api/transfers"), 3)

    def test_refusals_that_cannot_change_are_not_retried(self):
        for status, code_name in ((507, "sd_full"), (413, "fat_limit"), (403, "kept_read_only"), (503, "closing"),
                                  (404, "not_found")):
            self.console.requests.clear()
            self.console.injected["GET"] = [(status, code_name)]
            code, _, err = self.deploy("switch", "list")
            self.assertEqual(code, 1, status)
            self.assertEqual(len(self.console.requests), 1, status)
        self.assertEqual(self.sleeps, [])

    def test_a_locked_out_console_is_left_alone(self):
        self.console.injected["GET"] = [(429, "too_many_tries")]
        code, _, err = self.deploy("switch", "list")
        self.assertEqual((code, len(self.console.requests)), (1, 1))
        self.assertIn("locked out", err)

    def test_busy_rows_make_the_script_wait_and_then_proceed(self):
        self.console.transfers = [[{"kind": "upload", "job": "upload", "phase": "running", "name": "/x", "device": None}],
                                  [{"kind": "upload", "job": "upload", "phase": "waiting", "name": "/y",
                                    "device": "phone"}], []]
        game = self.make_game({"data/a": b"a", "text/t": b"t", "anim/a": b"a", "audio/a": b"a", "models/m": b"m"})
        code, out, _ = self.deploy("sync-data", "--game-dir", str(game), "--folder", "text")
        self.assertEqual(code, 0, out)
        self.assertEqual(self.sleeps[:2], [5.0, 7.5])
        self.assertIn("busy with upload /x", out)
        first_put = next(index for index, (method, _, _) in enumerate(self.console.requests) if method == "PUT")
        last_busy = max(index for index, (_, path, _) in enumerate(self.console.requests[:first_put])
                        if path == "/:api/transfers")
        self.assertLess(last_busy, first_put)

    def test_held_rows_of_this_machine_do_not_block(self):
        rows = [{"kind": "upload", "job": "upload", "phase": "waiting", "name": "/held", "device": None}]
        self.assertEqual(console_deploy.busy_rows(rows), [])
        self.assertEqual(len(console_deploy.busy_rows([dict(rows[0], phase="running")])), 1)
        self.assertEqual(len(console_deploy.busy_rows([dict(rows[0], device="3DS-phone")])), 1)

    def test_a_console_that_stays_busy_is_not_written_to(self):
        self.console.transfers = [[{"kind": "install", "phase": "running", "name": "/c.cia", "device": None}]] * 40
        game = self.make_game({"data/a": b"a", "text/t": b"t", "anim/a": b"a", "audio/a": b"a", "models/m": b"m"})
        code, _, err = self.deploy("--wait-idle", "10", "sync-data", "--game-dir", str(game))
        self.assertEqual(code, 1)
        self.assertIn("stays busy", err)
        self.assertEqual(self.console.count("PUT") + self.console.count("MKCOL"), 0)


class PushBuildTests(DeployCase):
    def test_a_3dsx_and_a_cia_go_to_their_paths_and_are_verified(self):
        three, cia = self.root / "game.3dsx", self.root / "game.cia"
        three.write_bytes(os.urandom(50_000))
        cia.write_bytes(os.urandom(70_000))
        code, out, _ = self.deploy("push-build", "--put", str(three), "/3ds/gtasa/gtasa.3dsx", "--put", str(cia),
                                   "/cias/gtasa.cia")
        self.assertEqual(code, 0, out)
        self.assertEqual(bytes(self.console.files["/3ds/gtasa/gtasa.3dsx"]), three.read_bytes())
        self.assertEqual(bytes(self.console.files["/cias/gtasa.cia"]), cia.read_bytes())
        self.assertEqual(self.console.count("GET", "/:api/hash"), 2)
        code, out, _ = self.deploy("push-build", "--put", str(three), "/3ds/gtasa/gtasa.3dsx")
        self.assertIn("sent 0 files", out)
        three.write_bytes(os.urandom(50_000))
        code, out, _ = self.deploy("push-build", "--put", str(three), "/3ds/gtasa/gtasa.3dsx")
        self.assertIn("differs", out)
        self.assertEqual(bytes(self.console.files["/3ds/gtasa/gtasa.3dsx"]), three.read_bytes())

    def test_other_files_and_other_paths_are_refused(self):
        thing = self.root / "notes.txt"
        thing.write_bytes(b"x")
        build = self.root / "g.3dsx"
        build.write_bytes(b"x")
        for arguments in (["--put", str(thing), "/3ds/notes.txt"], ["--put", str(build), "/3ds/g.cia"],
                          ["--put", str(build), "3ds/g.3dsx"], ["--put", str(build), "/3ds/../g.3dsx"],
                          ["--put", str(self.root / "missing.3dsx"), "/3ds/g.3dsx"]):
            code, _, err = self.deploy("push-build", *arguments)
            self.assertEqual(code, 2, arguments)
        self.assertEqual(self.console.requests, [])


class SwitchTests(DeployCase):
    user = "/3ds/gtasa/user"

    def test_a_marker_is_placed_empty_and_removed(self):
        code, out, _ = self.deploy("switch", "set", "flush-explicit")
        self.assertEqual(code, 0, out)
        self.assertEqual(bytes(self.console.files[f"{self.user}/flush-explicit"]), b"")
        self.assertIn(self.user, self.console.dirs)
        code, out, _ = self.deploy("switch", "clear", "flush-explicit")
        self.assertIn("removed", out)
        self.assertNotIn(f"{self.user}/flush-explicit", self.console.files)
        code, out, _ = self.deploy("switch", "clear", "flush-explicit")
        self.assertEqual((code, self.console.count("DELETE")), (0, 1))
        self.assertIn("already absent", out)

    def test_draw_distance_takes_one_decimal_number(self):
        self.assertEqual(self.deploy("switch", "set", "draw-distance", "0.7")[0], 0)
        self.assertEqual(bytes(self.console.files[f"{self.user}/draw-distance"]), b"0.7\n")
        self.assertEqual(self.deploy("switch", "set", "draw-distance", "0.9")[0], 0)
        self.assertEqual(bytes(self.console.files[f"{self.user}/draw-distance"]), b"0.9\n")
        code, out, _ = self.deploy("switch", "set", "draw-distance", "2")
        self.assertIn("limits", out)
        for bad in ("-1", "1e3", "abc", "0.5 0.6", ""):
            self.assertEqual(self.deploy("switch", "set", "draw-distance", bad)[0], 2, bad)
        self.assertEqual(self.deploy("switch", "set", "draw-distance")[0], 2)
        self.assertEqual(self.deploy("switch", "set", "test-new-game", "1")[0], 2)

    def test_unknown_names_and_missing_names_are_refused(self):
        self.assertEqual(self.deploy("switch", "set", "nope")[0], 2)
        self.assertEqual(self.deploy("switch", "set")[0], 2)
        self.assertEqual(self.deploy("switch", "clear", "draw-distance", "0.5")[0], 2)
        self.assertEqual(self.console.requests, [])

    def test_list_shows_which_switches_are_present(self):
        self.deploy("switch", "set", "test-new-game")
        self.deploy("switch", "set", "draw-distance", "0.6")
        code, out, _ = self.deploy("switch", "list")
        self.assertEqual(code, 0)
        self.assertIn("test-new-game: present, 0 bytes", out)
        self.assertIn("draw-distance: present, 4 bytes: 0.6", out)
        self.assertIn("flush-explicit: absent", out)


class FetchLogsTests(DeployCase):
    def setUp(self):
        super().setUp()
        patcher = mock.patch.object(console_deploy, "stamp", lambda: "20261209-120000")
        patcher.start()
        self.addCleanup(patcher.stop)
        self.console.dirs |= {"/3ds/gtasa", "/3ds/gtasa/user", "/3ds/gtasa/user/Gallery"}
        self.console.files["/3ds/gtasa/user/headless.log"] = bytearray(b"[1] startup\n[2] state: GS_FRONTEND\n")
        self.console.files["/3ds/gtasa/user/headless.prev.log"] = bytearray(b"[0] older\n")
        self.console.files["/3ds/gtasa/user/colour.log"] = bytearray(b"colour class: x\n")
        self.console.files["/3ds/gtasa/user/gta_sa.set"] = bytearray(b"settings")
        self.console.files["/3ds/gtasa/user/Gallery/shot1.bmp"] = bytearray(b"BM" + bytes(50))

    def test_logs_land_in_a_dated_directory_and_are_verified(self):
        out_dir = self.root / "logs"
        code, out, _ = self.deploy("fetch-logs", "--out", str(out_dir))
        self.assertEqual(code, 0, out)
        dated = out_dir / "20261209-120000"
        self.assertEqual(sorted(path.name for path in dated.iterdir()), ["colour.log", "headless.log", "headless.prev.log"])
        self.assertEqual((dated / "headless.log").read_bytes(), b"[1] startup\n[2] state: GS_FRONTEND\n")
        self.assertEqual(self.console.count("GET", "/:api/hash"), 3)
        self.assertEqual(self.console.count("DELETE") + self.console.count("PUT"), 0)

    def test_a_second_fetch_in_the_same_second_gets_its_own_directory(self):
        out_dir = self.root / "logs"
        self.deploy("fetch-logs", "--out", str(out_dir))
        self.deploy("fetch-logs", "--out", str(out_dir))
        self.assertEqual(sorted(path.name for path in out_dir.iterdir()), ["20261209-120000", "20261209-120000-2"])

    def test_captures_are_fetched_by_pattern_with_their_folders(self):
        out_dir = self.root / "logs"
        code, out, _ = self.deploy("fetch-logs", "--out", str(out_dir), "--include", "Gallery/*")
        self.assertEqual(code, 0, out)
        self.assertEqual((out_dir / "20261209-120000" / "Gallery" / "shot1.bmp").read_bytes(), b"BM" + bytes(50))
        self.assertFalse((out_dir / "20261209-120000" / "gta_sa.set").exists())

    def test_a_missing_previous_log_is_reported_not_fatal(self):
        del self.console.files["/3ds/gtasa/user/headless.prev.log"]
        code, out, _ = self.deploy("fetch-logs", "--out", str(self.root / "logs"))
        self.assertEqual(code, 0)
        self.assertIn("absent: headless.prev.log", out)

    def test_nothing_to_fetch_or_no_user_folder_fails_without_a_directory(self):
        for path in [path for path in self.console.files if path.endswith(".log")]:
            del self.console.files[path]
        code, _, err = self.deploy("fetch-logs", "--out", str(self.root / "logs"))
        self.assertEqual(code, 1)
        self.assertFalse((self.root / "logs").exists())
        self.console.dirs -= {"/3ds/gtasa/user", "/3ds/gtasa/user/Gallery"}
        self.console.files.clear()
        code, _, err = self.deploy("fetch-logs", "--out", str(self.root / "logs"))
        self.assertEqual(code, 1)
        self.assertIn("has not run", err)

    def test_a_download_that_differs_from_the_console_hash_fails(self):
        self.console.corrupt_hash["/3ds/gtasa/user/headless.log"] = 1
        code, _, err = self.deploy("fetch-logs", "--out", str(self.root / "logs"))
        self.assertEqual(code, 1)
        self.assertIn("differs after the download", err)

    def test_compare_dry_run_lists_sizes_and_writes_nothing(self):
        code, out, _ = self.deploy("--dry-run", "--compare", "fetch-logs", "--out", str(self.root / "logs"))
        self.assertEqual(code, 0)
        self.assertIn("fetch   /3ds/gtasa/user/headless.log", out)
        self.assertFalse((self.root / "logs").exists())


class StatusTests(DeployCase):
    def test_status_reports_the_card_and_idle_and_hides_the_address(self):
        code, out, _ = self.deploy("status")
        self.assertEqual(code, 0)
        self.assertIn("console: fake 1.0", out)
        self.assertIn("transfers: idle", out)
        self.assertIn("sd card:", out)
        self.assertNotIn("address-not-shown", out)
        self.assertNotIn("127.0.0.1", out)
        self.assertEqual(self.console.methods(), ["GET", "GET"])

    def test_status_names_the_busy_transfer(self):
        self.console.transfers = [[{"kind": "upload", "job": "upload", "phase": "running", "name": "/big", "device": None}]]
        code, out, _ = self.deploy("status")
        self.assertEqual(code, 0)
        self.assertIn("busy with upload /big", out)

    def test_an_unreachable_console_fails_with_a_message(self):
        dead = FakeConsole()
        url = dead.url
        dead.stop()
        code, _, err = run("--url", url, "status", environ={})
        self.assertEqual(code, 1)
        self.assertIn("no complete answer", err)
        self.assertEqual(self.sleeps, [])
        code, _, err = run("--url", url, "--retries", "1", "fetch-logs", "--out", str(self.root), environ={})
        self.assertEqual(code, 1)
        self.assertIn("run the command again", err)
        self.assertEqual(self.sleeps, [2.0])


class ProxyTests(DeployCase):
    def test_requests_go_through_a_connect_tunnel_with_its_credentials(self):
        proxy = ConnectProxy()
        self.addCleanup(proxy.stop)
        proxy_url = f"http://user:secret@127.0.0.1:{proxy.port}"
        code, out, err = self.deploy("--proxy", proxy_url, "status")
        self.assertEqual(code, 0, err)
        port = self.console.url.rsplit(":", 1)[1]
        self.assertEqual(proxy.seen[0], f"CONNECT 127.0.0.1:{port} HTTP/1.1")
        self.assertEqual(proxy.seen[1], "Basic " + base64.b64encode(b"user:secret").decode())
        self.assertNotIn("secret", out + err)

    def test_the_proxy_comes_from_the_environment_and_carries_uploads(self):
        proxy = ConnectProxy()
        self.addCleanup(proxy.stop)
        game = self.make_game({"data/a": b"a" * 70_000, "text/t": b"t", "anim/a": b"a", "audio/a": b"a",
                               "models/m": b"m"})
        environ = {"CONSOLE_DEPLOY_URL": self.console.url, "CONSOLE_DEPLOY_PROXY": f"127.0.0.1:{proxy.port}"}
        code, out, _ = run("sync-data", "--game-dir", str(game), "--folder", "data", environ=environ)
        self.assertEqual(code, 0, out)
        self.assertEqual(bytes(self.console.files["/3ds/gtasa/data/a"]), b"a" * 70_000)
        self.assertGreater(len(proxy.seen), 4)

    def test_a_refusing_proxy_is_an_error_without_the_credentials_in_it(self):
        proxy = ConnectProxy(status=407)
        self.addCleanup(proxy.stop)
        code, out, err = self.deploy("--proxy", f"http://user:secret@127.0.0.1:{proxy.port}", "status")
        self.assertEqual(code, 1)
        self.assertIn("407", err)
        self.assertNotIn("secret", out + err)
        self.assertEqual(self.console.requests, [])
        self.assertEqual(len([line for line in proxy.seen if line.startswith("CONNECT")]), 1)
        self.assertEqual(self.sleeps, [])


if __name__ == "__main__":
    unittest.main()
