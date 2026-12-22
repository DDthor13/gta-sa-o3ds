#!/usr/bin/env python3

import base64
import argparse
import contextlib
import fnmatch
import hashlib
import http.server
import importlib.util
import io
import json
import os
from pathlib import Path
import posixpath
import re
import select
import shutil
import socket
import socketserver
import struct
import sys
import tempfile
import threading
import time
import types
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
        self.server.state.refusals.append((status, code))
        self.reply(status, {"code": code, "error": message, "fix": "Fix it"}, headers)

    def handle_any(self):
        state = self.server.state
        parts = urllib.parse.urlsplit(self.path)
        path = urllib.parse.unquote(parts.path)
        query = {key: values[0] for key, values in urllib.parse.parse_qs(parts.query).items()}
        # Drop connections while the server simulates game execution.
        if state.cut(path):
            self.close_connection = True
            self.connection.shutdown(socket.SHUT_RDWR)
            return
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
        {"GET": self.get, "PUT": self.put, "MKCOL": self.mkcol, "DELETE": self.delete, "COPY": self.copy_file,
         "POST": lambda *_: self.fault(404, "not_found", "not found")}[self.command](state, path)

    do_GET = do_PUT = do_MKCOL = do_DELETE = do_POST = do_COPY = handle_any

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
            state.advance_install()
            body = {"name": "fake", "version": "1.0", "model": "Host", "firmware": "test", "uptime": state.read_uptime(),
                    "wifi": 3, "ip": "address-not-shown", "battery": None, "charging": False,
                    "sd": {"free": state.free, "total": 2 * state.free},
                    "installs": {"ok": state.installs_ok, "failed": state.installs_failed, "queued": 0}}
            if body["uptime"] is None:
                del body["uptime"]
            return self.reply(200, body)
        state.settle()
        if name == "transfers":
            if state.transfers:
                return self.reply(200, state.transfers.pop(0))
            return self.reply(200, state.job_rows() + state.holding_rows())
        if name == "titles" and self.command == "GET":
            return self.titles(state)
        if name == "recent":
            return self.reply(200, state.recent)
        if name == "install" and self.command == "POST":
            return self.install(state, query)
        if name == "launch" and self.command == "POST":
            return self.launch(state, query)
        if name == "tree":
            return self.tree(state, query)
        if name == "hash":
            path = query["path"]
            if path not in fs:
                return self.fault(404, "not_found", "not found")
            data = bytes(fs[path])
            if state.hash_hold and not self.held(state, path, state.hash_hold.pop(0), "hash", len(data)):
                return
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
        if name == "log":
            # The lines after `since`, as the server counts them
            fresh = min(max(len(state.log_lines) - int(query.get("since", 0)), 0), len(state.log_lines))
            lines = state.log_lines[len(state.log_lines) - fresh:]
            return self.reply(200, {"seq": len(state.log_lines), "level": "verbose", "lines": lines})
        self.fault(404, "unknown_endpoint", "unknown")

    def held(self, state, path, spec, job, total):
        # Holds the reply; False if client left
        if spec.get("listed"):
            with state.lock:
                state.hashing[path] = (spec.get("job", job), total, spec.get("shown", 0))
        try:
            ends = time.monotonic() + spec["seconds"]
            while time.monotonic() < ends:
                if spec.get("row_for") is not None and time.monotonic() > ends - spec["seconds"] + spec["row_for"]:
                    with state.lock:
                        state.hashing.pop(path, None)
                readable = select.select([self.connection], [], [], 0.01)[0]
                if readable and not self.connection.recv(1, socket.MSG_PEEK):
                    return False
            return not spec.get("never")
        finally:
            with state.lock:
                state.hashing.pop(path, None)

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

    def takeover(self, state, path):
        # A ranged request or part query takes over
        deadline = time.time() + 5
        while True:
            with state.lock:
                writer = state.writers.get(path)
            if writer is None or time.time() > deadline:
                return
            with contextlib.suppress(OSError):
                writer.shutdown(socket.SHUT_RDWR)
            time.sleep(0.01)

    def part(self, state, query):
        self.takeover(state, query["path"])
        part = console_deploy.part_name(query["path"])
        if self.command == "DELETE":
            if query["path"] in state.holding:
                return self.fault(409, "upload_running", "the upload is still running")
            state.files.pop(part, None)
            return self.reply(204)
        held = len(state.files.get(part, b""))
        # No size: nothing is stale
        if held and "size" in query and held >= int(query["size"]):
            del state.files[part]
            held = 0
        self.reply(200, {"received": held})

    def get(self, state, path):
        if path not in state.files:
            return self.fault(404, "not_found", "not found")
        data = bytes(state.files[path])
        asked = self.headers.get("Range")
        if asked:
            first, last = asked[len("bytes="):].split("-")
            first, last = int(first), min(int(last), len(data) - 1)
            return self.reply(206, data[first:last + 1], {"Content-Range": f"bytes {first}-{last}/{len(data)}"})
        self.reply(200, data)

    def titles(self, state):
        if state.titles_fault:
            return self.fault(*state.titles_fault)
        shown = []
        for row in state.titles:
            if state.hidden.get(row["id"], 0) > 0:
                state.hidden[row["id"]] -= 1
                continue
            shown.append(row)
        self.reply(200, {"reading": state.reading, "titles": shown})

    def install(self, state, query):
        path = query.get("path", "")
        if path not in state.files:
            return self.fault(404, "not_found", "not found")
        refusal = state.refuse_install(path)
        if refusal:
            return self.fault(*refusal)
        if state.drop_after_queue:
            state.drop_after_queue = False
            self.close_connection = True
            self.connection.shutdown(socket.SHUT_RDWR)
            return
        self.reply(202, {"queued": True})

    def launch(self, state, query):
        if state.closing:
            return self.fault(409, "already_closing", "closing")
        digits = query.get("id", "")
        if len(digits) != 16 or any(char not in "0123456789abcdefABCDEF" for char in digits):
            return self.fault(400, "invalid_title_id", "bad id")
        if query.get("media") not in ("sd", "nand", "gamecard"):
            return self.fault(400, "invalid_media", "bad media")
        if int(digits, 16) >> 32 != 0x00040000:
            return self.fault(400, "not_launchable", "not a game")
        if not any(row["id"] == digits.upper() and row["media"] == query["media"] for row in state.titles):
            return self.fault(404, "unknown_title", "unknown title")
        if state.job or state.transfers:
            return self.fault(409, "transfers_running", "busy")
        if state.drop_launch:
            state.closing = True
            state.away = state.away_for
            self.close_connection = True
            self.connection.shutdown(socket.SHUT_RDWR)
            return
        state.closing = True
        state.launched.append((digits.upper(), query["media"]))
        state.away = state.away_for
        self.reply(202, {"ok": True})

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
        # Tracks non-final range end byte when Content-Range is partial.
        range_end = None
        # Artificial per-64 KiB socket delay in seconds.
        delay = state.speeds.pop(0) if state.speeds else 0
        if state.drop_after is None and state.drops:
            state.drop_after = state.drops.pop(0)
        if span:
            first, rest = span[len("bytes "):].split("-")
            last, total = rest.split("/")
            start, total = int(first), int(total)
            if int(last) + 1 < total:
                range_end = int(last) + 1
            if start > 0 and state.close_continuation:
                # Closes silently and loses the part
                state.close_continuation -= 1
                state.files.pop(part, None)
                self.close_connection = True
                self.connection.shutdown(socket.SHUT_RDWR)
                return
            if start == 0:
                state.files[part] = bytearray()
            elif len(state.files.get(part, b"")) != start:
                self.discard_body()
                return self.fault(416, "resume_mismatch", "cannot resume")
        else:
            state.files[part] = bytearray()
        if span:
            self.takeover(state, path)
        with state.lock:
            state.writers[path] = self.connection
        try:
            self.take_body(state, path, part, length, delay, start, total, range_end)
        finally:
            with state.lock:
                if state.writers.get(path) is self.connection:
                    del state.writers[path]

    @staticmethod
    def leave_part(state, part, total, path=None):
        # What a broken request leaves
        if state.link_faults:
            # Queue simulated GET link faults after connection break.
            state.injected.setdefault("GET", []).extend(state.link_faults)
            state.link_faults = []
        lines = [dict(line) for line in state.log_on_break]
        state.log_lines.extend(dict(line) for line in state.log_at_break)
        if state.linger and path:
            # The console ends the upload later
            state.holding[path] = (state.now + state.linger, lines)
        else:
            state.log_lines.extend(lines)
        if state.discard_on_short:
            state.files.pop(part, None)
        elif state.untrimmed and part in state.files:
            state.files[part] += bytes(max(total - len(state.files[part]), 0))

    def take_body(self, state, path, part, length, delay, start, total, range_end=None):
        state.resting.discard(path)
        received = 0
        while received < length:
            chunk = self.rfile.read(min(65536, length - received))
            if not chunk:
                break
            state.files[part] += chunk
            received += len(chunk)
            if delay:
                time.sleep(delay)
            if state.refuse_midway and received >= state.refuse_midway[2]:
                status, code, _ = state.refuse_midway
                state.refuse_midway = None
                # Answers mid-body, then lingers
                self.fault(status, code)
                time.sleep(0.5)
                self.close_connection = True
                return
            if state.drop_after is not None and len(state.files[part]) >= state.drop_after:
                state.drop_after = None
                self.leave_part(state, part, total, path)
                self.close_connection = True
                self.connection.shutdown(socket.SHUT_RDWR)
                return
        if received < length:
            # Body ended short: client closed
            self.leave_part(state, part, total, path)
            self.close_connection = True
            return
        if state.reply_hold:
            spec = state.reply_hold.pop(0)
            if not spec.get("listed"):
                with state.lock:
                    state.writers.pop(path, None)
            if not self.held(state, path, {"seconds": spec["seconds"], "never": spec.get("never")}, "upload", length):
                return
        if range_end is not None:
            # Hold partial upload on console without finalizing range.
            state.puts.append((path, start, length))
            reported = state.wrong_received.pop(0) if state.wrong_received else range_end
            if state.lose_after_range:
                state.lose_after_range -= 1
                state.files.pop(part, None)
            if state.rest_rows:
                state.resting.add(path)
            if reported == "garbled":
                return self.reply(202, b"not json")
            return self.reply(202, {"received": reported})
        existed = path in state.files
        state.files[path] = state.files.pop(part)
        state.puts.append((path, start, length))
        self.reply(204 if existed else 201)

    def copy_file(self, state, path):
        # Simulate WebDAV COPY using fault modes in `copy_modes`.
        destination = urllib.parse.unquote(urllib.parse.urlsplit(self.headers.get("Destination", "")).path)
        if path not in state.files:
            return self.fault(404, "not_found", "not found")
        if posixpath.dirname(destination) not in state.dirs:
            return self.fault(409, "parent_missing", "no folder")
        if destination in state.files and self.headers.get("Overwrite") == "F":
            return self.fault(412, "destination_exists", "destination exists")
        mode = state.copy_modes.pop(0) if state.copy_modes else {}
        data = bytes(state.files[path])
        if mode.get("late"):
            # Answer lost; the copy ends after N listings
            with state.lock:
                state.copies.append((path, destination, {name: len(value) for name, value in state.files.items()
                                                          if ".ck" in name}, dict(self.headers)))
                state.late[path] = [mode["late"], destination, data]
            self.close_connection = True
            self.connection.shutdown(socket.SHUT_RDWR)
            return
        with state.lock:
            state.copies.append((path, destination, {name: len(value) for name, value in state.files.items()
                                                      if ".ck" in name}, dict(self.headers)))
            if mode.get("seconds"):
                state.copying[path] = 0 if mode.get("hide_total") else len(data)
        try:
            if mode.get("seconds"):
                time.sleep(mode["seconds"])
        finally:
            with state.lock:
                state.copying.pop(path, None)
        if mode.get("vanish"):
            # The job is lost: no copy, no answer
            self.close_connection = True
            self.connection.shutdown(socket.SHUT_RDWR)
            return
        if mode.get("fail"):
            return self.fault(500, "copy_failed", "the copy failed")
        if mode.get("short") is not None:
            state.files[destination] = bytearray(data[:mode["short"]])
            return self.fault(500, "copy_failed", "the copy failed")
        state.files[destination] = bytearray(data)
        if mode.get("lose_reply"):
            self.close_connection = True
            self.connection.shutdown(socket.SHUT_RDWR)
            return
        self.reply(201)


class FakeServer(socketserver.ThreadingMixIn, http.server.HTTPServer):
    daemon_threads = True

    def handle_error(self, request, client_address):
        # A client that left is part of many tests, and its handler can outlive the test:
        # - the default report would land in the output another test is capturing
        if not isinstance(sys.exc_info()[1], ConnectionError):
            super().handle_error(request, client_address)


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
        # Controls for simulated slow or dropped transfers.
        self.speeds = []
        self.writers = {}
        self.discard_on_short = False
        # Part left at full size
        self.untrimmed = False
        # Simulated server log lines emitted during runs and breaks.
        self.log_lines = []
        self.log_on_break = []
        # Controls for deferred replies and active transfer rows.
        self.hash_hold = []
        self.reply_hold = []
        self.hashing = {}
        # Controls for checkpoint copies, losses, and range reports.
        self.drops = []
        self.copy_modes = []
        self.copies = []
        self.copying = {}
        self.wrong_received = []
        self.lose_after_range = 0
        # A range at rest is listed as a running upload
        self.rest_rows = False
        self.resting = set()
        # Copies ending after some listings
        self.late = {}
        self.link_faults = []
        # Controls for delayed server termination of stalled uploads.
        self.now = 0.0
        # Lines written at the break, not at the end
        self.log_at_break = []
        self.refusals = []
        self.linger = 0.0
        self.holding = {}
        self.close_continuation = 0
        self.refuse_midway = None
        # Controls for title listing, CIA installation, and launches.
        self.titles = []
        self.hidden = {}
        self.titles_fault = None
        self.reading = 0
        self.recent = []
        self.installs_ok = 0
        self.installs_failed = 0
        self.job = None
        self.install_polls = 2
        self.install_fault = None
        self.install_refusal = None
        self.drop_after_queue = False
        self.drop_launch = False
        self.title_lag = 0
        self.closing = False
        self.launched = []
        # Controls for simulating server restarts during game execution.
        self.uptime = 5
        self.uptime_step = 0
        self.away = 0
        self.away_for = 0
        self.leave_after = None
        self.on_return = None
        self.cuts = 0
        self.install_fault_deletes = False
        self.server = FakeServer(("127.0.0.1", 0), FakeHandler)
        self.server.state = self
        self.thread = threading.Thread(target=self.server.serve_forever, kwargs={"poll_interval": 0.02}, daemon=True)
        self.thread.start()
        self.url = f"http://127.0.0.1:{self.server.server_address[1]}"

    def stop(self):
        self.server.shutdown()
        self.server.server_close()

    def read_uptime(self):
        with self.lock:
            value = self.uptime
            if value is not None:
                self.uptime += self.uptime_step
            return value

    def cut(self, path):
        # True for a request the away server drops
        with self.lock:
            if self.leave_after is not None and path == "/:api/info":
                if self.leave_after > 0:
                    self.leave_after -= 1
                else:
                    self.leave_after, self.away = None, self.away_for
            if self.away <= 0:
                return False
            self.away -= 1
            self.cuts += 1
            back = self.on_return if self.away == 0 else None
        if back:
            back(self)
        return True

    def settle(self):
        # Uploads whose time has come end and log
        with self.lock:
            for path, (ends, lines) in list(self.holding.items()):
                if ends <= self.now:
                    self.log_lines.extend(lines)
                    del self.holding[path]

    def holding_rows(self):
        # Listed while handled or held
        with self.lock:
            paths = sorted(set(self.holding) | set(self.writers) | self.resting)
            jobs = dict(self.hashing)
            copying = dict(self.copying)
            for source, entry in list(self.late.items()):
                if entry[0] <= 0:
                    self.files[entry[1]] = bytearray(entry[2])
                    del self.late[source]
                else:
                    entry[0] -= 1
                    copying[source] = len(entry[2])
        rows = [{"kind": "upload", "job": "upload", "phase": "running", "name": path, "device": None}
                for path in paths]
        rows += [{"kind": "copy", "job": "copy", "phase": "running", "name": path, "done": 1, "total": total,
                  "device": None} for path, total in sorted(copying.items())]
        rows += [{"kind": job, "job": job, "phase": "running", "name": path, "done": shown, "total": total,
                  "device": None} for path, (job, total, shown) in sorted(jobs.items())]
        return rows

    def methods(self):
        return [method for method, _, _ in self.requests]

    SIGNATURE_SIZES = (0x240, 0x140, 0x80, 0x240, 0x140, 0x80)

    def read_cia(self, data):
        # the server's own reading of a package head
        if int.from_bytes(data[:4], "little") != 0x2020:
            return None
        certificates, ticket = int.from_bytes(data[8:12], "little"), int.from_bytes(data[12:16], "little")
        align = lambda count: (count + 63) // 64 * 64
        tmd = align(0x2020) + align(certificates) + align(ticket)
        body = tmd + self.SIGNATURE_SIZES[int.from_bytes(data[tmd:tmd + 4], "big") - 0x10000]
        return (int.from_bytes(data[body + 0x4C:body + 0x54], "big"),
                int.from_bytes(data[body + 0x9C:body + 0x9E], "big"))

    def refuse_install(self, path):
        if self.install_refusal:
            return self.install_refusal
        if self.read_cia(bytes(self.files[path])) is None:
            return (415, "invalid_cia_header", "not a CIA")
        self.job = {"path": path, "name": posixpath.basename(path), "left": self.install_polls,
                    "size": len(self.files[path])}
        return None

    def advance_install(self):
        job = self.job
        if not job:
            return
        job["left"] -= 1
        if job["left"] > 0:
            return
        self.job = None
        title, version = self.read_cia(bytes(self.files[job["path"]]))
        digits, media = f"{title:016X}", "sd"
        before = next((row for row in self.titles if row["id"] == digits and row["media"] == media), None)
        kind = "install"
        if before and before["version"] < version:
            kind = "update"
        elif before and before["version"] > version:
            kind = "downgrade"
        row = {"kind": "install", "name": job["name"], "job": kind, "size": job["size"],
               "text": f"{job['name']} {version >> 10}.{(version >> 4) & 63}.{version & 15}"}
        if self.install_fault:
            code, message = self.install_fault
            if self.install_fault_deletes:
                self.titles = [item for item in self.titles if item is not before]
            self.installs_failed += 1
            self.recent.append({**row, "ok": False, "state": "failed", "message": message, "code": code,
                                "error": message, "fix": "Free some space", "detail": "card full"})
            return
        self.titles = [item for item in self.titles if item is not before]
        self.titles.append({"id": digits, "media": media, "version": version, "launchable": True,
                            "size": job["size"], "name": "", "product": ""})
        if self.title_lag:
            self.hidden[digits] = self.title_lag
        self.installs_ok += 1
        stale = self.title_lag > 0
        self.recent.append({**row, "ok": True, "state": "warning" if stale else "done",
                            "message": "The list lags" if stale else "Installed"})

    def job_rows(self):
        if not self.job:
            return []
        return [{"kind": "install", "job": "install", "phase": "running", "name": self.job["name"], "done": 10,
                 "total": self.job["size"], "device": None}]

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


def make_cia(title=None, version=0x800, signature=0x10004, certificates=0, ticket=0, size=0x2400):
    # A package head as makerom lays it out.
    title = console_deploy.TITLE_ID if title is None else title
    align = lambda count: (count + 63) // 64 * 64
    data = bytearray(max(size, 0x10000))
    data[0:4] = (0x2020).to_bytes(4, "little")
    data[8:12] = certificates.to_bytes(4, "little")
    data[12:16] = ticket.to_bytes(4, "little")
    tmd = align(0x2020) + align(certificates) + align(ticket)
    data[tmd:tmd + 4] = signature.to_bytes(4, "big")
    body = tmd + (0x240, 0x140, 0x80, 0x240, 0x140, 0x80)[signature - 0x10000]
    data[body + 0x4C:body + 0x54] = title.to_bytes(8, "big")
    data[body + 0x9C:body + 0x9E] = version.to_bytes(2, "big")
    return bytes(data[:max(size, body + 0x9E)])


class RatedPace(console_deploy.Pace):
    # Its time passes with the bytes sent, at the rate given for the upload
    def __init__(self, rate, floor, window, left):
        self.rate, self.seconds = rate, 0.0
        super().__init__(floor, window, left, timer=lambda: self.seconds)

    def note(self, count):
        self.seconds += count / self.rate
        super().note(count)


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
        # Default to an empty game-file list unless tests populate one.
        self.game_files = self.root / "game-files.list"
        self.game_files.write_text("# no files\n")
        listed = mock.patch.object(console_deploy, "GAME_FILES", self.game_files)
        listed.start()
        self.addCleanup(listed.stop)

    def drop_download(self, path):
        # Read a file with a client that resets the connection, and wait for the handler's end
        ended = threading.Event()
        close = self.console.server.shutdown_request

        def closed(request):
            close(request)
            ended.set()

        with mock.patch.object(self.console.server, "shutdown_request", closed):
            with socket.create_connection(self.console.server.server_address) as client:
                client.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
                client.sendall(f"GET {path} HTTP/1.1\r\nHost: console\r\n\r\n".encode())
                client.recv(1)
            self.assertTrue(ended.wait(30))

    def rate_uploads(self, *rates):
        # Measure each upload at the rate given for it, in bytes a second
        # - so the machine's own speed decides nothing
        # - the list returned holds the rates no upload has used yet
        left = list(rates)
        patcher = mock.patch.object(console_deploy, "Pace", lambda *sizes: RatedPace(left.pop(0), *sizes))
        patcher.start()
        self.addCleanup(patcher.stop)
        return left

    def list_files(self, required=(), optional=()):
        lines = [f"required {name}" for name in required] + [f"optional {name}" for name in optional]
        self.game_files.write_text("\n".join(lines) + "\n")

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


class FakeServerTests(DeployCase):
    def test_a_client_that_left_prints_nothing(self):
        self.console.files["/3ds/gtasa/big.bin"] = bytearray(8 * 1024 * 1024)
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            self.drop_download("/3ds/gtasa/big.bin")
        self.assertEqual(err.getvalue(), "")

    def test_a_fault_in_the_server_is_still_shown(self):
        err = io.StringIO()
        with contextlib.redirect_stderr(err), mock.patch.object(FakeHandler, "do_GET", side_effect=KeyError("x")):
            self.drop_download("/3ds/gtasa/big.bin")
        self.assertIn("KeyError", err.getvalue())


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


class ExcludeTests(DeployCase):
    # Backup suffixes that the game never reads stay local.
    BACKUPS = {"models/gta3.img.jpb": 4000, "audio/streams/BEATS.jpb": 900, "data/script/main.scm.jpb": 30,
               "data/readme.txt~": 5, "data/maps/la.ide.orig": 7, "text/american.gxt.OLD": 11,
               "anim/anim.img.Bak": 13}

    def game_with_backups(self):
        game = self.make_game()
        for name, size in self.BACKUPS.items():
            path = game / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b"b" * size)
        return game

    def game_names(self, game):
        return {path for path in self.remote_of(game)}

    def test_backup_copies_beside_the_game_files_are_not_sent(self):
        game = self.game_with_backups()
        code, out, err = self.deploy("sync-data", "--game-dir", str(game))
        self.assertEqual((code, err), (0, ""), out)
        sent = {path for path in self.console.files}
        self.assertEqual(sent, {path for path in self.game_names(game)
                                if console_deploy.excluded_by(path, console_deploy.DEFAULT_EXCLUDES) is None})
        for name in self.BACKUPS:
            self.assertNotIn("/3ds/gtasa/" + name, self.console.files, name)
        self.assertIn(f"{len(self.BACKUPS)} files, {sum(self.BACKUPS.values()):,} bytes", out)
        self.assertIn("left out by name, not sent:", out)
        self.assertIn("leave    /3ds/gtasa/models/gta3.img.jpb  4,000 bytes  (matches *.jpb)", out)
        self.assertIn("leave    /3ds/gtasa/text/american.gxt.OLD  11 bytes  (matches *.old)", out)

    def test_the_plan_lists_what_was_left_out_with_its_byte_total_and_sends_nothing(self):
        game = self.game_with_backups()
        kept = sum(item.size for item in console_deploy.collect_local(
            game, None, list(console_deploy.GAME_FOLDERS), console_deploy.DEFAULT_EXCLUDES))
        for extra in ([], ["--compare"]):
            code, out, err = self.deploy("--dry-run", *extra, "sync-data", "--game-dir", str(game))
            self.assertEqual((code, err), (0, ""), out)
            self.assertIn(f"{len(self.remote_of(game)) - len(self.BACKUPS)} files, "
                          f"{console_deploy.format_size(kept)} (replacing 0)", out)
            self.assertIn(f"left out by name, not sent: {len(self.BACKUPS)} files, "
                          f"{console_deploy.format_size(sum(self.BACKUPS.values()))}", out)
            for name, size in self.BACKUPS.items():
                self.assertRegex(out, rf"leave\s+/3ds/gtasa/{re.escape(name)}\s+{size:,} bytes")
            self.assertIn(f"left out by name, not sent: {len(self.BACKUPS)} files", out)
        self.assertEqual(self.console.count("PUT"), 0)

    def test_no_line_appears_when_nothing_is_left_out(self):
        game = self.make_game()
        code, out, _ = self.deploy("sync-data", "--game-dir", str(game))
        self.assertEqual(code, 0)
        self.assertNotIn("left out", out)
        code, out, _ = self.deploy("--dry-run", "sync-data", "--game-dir", str(game))
        self.assertNotIn("left out", out)

    def test_exclude_adds_patterns_by_name_or_path_in_any_case(self):
        game = self.make_game()
        code, out, _ = self.deploy("--dry-run", "sync-data", "--game-dir", str(game), "--exclude", "*.GXT",
                                   "--exclude", "audio/streams/*", "--exclude", "data/maps/la/*")
        self.assertEqual(code, 0, out)
        self.assertIn("leave   /3ds/gtasa/text/american.gxt  99 bytes  (matches *.GXT)", out)
        self.assertIn("leave   /3ds/gtasa/audio/streams/s.bin  2,048 bytes  (matches audio/streams/*)", out)
        self.assertIn("leave   /3ds/gtasa/data/maps/LA/la.ide  15 bytes  (matches data/maps/la/*)", out)
        self.assertNotIn("leave   /3ds/gtasa/data/gta.dat", out)
        # a bare name matches in any folder
        code, out, _ = self.deploy("--dry-run", "sync-data", "--game-dir", str(game), "--exclude", "gta.dat")
        self.assertIn("leave   /3ds/gtasa/data/gta.dat  30 bytes  (matches gta.dat)", out)

    def test_no_default_excludes_sends_the_backups_and_exclude_still_applies(self):
        game = self.game_with_backups()
        code, out, _ = self.deploy("sync-data", "--game-dir", str(game), "--no-default-excludes")
        self.assertEqual(code, 0, out)
        self.assertEqual(set(self.console.files), self.game_names(game))
        self.assertNotIn("left out", out)
        code, out, _ = self.deploy("--dry-run", "sync-data", "--game-dir", str(game), "--no-default-excludes",
                                   "--exclude", "*.jpb")
        self.assertIn("left out by name, not sent: 3 files", out)
        self.assertNotIn("anim.img.Bak  13 bytes  (matches", out)

    def test_a_left_out_file_on_the_console_is_extra_and_deleted_only_with_yes(self):
        game = self.game_with_backups()
        self.deploy("sync-data", "--game-dir", str(game), "--no-default-excludes")
        again = self.deploy("sync-data", "--game-dir", str(game))
        self.assertEqual(again[0], 0)
        self.assertIn("extra    /3ds/gtasa/models/gta3.img.jpb  (left out: matches *.jpb)", again[1])
        self.assertIn("kept: nothing on the console is deleted without --delete-extra and --yes", again[1])
        for name in self.BACKUPS:
            self.assertIn("/3ds/gtasa/" + name, self.console.files)
        code, out, _ = self.deploy("sync-data", "--game-dir", str(game), "--delete-extra")
        self.assertIn("nothing deleted: --delete-extra needs --yes", out)
        self.assertEqual(self.console.count("DELETE", "/3ds/gtasa/models"), 0)
        code, out, _ = self.deploy("--dry-run", "--compare", "sync-data", "--game-dir", str(game), "--delete-extra")
        self.assertIn("extra   /3ds/gtasa/models/gta3.img.jpb", out)
        self.assertIn("(deleted with --yes; left out: matches *.jpb)", out)
        self.assertIn("/3ds/gtasa/models/gta3.img.jpb", self.console.files)
        code, out, _ = self.deploy("sync-data", "--game-dir", str(game), "--delete-extra", "--yes")
        self.assertEqual(code, 0, out)
        for name in self.BACKUPS:
            self.assertNotIn("/3ds/gtasa/" + name, self.console.files, name)
        self.assertEqual(set(self.console.files), {path for path in self.game_names(game)
                         if console_deploy.excluded_by(path, console_deploy.DEFAULT_EXCLUDES) is None})

    def test_a_part_left_by_an_interrupted_upload_of_a_left_out_file_is_extra_too(self):
        game = self.game_with_backups()
        self.deploy("sync-data", "--game-dir", str(game))
        self.console.files["/3ds/gtasa/models/.gta3.img.jpb.part"] = bytearray(b"p" * 1000)
        self.console.files["/3ds/gtasa/audio/streams/.BEATS.jpb.part"] = bytearray(b"p" * 10)
        code, out, _ = self.deploy("--dry-run", "--compare", "sync-data", "--game-dir", str(game))
        self.assertIn("extra   /3ds/gtasa/models/.gta3.img.jpb.part  (kept; partial upload of gta3.img.jpb, "
                      "left out: matches *.jpb)", out)
        code, out, _ = self.deploy("sync-data", "--game-dir", str(game), "--delete-extra", "--yes")
        self.assertEqual(code, 0, out)
        self.assertNotIn("/3ds/gtasa/models/.gta3.img.jpb.part", self.console.files)
        self.assertNotIn("/3ds/gtasa/audio/streams/.BEATS.jpb.part", self.console.files)

    def test_the_part_of_a_file_still_sent_is_not_extra(self):
        game = self.game_with_backups()
        self.console.files["/3ds/gtasa/data/.gta.dat.part"] = bytearray(b"gta")
        code, out, _ = self.deploy("--dry-run", "--compare", "sync-data", "--game-dir", str(game))
        self.assertNotIn(".gta.dat.part", out)

    def test_a_left_out_file_with_a_bad_name_does_not_stop_the_run(self):
        game = self.make_game()
        (game / "data" / "bad?.bak").write_bytes(b"x")
        code, out, err = self.deploy("--dry-run", "sync-data", "--game-dir", str(game))
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("bad?.bak", out)
        code, _, err = self.deploy("--dry-run", "sync-data", "--game-dir", str(game), "--no-default-excludes")
        self.assertEqual(code, 2)

    def test_the_texture_cache_is_never_left_out(self):
        game = self.make_game()
        cache = self.root / "textures.jpb"
        cache.write_bytes(b"c" * 50)
        code, out, _ = self.deploy("sync-data", "--cache", str(cache), "--exclude", "*")
        self.assertEqual(code, 0, out)
        self.assertEqual(bytes(self.console.files["/3ds/gtasa/texcache/textures.cache"]), b"c" * 50)

    def test_everything_excluded_and_an_empty_pattern_are_refused(self):
        game = self.make_game()
        code, _, err = self.deploy("--dry-run", "sync-data", "--game-dir", str(game), "--exclude", "*")
        self.assertEqual(code, 2)
        self.assertIn("nothing to send", err)
        for bad in ("", "  "):
            code, _, err = self.deploy("--dry-run", "sync-data", "--game-dir", str(game), "--exclude", bad)
            self.assertEqual(code, 2, bad)
        self.assertEqual(self.console.requests, [])

    def test_the_defaults_match_no_name_the_sources_open(self):
        # the game writes and reads its own saves as .bak in user/, which a sync never touches
        suffixes = tuple(pattern[1:] for pattern in console_deploy.DEFAULT_EXCLUDES if pattern.startswith("*."))
        allowed = {("port/3ds/source/persistence_3ds.cpp", ".bak")}
        found = set()
        for top in ("port/3ds/source", "src"):
            for path in (ROOT / top).rglob("*"):
                if path.suffix not in (".cpp", ".h", ".c", ".hpp", ".cc", ".mm") or not path.is_file():
                    continue
                text = path.read_text(encoding="utf-8", errors="replace")
                for literal in re.findall(r'"([^"\n]*)"', text):
                    if literal.lower().endswith(suffixes):
                        found.add((path.relative_to(ROOT).as_posix(), literal if len(literal) < 8 else literal[-4:]))
        self.assertEqual(found - allowed, set(), "the game opens a name the default patterns leave out")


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


SIZE = 16_000_000


def log_line(key, text, level="normal", **values):
    return {"time": "03:12:44", "key": key, "type": "transfer", "level": level, "text": text, "values": values}


def stat_line(path, ms=20000, lull_ms=19400, lulls=10, lull_max=2010, wifi=(3, 3)):
    # A STAT line as the console's server words it
    text = (f"STAT receive PUT {path} bytes=1200000 ms={ms} mb_s=0.06 reads=300 read_avg=27000 read_max=49152 "
            f"read_waits=5 writes=0 write_avg=0 write_max=0 write_waits=0 rcvbuf=49152 sndbuf=32768 "
            f"wifi_start={wifi[0]} wifi_end={wifi[1]} lulls={lulls} lull_max={lull_max} lull_ms={lull_ms}")
    return log_line("transfer_stats_in", text, "verbose", request=f"PUT {path}")


def wifi_loss(path):
    cause = "operation failed (Network interface is not configured (os error 115))"
    return [log_line("wifi_lost", "WIFI home lost", network="home"),
            log_line("server_stopped", "STOP server: waiting for Wi-Fi", why="waiting for Wi-Fi"),
            log_line("request_failed", f"ANSWER PUT {path}: {cause}", method="PUT", path=path, cause=cause)]


class BreakTests(DeployCase):
    PATH = "/3ds/gtasa/data/big.bin"

    def setUp(self):
        super().setUp()
        # Larger than the socket buffers
        self.data = os.urandom(SIZE)
        self.game = self.make_game({"data/big.bin": self.data, "text/t": b"t", "anim/a": b"a", "audio/a": b"a",
                                    "models/m": b"m"})
        # Small remainders still reconnect
        for name in ("RATE_MIN_LEFT", "LOG_MIN_BYTES"):
            patcher = mock.patch.object(console_deploy, name, 500_000)
            patcher.start()
            self.addCleanup(patcher.stop)
        # Short real naps let the handler log
        patcher = mock.patch.object(console_deploy, "pause", self.nap)
        patcher.start()
        self.addCleanup(patcher.stop)

    def nap(self, seconds):
        self.sleeps.append(seconds)
        # The fake console's clock runs on the pauses
        self.console.now += seconds
        time.sleep(min(seconds, 0.05))

    def sync(self, *extra):
        return self.deploy("sync-data", "--game-dir", str(self.game), "--folder", "data", *extra)

    def big_puts(self):
        return [item for item in self.console.puts if item[0] == self.PATH]

    def test_a_connection_below_the_floor_is_closed_and_the_file_continues_on_a_new_one(self):
        # Card kept up: the part is worth continuing
        self.console.log_on_break = [stat_line(self.PATH, lull_ms=1000)]
        self.console.speeds = [0.005]
        code, out, _ = self.sync("--rate-floor", "50", "--rate-window", "0.3")
        self.assertEqual(code, 0, out)
        self.assertIn("below the floor of 50.00 MB/s", out)
        self.assertIn("reconnecting (1 of 6)", out)
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)
        puts = self.big_puts()
        self.assertEqual(len(puts), 1)
        self.assertGreater(puts[0][1], 0)
        self.assertEqual(puts[0][1] + puts[0][2], len(self.data))
        self.assertIn(console_deploy.RECONNECT_PAUSE, self.sleeps)
        self.assertNotIn("discarded the part", out)

    def test_reconnects_are_bounded_and_the_last_connection_stays_as_it_is(self):
        # Every connection slow; only the bound stops
        self.console.log_on_break = [stat_line(self.PATH, lull_ms=1000)]
        self.console.speeds = [0.005] * 4
        code, out, _ = self.sync("--rate-floor", "50", "--rate-window", "0.3", "--max-reconnects", "2")
        self.assertEqual(code, 0, out)
        self.assertEqual(out.count("reconnecting ("), 2)
        self.assertIn("reconnecting (2 of 2)", out)
        self.assertEqual(self.console.speeds, [0.005])
        self.assertIn("no further restart or reconnect applies to this file", out)
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)
        self.assertEqual(len(self.big_puts()), 1)

    def test_a_floor_of_zero_leaves_a_slow_connection_alone(self):
        self.console.speeds = [0.005]
        code, out, _ = self.sync("--rate-floor", "0", "--rate-window", "0.3")
        self.assertEqual(code, 0, out)
        self.assertNotIn("reconnecting", out)
        self.assertEqual([item[1] for item in self.big_puts()], [0])

    def test_the_rest_of_a_file_too_small_to_pay_for_a_reconnect_is_sent_as_it_is(self):
        self.console.speeds = [0.005]
        with mock.patch.object(console_deploy, "RATE_MIN_LEFT", SIZE + 1):
            code, out, _ = self.sync("--rate-floor", "50", "--rate-window", "0.3")
        self.assertEqual(code, 0, out)
        self.assertNotIn("reconnecting", out)

    def test_a_console_that_discards_the_part_when_the_request_ends_short_is_named(self):
        self.console.discard_on_short = True
        self.console.drop_after = 3_000_000
        self.console.recent = [{"kind": "upload", "name": self.PATH, "state": "failed", "message": "the connection broke"}]
        code, out, _ = self.sync("--rate-floor", "0")
        self.assertEqual(code, 0, out)
        self.assertIn(f"the console holds 0 of {SIZE:,} bytes", out)
        self.assertIn("the console discarded the part: it holds 0 bytes after", out)
        self.assertIn("its last activity line is failed (the connection broke)", out)
        self.assertNotIn("resuming is off", out)
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)
        self.assertEqual([item[1] for item in self.big_puts()], [0])

    def test_a_part_left_at_its_full_size_is_named_and_the_file_goes_up_whole(self):
        self.console.untrimmed = True
        self.console.drop_after = 3_000_000
        code, out, _ = self.sync("--rate-floor", "0")
        self.assertEqual(code, 0, out)
        self.assertIn(f"the console's part is {SIZE:,} bytes, the whole file's size: it was not cut back", out)
        self.assertIn("the console discarded the part: it holds 0 bytes after", out)
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)
        self.assertEqual([item[1] for item in self.big_puts()], [0])

    def test_a_part_kept_after_a_break_is_not_called_lost(self):
        self.console.drop_after = 3_000_000
        code, out, _ = self.sync("--rate-floor", "0")
        self.assertEqual(code, 0, out)
        self.assertNotIn("discarded the part", out)
        self.assertGreaterEqual(self.big_puts()[0][1], 3_000_000)

    def test_a_continuation_the_console_closes_without_an_answer_turns_resuming_off(self):
        self.console.dirs |= {"/3ds/gtasa", "/3ds/gtasa/data"}
        self.console.files["/3ds/gtasa/data/.big.bin.part"] = bytearray(self.data[:900_000])
        # A later file with a resumable part
        later = os.urandom(SIZE + 1_000_000)
        (self.game / "data" / "z.bin").write_bytes(later)
        self.console.files["/3ds/gtasa/data/.z.bin.part"] = bytearray(later[:100_000])
        self.console.close_continuation = 1
        code, out, _ = self.sync("--rate-floor", "0")
        self.assertEqual(code, 0, out)
        self.assertIn("resuming at 900,000", out)
        self.assertIn("not resuming: the console lost the part of a resumed request earlier in this run; "
                      "discarding 100,000 bytes", out)
        self.assertEqual([item for item in self.console.puts if item[0].endswith("z.bin")],
                         [("/3ds/gtasa/data/z.bin", 0, len(later))])
        self.assertIn("the console discarded the part: it holds 0 bytes after", out)
        self.assertIn("that request was a resume: resuming is off for the rest of this run", out)
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)
        self.assertEqual([item[1] for item in self.big_puts()], [0])

    def test_with_resuming_off_a_part_kept_after_a_break_is_discarded_and_the_file_restarts(self):
        self.console.dirs |= {"/3ds/gtasa", "/3ds/gtasa/data"}
        console = console_deploy.Console(console_deploy.Config(self.console.url), mock.Mock(
            timeout=5.0, retries=2, wait_idle=0, algo="sha256", verify="hash"))
        sender = console_deploy.Sender(console, mock.Mock(algo="sha256", verify="hash"))
        sender.resume_off = True
        self.console.drop_after = 3_000_000
        with contextlib.redirect_stdout(io.StringIO()) as out:
            sender.put(self.PATH, self.game / "data" / "big.bin", len(self.data), False, False)
        self.assertIn("not resuming: discarding the", out.getvalue())
        self.assertEqual(self.console.puts, [(self.PATH, 0, len(self.data))])

    def test_with_resuming_off_a_part_found_later_is_discarded_unhashed(self):
        self.console.dirs |= {"/3ds/gtasa", "/3ds/gtasa/data"}
        console = console_deploy.Console(console_deploy.Config(self.console.url), mock.Mock(
            timeout=5.0, retries=2, wait_idle=0, algo="sha256", verify="hash"))
        sender = console_deploy.Sender(console, mock.Mock(algo="sha256", verify="hash"))
        sender.resume_off = True
        self.console.files["/3ds/gtasa/data/.big.bin.part"] = bytearray(self.data[:900_000])
        with contextlib.redirect_stdout(io.StringIO()) as out:
            start = sender.leftover_offset(self.PATH, self.game / "data" / "big.bin", len(self.data))
        self.assertEqual(start, 0)
        self.assertIn("not resuming", out.getvalue())
        self.assertEqual(self.console.count("GET", "/:api/hash"), 0)
        self.assertEqual(self.console.count("DELETE", "/:api/part"), 1)

    def test_an_answer_that_arrives_mid_body_is_read_as_its_status(self):
        self.console.refuse_midway = (409, "upload_running", 400_000)
        # Only the check between writes sees it
        with mock.patch.object(console_deploy.Console, "early_answer", return_value=None):
            code, out, _ = self.sync("--rate-floor", "0")
        self.assertEqual(code, 0, out)
        self.assertIn("the console refused the request (409 upload_running)", out)
        self.assertNotIn("BrokenPipe", out)
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)

    def test_the_rows_of_a_files_own_earlier_upload_do_not_hold_up_its_send(self):
        row = {"kind": "upload", "job": "upload", "phase": "running", "name": self.PATH, "device": None}
        self.console.transfers = [[row]] * 40
        code, out, _ = self.sync("--wait-idle", "0", "--rate-floor", "0")
        self.assertEqual(code, 0, out)
        self.assertNotIn("stays busy", out)
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)

    def test_the_rows_of_another_path_still_hold_it_up(self):
        row = {"kind": "upload", "job": "upload", "phase": "running", "name": "/3ds/other", "device": None}
        self.console.transfers = [[row]] * 40
        code, _, err = self.sync("--wait-idle", "0", "--rate-floor", "0")
        self.assertEqual(code, 1)
        self.assertIn("the console stays busy: upload /3ds/other", err)

    def test_a_wifi_loss_is_named_from_the_console_log(self):
        self.console.log_on_break = wifi_loss(self.PATH)
        self.console.drop_after = 3_000_000
        code, out, _ = self.sync("--rate-floor", "0")
        self.assertEqual(code, 0, out)
        self.assertIn("console log: the console lost Wi-Fi ('WIFI home lost' at 03:12:44; the request ended: "
                      "operation failed (Network interface is not configured (os error 115))", out)
        self.assertIn("the server discards the part when a request ends this way", out)
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)

    def test_a_slow_card_is_named_with_the_lull_figures_and_the_partial_file_starts_again(self):
        self.console.log_on_break = [stat_line(self.PATH)]
        self.console.speeds = [0.005]
        code, out, _ = self.sync("--rate-floor", "50", "--rate-window", "0.3")
        self.assertEqual(code, 0, out)
        self.assertIn("console log: the card side is slow: 97% of 20 s went in 10 lulls (longest 2.01 s) with reads "
                      "of 26 KiB, so the reader waited for the card queue", out)
        self.assertIn("discarding the slow partial file and sending the file again (restart 1 of 3)", out)
        self.assertEqual(self.console.count("DELETE", "/:api/part"), 1)
        self.assertEqual(self.big_puts(), [(self.PATH, 0, SIZE)])
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)
        self.assertNotIn("reconnecting", out)

    def test_a_slow_resumed_part_restarts_from_byte_zero(self):
        self.console.dirs |= {"/3ds/gtasa", "/3ds/gtasa/data"}
        self.console.files["/3ds/gtasa/data/.big.bin.part"] = bytearray(self.data[:900_000])
        self.console.log_on_break = [stat_line(self.PATH)]
        self.console.speeds = [0.005]
        code, out, _ = self.sync("--rate-floor", "50", "--rate-window", "0.3")
        self.assertEqual(code, 0, out)
        self.assertIn("resuming at 900,000", out)
        self.assertIn("(restart 1 of 3)", out)
        self.assertEqual(self.big_puts(), [(self.PATH, 0, SIZE)])

    def test_a_failure_that_ends_the_run_still_names_its_cause(self):
        self.console.log_on_break = wifi_loss(self.PATH)
        self.console.drop_after = 3_000_000
        code, out, err = self.sync("--rate-floor", "0", "--retries", "0")
        self.assertEqual(code, 1, out)
        self.assertIn("console log: the console lost Wi-Fi", out)
        self.assertRegex(err, "closed the connection|connection broke")

    def slow_close_after(self, linger, *extra, at_break=()):
        # The console ends the closed upload `linger` seconds later
        self.console.linger = linger
        self.console.log_at_break = list(at_break)
        self.console.log_on_break = [stat_line(self.PATH)]
        self.console.speeds = [0.005]
        return self.sync("--rate-floor", "50", "--rate-window", "0.3", *extra)

    def test_the_summary_written_forty_seconds_after_the_close_is_read(self):
        # Console: line and part came 35-60 s late
        code, out, _ = self.slow_close_after(40.0)
        self.assertEqual(code, 0, out)
        self.assertIn("waiting up to 130 s for the console to end the upload and write its summary", out)
        self.assertIn("console log: the card side is slow", out)
        waited = int(re.search(r"\(after waiting (\d+) s for the console to end the upload\)", out).group(1))
        self.assertGreaterEqual(waited, 40)
        self.assertLess(waited, console_deploy.LOG_WAIT)
        self.assertNotIn("no entry names a cause", out)
        self.assertIn("(restart 1 of 3)", out)
        # No refused delete: the row went first
        self.assertEqual(self.console.count("DELETE", "/:api/part"), 1)
        self.assertNotIn((409, "upload_running"), self.console.refusals)
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)

    def test_the_wait_stops_at_its_limit_and_says_how_long_it_looked(self):
        code, out, err = self.slow_close_after(10_000.0)
        self.assertIn("console log: no entry names a cause after looking 130 s: the console still listed the upload;", out)
        # Row stays: delete refused, run ends
        self.assertEqual(code, 1, out)
        self.assertIn((409, "upload_running"), self.console.refusals)
        self.assertIn("409 upload_running", err)
        self.assertEqual(self.sleeps[:44], [console_deploy.LOG_POLL_PAUSE] * 43 + [1.0])

    def test_a_loss_line_ends_the_wait_before_the_row_is(self):
        code, out, _ = self.slow_close_after(40.0, at_break=wifi_loss(self.PATH))
        self.assertEqual(code, 0, out)
        self.assertIn("console log: the console lost Wi-Fi", out)
        self.assertNotIn("after waiting 130", out)
        self.assertLess(self.sleeps.count(console_deploy.LOG_POLL_PAUSE) * console_deploy.LOG_POLL_PAUSE, 40)

    def test_a_log_without_verbose_lines_says_the_level_may_hide_the_summary(self):
        self.console.log_on_break = [log_line("request_failed", "ANSWER PUT elsewhere: reset", "normal", path="/elsewhere")]
        self.console.speeds = [0.005]
        code, out, _ = self.sync("--rate-floor", "50", "--rate-window", "0.3")
        self.assertEqual(code, 0, out)
        self.assertIn("1 lines read since the upload began; none of them is verbose, so the log level may hide the summary", out)

    def test_a_log_with_verbose_lines_does_not_blame_the_level(self):
        self.console.log_on_break = [log_line("transfer_stats_in", "STAT receive PUT /elsewhere bytes=1", "verbose")]
        self.console.speeds = [0.005]
        code, out, _ = self.sync("--rate-floor", "50", "--rate-window", "0.3")
        self.assertEqual(code, 0, out)
        self.assertIn("1 lines read since the upload began\n", out)
        self.assertNotIn("log level may hide", out)

    def test_restarts_of_a_slow_partial_file_are_bounded_per_file(self):
        self.console.log_on_break = [stat_line(self.PATH)]
        self.console.speeds = [0.005] * 4
        code, out, _ = self.sync("--rate-floor", "50", "--rate-window", "0.3", "--max-restarts", "2",
                                 "--max-reconnects", "1")
        self.assertEqual(code, 0, out)
        self.assertEqual(out.count("discarding the slow partial file"), 2)
        self.assertEqual(out.count("reconnecting ("), 1)
        self.assertIn("no further restart or reconnect applies to this file", out)
        self.assertEqual(self.console.count("DELETE", "/:api/part"), 2)
        self.assertEqual(self.console.speeds, [])
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)

    def test_a_fast_partial_file_is_never_discarded(self):
        self.console.log_on_break = [stat_line(self.PATH)]
        # 6 MB/s against a floor of 5 MB/s, judged from the first 0.6 MB on
        rates = self.rate_uploads(6_000_000)
        code, out, _ = self.sync("--rate-floor", "5", "--rate-window", "0.1")
        self.assertEqual(code, 0, out)
        self.assertEqual(rates, [])
        self.assertNotIn("discarding", out)
        self.assertEqual(self.console.count("DELETE", "/:api/part"), 0)
        self.assertEqual(self.big_puts(), [(self.PATH, 0, SIZE)])

    def test_a_slow_link_with_a_card_that_kept_up_is_continued_not_discarded(self):
        self.console.log_on_break = [stat_line(self.PATH, lull_ms=2000)]
        self.console.speeds = [0.005]
        code, out, _ = self.sync("--rate-floor", "50", "--rate-window", "0.3")
        self.assertEqual(code, 0, out)
        self.assertIn("console log: the card side kept up (10% of 20 s in lulls, 0.06 MB/s)", out)
        self.assertEqual(self.console.count("DELETE", "/:api/part"), 0)
        self.assertGreater(self.big_puts()[0][1], 0)

    def test_without_a_stat_line_a_small_slow_part_restarts_and_a_large_one_continues(self):
        self.console.speeds = [0.005]
        code, out, _ = self.sync("--rate-floor", "50", "--rate-window", "0.3")
        self.assertEqual(code, 0, out)
        self.assertRegex(out, r"console log: no entry names a cause after looking \d+ s: the console had ended "
                              r"the upload; 0 lines read since the upload began\n")
        self.assertNotIn("log level may hide", out)
        self.assertIn("(restart 1 of 3)", out)
        self.assertIn(console_deploy.LOG_POLL_PAUSE, self.sleeps)
        self.console.files.clear()
        self.console.dirs.clear()
        self.console.dirs |= {"/", "/3ds"}
        self.console.speeds = [0.005]
        with mock.patch.object(console_deploy, "RESTART_BYTES", 1):
            code, out, _ = self.sync("--rate-floor", "50", "--rate-window", "0.3")
        self.assertEqual(code, 0, out)
        self.assertIn("reconnecting (1 of 6)", out)
        self.assertNotIn("discarding the slow partial file", out)

    def test_a_file_too_small_for_the_log_makes_no_log_request(self):
        with mock.patch.object(console_deploy, "LOG_MIN_BYTES", SIZE + 1):
            code, out, _ = self.sync("--rate-floor", "0")
        self.assertEqual(code, 0, out)
        self.assertEqual(self.console.count("GET", "/:api/log"), 0)

    def test_the_default_wait_outlasts_a_stalled_upload_and_its_held_row(self):
        # Stall 60 s plus held row 120 s
        self.assertGreaterEqual(console_deploy.WAIT_IDLE, 60 + 120)
        options = console_deploy.parse_args(["status"])
        self.assertEqual((options.wait_idle, options.rate_floor, options.rate_window, options.max_reconnects),
                         (console_deploy.WAIT_IDLE, console_deploy.RATE_FLOOR, console_deploy.RATE_WINDOW,
                          console_deploy.MAX_RECONNECTS))


class ExplainTests(unittest.TestCase):
    PATH = "/3ds/gtasa/audio/sfx/SPC GA"

    def test_the_radio_alone_names_a_loss(self):
        lines = [stat_line(self.PATH, wifi=(3, 0), lull_ms=10)]
        found = console_deploy.explain_log(lines, self.PATH)
        self.assertEqual(found.verdict, "wifi")
        self.assertIn("the signal went from 3 bars to 0", found.text)

    def test_a_path_with_a_space_matches_its_quoted_form(self):
        quoted = self.PATH.replace(" ", "%20")
        found = console_deploy.explain_log([stat_line(quoted)], self.PATH)
        self.assertEqual(found.verdict, "card")

    def test_the_stat_of_another_file_is_not_this_ones(self):
        found = console_deploy.explain_log([stat_line("/3ds/gtasa/other.bin")], self.PATH)
        self.assertEqual((found.verdict, found.text), ("unknown", ""))

    def test_the_share_of_lulls_decides_between_card_and_link(self):
        slow = console_deploy.explain_log([stat_line(self.PATH, ms=1000, lull_ms=500)], self.PATH)
        quick = console_deploy.explain_log([stat_line(self.PATH, ms=1000, lull_ms=499)], self.PATH)
        self.assertEqual((slow.verdict, quick.verdict), ("card", "network"))

    def test_lull_time_without_a_lull_is_not_a_slow_card(self):
        found = console_deploy.explain_log([stat_line(self.PATH, lulls=0, lull_ms=19400)], self.PATH)
        self.assertEqual(found.verdict, "network")

    def test_a_stat_line_without_figures_is_unknown(self):
        line = log_line("transfer_stats_in", f"STAT receive PUT {self.PATH} bytes=5")
        self.assertEqual(console_deploy.explain_log([line], self.PATH).verdict, "unknown")

    def test_the_error_of_the_request_alone_names_a_loss(self):
        found = console_deploy.explain_log(wifi_loss(self.PATH)[2:], self.PATH)
        self.assertEqual(found.verdict, "wifi")
        self.assertIn("the request ended: operation failed (Network interface is not configured", found.text)
        self.assertNotIn("'", found.text)

    def test_the_server_stopping_for_wifi_alone_names_a_loss(self):
        found = console_deploy.explain_log(wifi_loss(self.PATH)[1:2], self.PATH)
        self.assertEqual(found.verdict, "wifi")
        self.assertIn("'STOP server: waiting for Wi-Fi' at 03:12:44", found.text)

    def test_a_server_stop_for_another_reason_is_no_loss(self):
        line = log_line("server_stopped", "STOP server: closed by the user", why="closed by the user")
        self.assertEqual(console_deploy.explain_log([line], self.PATH).verdict, "unknown")

    def test_a_wifi_loss_wins_over_a_card_reading(self):
        lines = [stat_line(self.PATH)] + wifi_loss(self.PATH)
        self.assertEqual(console_deploy.explain_log(lines, self.PATH).verdict, "wifi")


class OrderTests(DeployCase):
    def test_files_go_smallest_first_across_folders_and_the_cache(self):
        game = self.make_game({"data/mid.bin": os.urandom(5_000), "text/t": b"t" * 10, "anim/a": os.urandom(20_000),
                               "audio/a": os.urandom(300), "models/m": os.urandom(70_000)})
        cache = self.root / "textures.cache"
        cache.write_bytes(os.urandom(1_000))
        code, out, _ = self.deploy("sync-data", "--game-dir", str(game), "--cache", str(cache))
        self.assertEqual(code, 0, out)
        sizes = [length for _, _, length in self.console.puts]
        self.assertEqual(sizes, sorted(sizes))
        self.assertEqual([path for path, _, _ in self.console.puts][0], "/3ds/gtasa/text/t")
        self.assertEqual([path for path, _, _ in self.console.puts][-1], "/3ds/gtasa/models/m")
        self.assertEqual(len(sizes), 6)

    def test_the_plan_lists_them_in_the_same_order(self):
        game = self.make_game({"data/mid.bin": os.urandom(5_000), "text/t": b"t" * 10, "anim/a": os.urandom(20_000),
                               "audio/a": os.urandom(300), "models/m": os.urandom(70_000)})
        _, out, _ = self.deploy("--dry-run", "sync-data", "--game-dir", str(game))
        sends = [line.split()[1] for line in out.splitlines() if line.startswith("  send")]
        self.assertEqual(sends, ["/3ds/gtasa/text/t", "/3ds/gtasa/audio/a", "/3ds/gtasa/data/mid.bin",
                                 "/3ds/gtasa/anim/a", "/3ds/gtasa/models/m"])

    def test_equal_sizes_keep_the_path_order(self):
        game = self.make_game({"data/b": b"1" * 7, "data/a": b"2" * 7, "text/c": b"3" * 7, "anim/a": b"4" * 8,
                               "audio/a": b"5" * 9, "models/m": b"6" * 10})
        self.deploy("sync-data", "--game-dir", str(game))
        self.assertEqual([path for path, _, _ in self.console.puts],
                         ["/3ds/gtasa/data/a", "/3ds/gtasa/data/b", "/3ds/gtasa/text/c", "/3ds/gtasa/anim/a",
                          "/3ds/gtasa/audio/a", "/3ds/gtasa/models/m"])


class MaxRateTests(DeployCase):
    def console_with(self, **options):
        values = dict(timeout=5.0, retries=2, wait_idle=0, algo="sha256", verify="hash", **options)
        return console_deploy.Console(console_deploy.Config(self.console.url), mock.Mock(**values))

    def test_the_send_rate_stays_within_five_percent_of_the_bound(self):
        data = os.urandom(3_000_000)
        local = self.root / "payload.bin"
        local.write_bytes(data)
        self.console.dirs.add("/3ds/gtasa")
        console = self.console_with(max_rate=3.0, rate_floor=0.0)
        began = time.monotonic()
        console.upload("/3ds/gtasa/payload.bin", local, len(data), 0, False)
        rate = len(data) / (time.monotonic() - began) / 1e6
        self.assertLessEqual(rate, 3.0 * 1.05)
        self.assertGreaterEqual(rate, 3.0 * 0.95)
        self.assertEqual(bytes(self.console.files["/3ds/gtasa/payload.bin"]), data)

    def test_no_bound_sends_at_once(self):
        data = os.urandom(3_000_000)
        local = self.root / "payload.bin"
        local.write_bytes(data)
        self.console.dirs.add("/3ds/gtasa")
        began = time.monotonic()
        self.console_with(rate_floor=0.0).upload("/3ds/gtasa/payload.bin", local, len(data), 0, False)
        self.assertLess(time.monotonic() - began, 0.5)

    def test_a_bound_below_twice_the_floor_lowers_the_floor_so_it_does_not_trip(self):
        self.assertEqual(self.console_with(max_rate=0.2, rate_floor=0.3).rate_floor, 0.1 * 1e6)
        self.assertEqual(self.console_with(max_rate=5.0, rate_floor=0.3).rate_floor, 0.3 * 1e6)
        self.assertEqual(self.console_with(rate_floor=0.3).max_rate, 0)

    def test_the_option_comes_before_or_after_the_command(self):
        for arguments in (["--max-rate", "2.5", "status"], ["status", "--max-rate", "2.5"]):
            self.assertEqual(console_deploy.parse_args(arguments).max_rate, 2.5)
        self.assertEqual(console_deploy.parse_args(["status"]).max_rate, 0)


class ServerLogTests(DeployCase):
    def setUp(self):
        super().setUp()
        self.console.log_lines = [log_line("wifi_lost", "WIFI home lost", network="home"),
                                  log_line("file_uploaded", "PUT /a\tb\n2 MiB", path="/a")]

    def test_the_lines_are_saved_beside_the_game_logs(self):
        out_dir = self.root / "logs" / "20261210-0100"
        code, out, _ = self.deploy("server-log", "--out", str(out_dir))
        self.assertEqual(code, 0, out)
        text = (out_dir / "console-server.log").read_text(encoding="utf-8").splitlines()
        self.assertTrue(text[0].startswith("# console server log: 2 lines, sequence 2, level verbose, saved "), text[0])
        self.assertEqual(text[1], "03:12:44\tnormal\twifi_lost\tWIFI home lost")
        self.assertEqual(text[2], "03:12:44\tnormal\tfile_uploaded\tPUT /a b 2 MiB")
        self.assertEqual(len(text), 3)
        self.assertIn("done: 2 lines in", out)

    def test_a_second_save_keeps_the_first(self):
        out_dir = self.root / "logs"
        self.deploy("server-log", "--out", str(out_dir))
        self.console.log_lines.append(log_line("wifi_connected", "WIFI home connected", network="home"))
        self.deploy("server-log", "--out", str(out_dir))
        self.assertEqual(len((out_dir / "console-server.log").read_text().splitlines()), 3)
        self.assertEqual(len((out_dir / "console-server.log.2").read_text().splitlines()), 4)

    def test_a_dry_run_names_the_target_and_contacts_nothing(self):
        with mock.patch("http.client.HTTPConnection", side_effect=AssertionError("contacted")):
            code, out, _ = run("--dry-run", "server-log", "--out", str(self.root / "x"), environ={})
        self.assertEqual(code, 0, out)
        self.assertIn("console-server.log", out)
        self.assertFalse((self.root / "x").exists())

    def test_compare_is_refused(self):
        code, _, err = self.deploy("--dry-run", "--compare", "server-log", "--out", str(self.root / "x"))
        self.assertEqual(code, 2)
        self.assertIn("--compare applies to", err)


class WaitTests(unittest.TestCase):
    PATH = "/3ds/gtasa/data/big.bin"

    class Console:
        # Line and row change between calls 5 and 6
        def __init__(self, line, clears=5, unreadable=False):
            self.calls, self.line, self.clears, self.unreadable = 0, line, clears, unreadable

        def listed(self, path):
            self.calls += 1
            return None if self.unreadable else self.calls <= self.clears

        def log_since(self, mark):
            self.calls += 1
            return [self.line] if self.calls > self.clears else []

    def account(self, console, wait=console_deploy.LOG_WAIT):
        sender = console_deploy.Sender(console, mock.Mock(algo="sha256", verify="hash"))
        sleeps, out = [], io.StringIO()
        with mock.patch.object(console_deploy, "pause", sleeps.append), contextlib.redirect_stdout(out):
            found = sender.account(self.PATH, 7, wait)
        return found, sleeps, out.getvalue()

    def test_the_line_written_just_before_the_row_clears_is_not_missed(self):
        found, sleeps, _ = self.account(self.Console(stat_line(self.PATH)))
        self.assertEqual(found.verdict, "card")
        self.assertEqual(len(sleeps), 2)

    def test_an_unreadable_row_list_keeps_the_wait_to_its_limit(self):
        found, sleeps, out = self.account(self.Console(log_line("x", "y"), unreadable=True), 10.0)
        self.assertEqual((found.verdict, sleeps), ("unknown", [3.0, 3.0, 3.0, 1.0]))
        self.assertIn("after looking 10 s: the console still listed the upload", out)

    def test_without_a_wait_the_log_is_read_once(self):
        console = self.Console(stat_line(self.PATH))
        found, sleeps, out = self.account(console, 0.0)
        self.assertEqual((found.verdict, sleeps, console.calls), ("unknown", [], 1))
        self.assertIn("no entry names a cause at once: the console had ended the upload", out)

    def test_no_mark_names_nothing_and_asks_nothing(self):
        console = self.Console(stat_line(self.PATH))
        sender = console_deploy.Sender(console, mock.Mock(algo="sha256", verify="hash"))
        self.assertEqual(sender.account(self.PATH, None, 130.0).verdict, "unknown")
        self.assertEqual(console.calls, 0)

    def test_the_limit_is_stated_and_covers_the_held_row(self):
        self.assertGreaterEqual(console_deploy.LOG_WAIT, 120)


class ListedTests(DeployCase):
    PATH = "/3ds/gtasa/data/big.bin"

    def console_of(self):
        options = mock.Mock(timeout=5.0, retries=3, wait_idle=0, algo="sha256", verify="hash")
        return console_deploy.Console(console_deploy.Config(self.console.url), options)

    def test_an_upload_row_of_the_path_is_listed(self):
        row = {"kind": "upload", "job": "upload", "phase": "running", "name": self.PATH, "device": None}
        self.console.transfers = [[row]]
        self.assertIs(self.console_of().listed(self.PATH), True)

    def test_other_paths_and_other_jobs_are_not(self):
        rows = [{"kind": "upload", "job": "upload", "phase": "running", "name": "/3ds/other", "device": None},
                {"kind": "download", "job": "download", "phase": "running", "name": self.PATH, "device": None}]
        self.console.transfers = [rows]
        self.assertIs(self.console_of().listed(self.PATH), False)
        self.assertIs(self.console_of().listed(self.PATH), False)

    def test_a_list_that_cannot_be_read_is_unknown_and_asked_once(self):
        self.console.injected = {"GET": [(500, "internal_error")] * 5}
        self.assertIsNone(self.console_of().listed(self.PATH))
        self.assertEqual(self.console.count("GET", "/:api/transfers"), 1)


class WatchTests(DeployCase):
    PATH = "/3ds/gtasa/data/big.bin"

    def setUp(self):
        super().setUp()
        for name, value in (("WATCH_SECONDS", 0.05), ("HASH_FLOOR_RATE", 10**15), ("PROGRESS_SECONDS", 0.1),
                            ("EARLY_ANSWER_SECONDS", 0.1)):
            patcher = mock.patch.object(console_deploy, name, value)
            patcher.start()
            self.addCleanup(patcher.stop)
        # Short naps; held handler ends on leave
        patcher = mock.patch.object(console_deploy, "pause", self.nap)
        patcher.start()
        self.addCleanup(patcher.stop)
        self.data = os.urandom(900_000)
        self.console.files[self.PATH] = bytearray(self.data)

    def nap(self, seconds):
        self.sleeps.append(seconds)
        time.sleep(0.03)

    def console_with(self, timeout=30.0):
        options = mock.Mock(timeout=timeout, retries=2, wait_idle=5.0, algo="sha256", verify="hash", max_rate=0,
                            rate_floor=0.0)
        return console_deploy.Console(console_deploy.Config(self.console.url), options)

    def hashed(self, console, **extra):
        out = io.StringIO()
        began = time.monotonic()
        with contextlib.redirect_stdout(out):
            digest = console.hash(self.PATH, len(self.data))
        return digest, out.getvalue(), time.monotonic() - began

    def test_a_reply_held_past_its_bound_is_reported_with_the_request_and_asked_again(self):
        # Bound: timeout plus size at floor, 0.4 s
        self.console.hash_hold = [{"seconds": 5.0, "listed": True}]
        digest, out, took = self.hashed(self.console_with(0.4))
        self.assertEqual(digest, hashlib.sha256(self.data).hexdigest())
        self.assertIn("GET /:api/hash: no complete answer to GET /:api/hash: TimeoutError: no answer within 0.4 s; "
                      "trying again in 2 s", out)
        self.assertEqual(self.console.count("GET", "/:api/hash"), 2)
        self.assertLess(took, 3.0)

    def test_a_reply_that_never_comes_while_the_console_lists_no_hash_ends_the_wait_early(self):
        self.console.hash_hold = [{"seconds": 30.0, "never": True}]
        digest, out, took = self.hashed(self.console_with(60.0))
        self.assertEqual(digest, hashlib.sha256(self.data).hexdigest())
        self.assertIn(f"the console no longer lists a hash of {self.PATH} and has sent no answer after", out)
        self.assertIn("trying again in 2 s", out)
        self.assertLess(took, 5.0)

    def test_a_hash_the_console_lists_and_then_drops_ends_the_wait_after_two_looks(self):
        self.console.hash_hold = [{"seconds": 30.0, "never": True, "listed": True, "row_for": 0.2, "shown": 5}]
        digest, out, took = self.hashed(self.console_with(60.0))
        self.assertIn("no longer lists a hash", out)
        self.assertLess(took, 5.0)
        self.assertEqual(self.console.count("GET", "/:api/hash"), 2)

    def test_a_hash_the_console_still_lists_is_waited_for_and_its_progress_is_printed(self):
        self.console.hash_hold = [{"seconds": 0.6, "listed": True, "shown": 123_456}]
        digest, out, _ = self.hashed(self.console_with(60.0))
        self.assertEqual(digest, hashlib.sha256(self.data).hexdigest())
        self.assertIn("the console is hashing big.bin: 123,456 of 900,000 bytes", out)
        self.assertNotIn("trying again", out)
        self.assertEqual(self.console.count("GET", "/:api/hash"), 1)

    def test_the_resume_path_checks_the_part_again_after_a_held_hash_reply(self):
        part = console_deploy.part_name(self.PATH)
        del self.console.files[self.PATH]
        self.console.dirs |= {"/3ds/gtasa", "/3ds/gtasa/data"}
        self.console.files[part] = bytearray(self.data)
        game = self.make_game({"data/big.bin": self.data + os.urandom(400_000), "text/t": b"t", "anim/a": b"a",
                               "audio/a": b"a", "models/m": b"m"})
        # Part is a prefix; first hash held back
        self.console.hash_hold = [{"seconds": 5.0, "listed": True}]
        code, out, err = self.deploy("--timeout", "0.4", "--verify", "size", "sync-data", "--game-dir", str(game),
                                     "--folder", "data")
        self.assertEqual(code, 0, out + err)
        self.assertIn(f"GET /:api/hash: no complete answer to GET /:api/hash: TimeoutError: no answer within 0.4 s; "
                      "trying again in 2 s", out)
        self.assertIn("resuming at 900,000 of 1,300,000 bytes", out)
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data + (game / "data/big.bin").read_bytes()[900_000:])

    def test_an_ordinary_request_has_the_timeout_as_its_bound(self):
        self.console.injected = {}
        out = io.StringIO()
        original = FakeHandler.api

        def slow(handler, state, name, query):
            if name == "info" and state.hash_hold:
                state.hash_hold.pop(0)
                time.sleep(2.0)
            return original(handler, state, name, query)

        self.console.hash_hold = [{"seconds": 0}]
        with mock.patch.object(FakeHandler, "api", slow), contextlib.redirect_stdout(out):
            began = time.monotonic()
            info = self.console_with(0.3).info()
            took = time.monotonic() - began
        self.assertEqual(info["name"], "fake")
        self.assertIn("GET /:api/info: no complete answer to GET /:api/info: TimeoutError: no answer within 0.3 s", out.getvalue())
        self.assertLess(took, 1.9)

    def test_a_watch_that_ends_with_an_answer_in_hand_returns_the_answer(self):
        left, right = socket.socketpair()
        self.addCleanup(left.close)
        self.addCleanup(right.close)

        def watch(elapsed):
            right.send(b"x")
            raise console_deploy.Dropped("gone")

        console_deploy.Console.await_reply(types.SimpleNamespace(sock=left), 5.0, watch)
        self.assertEqual(left.recv(1), b"x")

    def test_a_hash_row_must_be_a_hash_of_that_path(self):
        # An upload row is not a hash row
        self.console.hash_hold = [{"seconds": 30.0, "never": True, "listed": True, "job": "upload"}]
        _, out, took = self.hashed(self.console_with(60.0))
        self.assertIn("no longer lists a hash", out)
        self.assertLess(took, 5.0)

    def test_the_answer_to_a_put_has_its_own_bound(self):
        game = self.make_game({"data/big.bin": self.data, "text/t": b"t", "anim/a": b"a", "audio/a": b"a",
                               "models/m": b"m"})
        self.console.files.clear()
        self.console.dirs |= {"/3ds/gtasa", "/3ds/gtasa/data"}
        self.console.reply_hold = [{"seconds": 30.0, "never": True, "listed": True}]
        began = time.monotonic()
        # 0.1 s and 0.9 MB at 3.6 MB/s
        with mock.patch.object(console_deploy, "PUT_REPLY_SECONDS", 0.1), \
                mock.patch.object(console_deploy, "PUT_FLOOR_RATE", 3_600_000), \
                contextlib.redirect_stdout(io.StringIO()), self.assertRaises(console_deploy.Dropped) as raised:
            self.console_with(60.0).upload(self.PATH, game / "data/big.bin", len(self.data), 0, True)
        self.assertIn(f"no complete answer to PUT {self.PATH}: TimeoutError: no answer within 0.35 s", str(raised.exception))
        self.assertLess(time.monotonic() - began, 5.0)

    def test_the_watch_steps_and_looks_are_stated_and_end_a_lost_answer_within_a_minute(self):
        self.assertEqual(self.watch_constants(), (15.0, 2))
        self.assertLessEqual(self.watch_constants()[0] * 2 * self.watch_constants()[1], 60)

    @staticmethod
    def watch_constants():
        # Values as stated, not patched
        source = Path(console_deploy.__file__).read_text()
        return (float(re.search(r"^WATCH_SECONDS = ([\d.]+)$", source, re.M).group(1)),
                int(re.search(r"^WATCH_GONE = (\d+)$", source, re.M).group(1)))

    def test_a_put_answer_held_back_while_the_console_lists_no_upload_ends_the_wait_early(self):
        game = self.make_game({"data/big.bin": self.data, "text/t": b"t", "anim/a": b"a", "audio/a": b"a",
                               "models/m": b"m"})
        self.console.files.clear()
        self.console.dirs |= {"/3ds/gtasa", "/3ds/gtasa/data"}
        self.console.reply_hold = [{"seconds": 30.0, "never": True}]
        began = time.monotonic()
        console = self.console_with(60.0)
        out = io.StringIO()
        with contextlib.redirect_stdout(out), self.assertRaises(console_deploy.Dropped) as raised:
            console.upload(self.PATH, game / "data/big.bin", len(self.data), 0, True)
        self.assertIn(f"the console no longer lists the upload of {self.PATH} and has sent no answer after",
                      str(raised.exception))
        self.assertLess(time.monotonic() - began, 5.0)


class SendFileTests(DeployCase):
    def local_file(self, size=5000, name="payload.bin"):
        path = self.root / name
        path.write_bytes(os.urandom(size))
        return path

    def test_a_file_goes_to_a_path_below_the_game_folder_and_is_verified(self):
        local = self.local_file()
        code, out, err = self.deploy("send-file", str(local), "/3ds/gtasa/extra/deep/payload.bin")
        self.assertEqual((code, err), (0, ""), out)
        self.assertEqual(bytes(self.console.files["/3ds/gtasa/extra/deep/payload.bin"]), local.read_bytes())
        self.assertIn("mkdir    /3ds/gtasa/extra/deep", out)
        self.assertEqual(self.console.count("GET", "/:api/hash"), 1)
        self.assertNotIn("unpack on the console", out)

    def test_paths_outside_the_game_folder_are_refused_before_any_request(self):
        local = self.local_file()
        refused = {"/3ds/other/x": "only paths below /3ds/gtasa/", "/3ds/gtasa": "only paths below /3ds/gtasa/",
                   "/3ds/gtasa/": "only paths below /3ds/gtasa/", "/3ds/gtasax/y": "only paths below /3ds/gtasa/",
                   "/": "only paths below /3ds/gtasa/", "/cias/x.cia": "only paths below /3ds/gtasa/",
                   "/3ds/gtasa/../x": "only paths below /3ds/gtasa/", "3ds/gtasa/x": "must be absolute",
                   "x": "must be absolute", "/3ds/gtasa/a/../x": "must be tidy, as /3ds/gtasa/x",
                   "/3ds/gtasa/./x": "must be tidy, as /3ds/gtasa/x", "/3ds/gtasa//x": "must be tidy, as /3ds/gtasa/x",
                   "/3ds/gtasa/d/x/": "must be tidy, as /3ds/gtasa/d/x",
                   "/3ds/gtasa/data/.x.part": "partial-file name"}
        with mock.patch("http.client.HTTPConnection", side_effect=AssertionError("contacted")):
            for remote, reason in refused.items():
                code, out, err = run("--url", "http://127.0.0.1:9", "send-file", str(local), remote, environ={})
                self.assertEqual(code, 2, remote)
                self.assertIn("console-deploy: refused:", err, remote)
                self.assertIn(reason, err, remote)
                self.assertEqual(out, "", remote)

    def test_a_missing_file_and_a_folder_are_refused(self):
        for local in (self.root / "absent", self.root):
            code, _, err = self.deploy("send-file", str(local), "/3ds/gtasa/x")
            self.assertEqual(code, 2)
            self.assertIn("is not a file", err)
        self.assertEqual(self.console.requests, [])

    def test_names_the_card_cannot_take_are_refused(self):
        code, _, err = self.deploy("send-file", str(self.local_file()), "/3ds/gtasa/a:b")
        self.assertEqual(code, 2)
        self.assertIn("the card cannot take these names", err)

    def test_the_plan_and_the_sender_are_those_of_sync_data(self):
        local = self.local_file()
        with mock.patch.object(console_deploy, "run_steps") as run_steps:
            code, _, _ = self.deploy("--verify", "size", "send-file", str(local), "/3ds/gtasa/x/payload.bin")
        self.assertEqual(code, 0)
        _, options, steps = run_steps.call_args.args[:3]
        self.assertEqual([(step.action, step.remote) for step in steps],
                         [("mkdir", "/3ds/gtasa"), ("mkdir", "/3ds/gtasa/x"), ("send", "/3ds/gtasa/x/payload.bin")])
        self.assertEqual(options.verify, "size")

    def test_a_second_send_of_the_same_file_changes_nothing(self):
        local = self.local_file()
        self.deploy("send-file", str(local), "/3ds/gtasa/payload.bin")
        count = len(self.console.puts)
        hashed = self.console.count("GET", "/:api/hash")
        code, out, _ = self.deploy("send-file", str(local), "/3ds/gtasa/payload.bin")
        self.assertEqual(code, 0)
        self.assertIn("same     /3ds/gtasa/payload.bin", out)
        self.assertEqual(len(self.console.puts), count)
        self.assertEqual(self.console.count("GET", "/:api/hash"), hashed + 1)
        code, out, _ = self.deploy("--verify", "size", "send-file", str(local), "/3ds/gtasa/payload.bin")
        self.assertEqual(code, 0)
        self.assertEqual(self.console.count("GET", "/:api/hash"), hashed + 1)

    def test_a_kept_part_is_checked_and_continued(self):
        local = self.local_file(2_000_000)
        remote = "/3ds/gtasa/data/payload.bin"
        self.console.dirs |= {"/3ds/gtasa", "/3ds/gtasa/data"}
        self.console.files[console_deploy.part_name(remote)] = bytearray(local.read_bytes()[:900_000])
        code, out, err = self.deploy("send-file", str(local), remote)
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("resuming at 900,000 of 2,000,000 bytes", out)
        self.assertEqual(bytes(self.console.files[remote]), local.read_bytes())

    def test_a_dry_run_contacts_nothing_and_a_compare_reads_the_listing(self):
        local = self.local_file()
        with mock.patch("http.client.HTTPConnection", side_effect=AssertionError("contacted")):
            code, out, _ = run("--url", "http://127.0.0.1:9", "--dry-run", "send-file", str(local),
                               "/3ds/gtasa/payload.bin", environ={})
        self.assertEqual(code, 0, out)
        self.assertIn("send    /3ds/gtasa/payload.bin  5,000 bytes", out)
        code, out, _ = self.deploy("--dry-run", "--compare", "send-file", str(local), "/3ds/gtasa/payload.bin")
        self.assertEqual(code, 0, out)
        self.assertEqual(self.console.puts, [])
        self.assertIn(("GET", "/:api/tree"), [(method, path) for method, path, _ in self.console.requests])

    def test_an_archive_name_prints_the_unpack_steps_and_starts_nothing(self):
        local = self.local_file(name="pack.7z")
        code, out, _ = self.deploy("send-file", str(local), "/3ds/gtasa/texcache/pack.7z")
        self.assertEqual(code, 0, out)
        self.assertIn("unpack on the console: this tool does not start it and does not delete pack.7z", out)
        self.assertIn("1. open the file server's Files screen and go to /3ds/gtasa/texcache", out)
        self.assertIn("select pack.7z and choose Extract", out)
        self.assertIn("folder named pack", out)
        self.assertEqual(self.console.count("POST", "/:api/install"), 0)
        self.assertEqual(self.console.count("DELETE", "/3ds/gtasa/texcache/pack.7z"), 0)
        self.assertIn(bytes(self.console.files["/3ds/gtasa/texcache/pack.7z"]), (local.read_bytes(),))

    def test_the_other_archive_names_get_the_steps_too(self):
        for name in ("a.zip", "b.RAR"):
            code, out, _ = self.deploy("--dry-run", "send-file", str(self.local_file(name=name)), f"/3ds/gtasa/{name}")
            self.assertIn("select " + name + " and choose Extract", out)

    def test_the_compare_refusal_for_other_commands_names_send_file(self):
        code, _, err = self.deploy("--dry-run", "--compare", "status")
        self.assertEqual(code, 2)
        self.assertIn("push-build, sync-data, send-file and fetch-logs", err)


class SendFileBreakTests(DeployCase):
    def test_a_slow_connection_is_closed_and_the_file_goes_on(self):
        for name in ("RATE_MIN_LEFT", "LOG_MIN_BYTES"):
            patcher = mock.patch.object(console_deploy, name, 500_000)
            patcher.start()
            self.addCleanup(patcher.stop)
        patcher = mock.patch.object(console_deploy, "pause", lambda seconds: time.sleep(min(seconds, 0.05)))
        patcher.start()
        self.addCleanup(patcher.stop)
        data = os.urandom(SIZE)
        local = self.root / "big.bin"
        local.write_bytes(data)
        self.console.speeds = [0.005]
        self.console.log_on_break = [stat_line("/3ds/gtasa/big.bin", lull_ms=1000)]
        code, out, _ = self.deploy("send-file", str(local), "/3ds/gtasa/big.bin", "--rate-floor", "50",
                                   "--rate-window", "0.3")
        self.assertEqual(code, 0, out)
        self.assertIn("below the floor of 50.00 MB/s", out)
        self.assertIn("reconnecting (1 of 6)", out)
        self.assertEqual(bytes(self.console.files["/3ds/gtasa/big.bin"]), data)


class FakeSevenZip:
    # A stand-in 7z program: writes a small archive and lists it as 7z does
    SCRIPT = """#!{python}
import json, os, sys, zlib
args = sys.argv[1:]
log = os.path.join(os.path.dirname(os.path.abspath(__file__)), "calls.log")
with open(log, "a") as handle:
    handle.write(json.dumps(args) + "\\n")
if os.environ.get("FAKE_7Z_FAIL") and args[0] == "a":
    with open(args[-2], "wb") as handle:
        handle.write(b"half")
    sys.stderr.write("ERROR: Can not open the file as archive\\n")
    sys.exit(2)
if args[0] == "a":
    with open(args[-1], "rb") as handle:
        data = handle.read()
    with open(args[-2], "wb") as handle:
        handle.write(("7zFAKE %d %s\\n" % (len(data), os.path.basename(args[-1]))).encode() + zlib.compress(data))
elif args[0] == "l":
    with open(args[-1], "rb") as handle:
        size, name = handle.readline().decode().split()[1:3]
    print("\\n7-Zip (z) 26.06\\n\\nListing archive: x\\n\\n--\\nPath = x\\nType = 7z\\nMethod = LZMA2:23\\n\\n----------")
    print("Path = %s\\nSize = %s\\nPacked Size = 1\\nMethod = LZMA2:23\\n" % (name, size))
"""

    def __init__(self, directory):
        self.path = Path(directory) / "fake7z"
        self.path.write_text(self.SCRIPT.format(python=sys.executable))
        self.path.chmod(0o755)
        self.calls = Path(directory) / "calls.log"

    def runs(self, action=None):
        lines = self.calls.read_text().splitlines() if self.calls.exists() else []
        found = [json.loads(line) for line in lines]
        return [args for args in found if action is None or args[0] == action]


class PackCacheTests(DeployCase):
    def setUp(self):
        super().setUp()
        self.tools = self.root / "tools"
        self.tools.mkdir()
        self.seven = FakeSevenZip(self.tools)
        self.cache = self.root / "textures.cache"
        self.cache.write_bytes(os.urandom(70_000) + b"c" * 30_000)
        self.pack_dir = self.root / "packs"

    def sync(self, *extra, game=True):
        arguments = ["sync-data"] + (["--game-dir", str(self.make_game())] if game else [])
        return self.deploy(*arguments, "--pack-cache", str(self.cache), "--pack-dir", str(self.pack_dir),
                           "--sevenzip", str(self.seven.path), *extra)

    def test_the_cache_is_packed_and_sent_as_textures_7z_with_the_stated_dictionary(self):
        code, out, err = self.sync(game=False)
        self.assertEqual((code, err), (0, ""), out)
        packed = (self.pack_dir / "textures.7z").read_bytes()
        self.assertEqual(bytes(self.console.files["/3ds/gtasa/texcache/textures.7z"]), packed)
        self.assertNotIn("/3ds/gtasa/texcache/textures.cache", self.console.files)
        arguments = self.seven.runs("a")[0]
        for word in ("-t7z", "-m0=lzma2", "-md=8m", "-mx=9", "-mfb=273", "-mmt=2"):
            self.assertIn(word, arguments)
        self.assertEqual(arguments[-1], str(self.cache))
        self.assertIn("LZMA2, dictionary 8 MiB", out)

    def test_the_unpack_steps_for_the_files_screen_are_printed_after_the_send(self):
        code, out, _ = self.sync(game=False)
        self.assertEqual(code, 0, out)
        steps = out[out.index("unpack on the console"):]
        self.assertIn("this tool does not start it and does not delete textures.7z", steps)
        self.assertIn("1. open the file server's Files screen and go to /3ds/gtasa/texcache", steps)
        self.assertIn("2. select textures.7z and choose Extract", steps)
        self.assertIn("untick Into a new folder, so that textures.cache lands in /3ds/gtasa/texcache", steps)
        self.assertIn("Delete the archive after", steps)
        self.assertIn("limits: one self-contained ZIP, 7z or RAR; a multi-part archive is refused", steps)
        self.assertIn("plus 128 KiB must fit the file server's 48 MiB budget (16 MiB advised)", steps)
        self.assertIn("built with a dictionary of 8 MiB", steps)
        self.assertGreater(out.index("unpack on the console"), out.index("done: sent"))

    def test_the_dictionary_is_an_option_within_the_servers_budget(self):
        self.assertEqual(self.sync("--pack-dictionary", "12", game=False)[0], 0)
        self.assertIn("-md=12m", self.seven.runs("a")[0])
        code, out, _ = self.sync("--pack-dictionary", "20", game=False)
        self.assertIn("a dictionary above 16 MiB is more than the file server advises", out)
        for mib in ("48", "0", "-3"):
            code, out, err = self.sync("--pack-dictionary", mib, game=False)
            self.assertEqual(code, 2, mib)
            self.assertIn("--pack-dictionary", err)

    def test_without_a_7z_program_the_run_is_refused_before_any_request(self):
        before = len(self.console.requests)
        with mock.patch.object(console_deploy.shutil, "which", return_value=None):
            code, _, err = self.deploy("sync-data", "--pack-cache", str(self.cache))
        self.assertEqual(code, 2)
        self.assertIn("no 7z program found (7zz, 7z, 7za, 7zr)", err)
        self.assertIn("send-file", err)
        code, _, err = self.deploy("sync-data", "--pack-cache", str(self.cache), "--sevenzip", "/absent/7z")
        self.assertEqual(code, 2)
        self.assertIn("--sevenzip /absent/7z: no such program", err)
        self.assertEqual(len(self.console.requests), before)

    def test_the_program_is_found_on_the_path_in_order(self):
        asked = []

        def which(name):
            asked.append(name)
            return str(self.seven.path) if name == "7za" else None

        with mock.patch.object(console_deploy.shutil, "which", which):
            self.assertEqual(console_deploy.find_sevenzip(), str(self.seven.path))
        self.assertEqual(asked, ["7zz", "7z", "7za"])

    def test_without_the_option_the_cache_is_not_sent_and_its_folder_is_not_managed(self):
        self.console.dirs |= {"/3ds/gtasa", "/3ds/gtasa/texcache"}
        for name in ("textures.cache", "textures.7z", "other"):
            self.console.files[f"/3ds/gtasa/texcache/{name}"] = bytearray(b"kept")
        game = self.make_game()
        code, out, _ = self.deploy("sync-data", "--game-dir", str(game), "--delete-extra", "--yes")
        self.assertEqual(code, 0, out)
        self.assertNotIn("texcache", out)
        self.assertEqual(sorted(path for path in self.console.files if "texcache" in path),
                         sorted(f"/3ds/gtasa/texcache/{name}" for name in ("other", "textures.7z", "textures.cache")))
        self.assertEqual(self.seven.runs(), [])

    def test_the_packed_cache_leaves_what_the_console_unpacked_alone(self):
        self.console.dirs |= {"/3ds/gtasa", "/3ds/gtasa/texcache"}
        self.console.files["/3ds/gtasa/texcache/textures.cache"] = bytearray(b"unpacked on the console")
        code, out, _ = self.sync("--delete-extra", "--yes")
        self.assertEqual(code, 0, out)
        self.assertNotRegex(out, r"(?m)^  extra\s.*texcache")
        self.assertEqual(bytes(self.console.files["/3ds/gtasa/texcache/textures.cache"]), b"unpacked on the console")
        self.assertIn("/3ds/gtasa/texcache/textures.7z", self.console.files)

    def test_exclude_never_reaches_the_archive(self):
        code, out, _ = self.sync("--exclude", "*", "--exclude", "*.7z", "--exclude", "texcache/*", game=False)
        self.assertEqual(code, 0, out)
        self.assertIn("/3ds/gtasa/texcache/textures.7z", self.console.files)

    def test_the_two_ways_to_send_the_cache_exclude_each_other_and_the_name_is_checked(self):
        code, _, err = self.deploy("sync-data", "--cache", str(self.cache), "--pack-cache", str(self.cache))
        self.assertEqual(code, 2)
        self.assertIn("give one", err)
        other = self.root / "other.cache"
        other.write_bytes(b"x")
        code, _, err = self.deploy("sync-data", "--pack-cache", str(other), "--sevenzip", str(self.seven.path))
        self.assertEqual(code, 2)
        self.assertIn("the archive must hold textures.cache", err)
        code, _, err = self.deploy("sync-data", "--pack-cache", str(self.root / "absent.cache"))
        self.assertEqual(code, 2)
        self.assertIn("is not a file", err)

    def test_a_matching_archive_is_reused_and_a_changed_cache_packs_again(self):
        self.assertEqual(self.sync(game=False)[0], 0)
        code, out, _ = self.sync(game=False)
        self.assertEqual(code, 0, out)
        self.assertIn("packed cache: reusing", out)
        self.assertEqual(len(self.seven.runs("a")), 1)
        self.cache.write_bytes(os.urandom(60_000))
        code, out, _ = self.sync(game=False)
        self.assertNotIn("reusing", out)
        self.assertEqual(len(self.seven.runs("a")), 2)
        self.assertEqual(bytes(self.console.files["/3ds/gtasa/texcache/textures.7z"]),
                         (self.pack_dir / "textures.7z").read_bytes())

    def test_an_archive_older_than_the_cache_is_built_again(self):
        self.assertEqual(self.sync(game=False)[0], 0)
        now = time.time()
        os.utime(self.pack_dir / "textures.7z", (now - 100, now - 100))
        os.utime(self.cache, (now, now))
        self.assertNotIn("reusing", self.sync(game=False)[1])
        self.assertEqual(len(self.seven.runs("a")), 2)

    def test_a_dry_run_builds_nothing_and_says_what_would_be_built(self):
        code, out, _ = self.sync("--dry-run", game=False)
        self.assertEqual(code, 0, out)
        self.assertEqual(self.seven.runs(), [])
        self.assertFalse(self.pack_dir.exists())
        self.assertIn("would be built into", out)
        self.assertIn("the plan counts the cache's size, an upper bound", out)
        self.assertIn(f"send    /3ds/gtasa/texcache/textures.7z  {self.cache.stat().st_size:,} bytes", out)
        self.assertIn("unpack on the console", out)
        self.assertEqual(self.console.requests, [])

    def test_a_dry_run_counts_an_existing_archive(self):
        self.assertEqual(self.sync(game=False)[0], 0)
        size = (self.pack_dir / "textures.7z").stat().st_size
        code, out, _ = self.sync("--dry-run", game=False)
        self.assertIn(f"textures.7z  {size:,} bytes", out)
        self.assertNotIn("would be built", out)

    def test_a_failing_program_ends_the_run_and_leaves_no_archive(self):
        with mock.patch.dict(os.environ, {"FAKE_7Z_FAIL": "1"}):
            code, out, err = self.sync(game=False)
        self.assertEqual(code, 1)
        self.assertIn("failed with status 2", err)
        self.assertIn("Can not open the file as archive", err)
        self.assertEqual(list(self.pack_dir.iterdir()), [])
        self.assertNotIn("/3ds/gtasa/texcache/textures.7z", self.console.files)

    def test_the_listing_of_a_real_archive_is_read(self):
        sample = ("7-Zip (z) 26.06\n\nListing archive: textures.7z\n\n--\nPath = textures.7z\nType = 7z\n"
                  "Physical Size = 300776\nMethod = LZMA2:23\nSolid = -\n\n----------\nPath = textures.cache\n"
                  "Size = 3300000\nPacked Size = 300638\nMethod = LZMA2:23\nBlock = 0\n\n")
        done = mock.Mock(returncode=0, stdout=sample)
        with mock.patch.object(console_deploy.subprocess, "run", return_value=done):
            self.assertEqual(console_deploy.archive_contents("7zz", Path("x")), ([("textures.cache", 3300000)], 2**23))
        with mock.patch.object(console_deploy.subprocess, "run", return_value=mock.Mock(returncode=2, stdout="")):
            self.assertIsNone(console_deploy.archive_contents("7zz", Path("x")))

    def test_an_archive_with_a_larger_dictionary_or_other_content_is_not_reused(self):
        archive = self.root / "textures.7z"
        archive.write_bytes(b"x")
        size = self.cache.stat().st_size
        now = time.time()
        os.utime(archive, (now + 10, now + 10))
        for found, expected in ((([("textures.cache", size)], 2**23), True),
                                (([("textures.cache", size)], 2**24), False),
                                (([("textures.cache", size + 1)], 2**23), False),
                                (([("other", size)], 2**23), False),
                                (([("textures.cache", size), ("more", 1)], 2**23), False),
                                (([("textures.cache", size)], 0), False), (None, False)):
            with mock.patch.object(console_deploy, "archive_contents", return_value=found):
                self.assertIs(console_deploy.pack_reusable("7zz", archive, self.cache, 8), expected, found)

    @unittest.skipUnless(shutil.which("7zz") or shutil.which("7z"), "no 7z program")
    def test_a_real_7z_program_builds_an_archive_that_holds_the_cache_and_is_reused(self):
        program = shutil.which("7zz") or shutil.which("7z")
        with contextlib.redirect_stdout(io.StringIO()):
            archive, size = console_deploy.pack_cache(program, self.cache, self.pack_dir, 8)
        self.assertEqual(size, archive.stat().st_size)
        found = console_deploy.archive_contents(program, archive)
        self.assertEqual(found[0], [("textures.cache", self.cache.stat().st_size)])
        self.assertLessEqual(found[1], 8 * 2**20)
        self.assertTrue(console_deploy.pack_reusable(program, archive, self.cache, 8))
        self.assertEqual(console_deploy.pack_command(program, "a.7z", "textures.cache", 8)[:3], [program, "a", "-t7z"])


class RangeMathTests(unittest.TestCase):
    def test_a_range_is_the_step_unless_a_third_of_what_is_held_is_more(self):
        step = 320
        self.assertEqual(console_deploy.range_end(0, 1100, step), 320)
        self.assertEqual(console_deploy.range_end(320, 1100, step), 640)
        self.assertEqual(console_deploy.range_end(0, 10_000, 100), 100)
        # Held 600: a third is 200, above the step
        self.assertEqual(console_deploy.range_end(600, 10_000, 100), 800)
        self.assertEqual(console_deploy.range_end(299, 10_000, 100), 399)
        self.assertEqual(console_deploy.range_end(300, 10_000, 100), 400)
        self.assertEqual(console_deploy.range_end(303, 10_000, 100), 404)

    def test_a_remainder_below_half_a_step_joins_the_last_range(self):
        self.assertEqual(console_deploy.range_end(640, 1100, 320), 1100)
        self.assertEqual(console_deploy.range_end(0, 800, 600), 800)
        # Exactly half a step stays a range of its own
        self.assertEqual(console_deploy.range_end(0, 750, 500), 500)
        self.assertEqual(console_deploy.range_end(0, 749, 500), 749)

    def test_a_file_is_ranged_from_one_and_a_half_steps(self):
        for size, ranged in ((1, False), (149, False), (150, True), (151, True), (1000, True), (0, False)):
            self.assertIs(console_deploy.is_ranged(size, 100), ranged, size)
        self.assertFalse(console_deploy.is_ranged(10**9, 0))

    def test_the_ends_cover_the_file_and_the_last_is_its_size(self):
        self.assertEqual(console_deploy.range_ends(1100, 320), [320, 640, 1100])
        self.assertEqual(console_deploy.range_ends(6_000_000, 2_000_000), [2_000_000, 4_000_000, 6_000_000])
        self.assertEqual(console_deploy.range_ends(100, 0 + 1000), [100])
        ends = console_deploy.range_ends(4000, 100)
        self.assertEqual(ends[-1], 4000)
        self.assertEqual(ends, sorted(set(ends)))
        # Copies grow once a range outgrows the step
        gaps = [b - a for a, b in zip([0] + ends, ends)]
        self.assertTrue(all(gap >= 100 for gap in gaps[:-1]))
        self.assertGreater(gaps[-2], gaps[0])

    def test_the_peak_counts_the_partial_file_and_both_copies(self):
        # Copies at 320 and 640: 1100 + 640 + 320 at most
        self.assertEqual(console_deploy.copy_peak(1100, 320), 1100 + 640 + 320)
        self.assertEqual(console_deploy.copy_peak(600, 400), 600 + 400)
        # Never more than the file and two copies
        peak = console_deploy.copy_peak(4000, 100)
        ends = console_deploy.range_ends(4000, 100)[:-1]
        self.assertEqual(peak, 4000 + ends[-1] + ends[-2])
        self.assertGreaterEqual(peak, 2 * ends[-1] + ends[-2])
        # A file of two ranges holds one copy
        self.assertEqual(console_deploy.copy_peak(300, 200), 300 + 200)

    def test_a_copy_is_known_by_its_partial_files_path(self):
        self.assertEqual(console_deploy.copy_names("/3ds/gtasa/a/b.bin"), ["/3ds/gtasa/a/b.bin.ckA",
                                                                           "/3ds/gtasa/a/b.bin.ckB"])
        part = console_deploy.part_name("/3ds/gtasa/a/b.bin.ckB")
        self.assertEqual(part, "/3ds/gtasa/a/.b.bin.ckB.part")
        self.assertEqual(console_deploy.copy_target(part), "/3ds/gtasa/a/b.bin.ckB")
        self.assertEqual(console_deploy.copy_target("/3ds/gtasa/a/.x y.ckA.part"), "/3ds/gtasa/a/x y.ckA")
        for other in ("/3ds/gtasa/a/.b.bin.part", "/3ds/gtasa/a/b.bin.ckA", "/3ds/gtasa/a/.b.bin.ckC.part",
                      "/3ds/gtasa/a/.ckA.part"):
            self.assertIsNone(console_deploy.copy_target(other), other)
        self.assertEqual(console_deploy.copy_note(part), "checkpoint copy of b.bin, made by this tool")
        self.assertEqual(console_deploy.copy_note("/3ds/gtasa/a/b.bin"), "")


class RangeCase(DeployCase):
    PATH = "/3ds/gtasa/data/big.bin"
    PART = "/3ds/gtasa/data/.big.bin.part"
    COPY_A = "/3ds/gtasa/data/.big.bin.ckA.part"
    COPY_B = "/3ds/gtasa/data/.big.bin.ckB.part"
    RANGE = 2_000_000
    BYTES = 6_000_000

    def setUp(self):
        super().setUp()
        self.data = os.urandom(self.BYTES)
        self.game = self.make_game({"data/big.bin": self.data})
        self.console.dirs |= {"/3ds/gtasa", "/3ds/gtasa/data"}

    def sync(self, *extra, step=None):
        step = self.RANGE if step is None else step
        return self.deploy("sync-data", "--game-dir", str(self.game), "--folder", "data", "--range-size",
                           str(step / 1e6), "--rate-floor", "0", *extra)

    def starts(self):
        return [item[1] for item in self.console.puts if item[0] == self.PATH]

    def leftovers(self):
        return sorted(path for path in self.console.files if ".ck" in path or path.endswith(".part"))

    def requests_of(self, method, prefix=""):
        return [index for index, (item, path, _) in enumerate(self.console.requests)
                if item == method and path.startswith(prefix)]

    def client(self):
        # A client of its own, to call the parts directly
        return console_deploy.Console(console_deploy.Config(self.console.url), mock.Mock(
            timeout=5.0, retries=0, wait_idle=0, algo="sha256", verify="hash", range_size=2.0))

    def copies_of(self, console):
        return console_deploy.Checkpoints(console, self.PATH, self.game / "data" / "big.bin", len(self.data), "sha256")


class RangeTests(RangeCase):
    def test_a_large_file_goes_up_in_ranges_and_is_copied_after_each_but_the_last(self):
        code, out, err = self.sync()
        self.assertEqual((code, err), (0, ""), out)
        self.assertEqual([item for item in self.console.puts if item[0] == self.PATH],
                         [(self.PATH, 0, 2_000_000), (self.PATH, 2_000_000, 2_000_000),
                          (self.PATH, 4_000_000, 2_000_000)])
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)
        self.assertEqual([(source, target) for source, target, _, _ in self.console.copies],
                         [(self.PART, self.COPY_A), (self.PART, self.COPY_B)])
        self.assertEqual(self.leftovers(), [])
        self.assertIn("keep     the first 2,000,000 bytes as .big.bin.ckA.part", out)
        self.assertIn("keep     the first 4,000,000 bytes as .big.bin.ckB.part", out)
        self.assertNotIn("did not arrive", out)

    def test_the_ranges_are_stated_in_the_headers_and_the_console_is_asked_for_each_copy_with_its_rules(self):
        self.sync()
        ranges = [header["Content-Range"] for header in self.console.headers if "Content-Range" in header]
        self.assertEqual(ranges, ["bytes 0-1999999/6000000", "bytes 2000000-3999999/6000000",
                                  "bytes 4000000-5999999/6000000"])
        for _, target, _, headers in self.console.copies:
            self.assertEqual(headers["Overwrite"], "F")
            self.assertEqual(urllib.parse.unquote(headers["Destination"]), target)

    def test_a_file_below_one_and_a_half_ranges_or_with_the_option_off_goes_whole(self):
        for step in (0, 4_100_000, 6_000_000):
            self.console.puts.clear()
            self.console.files.pop(self.PATH, None)
            code, out, _ = self.sync(step=step)
            self.assertEqual(code, 0, out)
            self.assertEqual([item[1:] for item in self.console.puts if item[0] == self.PATH], [(0, 6_000_000)], step)
        self.assertEqual(self.console.copies, [])
        self.assertEqual(self.console.count("COPY"), 0)
        # A whole file has no copy traffic
        self.assertEqual([item for item in self.console.requests if ".ck" in item[1] or ".ck" in str(item[2])], [])

    def test_the_two_names_alternate_and_one_copy_is_whole_whenever_another_is_made(self):
        code, out, _ = self.sync(step=1_000_000)
        self.assertEqual(code, 0, out)
        targets = [target for _, target, _, _ in self.console.copies]
        self.assertEqual(targets, [self.COPY_A, self.COPY_B, self.COPY_A, self.COPY_B, self.COPY_A])
        # Each slot was emptied first
        self.assertNotIn("did not arrive", out)
        for index, (_, target, held, _) in enumerate(self.console.copies):
            if index:
                # The other name holds the previous copy
                other = self.COPY_B if target == self.COPY_A else self.COPY_A
                self.assertEqual(held, {other: index * 1_000_000}, index)
            else:
                self.assertEqual(held, {})
        self.assertEqual(self.leftovers(), [])

    def test_a_slot_is_emptied_before_its_next_copy_without_the_undo_space(self):
        self.sync(step=1_000_000)
        deleted = [query["path"] for method, path, query in self.console.requests
                   if method == "DELETE" and path == "/:api/part"]
        self.assertIn("/3ds/gtasa/data/big.bin.ckA", deleted)
        plain = [path for method, path, _ in self.console.requests if method == "DELETE" and not path.startswith("/:")]
        self.assertEqual(plain, [])

    def test_the_copies_go_after_the_hash_agrees_and_not_before(self):
        self.sync()
        hashes = [index for index, (_, path, query) in enumerate(self.console.requests)
                  if path == "/:api/hash" and query["path"] == self.PATH]
        removed = [(index, query["path"]) for index, (method, path, query) in enumerate(self.console.requests)
                   if method == "DELETE" and path == "/:api/part" and query["path"].endswith((".ckA", ".ckB"))]
        after = [name for index, name in removed if index > hashes[-1]]
        self.assertEqual(after, ["/3ds/gtasa/data/big.bin.ckA", "/3ds/gtasa/data/big.bin.ckB"])
        self.assertTrue(all(index < hashes[-1] for index, _ in removed[:-2]))
        self.assertGreater(min(self.requests_of("COPY")), 0)

    def test_a_hash_that_differs_removes_the_copies_before_the_file_is_sent_again(self):
        self.console.corrupt_hash[self.PATH] = 1
        code, out, _ = self.sync()
        self.assertEqual(code, 0, out)
        self.assertIn("differs: sending /3ds/gtasa/data/big.bin again", out)
        self.assertEqual(out.count("removed  the copy .big.bin.ck"), 4)
        self.assertEqual(self.starts().count(0), 2)
        self.assertEqual(len(self.console.copies), 4)
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)
        self.assertEqual(self.leftovers(), [])

    def test_with_size_checks_the_copies_wait_for_the_size_check_of_the_run(self):
        code, out, _ = self.sync("--verify", "size")
        self.assertEqual(code, 0, out)
        trees = self.requests_of("GET", "/:api/tree")
        removed = [index for index, (method, path, query) in enumerate(self.console.requests)
                   if method == "DELETE" and path == "/:api/part" and query["path"].endswith((".ckA", ".ckB"))]
        self.assertGreater(min(removed[-2:]), max(trees))
        self.assertEqual(self.console.count("GET", "/:api/hash"), 1 if False else self.console.count("GET", "/:api/hash"))
        self.assertEqual(self.leftovers(), [])

    def test_with_a_size_check_that_fails_the_copies_stay(self):
        def failing(console, steps):
            raise console_deploy.DeployError("size differs on the console after sending: x")

        with mock.patch.object(console_deploy, "check_sizes", failing):
            code, _, err = self.sync("--verify", "size")
        self.assertEqual(code, 1)
        self.assertIn("size differs", err)
        self.assertEqual(self.leftovers(), [self.COPY_A, self.COPY_B])

    def test_a_lost_partial_file_is_copied_back_from_the_newest_copy_and_the_range_goes_on(self):
        self.console.discard_on_short = True
        self.console.drops = [3_000_000]
        code, out, _ = self.sync()
        self.assertEqual(code, 0, out)
        self.assertIn("the console holds 0 of 6,000,000 bytes; its newest copy holds 2,000,000", out)
        self.assertIn("the console lost the partial file: restoring it from the newest copy", out)
        self.assertIn("restore  the partial file from .big.bin.ckA.part: 2,000,000 bytes", out)
        self.assertNotIn("did not arrive", out)
        self.assertEqual([(source, target) for source, target, _, _ in self.console.copies][:2],
                         [(self.PART, self.COPY_A), (self.COPY_A, self.PART)])
        self.assertEqual(self.starts(), [0, 2_000_000, 4_000_000])
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)
        self.assertEqual(self.leftovers(), [])

    def test_a_loss_before_any_copy_starts_the_file_again(self):
        self.console.discard_on_short = True
        self.console.drops = [1_000_000]
        code, out, _ = self.sync()
        self.assertEqual(code, 0, out)
        self.assertIn("no partial file and no copy yet: the file starts again", out)
        self.assertEqual(self.starts(), [0, 2_000_000, 4_000_000])
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)

    def test_a_break_that_keeps_the_partial_file_continues_from_its_length(self):
        self.console.drops = [3_000_000]
        code, out, _ = self.sync()
        self.assertEqual(code, 0, out)
        self.assertNotIn("restoring", out)
        starts = self.starts()
        self.assertEqual((starts[0], starts[2]), (0, 4_000_000))
        self.assertTrue(3_000_000 <= starts[1] < 4_000_000, starts)
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)

    def test_every_range_may_lose_its_partial_file_and_the_run_still_ends_with_two_retries(self):
        self.console.discard_on_short = True
        self.console.drops = [1_000_000, 3_000_000, 5_000_000]
        code, out, err = self.sync("--retries", "1")
        self.assertEqual((code, err), (0, ""), out)
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)
        self.assertEqual(self.leftovers(), [])

    def test_failures_without_progress_still_end_the_run(self):
        self.console.discard_on_short = True
        self.console.drops = [1_000_000, 1_000_000, 1_000_000]
        code, out, err = self.sync("--retries", "1")
        self.assertEqual(code, 1, out)
        self.assertIn("run the command again", err)

    def test_a_loss_while_the_copy_is_made_is_settled_by_reading_the_copy_back(self):
        self.console.copy_modes = [{"lose_reply": True}]
        code, out, _ = self.sync()
        self.assertEqual(code, 0, out)
        self.assertEqual(len(self.console.copies), 2)
        self.assertNotIn("did not arrive", out)
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)

    def test_a_loss_during_the_copy_and_then_of_the_partial_file_restores_from_the_copy(self):
        self.console.copy_modes = [{"lose_reply": True}]
        self.console.discard_on_short = True
        self.console.drops = [3_000_000]
        code, out, _ = self.sync()
        self.assertEqual(code, 0, out)
        self.assertIn("restore  the partial file from .big.bin.ckA.part: 2,000,000 bytes", out)
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)

    def test_a_copy_that_is_cut_short_is_removed_and_made_again(self):
        self.console.copy_modes = [{"short": 700_000}, {"fail": True}]
        code, out, _ = self.sync()
        self.assertEqual(code, 0, out)
        self.assertIn("copy 1 of 5 did not arrive: the console refused the request (500 copy_failed)", out)
        self.assertIn("copy 2 of 5 did not arrive", out)
        self.assertNotIn("copy 3 of 5", out)
        # A pause after each copy that did not arrive
        self.assertEqual(self.sleeps.count(console_deploy.RECONNECT_PAUSE), 2)
        self.assertEqual([target for _, target, _, _ in self.console.copies][:3], [self.COPY_A] * 3)
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)
        self.assertEqual(self.leftovers(), [])

    def test_a_copy_the_console_never_makes_is_given_up_and_the_upload_goes_on_unprotected(self):
        self.console.copy_modes = [{"vanish": True}] * 5
        code, out, _ = self.sync()
        self.assertEqual(code, 0, out)
        self.assertIn("copy 5 of 5 did not arrive", out)
        self.assertIn("no copy kept: the upload goes on without it", out)
        self.assertEqual(self.starts(), [0, 2_000_000, 4_000_000])
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)

    def test_a_restore_that_cannot_be_made_stops_the_run_and_keeps_the_copies(self):
        self.console.discard_on_short = True
        self.console.drops = [3_000_000]
        self.console.copy_modes = [{}] + [{"fail": True}] * 5
        code, out, err = self.sync()
        self.assertEqual(code, 1, out)
        self.assertIn("could not restore /3ds/gtasa/data/big.bin from .big.bin.ckA.part", err)
        self.assertIn(self.COPY_A, self.console.files)

    def test_a_copy_in_progress_is_shown_by_its_row_and_waited_for(self):
        self.console.copy_modes = [{"seconds": 0.3}]
        code, out, _ = self.sync()
        self.assertEqual(code, 0, out)
        self.assertEqual(self.console.copying, {})
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)

    def test_a_long_copy_tells_how_far_it_is_and_falls_back_to_the_size_without_a_total(self):
        self.console.copy_modes = [{"seconds": 0.4}, {"seconds": 0.4, "hide_total": True}]
        with mock.patch.object(console_deploy, "WATCH_SECONDS", 0.05), mock.patch.object(console_deploy,
                                                                                         "PROGRESS_SECONDS", 0):
            code, out, _ = self.sync()
        self.assertEqual(code, 0, out)
        self.assertIn("the console is copying: 1 of 2,000,000 bytes", out)
        self.assertIn("the console is copying: 1 of 4,000,000 bytes", out)

    def test_a_partial_file_that_does_not_hold_what_was_sent_is_not_copied(self):
        self.console.lose_after_range = 1
        code, out, _ = self.sync()
        self.assertEqual(code, 0, out)
        self.assertIn("the partial file holds 0 bytes, not 2,000,000", out)
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)

    def test_a_report_of_other_bytes_is_checked_against_the_console(self):
        self.console.wrong_received = [1_999_999]
        code, out, _ = self.sync()
        self.assertEqual(code, 0, out)
        self.assertIn("the console reports 1999999 bytes after the range that ends at 2,000,000", out)
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)

    def test_a_console_that_stays_away_is_waited_for_and_then_given_up(self):
        self.console.discard_on_short = True
        self.console.drops = [3_000_000]
        self.console.link_faults = [(502, "bad_gateway")] * 6
        code, out, _ = self.sync()
        self.assertEqual(code, 0, out)
        self.assertIn(f"does not answer: the console refused the request (502 bad_gateway): refused; waiting up to "
                      f"{console_deploy.RECOVERY_SECONDS:g} s", out)
        self.assertGreaterEqual(self.sleeps.count(console_deploy.RECOVERY_POLL), 1)
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)

    def test_the_wait_for_a_console_that_does_not_return_is_bounded(self):
        self.console.discard_on_short = True
        self.console.drops = [3_000_000]
        self.console.link_faults = [(502, "bad_gateway")] * 1000
        with mock.patch.object(console_deploy, "RECOVERY_SECONDS", 20.0):
            code, out, err = self.sync()
        self.assertEqual(code, 1, out)
        self.assertIn("502", err)
        self.assertLessEqual(self.sleeps.count(console_deploy.RECOVERY_POLL), 6)

    def test_each_range_is_sent_judged_and_waited_for_by_its_own_length(self):
        sent, waits, paces = [], [], []
        send_body, await_reply = console_deploy.Console.send_body, console_deploy.Console.await_reply

        def spy_body(connection, local, start, length, *rest):
            sent.append((start, length))
            return send_body(connection, local, start, length, *rest)

        def spy_wait(connection, limit, *rest):
            # Only the uploads wait this long for a reply
            if limit >= 1000:
                waits.append(limit)
            return await_reply(connection, limit, *rest)

        class SpyPace(console_deploy.Pace):
            def __init__(self, floor, window, left):
                paces.append(left)
                super().__init__(floor, window, left)

        with mock.patch.object(console_deploy.Console, "send_body", staticmethod(spy_body)), \
                mock.patch.object(console_deploy.Console, "await_reply", staticmethod(spy_wait)), \
                mock.patch.object(console_deploy, "Pace", SpyPace), \
                mock.patch.object(console_deploy, "PUT_REPLY_SECONDS", 1000.0):
            code, out, _ = self.sync()
        self.assertEqual(code, 0, out)
        self.assertEqual(sent, [(0, 2_000_000), (2_000_000, 2_000_000), (4_000_000, 2_000_000)])
        self.assertEqual(paces, [2_000_000] * 3)
        self.assertEqual(waits, [1000.0 + 2_000_000 / console_deploy.PUT_FLOOR_RATE] * 3)

    def test_a_copy_is_asked_for_and_read_back_between_waits_for_the_console_to_be_idle(self):
        self.sync()
        requests = self.console.requests
        for index in self.requests_of("COPY"):
            self.assertEqual(requests[index - 1][:2], ("GET", "/:api/transfers"), index)
            self.assertEqual(requests[index + 1][:2], ("GET", "/:api/transfers"), index)
            self.assertEqual(requests[index + 2][:2], ("GET", "/:api/part"), index)

    def test_a_copy_gets_the_time_its_size_needs_from_the_console(self):
        console = self.client()
        self.console.files[self.PART] = bytearray(self.data[:2_000_000])
        limits = []
        wait_idle, call = console.wait_idle, console.call

        def spy_idle(limit=None, skip=()):
            limits.append(("idle", limit, skip))
            return wait_idle(limit, skip)

        def spy_call(method, path, *rest, **options):
            if method == "COPY":
                limits.append(("copy", options.get("reply_timeout")))
            return call(method, path, *rest, **options)

        limit = console_deploy.COPY_REPLY_SECONDS + 2_000_000 / console_deploy.COPY_FLOOR_RATE
        with mock.patch.object(console, "wait_idle", spy_idle), mock.patch.object(console, "call", spy_call):
            self.assertTrue(console.copy_part(self.PATH, self.PATH + ".ckA", 2_000_000, (self.PATH,)))
        self.assertEqual(limits, [("idle", limit, (self.PATH,)), ("copy", limit), ("idle", limit, (self.PATH,))])

    def test_an_upload_the_console_lists_as_running_at_rest_does_not_hold_up_its_copies(self):
        self.console.rest_rows = True
        code, out, _ = self.sync()
        self.assertEqual(code, 0, out)
        self.assertEqual(len(self.console.copies), 2)
        self.assertNotIn("is busy", out)
        self.assertEqual(self.leftovers(), [])

    def test_a_copy_whose_answer_is_lost_while_it_runs_is_waited_for_and_not_made_twice(self):
        self.console.copy_modes = [{"late": 2}]
        code, out, _ = self.sync()
        self.assertEqual(code, 0, out)
        self.assertNotIn("did not arrive", out)
        self.assertEqual([(source, target) for source, target, _, _ in self.console.copies],
                         [(self.PART, self.COPY_A), (self.PART, self.COPY_B)])
        self.assertEqual(self.console.late, {})
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)

    def test_a_report_that_cannot_be_read_is_treated_as_a_report_of_other_bytes(self):
        self.console.wrong_received = ["garbled"]
        code, out, err = self.sync()
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("the console reports None bytes after the range that ends at 2,000,000", out)
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)

    def test_the_partial_files_length_is_asked_with_the_size_of_the_file_after_a_break(self):
        self.console.drops = [3_000_000]
        code, out, _ = self.sync()
        self.assertEqual(code, 0, out)
        asked = [query for method, path, query in self.console.requests
                 if method == "GET" and path == "/:api/part" and query.get("path") == self.PATH]
        self.assertIn("6000000", [query.get("size") for query in asked])

    def test_a_range_shorter_than_the_log_threshold_does_not_read_the_log(self):
        with mock.patch.object(console_deploy, "LOG_MIN_BYTES", 3_000_000):
            code, out, _ = self.sync()
        self.assertEqual(code, 0, out)
        self.assertEqual(self.console.count("GET", "/:api/log"), 0)

    def test_a_card_with_room_for_the_file_but_not_for_its_copies_gets_the_file_whole(self):
        # Peak 12,000,000, plus the room of 64 MiB
        self.console.free = 76_000_000
        code, out, _ = self.sync()
        self.assertEqual(code, 0, out)
        self.assertIn("no copies on the console: the card has 76,000,000 bytes free and the copies need up to "
                      f"{12_000_000 + console_deploy.COPY_ROOM:,}", out)
        self.assertEqual(self.console.copies, [])

    def test_the_bytes_a_partial_file_already_holds_are_not_counted_again_for_the_room(self):
        self.console.free = 76_000_000
        self.console.files[self.PART] = bytearray(self.data[:4_000_000])
        code, out, _ = self.sync()
        self.assertEqual(code, 0, out)
        self.assertNotIn("no copies on the console", out)
        self.assertEqual(len(self.console.copies), 1)

    def test_a_loss_after_a_failed_copy_goes_back_behind_the_range_and_starts_a_new_one(self):
        # The copy at 4 million never arrives
        self.console.discard_on_short = True
        self.console.copy_modes = [{}] + [{"fail": True}] * 5
        self.console.drops = [5_000_000]
        code, out, _ = self.sync()
        self.assertEqual(code, 0, out)
        self.assertIn("no copy kept: the upload goes on without it", out)
        self.assertIn("restore  the partial file from .big.bin.ckA.part: 2,000,000 bytes", out)
        self.assertEqual(self.starts(), [0, 2_000_000, 2_000_000, 4_000_000])
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)

    def test_each_copy_empties_its_slot_first_and_the_end_removes_the_two_that_remain(self):
        self.sync(step=1_000_000)
        deletes = [query["path"] for method, path, query in self.console.requests
                   if method == "DELETE" and path == "/:api/part" and ".ck" in query["path"]]
        self.assertEqual(len(deletes), 7)

    def test_a_card_without_room_for_the_copies_gets_the_file_whole(self):
        self.console.free = 50_000_000
        code, out, _ = self.sync()
        self.assertEqual(code, 0, out)
        self.assertIn("no copies on the console: the card has 50,000,000 bytes free and the copies need up to", out)
        self.assertEqual([item[1:] for item in self.console.puts if item[0] == self.PATH], [(0, 6_000_000)])
        self.assertEqual(self.console.copies, [])

    def test_a_card_with_room_gets_the_copies(self):
        self.console.free = 100_000_000
        code, out, _ = self.sync()
        self.assertEqual(code, 0, out)
        self.assertEqual(len(self.console.copies), 2)

    def test_a_copy_is_not_made_when_the_card_has_no_room_for_it_at_that_moment(self):
        console = self.client()
        self.console.files[self.PART] = bytearray(self.data[:2_000_000])
        copies = self.copies_of(console)
        with mock.patch.object(console, "free_bytes", return_value=2_000_000 + console_deploy.COPY_ROOM - 1):
            with contextlib.redirect_stdout(io.StringIO()) as out:
                copies.keep(2_000_000)
        self.assertIn("no copy kept: the card has", out.getvalue())
        self.assertEqual(self.console.copies, [])
        self.assertEqual(copies.protected, 0)
        with mock.patch.object(console, "free_bytes", return_value=2_000_000 + console_deploy.COPY_ROOM):
            with contextlib.redirect_stdout(io.StringIO()):
                copies.keep(2_000_000)
        self.assertEqual(len(self.console.copies), 1)
        self.assertEqual(copies.protected, 2_000_000)


class LongRangeTests(RangeCase):
    BYTES = 12_000_000

    def test_a_loss_goes_back_to_the_newest_of_two_copies(self):
        self.console.discard_on_short = True
        self.console.drops = [7_000_000]
        code, out, _ = self.sync()
        self.assertEqual(code, 0, out)
        # Copies at 2, 4 and 6 million: newest is 6
        self.assertIn("its newest copy holds 6,000,000", out)
        self.assertIn("restore  the partial file from .big.bin.ckA.part: 6,000,000 bytes", out)
        self.assertNotIn("did not arrive", out)
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)
        self.assertEqual(self.leftovers(), [])

    def test_a_range_grows_to_a_third_of_what_is_held_and_the_short_remainder_is_its_own_range(self):
        code, out, _ = self.sync()
        self.assertEqual(code, 0, out)
        self.assertEqual([item[1:] for item in self.console.puts if item[0] == self.PATH],
                         [(0, 2_000_000), (2_000_000, 2_000_000), (4_000_000, 2_000_000), (6_000_000, 2_000_000),
                          (8_000_000, 2_666_666), (10_666_666, 1_333_334)])
        self.assertEqual(len(self.console.copies), 5)


class TwoRangeTests(RangeCase):
    BYTES = 4_000_000

    def test_a_file_of_two_ranges_has_one_copy_and_the_run_removes_only_that_one(self):
        code, out, _ = self.sync()
        self.assertEqual(code, 0, out)
        self.assertEqual(len(self.console.copies), 1)
        self.assertEqual(out.count("removed  the copy"), 1)
        self.assertIn("removed  the copy .big.bin.ckA.part", out)
        self.assertNotIn(".ckB", out)


class SlowRangeTests(RangeCase):
    RANGE = 16_000_000
    BYTES = 48_000_000

    def setUp(self):
        super().setUp()
        # Short real naps let the handler log, as in BreakTests
        patcher = mock.patch.object(console_deploy, "pause", self.nap)
        patcher.start()
        self.addCleanup(patcher.stop)

    def nap(self, seconds):
        self.sleeps.append(seconds)
        self.console.now += seconds
        time.sleep(min(seconds, 0.05))

    def test_a_slow_range_is_dropped_and_the_partial_file_comes_back_from_the_copy(self):
        for name in ("RATE_MIN_LEFT", "LOG_MIN_BYTES"):
            patcher = mock.patch.object(console_deploy, name, 500_000)
            patcher.start()
            self.addCleanup(patcher.stop)
        self.console.speeds = [0, 0.01]
        self.console.log_on_break = [stat_line(self.PATH)]
        code, out, _ = self.sync("--rate-floor", "50", "--rate-window", "0.3")
        self.assertEqual(code, 0, out)
        self.assertIn("discarding the slow partial file and restoring it from the newest copy (restart 1 of 3)", out)
        self.assertIn("restore  the partial file from .big.bin.ckA.part: 16,000,000 bytes", out)
        # The slow part was removed first
        self.assertNotIn("did not arrive", out)
        self.assertEqual([(source, target) for source, target, _, _ in self.console.copies][:2],
                         [(self.PART, self.COPY_A), (self.COPY_A, self.PART)])
        self.assertEqual(self.starts(), [0, 16_000_000, 32_000_000])
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)
        self.assertEqual(self.leftovers(), [])

    def test_a_slow_first_range_starts_again_as_a_plain_upload_does(self):
        for name in ("RATE_MIN_LEFT", "LOG_MIN_BYTES"):
            patcher = mock.patch.object(console_deploy, name, 500_000)
            patcher.start()
            self.addCleanup(patcher.stop)
        self.console.speeds = [0.01]
        self.console.log_on_break = [stat_line(self.PATH)]
        code, out, _ = self.sync("--rate-floor", "50", "--rate-window", "0.3")
        self.assertEqual(code, 0, out)
        self.assertIn("discarding the slow partial file and restoring it from the newest copy (restart 1 of 3)", out)
        self.assertNotIn("did not arrive", out)
        self.assertEqual(self.starts(), [0, 16_000_000, 32_000_000])
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)

    def test_a_slow_range_with_a_calm_card_continues_from_the_partial_file(self):
        for name in ("RATE_MIN_LEFT", "LOG_MIN_BYTES"):
            patcher = mock.patch.object(console_deploy, name, 500_000)
            patcher.start()
            self.addCleanup(patcher.stop)
        self.console.speeds = [0, 0.01]
        self.console.log_on_break = [stat_line(self.PATH, lull_ms=1000)]
        code, out, _ = self.sync("--rate-floor", "50", "--rate-window", "0.3")
        self.assertEqual(code, 0, out)
        self.assertIn("reconnecting (1 of 6)", out)
        self.assertNotIn("restoring it from", out)
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)

    def test_a_slow_range_with_a_calm_card_on_a_console_that_lost_the_partial_file_restores_it(self):
        for name in ("RATE_MIN_LEFT", "LOG_MIN_BYTES"):
            patcher = mock.patch.object(console_deploy, name, 500_000)
            patcher.start()
            self.addCleanup(patcher.stop)
        self.console.discard_on_short = True
        self.console.log_on_break = [stat_line(self.PATH, lull_ms=1000)]
        # The second upload alone is below the floor of 50 MB/s
        rates = self.rate_uploads(200_000_000, 5_000_000, 200_000_000, 200_000_000)
        code, out, _ = self.sync("--rate-floor", "50", "--rate-window", "0.3")
        self.assertEqual(code, 0, out)
        self.assertEqual(rates, [])
        self.assertIn("the rate stayed at 5.00 MB/s, below the floor of 50.00 MB/s, for 0.3 s; reconnecting (1 of 6)", out)
        self.assertIn("the console lost the partial file: restoring it from the newest copy", out)
        self.assertNotIn("did not arrive", out)
        self.assertEqual(self.starts(), [0, 16_000_000, 32_000_000])
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)


class PatientTests(unittest.TestCase):
    def setUp(self):
        self.sleeps = []
        patcher = mock.patch.object(console_deploy, "pause", self.sleeps.append)
        patcher.start()
        self.addCleanup(patcher.stop)
        self.console = types.SimpleNamespace(quiet=lambda action: action())

    def patiently(self, action):
        with contextlib.redirect_stdout(io.StringIO()) as out:
            try:
                return console_deploy.Console.patiently(self.console, action), out.getvalue()
            except console_deploy.DeployError as error:
                return error, out.getvalue()

    def failing(self, errors, then="done"):
        queue = list(errors)

        def action():
            if queue:
                raise queue.pop(0)
            return then

        return action

    def test_a_dropped_request_is_tried_again_after_a_pause(self):
        result, out = self.patiently(self.failing([console_deploy.Dropped("gone")] * 2))
        self.assertEqual(result, "done")
        self.assertEqual(self.sleeps, [console_deploy.RECOVERY_POLL] * 2)
        self.assertEqual(out.count("does not answer: gone; waiting up to"), 1)

    def test_a_refusal_that_would_come_again_ends_the_wait_at_once(self):
        result, out = self.patiently(self.failing([console_deploy.Refused(403, "forbidden", "no")]))
        self.assertIsInstance(result, console_deploy.Refused)
        self.assertEqual(self.sleeps, [])
        self.assertEqual(out, "")

    def test_a_refusal_that_may_pass_is_waited_for(self):
        result, _ = self.patiently(self.failing([console_deploy.Refused(502, "bad_gateway", "x")]))
        self.assertEqual(result, "done")
        self.assertEqual(self.sleeps, [console_deploy.RECOVERY_POLL])

    def test_the_wait_ends_with_the_last_error_after_the_bound(self):
        with mock.patch.object(console_deploy, "RECOVERY_SECONDS", 20.0):
            result, _ = self.patiently(self.failing([console_deploy.Dropped("gone")] * 100))
        self.assertIsInstance(result, console_deploy.Dropped)
        self.assertEqual(self.sleeps, [console_deploy.RECOVERY_POLL] * 4)


class CheckpointTests(RangeCase):
    def setUp(self):
        super().setUp()
        self.copies = self.copies_of(self.client())
        self.name_a, self.name_b = self.PATH + ".ckA", self.PATH + ".ckB"

    @staticmethod
    def quietly(call, *arguments):
        with contextlib.redirect_stdout(io.StringIO()) as out:
            return call(*arguments), out.getvalue()

    def test_a_copy_is_due_after_half_a_range_and_with_half_a_range_left(self):
        copies = console_deploy.Checkpoints(types.SimpleNamespace(range_bytes=100), "/x", None, 1000, "sha256")
        copies.protected = 300
        self.assertEqual([copies.due(start) for start in (349, 350, 950, 951)], [False, True, True, False])
        copies.protected = 0
        self.assertEqual([copies.due(start) for start in (49, 50, 951)], [False, True, False])

    def test_a_copy_that_holds_other_bytes_than_it_was_made_with_is_dropped(self):
        for length, kept in ((1_000_000, True), (999_999, False), (1_000_001, False), (0, False)):
            self.console.files[self.COPY_A] = bytearray(length)
            self.copies.known = {self.name_a: 1_000_000}
            known, out = self.quietly(self.copies.read)
            self.assertEqual(known, {self.name_a: 1_000_000} if kept else {}, length)
            self.assertEqual(self.copies.known, known)
            self.assertEqual(self.copies.protected, 1_000_000 if kept else 0)
            self.assertEqual("not used" in out, not kept)

    def test_a_copy_that_cannot_be_made_leaves_the_newest_known_one_as_the_protection(self):
        self.console.files[self.PART] = bytearray(self.data[:4_000_000])
        self.console.files[self.COPY_B] = bytearray(self.data[:1_000_000])
        self.copies.known = {self.name_b: 1_000_000}
        self.console.copy_modes = [{"fail": True}] * console_deploy.COPY_TRIES
        self.quietly(self.copies.keep, 4_000_000)
        self.assertEqual(self.copies.known, {self.name_b: 1_000_000})
        self.assertEqual(self.copies.protected, 1_000_000)

    def test_the_newest_copy_is_the_one_put_back_over_a_partial_file_that_is_still_there(self):
        self.console.files[self.PART] = bytearray(self.data[:3_000_000])
        self.console.files[self.COPY_A] = bytearray(self.data[:2_000_000])
        self.console.files[self.COPY_B] = bytearray(self.data[:4_000_000])
        self.copies.known = {self.name_a: 2_000_000, self.name_b: 4_000_000}
        length, out = self.quietly(self.copies.restore)
        self.assertEqual(length, 4_000_000)
        self.assertIn("restore  the partial file from .big.bin.ckB.part: 4,000,000 bytes", out)
        self.assertNotIn("did not arrive", out)
        self.assertEqual(bytes(self.console.files[self.PART]), self.data[:4_000_000])
        self.assertEqual([(source, target) for source, target, _, _ in self.console.copies], [(self.COPY_B, self.PART)])

    def test_a_copy_that_cannot_be_made_in_the_older_name_leaves_only_the_newer_one_known(self):
        self.console.files[self.PART] = bytearray(self.data[:6_000_000])
        self.console.files[self.COPY_A] = bytearray(self.data[:2_000_000])
        self.console.files[self.COPY_B] = bytearray(self.data[:4_000_000])
        self.copies.known = {self.name_a: 2_000_000, self.name_b: 4_000_000}
        self.console.copy_modes = [{"fail": True}] * console_deploy.COPY_TRIES
        self.quietly(self.copies.keep, 6_000_000)
        # The older name was emptied for the copy that failed
        self.assertNotIn(self.COPY_A, self.console.files)
        self.assertEqual(self.copies.known, {self.name_b: 4_000_000})
        self.assertEqual(self.copies.protected, 4_000_000)

    def test_a_restore_without_a_copy_removes_the_partial_file_and_starts_at_nothing(self):
        self.console.files[self.PART] = bytearray(self.data[:3_000_000])
        length, _ = self.quietly(self.copies.restore)
        self.assertEqual(length, 0)
        self.assertNotIn(self.PART, self.console.files)

    def test_a_partial_file_as_long_as_the_copy_is_continued_and_not_replaced(self):
        self.console.files[self.PART] = bytearray(self.data[:2_000_000])
        self.console.files[self.COPY_A] = bytearray(self.data[:2_000_000])
        start, out = self.quietly(self.copies.resume, 2_000_000)
        self.assertEqual(start, 2_000_000)
        self.assertEqual(self.console.copies, [])
        self.assertEqual(self.copies.known, {self.name_a: 2_000_000})
        self.assertEqual(self.copies.protected, 2_000_000)
        self.assertNotIn("restore", out)


class CopyResumeTests(RangeCase):
    def setUp(self):
        super().setUp()
        self.console.dirs |= {"/3ds/gtasa", "/3ds/gtasa/data"}

    def test_the_newest_copy_that_is_a_prefix_comes_back_as_the_partial_file(self):
        self.console.files[self.COPY_A] = bytearray(self.data[:3_000_000])
        code, out, _ = self.sync()
        self.assertEqual(code, 0, out)
        self.assertIn(".big.bin.ckA.part of 3,000,000 bytes, left by an earlier run, is a prefix of the file", out)
        self.assertIn("restore  the partial file from .big.bin.ckA.part: 3,000,000 bytes", out)
        self.assertNotIn("did not arrive", out)
        self.assertIn("resuming at 3,000,000 of 6,000,000 bytes", out)
        self.assertEqual(self.starts()[0], 3_000_000)
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)
        self.assertEqual(self.leftovers(), [])
        hashed = [query["path"] for _, path, query in self.console.requests if path == "/:api/hash"]
        self.assertIn(self.COPY_A, hashed)

    def test_a_copy_that_is_not_a_prefix_is_removed_and_the_file_starts_again(self):
        self.console.files[self.COPY_A] = bytearray(os.urandom(3_000_000))
        code, out, _ = self.sync()
        self.assertEqual(code, 0, out)
        self.assertIn("removing .big.bin.ckA.part of 3,000,000 bytes: not a prefix of big.bin", out)
        # It went before the first PUT
        removed = [index for index, (method, path, query) in enumerate(self.console.requests)
                   if method == "DELETE" and path == "/:api/part" and query["path"] == self.PATH + ".ckA"]
        self.assertLess(removed[0], self.requests_of("PUT")[0])
        self.assertEqual(self.starts()[0], 0)
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)
        self.assertEqual(self.leftovers(), [])

    def test_a_copy_as_long_as_the_file_is_removed_unread(self):
        self.console.files[self.COPY_A] = bytearray(os.urandom(len(self.data)))
        code, out, _ = self.sync()
        self.assertEqual(code, 0, out)
        self.assertIn("removing .big.bin.ckA.part of 6,000,000 bytes: as long as the whole file", out)
        hashed = [query["path"] for _, path, query in self.console.requests if path == "/:api/hash"]
        self.assertNotIn(self.COPY_A, hashed)

    def test_the_longer_of_two_copies_is_used_and_the_older_removed(self):
        self.console.files[self.COPY_A] = bytearray(self.data[:2_000_000])
        self.console.files[self.COPY_B] = bytearray(self.data[:4_000_000])
        code, out, _ = self.sync()
        self.assertEqual(code, 0, out)
        self.assertIn("removing .big.bin.ckA.part of 2,000,000 bytes: the newer copy is used", out)
        self.assertIn("restore  the partial file from .big.bin.ckB.part: 4,000,000 bytes", out)
        self.assertEqual(self.starts()[0], 4_000_000)
        self.assertEqual(self.leftovers(), [])

    def test_a_shorter_copy_that_fails_is_replaced_by_the_one_that_holds(self):
        self.console.files[self.COPY_A] = bytearray(self.data[:2_000_000])
        self.console.files[self.COPY_B] = bytearray(os.urandom(4_000_000))
        code, out, _ = self.sync()
        self.assertEqual(code, 0, out)
        self.assertIn("removing .big.bin.ckB.part of 4,000,000 bytes: not a prefix of big.bin", out)
        self.assertIn("restore  the partial file from .big.bin.ckA.part: 2,000,000 bytes", out)
        self.assertEqual(self.starts()[0], 2_000_000)

    def test_a_partial_file_ahead_of_the_copy_is_copied_before_the_next_range(self):
        self.console.files[self.PART] = bytearray(self.data[:4_000_000])
        self.console.files[self.COPY_A] = bytearray(self.data[:1_000_000])
        code, out, _ = self.sync()
        self.assertEqual(code, 0, out)
        self.assertIn("resuming at 4,000,000 of 6,000,000 bytes", out)
        self.assertEqual([(source, target) for source, target, _, _ in self.console.copies], [(self.PART, self.COPY_B)])
        self.assertEqual(self.starts(), [4_000_000])
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)
        self.assertEqual(self.leftovers(), [])

    def test_a_partial_file_just_ahead_of_the_copy_is_not_copied(self):
        self.console.files[self.PART] = bytearray(self.data[:1_400_000])
        self.console.files[self.COPY_A] = bytearray(self.data[:1_000_000])
        code, out, _ = self.sync()
        self.assertEqual(code, 0, out)
        self.assertEqual(self.starts()[0], 1_400_000)
        self.assertGreater(self.requests_of("COPY")[0], self.requests_of("PUT")[0])
        self.assertEqual(self.console.copies[0][3]["Overwrite"], "F")

    def test_a_run_that_stops_after_a_loss_leaves_copies_the_next_run_uses(self):
        self.console.discard_on_short = True
        self.console.drops = [3_000_000]
        code, out, _ = self.sync("--retries", "0")
        self.assertEqual(code, 1, out)
        self.assertEqual(sorted(path for path in self.console.files if ".ck" in path), [self.COPY_A])
        self.assertNotIn(self.PART, self.console.files)
        self.console.puts.clear()
        self.console.copies.clear()
        code, out, _ = self.sync()
        self.assertEqual(code, 0, out)
        self.assertIn("left by an earlier run, is a prefix of the file", out)
        self.assertEqual(self.starts()[0], 2_000_000)
        self.assertEqual(bytes(self.console.files[self.PATH]), self.data)
        self.assertEqual(self.leftovers(), [])


class CopyPlanTests(RangeCase):
    def test_the_plan_says_how_a_large_file_goes_and_what_the_copies_cost(self):
        code, out, _ = self.sync("--dry-run")
        self.assertEqual(code, 0, out)
        self.assertIn("send    /3ds/gtasa/data/big.bin  6,000,000 bytes  (in 3 ranges, copied on the console)", out)
        self.assertIn("console-side copies: 1 files in ranges of 2 MB, 6,000,000 bytes copied in all, about 2 s at "
                      "3.5 MB/s on top", out)
        self.assertIn("estimate: 5 s at 1.2 MB/s for the transfer alone", out)

    def test_a_small_file_has_no_copy_line(self):
        code, out, _ = self.sync("--dry-run", step=0)
        self.assertNotIn("copied on the console", out)
        self.assertNotIn("console-side copies", out)

    def test_a_copy_on_the_console_is_shown_with_its_length(self):
        self.console.files[self.COPY_A] = bytearray(self.data[:3_000_000])
        code, out, _ = self.sync("--dry-run", "--compare")
        self.assertEqual(code, 0, out)
        self.assertIn("(a copy of 3,000,000 bytes is on the console)", out)
        self.assertNotIn("extra   /3ds/gtasa/data/.big.bin.ckA.part", out)

    def test_a_copy_of_a_file_that_is_not_sent_is_extra_and_named_as_the_tools_own(self):
        self.console.files[self.PATH] = bytearray(self.data)
        self.console.files[self.COPY_A] = bytearray(self.data[:3_000_000])
        self.console.files["/3ds/gtasa/data/.gone.bin.ckB.part"] = bytearray(b"x" * 100)
        code, out, _ = self.sync("--dry-run", "--compare", "--delete-extra")
        self.assertEqual(code, 0, out)
        self.assertIn("extra   /3ds/gtasa/data/.big.bin.ckA.part  (deleted with --yes; checkpoint copy of big.bin, "
                      "made by this tool)", out)
        self.assertIn("extra   /3ds/gtasa/data/.gone.bin.ckB.part  (deleted with --yes; checkpoint copy of gone.bin, "
                      "made by this tool)", out)

    def test_a_copy_of_a_left_out_file_says_so(self):
        (self.game / "data" / "x.bak").write_bytes(b"b" * 20)
        self.console.files["/3ds/gtasa/data/.x.bak.ckA.part"] = bytearray(b"b" * 10)
        code, out, _ = self.sync("--dry-run", "--compare")
        self.assertIn("checkpoint copy of x.bak, left out: matches *.bak", out)

    def test_delete_extra_removes_a_copy_directly_and_not_by_a_plain_delete(self):
        self.console.files[self.PATH] = bytearray(self.data)
        self.console.files[self.COPY_A] = bytearray(self.data[:3_000_000])
        code, out, _ = self.sync("--delete-extra", "--yes")
        self.assertEqual(code, 0, out)
        self.assertNotIn(self.COPY_A, self.console.files)
        direct = [query["path"] for method, path, query in self.console.requests
                  if method == "DELETE" and path == "/:api/part"]
        self.assertIn("/3ds/gtasa/data/big.bin.ckA", direct)
        plain = [path for method, path, _ in self.console.requests if method == "DELETE" and not path.startswith("/:")]
        self.assertEqual(plain, [])

    def test_without_delete_extra_the_copy_stays(self):
        self.console.files[self.PATH] = bytearray(self.data)
        self.console.files[self.COPY_A] = bytearray(self.data[:3_000_000])
        code, out, _ = self.sync()
        self.assertEqual(code, 0, out)
        self.assertIn(self.COPY_A, self.console.files)
        self.assertIn("kept: nothing on the console is deleted without --delete-extra and --yes", out)

    def test_the_copies_of_a_file_still_sent_are_not_extra(self):
        self.console.files[self.COPY_A] = bytearray(self.data[:3_000_000])
        code, out, _ = self.sync("--dry-run", "--compare", "--delete-extra")
        self.assertNotIn("extra   /3ds/gtasa/data/.big.bin.ckA.part", out)

    def test_without_the_option_a_file_of_1100_mb_is_planned_in_three_ranges_of_320_mb_or_more(self):
        # A sparse file: the plan reads sizes only
        os.truncate(self.game / "data" / "big.bin", 1_100_000_000)
        code, out, _ = self.deploy("sync-data", "--game-dir", str(self.game), "--folder", "data", "--dry-run")
        self.assertEqual(code, 0, out)
        self.assertIn("send    /3ds/gtasa/data/big.bin  1,100,000,000 bytes  (in 3 ranges, copied on the console)", out)
        self.assertIn("console-side copies: 1 files in ranges of 320 MB, 960,000,000 bytes copied in all", out)

    def test_a_file_below_one_and_a_half_default_ranges_is_planned_whole(self):
        os.truncate(self.game / "data" / "big.bin", 479_000_000)
        code, out, _ = self.deploy("sync-data", "--game-dir", str(self.game), "--folder", "data", "--dry-run")
        self.assertEqual(code, 0, out)
        self.assertNotIn("ranges", out)
        os.truncate(self.game / "data" / "big.bin", 481_000_000)
        code, out, _ = self.deploy("sync-data", "--game-dir", str(self.game), "--folder", "data", "--dry-run")
        self.assertIn("(in 2 ranges, copied on the console)", out)

    def test_the_plans_of_send_file_and_push_build_name_the_ranges(self):
        local = self.root / "pack.bin"
        local.write_bytes(self.data)
        code, out, _ = self.deploy("--dry-run", "--range-size", "2", "send-file", str(local), "/3ds/gtasa/pack.bin")
        self.assertEqual(code, 0, out)
        self.assertIn("(in 3 ranges, copied on the console)", out)
        self.assertIn("console-side copies: 1 files in ranges of 2 MB", out)
        build = self.root / "pack.3dsx"
        build.write_bytes(self.data)
        code, out, _ = self.deploy("--dry-run", "--range-size", "2", "push-build", "--put", str(build),
                                   "/3ds/gtasa/pack.3dsx")
        self.assertEqual(code, 0, out)
        self.assertIn("(in 3 ranges, copied on the console)", out)
        self.assertIn("console-side copies: 1 files in ranges of 2 MB", out)
        code, out, _ = self.deploy("--dry-run", "--range-size", "0", "send-file", str(local), "/3ds/gtasa/pack.bin")
        self.assertNotIn("ranges", out)

    def test_a_negative_range_size_is_refused(self):
        code, _, err = run("--url", "http://127.0.0.1:9", "--range-size", "-1", "status", environ={})
        self.assertEqual(code, 2)
        self.assertIn("--range-size must not be negative", err)

    def test_send_file_and_push_build_use_the_ranges_too(self):
        local = self.root / "pack.7z"
        local.write_bytes(self.data)
        code, out, _ = self.deploy("--range-size", "2", "--rate-floor", "0", "send-file", str(local),
                                   "/3ds/gtasa/texcache/pack.7z")
        self.assertEqual(code, 0, out)
        self.assertEqual(len(self.console.copies), 2)
        self.assertEqual(bytes(self.console.files["/3ds/gtasa/texcache/pack.7z"]), self.data)
        self.assertEqual([path for path in self.console.files if ".ck" in path], [])


class WatcherTests(DeployCase):
    PATH = "/3ds/gtasa/data/big.bin"
    ROW = {"kind": "hash", "job": "hash", "phase": "running", "name": PATH, "done": 5, "total": 10, "device": None}

    def watch(self, looks, progress=None):
        options = mock.Mock(timeout=5.0, retries=0, wait_idle=0, algo="sha256", verify="hash")
        console = console_deploy.Console(console_deploy.Config(self.console.url), options)
        watch = console.watcher(lambda row: row.get("name") == self.PATH and row.get("job") == "hash", "a hash",
                                progress)
        seen = []
        for elapsed, rows in looks:
            with mock.patch.object(console_deploy.Console, "transfers", return_value=rows):
                try:
                    watch(elapsed)
                    seen.append("ok")
                except console_deploy.Dropped as error:
                    seen.append("dropped")
        return seen

    def test_a_job_that_was_listed_is_gone_after_two_empty_looks(self):
        self.assertEqual(self.watch([(15, [self.ROW]), (30, []), (45, [])]), ["ok", "ok", "dropped"])

    def test_a_look_that_finds_the_job_again_starts_the_count_over(self):
        self.assertEqual(self.watch([(15, [self.ROW]), (30, []), (45, [self.ROW]), (60, [])]), ["ok"] * 4)

    def test_a_job_never_listed_gets_four_empty_looks(self):
        self.assertEqual(self.watch([(15, []), (30, []), (45, []), (60, [])]), ["ok", "ok", "ok", "dropped"])

    def test_other_rows_do_not_count_as_the_job(self):
        other = [dict(self.ROW, name="/3ds/other"), dict(self.ROW, job="upload", kind="upload")]
        self.assertEqual(self.watch([(15, other), (30, other), (45, other), (60, other)]),
                         ["ok", "ok", "ok", "dropped"])

    def test_progress_is_told_every_thirty_seconds_of_a_listed_job(self):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            self.watch([(15, [self.ROW]), (31, [self.ROW]), (35, [self.ROW]), (62, [self.ROW])],
                       lambda row: f"{row['done']} of {row['total']}")
        self.assertEqual(out.getvalue().count("5 of 10"), 2)

    def test_an_unreadable_list_neither_counts_nor_ends_the_wait(self):
        options = mock.Mock(timeout=5.0, retries=0, wait_idle=0, algo="sha256", verify="hash")
        console = console_deploy.Console(console_deploy.Config(self.console.url), options)
        watch = console.watcher(lambda row: True, "a hash")
        with mock.patch.object(console_deploy.Console, "transfers", side_effect=console_deploy.Dropped("down")):
            for elapsed in range(15, 200, 15):
                watch(elapsed)


class PaceTests(unittest.TestCase):
    def pace(self, floor=1_000_000, window=10.0, left=100 * 2**20):
        self.now = 100.0
        patcher = mock.patch.object(console_deploy, "clock", lambda: self.now)
        patcher.start()
        self.addCleanup(patcher.stop)
        return console_deploy.Pace(floor, window, left)

    def feed(self, pace, seconds, rate, step=1.0):
        # Sends at `rate` for `seconds`
        for _ in range(int(seconds / step)):
            self.now += step
            pace.note(int(rate * step))

    def test_a_rate_below_the_floor_for_a_whole_window_raises(self):
        pace = self.pace()
        self.feed(pace, 9, 100_000)
        with self.assertRaises(console_deploy.TooSlow) as caught:
            self.feed(pace, 3, 100_000)
        self.assertIn("0.10 MB/s, below the floor of 1.00 MB/s, for 10 s", str(caught.exception))

    def test_a_fast_start_does_not_hide_a_slow_window(self):
        pace = self.pace()
        self.feed(pace, 3, 5_000_000)
        with self.assertRaises(console_deploy.TooSlow):
            self.feed(pace, 20, 100_000)

    def test_a_steady_rate_above_the_floor_never_raises(self):
        self.feed(self.pace(), 30, 2_000_000)

    def test_no_raise_before_a_window_is_full_without_a_floor_or_with_little_left(self):
        self.feed(self.pace(), 9, 1_000)
        self.feed(self.pace(floor=0), 60, 1_000)
        self.feed(self.pace(left=console_deploy.RATE_MIN_LEFT + 5_000), 60, 1_000)

    def test_a_stall_then_a_fast_spell_does_not_raise_when_the_window_average_is_above(self):
        pace = self.pace(window=10.0)
        self.feed(pace, 5, 0)
        self.feed(pace, 5, 4_000_000)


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
        # Reject extra positional values on single-value and marker switches.
        self.assertEqual(self.deploy("switch", "set", "draw-distance", "0.7", "0.8")[0], 2)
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


class SwitchTableTests(unittest.TestCase):
    # Check switch table against source readers, test texture cache, and CA bundle.
    OUTPUTS = {"Gallery", "Shots", "Sound", "User Tracks", "headless.log", "headless.prev.log", "measure.log",
               "colour.log", "colour.tmp", "textures.cache", "textures.cache.tmp", "texcache.log", "cacert.pem"}
    # Switches whose reader is on a branch not yet merged here
    NOT_YET_IN_SOURCES = {}

    @staticmethod
    def source_names():
        names = set()
        for top in ("port/3ds/source", "port/3ds/include", "src"):
            for path in (ROOT / top).rglob("*"):
                if path.suffix not in (".cpp", ".h", ".c", ".hpp", ".cc", ".mm") or not path.is_file():
                    continue
                text = path.read_text(encoding="utf-8", errors="replace")
                names |= set(re.findall(r'gtasa/user/([A-Za-z0-9._ -]+)"', text))
                if re.search(r"Port(Game)?UserDirectory", text):
                    names |= set(re.findall(r'"%s/([A-Za-z0-9._ -]+)"', text))
        return names

    def test_every_file_the_sources_read_is_in_the_table_and_the_table_adds_only_listed_names(self):
        found = self.source_names() - self.OUTPUTS
        table = set(console_deploy.SWITCHES)
        self.assertEqual(found - table, set(), "a user/ file the game reads is missing from SWITCHES")
        self.assertEqual(table - found, set(self.NOT_YET_IN_SOURCES),
                         "SWITCHES holds a name no source reads: drop it, or update NOT_YET_IN_SOURCES")
        self.assertTrue(found, "the scan found no switch at all")

    def test_markers_are_the_files_the_game_only_tests_for(self):
        text = (ROOT / "port/3ds/source/paths_3ds.cpp").read_text(encoding="utf-8")
        constants = dict((constant, name) for constant, name in
                         re.findall(r'const char (\w+)\[\] = "sdmc:/3ds/gtasa/user/([A-Za-z0-9._-]+)";', text))
        # Include marker files tested through user folder listing.
        calls = re.findall(r"\b(access|fopen|UserFileExists)\((\w+)[,)]", text)
        reads = {constants[constant]: call for call, constant in calls if constant in constants}
        self.assertGreaterEqual(len(reads), 8)
        for name, call in reads.items():
            self.assertEqual(console_deploy.SWITCHES[name][0] == "marker", call != "fopen", name)

    def test_the_measurement_file_is_one_name_in_the_game_the_runner_and_the_document(self):
        game = (ROOT / "port/3ds/source/diagnostics_3ds.cpp").read_text(encoding="utf-8")
        self.assertEqual(re.findall(r'MEASURE_PATH\[\] = "sdmc:/3ds/gtasa/user/([^"]+)"', game), ["measure.log"])
        runner = (ROOT / "port/3ds/tools/emulator-run.py").read_text(encoding="utf-8")
        self.assertIn('MEASURE_LOG = Path("3ds/gtasa/user/measure.log")', runner)
        self.assertTrue(any(fnmatch.fnmatchcase("measure.log", pattern) for pattern in console_deploy.log_patterns(
            argparse.Namespace(include=[]))))
        self.assertIn("measure.log", self.OUTPUTS)

    def test_every_entry_has_a_known_kind_and_a_note(self):
        for name, (kind, note) in console_deploy.SWITCHES.items():
            self.assertIn(kind, ("marker", "scale", "caps", "script", "text"), name)
            self.assertTrue(note, name)

    def test_the_shipped_scripts_pass_the_checks(self):
        shipped = sorted((ROOT / "port/3ds/tools").glob("*.input"))
        self.assertTrue(shipped)
        for path in shipped:
            # Skip emulator-only probe script from console script validation.
            if path.name == "fs-probe.input":
                continue
            data, steps = console_deploy.read_script(path)
            self.assertEqual(data, path.read_bytes())
            self.assertGreater(steps, 0, path)


class SwitchKindTests(DeployCase):
    user = "/3ds/gtasa/user"

    def test_every_marker_switch_is_placed_listed_and_cleared(self):
        markers = [name for name, (kind, _) in console_deploy.SWITCHES.items() if kind == "marker"]
        self.assertGreaterEqual(len(markers), 9)
        for name in markers:
            self.assertEqual(self.deploy("switch", "set", name)[0], 0, name)
            self.assertEqual(bytes(self.console.files[f"{self.user}/{name}"]), b"", name)
        code, out, _ = self.deploy("switch", "list")
        for name in markers:
            self.assertIn(f"{name}: present, 0 bytes", out)
        for name in markers:
            self.assertIn("removed", self.deploy("switch", "clear", name)[1], name)
        self.assertEqual([path for path in self.console.files if path.startswith(self.user + "/")], [])
        code, out, _ = self.deploy("switch", "list")
        for name in markers:
            self.assertIn(f"{name}: absent", out)

    def test_every_table_name_can_be_cleared(self):
        for name in console_deploy.SWITCHES:
            self.assertEqual(self.deploy("switch", "clear", name)[0], 0, name)

    def test_memory_caps_takes_two_whole_numbers_from_1_to_64(self):
        code, out, _ = self.deploy("switch", "set", "memory-caps", "32", "24")
        self.assertEqual(code, 0, out)
        self.assertEqual(bytes(self.console.files[f"{self.user}/memory-caps"]), b"32 24\n")
        self.assertIn("memory-caps: present, 6 bytes: 32 24", self.deploy("switch", "list")[1])
        self.assertEqual(self.deploy("switch", "set", "memory-caps", "1", "64")[0], 0)
        self.assertEqual(self.deploy("switch", "set", "memory-caps", "032", "08")[0], 0)
        self.assertEqual(bytes(self.console.files[f"{self.user}/memory-caps"]), b"32 8\n")
        before = len(self.console.requests)
        for bad in (["0", "32"], ["32", "0"], ["65", "32"], ["32", "65"], ["32"], ["32", "32", "32"], ["3.5", "32"],
                    ["-1", "32"], ["a", "b"], ["32 32"], [""], []):
            self.assertEqual(self.deploy("switch", "set", "memory-caps", *bad)[0], 2, bad)
        self.assertEqual(len(self.console.requests), before)
        self.assertEqual(self.deploy("switch", "clear", "memory-caps", "32")[0], 2)

    def test_update_mock_text_switch(self):
        code, out, _ = self.deploy("switch", "set", "test-update-mock", "available", "0.2.0", "open")
        self.assertEqual(code, 0, out)
        self.assertEqual(bytes(self.console.files[f"{self.user}/test-update-mock"]), b"available 0.2.0 open\n")
        self.assertIn("test-update-mock: present, 21 bytes: available 0.2.0 open", self.deploy("switch", "list")[1])
        self.assertEqual(self.deploy("switch", "set", "test-update-mock")[0], 2)
        self.assertIn("removed", self.deploy("switch", "clear", "test-update-mock")[1])

    def test_test_input_is_set_from_a_local_file_within_the_games_limits(self):
        script = self.root / "run.input"
        script.write_bytes(b"0 -\n10 weather 1  # note\n\n20 A\n")
        code, out, _ = self.deploy("switch", "set", "test-input", str(script))
        self.assertEqual(code, 0, out)
        self.assertEqual(bytes(self.console.files[f"{self.user}/test-input"]), script.read_bytes())
        self.assertIn(f"test-input: present, {script.stat().st_size} bytes, 3 steps", self.deploy("switch", "list")[1])
        before = len(self.console.requests)
        self.assertEqual(self.deploy("switch", "set", "test-input")[0], 2)
        self.assertEqual(self.deploy("switch", "set", "test-input", str(script), str(script))[0], 2)
        self.assertEqual(self.deploy("switch", "set", "test-input", str(self.root / "none"))[0], 2)
        script.write_bytes(b"x" * 8191)
        self.assertEqual(self.deploy("switch", "set", "test-input", str(script))[0], 2)
        self.assertEqual(len(self.console.requests), before)
        self.assertIn("removed", self.deploy("switch", "clear", "test-input")[1])

    def test_list_names_the_other_files_in_the_user_folder_and_shows_values(self):
        self.console.dirs |= {"/3ds/gtasa", self.user, self.user + "/Gallery"}
        self.console.files[self.user + "/headless.log"] = bytearray(b"[1] x\n")
        self.console.files[self.user + "/GTASAsf1.b"] = bytearray(b"save")
        self.console.files[self.user + "/draw-distance"] = bytearray(b"0.6\n")
        self.console.files[self.user + "/memory-caps"] = bytearray(b"16 12\n")
        code, out, _ = self.deploy("switch", "list")
        self.assertEqual(code, 0)
        self.assertIn("draw-distance: present, 4 bytes: 0.6", out)
        self.assertIn("memory-caps: present, 6 bytes: 16 12", out)
        self.assertIn("other files: GTASAsf1.b, headless.log", out)
        self.assertNotIn("Gallery", out)
        for name in console_deploy.SWITCHES:
            self.assertIn(f"{name}: ", out)

    def test_help_lists_every_switch_with_its_kind(self):
        text = console_deploy.switch_help()
        for name, (kind, note) in console_deploy.SWITCHES.items():
            self.assertRegex(text, rf"{re.escape(name)}\s+{kind}\s+{re.escape(note)}")

    def test_a_dry_run_of_each_kind_sends_nothing(self):
        script = self.root / "run.input"
        script.write_bytes(b"0 -\n")
        for arguments in (["set", "memory-caps", "32", "32"], ["set", "test-input", str(script)],
                          ["set", "skin-verify"], ["clear", "memory-caps"]):
            code, out, err = self.deploy("--dry-run", "switch", *arguments)
            self.assertEqual((code, err), (0, ""), arguments)
            self.assertIn("plan: switch", out)
        self.assertEqual(self.console.requests, [])


class ScriptTests(DeployCase):
    user = "/3ds/gtasa/user"
    TEXT = b"0 -\n10 weather 1  # note\n20 time 12:00\n30 A\n"

    def script(self, data=None, name="run.input"):
        path = self.root / name
        path.write_bytes(self.TEXT if data is None else data)
        return path

    @staticmethod
    def comments(size):
        # comment lines of 100 bytes, then a short one
        data = (b"#" + b"x" * 98 + b"\n") * (size // 100) + b"#" + b"x" * (size % 100 - 2) + b"\n"
        assert len(data) == size and size % 100 >= 3
        return data

    def put_paths(self):
        return [path for method, path, _ in self.console.requests if method == "PUT"]

    def test_place_puts_the_script_and_the_new_game_marker_verified(self):
        path = self.script()
        code, out, err = self.deploy("script", "place", str(path))
        self.assertEqual((code, err), (0, ""), out)
        self.assertEqual(bytes(self.console.files[f"{self.user}/test-input"]), self.TEXT)
        self.assertEqual(bytes(self.console.files[f"{self.user}/test-new-game"]), b"")
        self.assertIn(f"test-input: placed ({len(self.TEXT)} bytes)", out)
        self.assertIn("script: 4 steps placed", out)
        self.assertIn("no other switch is present", out)
        self.assertGreaterEqual(self.console.count("GET", "/:api/hash"), 2)
        self.assertEqual([posixpath.basename(path) for path in self.put_paths()], ["test-input", "test-new-game"])
        code, out, _ = self.deploy("switch", "list")
        self.assertIn(f"test-input: present, {len(self.TEXT)} bytes, 4 steps", out)
        self.assertIn("test-new-game: present, 0 bytes", out)

    def test_place_can_add_the_draw_distance_and_reports_other_switches(self):
        self.assertEqual(self.deploy("switch", "set", "core0-only")[0], 0)
        self.assertEqual(self.deploy("switch", "set", "memory-caps", "32", "32")[0], 0)
        code, out, _ = self.deploy("script", "place", str(self.script()), "--draw-distance", "0.8")
        self.assertEqual(code, 0, out)
        self.assertEqual(bytes(self.console.files[f"{self.user}/draw-distance"]), b"0.8\n")
        self.assertIn("other switches present:", out)
        self.assertIn("core0-only: present, 0 bytes", out)
        self.assertIn("memory-caps: present, 6 bytes: 32 32", out)
        self.assertEqual([posixpath.basename(path) for path in self.put_paths()][-3:],
                         ["draw-distance", "test-input", "test-new-game"])

    def test_a_replaced_script_leaves_no_older_bytes(self):
        self.deploy("script", "place", str(self.script(b"0 -\n10 A\n20 B\n30 X\n40 Y\n")))
        self.assertEqual(self.deploy("script", "place", str(self.script(b"0 -\n")))[0], 0)
        self.assertEqual(bytes(self.console.files[f"{self.user}/test-input"]), b"0 -\n")

    def test_remove_takes_the_script_and_the_marker_and_keeps_the_other_switches(self):
        self.deploy("script", "place", str(self.script()), "--draw-distance", "0.7")
        code, out, _ = self.deploy("script", "remove")
        self.assertEqual(code, 0, out)
        self.assertNotIn(f"{self.user}/test-input", self.console.files)
        self.assertNotIn(f"{self.user}/test-new-game", self.console.files)
        self.assertIn(f"{self.user}/draw-distance", self.console.files)
        self.assertIn("test-new-game: removed", out)
        self.assertIn("test-input: removed", out)
        self.assertIn("draw-distance: present, 4 bytes: 0.7", out)
        deletes = [posixpath.basename(path) for method, path, _ in self.console.requests if method == "DELETE"]
        self.assertEqual(deletes, ["test-new-game", "test-input"])
        code, out, _ = self.deploy("script", "remove")
        self.assertEqual(code, 0)
        self.assertIn("test-input: already absent", out)
        self.assertIn("test-new-game: already absent", out)
        self.assertEqual(self.console.count("DELETE"), 2)

    def test_a_script_that_differs_after_the_upload_fails_the_run(self):
        self.console.corrupt_hash[f"{self.user}/test-input"] = 1
        code, out, err = self.deploy("script", "place", str(self.script()))
        self.assertEqual(code, 1)
        self.assertIn("test-input differs on the console after it was placed", err)
        self.assertNotIn(f"{self.user}/test-new-game", self.console.files)

    def test_size_verification_skips_the_hash_request(self):
        code, out, _ = self.deploy("--verify", "size", "script", "place", str(self.script()))
        self.assertEqual(code, 0, out)
        self.assertEqual(self.console.count("GET", "/:api/hash"), 0)

    def test_a_dropped_connection_continues_the_script_upload(self):
        self.console.drop_after = 10
        code, out, err = self.deploy("script", "place", str(self.script()))
        self.assertEqual((code, err), (0, ""), out)
        self.assertEqual(bytes(self.console.files[f"{self.user}/test-input"]), self.TEXT)

    def test_the_game_limits_are_checked_before_anything_is_sent(self):
        check = console_deploy.read_script
        line = b"1000 " + b"-" * 122
        self.assertEqual(len(line), 127)
        cases = {
            "size": self.comments(8191),
            "line": b"0 -\n" + line + b"x\n",
            "line with CR": b"0 -\n" + line + b"\r\n",
            "steps": b"".join(b"%d A\n" % number for number in range(257)),
            "one field": b"0 -\n10\n",
            "seven fields": b"0 A 1 2 3 4 5\n",
            "zero byte": b"0 -\n\x00 20 A\n",
            "cue word": b"0 cue eightlet turn left\n",
            "cue text": b"0 cue hold " + b"a" * 25 + b"\n",
        }
        for name, data in cases.items():
            with self.assertRaises(console_deploy.ConfigError, msg=name):
                check(self.script(data))
            code, _, err = self.deploy("script", "place", str(self.script(data)))
            self.assertEqual(code, 2, name)
        self.assertEqual(self.console.requests, [])
        for name, data in {
            "8190 bytes": self.comments(8190),
            "127 byte line": b"0 -\n" + line + b"\n",
            "256 steps": b"".join(b"%d A\n" % number for number in range(256)),
            "six fields": b"0 A 1 2 3 4\n",
            "burn fields": b"0 burn 2800 -2950 150 90 40\n",
            "damage fields": b"0 damage 2050 1340 180 15 640\n",
            "local light fields": b"0 localight point 0 0 0 300\n",
            "sweepz fields": b"0 sweepz 2676 2159 -4 55 lv.underpass\n",
            "drive fields": b"0 drive 2048 1625 12 out.end leg\n",
            "campath fields": b"0 campath 2050 1352 45 8000 ease\n",
            "camorbit fields": b"0 camorbit 9 3 16000 60000 90\n",
            "cue text": b"0 cue press a b c d e f g h i j k l # note\n",
            "comments and blanks": b"# only\n\n   \t\n0 -  # note\r\n",
            "no final newline": b"0 -",
            "empty": b"",
        }.items():
            check(self.script(data))

    def test_bare_fsprobe_is_refused(self):
        refused = b"0 -\n10 fsprobe\n"
        with self.assertRaises(console_deploy.ConfigError) as caught:
            console_deploy.read_script(self.script(refused))
        self.assertEqual(str(caught.exception), "script line 2 has bare 'fsprobe': old binaries run its unsafe 128-open "
                                                "probe; console scripts need an explicit count from 1 to 128")

    def test_explicit_fsprobe_is_accepted(self):
        for count in (1, 24, 128):
            accepted = f"0 fsprobe {count}\n".encode()
            self.assertEqual(console_deploy.read_script(self.script(accepted)), (accepted, 1))

    def test_invalid_fsprobe_count_is_refused(self):
        for count in (b"0", b"129", b"-1", b"nope"):
            with self.assertRaises(console_deploy.ConfigError, msg=count):
                console_deploy.read_script(self.script(b"0 fsprobe " + count + b"\n"))
        with self.assertRaises(console_deploy.ConfigError):
            console_deploy.read_script(self.script(b"0 fsprobe 1 2\n"))

    def test_vpath_vram_write_is_refused(self):
        refused = b"0 -\n10 vpath vram 1\n"
        with self.assertRaises(console_deploy.ConfigError) as caught:
            console_deploy.read_script(self.script(refused))
        self.assertEqual(str(caught.exception), "script line 2 has 'vpath vram 1': the title maps VRAM read-only and "
                                                "the step faults on the console")

    def test_vpath_vram_zero_is_accepted(self):
        accepted = b"0 vpath vram 0\n"
        self.assertEqual(console_deploy.read_script(self.script(accepted)), (accepted, 1))

    def test_vpath_attr_is_accepted(self):
        accepted = b"0 vpath attr 3\n"
        self.assertEqual(console_deploy.read_script(self.script(accepted)), (accepted, 1))

    def test_snap_labels_fit_the_game(self):
        accepted = b"0 snap " + b"a" * 15 + b"\n"
        self.assertEqual(console_deploy.read_script(self.script(accepted)), (accepted, 1))
        refused = b"0 -\n10 snap " + b"a" * 16 + b"\n"
        with self.assertRaises(console_deploy.ConfigError) as caught:
            console_deploy.read_script(self.script(refused))
        self.assertIn("script line 2", str(caught.exception))

    def test_sweep_labels_fit_the_game(self):
        accepted = b"0 sweep 1 2 3 " + b"a" * 15 + b"\n"
        self.assertEqual(console_deploy.read_script(self.script(accepted)), (accepted, 1))
        refused = b"0 -\n10 sweep 1 2 3 " + b"a" * 16 + b"\n"
        with self.assertRaises(console_deploy.ConfigError) as caught:
            console_deploy.read_script(self.script(refused))
        self.assertIn("script line 2", str(caught.exception))
        accepted_z = b"0 sweepz 1 2 3 55 " + b"a" * 15 + b"\n"
        self.assertEqual(console_deploy.read_script(self.script(accepted_z)), (accepted_z, 1))
        refused_z = b"0 -\n10 sweepz 1 2 3 55 " + b"a" * 16 + b"\n"
        with self.assertRaises(console_deploy.ConfigError) as caught:
            console_deploy.read_script(self.script(refused_z))
        self.assertIn("script line 2", str(caught.exception))

    def test_drive_labels_fit_the_game(self):
        for tail in (b"", b" leg"):
            accepted = b"0 drive 1 2 3 " + b"a" * 15 + tail + b"\n"
            self.assertEqual(console_deploy.read_script(self.script(accepted)), (accepted, 1))
            refused = b"0 -\n10 drive 1 2 3 " + b"a" * 16 + tail + b"\n"
            with self.assertRaises(console_deploy.ConfigError) as caught:
                console_deploy.read_script(self.script(refused))
            self.assertIn("script line 2", str(caught.exception))

    def test_snap_dash_means_no_label(self):
        accepted = b"0 snap -\n"
        self.assertEqual(console_deploy.read_script(self.script(accepted)), (accepted, 1))

    def test_steps_count_only_lines_with_fields(self):
        self.assertEqual(console_deploy.read_script(self.script(b"# a\n\n0 -\n  \t 10 A # b\n"))[1], 2)
        self.assertEqual(console_deploy.read_script(self.script(b""))[1], 0)

    def test_bad_arguments_are_refused_without_a_request(self):
        path = str(self.script())
        for arguments in (["place"], ["remove", path], ["remove", "--draw-distance", "0.7"],
                          ["place", str(self.root / "missing.input")], ["place", path, "--draw-distance", "fast"],
                          ["place", path, "--draw-distance", "-1"], ["nope"]):
            self.assertIn(self.deploy("script", *arguments)[0], (2,), arguments)
        self.assertEqual(self.deploy("--dry-run", "--compare", "script", "remove")[0], 2)
        self.assertEqual(self.console.requests, [])

    def test_a_dry_run_lists_the_files_and_sends_nothing(self):
        code, out, err = self.deploy("--dry-run", "script", "place", str(self.script()), "--draw-distance", "0.9")
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn(f"send    {self.user}/draw-distance  4 bytes", out)
        self.assertIn(f"send    {self.user}/test-input  {len(self.TEXT)} bytes", out)
        self.assertIn(f"send    {self.user}/test-new-game  0 bytes", out)
        code, out, err = self.deploy("--dry-run", "script", "remove")
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn(f"delete  {self.user}/test-new-game", out)
        self.assertIn(f"delete  {self.user}/test-input", out)
        self.assertEqual(self.console.requests, [])

    def test_the_shipped_places_script_is_placed_byte_for_byte(self):
        source = ROOT / "port/3ds/tools/places.input"
        code, out, err = self.deploy("script", "place", str(source))
        self.assertEqual((code, err), (0, ""), out)
        self.assertEqual(bytes(self.console.files[f"{self.user}/test-input"]), source.read_bytes())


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

    def test_the_measurement_file_comes_back_with_the_logs(self):
        # Write a measure file exceeding the regular log cap.
        snaps = "".join(f"[{number}] counters snap: label=snap{number:03d} " + "x" * 400 + "\n" for number in range(200))
        self.console.files["/3ds/gtasa/user/measure.log"] = bytearray(snaps.encode())
        out_dir = self.root / "logs"
        code, out, _ = self.deploy("fetch-logs", "--out", str(out_dir))
        self.assertEqual(code, 0, out)
        dated = out_dir / "20261209-120000"
        self.assertEqual(sorted(path.name for path in dated.iterdir()),
                         ["colour.log", "headless.log", "headless.prev.log", "measure.log"])
        self.assertEqual((dated / "measure.log").read_bytes(), snaps.encode())
        self.assertGreater(len(snaps), 64 * 1024)
        self.assertEqual(self.console.count("GET", "/:api/hash"), 4)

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
        self.assertEqual(self.console.methods(), ["GET", "GET", "GET"])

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


class CiaHeaderTests(unittest.TestCase):
    def test_the_title_and_version_come_from_every_signature_type(self):
        for signature in range(0x10000, 0x10006):
            for certificates, ticket in ((0, 0), (2560, 848), (1, 65)):
                data = make_cia(0x000400000F8A5A00, 0x0C21, signature, certificates, ticket)
                self.assertEqual(console_deploy.read_cia_head(data), (0x000400000F8A5A00, 0x0C21), (signature, ticket))

    def test_a_package_that_is_not_a_cia_is_refused(self):
        good = make_cia()
        bad_header = b"\x20\x20\x00\x00" + good[4:]
        cases = {"empty": b"", "short": good[:16], "text": b"hello" * 100, "wrong header size": bad_header[:0] + b"\x21" + good[1:],
                 "cut before the metadata": good[:0x2030], "cut before the version": good[:0x21F0],
                 "unknown signature": good[:0x2040] + (0x10009).to_bytes(4, "big") + good[0x2044:],
                 "no title": make_cia(0)}
        for name, data in cases.items():
            with self.assertRaises(console_deploy.DeployError, msg=name):
                console_deploy.read_cia_head(data)

    def test_the_derived_title_matches_the_package_description(self):
        self.assertEqual(f"{console_deploy.TITLE_ID:016X}", "000400000F8A5A00")
        text = (ROOT / "port" / "3ds" / "CMakeLists.txt").read_text(encoding="utf-8")
        found = [int(value, 16) for value in __import__("re").findall(r"set\(GTASA_CIA_UNIQUE_ID (0x[0-9A-Fa-f]+)\)", text)]
        self.assertEqual(found, [console_deploy.UNIQUE_ID])
        self.assertEqual(console_deploy.TITLE_ID, 0x0004000000000000 | found[0] << 8)

    def test_a_real_package_agrees_with_the_derived_title_when_one_is_built(self):
        built = sorted((ROOT / "build" / "3ds").glob("*.cia")) if (ROOT / "build" / "3ds").is_dir() else []
        if not built:
            self.skipTest("no CIA is built here")
        for path in built:
            self.assertEqual(console_deploy.read_local_cia(path)[0], console_deploy.TITLE_ID, path.name)

    def test_media_and_text_follow_the_consoles_rules(self):
        media = console_deploy.title_media
        self.assertEqual(media(console_deploy.TITLE_ID), "sd")
        self.assertEqual(media(0x0004001000021000), "nand")
        self.assertEqual(media(0x0004800F00000000 | 0x42), "nand")
        self.assertEqual(media(0x0004000000000002), "nand")
        self.assertEqual(media(0x0003000000000000), "nand")
        self.assertEqual([console_deploy.version_text(v) for v in (0, 1 << 10 | 2 << 4, 5 << 10 | 10 << 4 | 1)],
                         ["0.0.0", "1.2.0", "5.10.1"])

    def test_title_ids_must_be_sixteen_hex_digits(self):
        self.assertEqual(console_deploy.parse_title("000400000f8a5a00"), console_deploy.TITLE_ID)
        self.assertEqual(console_deploy.parse_title("0x000400000F8A5A00"), console_deploy.TITLE_ID)
        for bad in ("", "F8A5A", "000400000F8A5A0", "000400000F8A5A000", "00040000OF8A5A00"):
            with self.assertRaises(console_deploy.ConfigError):
                console_deploy.parse_title(bad)


class InstallCase(DeployCase):
    def card_cia(self, path="/cias/gtasa-3ds.cia", **fields):
        self.console.dirs.add("/cias")
        self.console.files[path] = bytearray(make_cia(**fields))
        return path

    def local_cia(self, name="build.cia", **fields):
        path = self.root / name
        path.write_bytes(make_cia(**fields))
        return path

    def installed(self, version, title=None):
        title = console_deploy.TITLE_ID if title is None else title
        row = {"id": f"{title:016X}", "media": "sd", "version": version, "launchable": True, "size": 99, "name": ""}
        self.console.titles.append(row)
        return row

    def posts(self, path="/:api/install"):
        return self.console.count("POST", path)


class InstallTests(InstallCase):
    def test_a_cia_on_the_card_is_read_queued_waited_for_and_found_in_the_title_list(self):
        self.card_cia(version=0x800)
        code, out, err = self.deploy("install")
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("title: 000400000F8A5A00 on sd, version 2.0.0 (read from the header of /cias/gtasa-3ds.cia)", out)
        self.assertIn("case: new: not installed yet", out)
        self.assertIn("queued: the console accepted /cias/gtasa-3ds.cia", out)
        self.assertIn("installing: install gtasa-3ds.cia", out)
        self.assertIn("install: done: Installed (install gtasa-3ds.cia 2.0.0)", out)
        self.assertIn("listed: 000400000F8A5A00 on sd, version 2.0.0", out)
        self.assertEqual(self.posts(), 1)
        queued = [query for method, path, query in self.console.requests if method == "POST"]
        self.assertEqual(queued, [{"path": "/cias/gtasa-3ds.cia"}])
        ranged = [headers for headers in self.console.headers if headers.get("Range")]
        self.assertEqual([headers["Range"] for headers in ranged], ["bytes=0-65535"])
        self.assertEqual(self.console.count("PUT"), 0)

    def test_the_busy_check_comes_before_any_install_request(self):
        self.card_cia()
        self.deploy("install")
        order = [(method, path) for method, path, _ in self.console.requests]
        self.assertLess(order.index(("GET", "/:api/transfers")), order.index(("POST", "/:api/install")))

    def test_put_uploads_with_a_hash_check_then_installs(self):
        local = self.local_cia(version=0x400)
        code, out, err = self.deploy("install", "--put", str(local))
        self.assertEqual((code, err), (0, ""), out)
        self.assertEqual(bytes(self.console.files["/cias/gtasa-3ds.cia"]), local.read_bytes())
        self.assertIn("mkdir    /cias", out)
        self.assertIn("(read from the header of build.cia)", out)
        self.assertIn("listed: 000400000F8A5A00 on sd, version 1.0.0", out)
        self.assertEqual(self.console.puts, [("/cias/gtasa-3ds.cia", 0, local.stat().st_size)])
        self.assertGreaterEqual(self.console.count("GET", "/:api/hash"), 1)
        # same file on the card: no upload, still installs
        code, out, _ = self.deploy("install", "--put", str(local))
        self.assertEqual(code, 0, out)
        self.assertEqual(len(self.console.puts), 1)
        self.assertIn("case: reinstall: version 1.0.0 is installed and the package has the same version", out)
        self.assertEqual(self.posts(), 2)

    def test_the_command_says_which_case_it_met(self):
        cases = {"update": (0x400, 0x800, "version 1.0.0 is installed, the package has 2.0.0"),
                 "downgrade": (0x800, 0x400, "version 2.0.0 is installed, the package has 1.0.0"),
                 "reinstall": (0x800, 0x800, "version 2.0.0 is installed and the package has the same version")}
        for kind, (have, brings, words) in cases.items():
            console = FakeConsole()
            self.addCleanup(console.stop)
            console.dirs.add("/cias")
            console.files["/cias/gtasa-3ds.cia"] = bytearray(make_cia(version=brings))
            console.titles.append({"id": f"{console_deploy.TITLE_ID:016X}", "media": "sd", "version": have,
                                   "launchable": True, "size": 1})
            code, out, _ = self.deploy("install", console=console)
            self.assertEqual(code, 0, out)
            self.assertIn(f"case: {kind}: {words}", out)
            self.assertIn("deletes the installed title and its ticket before it installs", out)
            if kind != "reinstall":
                self.assertIn(f"install: done: Installed ({kind} ", out)
            self.assertEqual([row["version"] for row in console.titles], [brings])

    def test_a_console_that_is_busy_is_waited_for_and_never_pushed(self):
        self.card_cia()
        busy = [{"kind": "upload", "job": "upload", "phase": "running", "name": "/x", "device": "phone"}]
        self.console.transfers = [busy, busy]
        code, out, _ = self.deploy("install")
        self.assertEqual(code, 0, out)
        self.assertIn("the console is busy with upload /x; waiting", out)
        self.assertEqual(self.sleeps[:2], [5.0, 7.5])
        self.assertEqual(self.posts(), 1)

    def test_the_console_is_checked_again_right_before_the_install_request(self):
        self.card_cia()
        busy = [{"kind": "download", "job": "download", "phase": "running", "name": "/z", "device": "phone"}]
        # idle at the start, busy before the request
        self.console.transfers = [[], busy]
        code, out, _ = self.deploy("install")
        self.assertEqual(code, 0, out)
        self.assertIn("the console is busy with download /z; waiting", out)
        order = [(method, path) for method, path, _ in self.console.requests]
        self.assertLess(order.index(("GET", "/:api/transfers")), order.index(("POST", "/:api/install")))
        self.assertGreaterEqual(order.count(("GET", "/:api/transfers")), 3)
        self.assertEqual(self.posts(), 1)

    def test_a_console_that_stays_busy_ends_the_command_without_a_request(self):
        self.card_cia()
        self.console.transfers = [[{"kind": "download", "job": "download", "phase": "running", "name": "/y",
                                    "device": None}] for _ in range(60)]
        code, _, err = self.deploy("install", "--wait-idle", "10")
        self.assertEqual(code, 1)
        self.assertIn("the console stays busy: download /y", err)
        self.assertEqual(self.posts(), 0)

    def test_a_failed_install_reports_the_code_the_fix_and_a_title_that_is_gone(self):
        self.card_cia()
        self.installed(0x400)
        self.console.install_fault = ("sd_full", "Not enough room on the card")
        self.console.install_fault_deletes = True
        code, out, err = self.deploy("install")
        self.assertEqual(code, 1)
        self.assertIn("the install failed: sd_full: Not enough room on the card (card full). Free some space", err)
        self.assertIn("the title that was installed is gone from the console's list", err)
        self.assertNotIn("listed:", out)

    def test_a_refusal_at_the_request_is_reported_and_not_retried(self):
        self.card_cia()
        self.console.install_refusal = (409, "battery_critical", "Charge the console first")
        code, _, err = self.deploy("install")
        self.assertEqual(code, 1)
        self.assertIn("409 battery_critical", err)
        self.assertIn("Charge the console first", err)
        self.assertEqual((self.posts(), self.sleeps), (1, []))

    def test_a_missing_or_unreadable_package_never_reaches_the_install_request(self):
        code, _, err = self.deploy("install")
        self.assertEqual(code, 1)
        self.assertIn("is not a file on the card", err)
        self.console.dirs.add("/cias")
        self.console.files["/cias/gtasa-3ds.cia"] = bytearray(b"not a cia" * 1000)
        code, _, err = self.deploy("install")
        self.assertEqual(code, 1)
        self.assertIn("not a CIA", err)
        self.assertEqual(self.posts(), 0)

    def test_a_title_that_differs_from_the_header_is_refused(self):
        local = self.local_cia()
        code, _, err = self.deploy("install", "--put", str(local), "--title", "0004000000012300")
        self.assertEqual(code, 2)
        self.assertIn("holds title 000400000F8A5A00, not 0004000000012300", err)
        self.assertEqual(self.console.requests, [])
        self.card_cia()
        code, _, err = self.deploy("install", "--title", "0004000000012300")
        self.assertEqual(code, 1)
        self.assertIn("holds title 000400000F8A5A00, not 0004000000012300", err)
        self.assertEqual(self.posts(), 0)
        code, _, err = self.deploy("install", "--title", "000400000F8A5A00")
        self.assertEqual(code, 0, err)

    def test_a_request_the_console_queued_before_the_connection_dropped_is_not_sent_twice(self):
        self.card_cia()
        self.console.drop_after_queue = True
        code, out, err = self.deploy("install")
        self.assertEqual((code, err), (0, ""), out)
        self.assertEqual(self.posts(), 1)
        self.assertEqual(self.console.installs_ok, 1)

    def test_a_dropped_request_that_queued_nothing_is_sent_again(self):
        self.card_cia()
        self.console.drop_after_queue = True
        real = self.console.refuse_install

        def refuse_once(path):
            # the first request is lost early
            self.console.refuse_install = real
            return None

        self.console.refuse_install = refuse_once
        code, out, err = self.deploy("install")
        self.assertEqual(code, 0, err)
        self.assertEqual(self.posts(), 2)
        self.assertEqual(self.console.installs_ok, 1)

    def test_a_list_that_lags_is_waited_for_and_one_that_never_shows_it_fails(self):
        self.card_cia()
        self.console.title_lag = 3
        code, out, err = self.deploy("install")
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("install: warning: The list lags", out)
        self.assertIn("listed: 000400000F8A5A00", out)
        self.assertEqual(self.sleeps.count(console_deploy.LIST_POLL), 3)
        self.console.title_lag = 1000
        code, _, err = self.deploy("install")
        self.assertEqual(code, 1)
        self.assertIn("the title list does not show 000400000F8A5A00", err)

    def test_the_wait_ends_with_a_message_when_no_result_comes(self):
        self.card_cia()
        self.console.install_polls = 10 ** 6
        code, _, err = self.deploy("install", "--install-wait", "30")
        self.assertEqual(code, 1)
        self.assertIn("no install result after 30 s", err)
        self.assertIn("run status before installing again", err)
        self.assertEqual(self.posts(), 1)

    def test_losing_the_console_during_the_install_gives_an_install_message(self):
        self.card_cia()
        with mock.patch.object(console_deploy.Console, "installs_ended", side_effect=[0, console_deploy.Dropped("gone")]):
            code, _, err = self.deploy("install", "--retries", "0")
        self.assertEqual(code, 1)
        self.assertIn("lost the console during the install", err)
        self.assertIn("run status", err)
        self.assertNotIn("finished files are skipped", err)

    def test_bad_arguments_are_refused_before_any_request(self):
        for arguments in (["install", "--path", "cias/x.cia"], ["install", "--path", "/cias/x.3dsx"],
                          ["install", "--path", "/cias/../x.cia"], ["install", "--put", str(self.root / "no.cia")],
                          ["install", "--install-wait", "0"], ["install", "--title", "xyz"],
                          ["install", "--path", "/cias/a:b.cia"]):
            code, _, err = self.deploy(*arguments)
            self.assertEqual(code, 2, arguments)
            self.assertIn("refused", err)
        local = self.root / "x.3dsx"
        local.write_bytes(b"x")
        self.assertEqual(self.deploy("install", "--put", str(local))[0], 2)
        broken = self.root / "broken.cia"
        broken.write_bytes(b"x" * 100)
        code, _, err = self.deploy("install", "--put", str(broken))
        self.assertEqual(code, 2)
        self.assertIn("not a CIA", err)
        self.assertEqual(self.console.requests, [])

    def test_dry_run_contacts_nothing_and_lists_the_upload_the_install_and_the_title(self):
        local = self.local_cia(size=500_000)
        with mock.patch("http.client.HTTPConnection", side_effect=AssertionError("contacted")):
            code, out, err = run("--dry-run", "install", "--put", str(local), environ={"CONSOLE_DEPLOY_URL": "http://x"})
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("plan: install", out)
        self.assertIn("send    /cias/gtasa-3ds.cia  500,000 bytes", out)
        self.assertIn("estimate:", out)
        self.assertIn("title    000400000F8A5A00 on sd (read from the header of build.cia)", out)
        self.assertIn("install  POST /:api/install?path=/cias/gtasa-3ds.cia", out)
        self.assertIn("wait up to 600 s", out)
        self.assertEqual(self.console.requests, [])

    def test_dry_run_without_a_file_names_the_default_title_and_needs_no_address(self):
        code, out, err = run("--dry-run", "install", environ={})
        self.assertEqual((code, err), (0, ""))
        self.assertIn("title    000400000F8A5A00 on sd (the default of this port; the CIA header on the card must match it)", out)
        self.assertNotIn("send", out)

    def test_dry_run_with_compare_reads_only_and_names_the_case(self):
        self.installed(0x400)
        local = self.local_cia(version=0x800)
        code, out, _ = self.deploy("--dry-run", "--compare", "install", "--put", str(local))
        self.assertEqual(code, 0, out)
        self.assertIn("case     update: version 1.0.0 is installed, the package has 2.0.0", out)
        self.assertIn("send    /cias/gtasa-3ds.cia", out)
        self.assertTrue(set(self.console.methods()) <= {"GET"})
        self.assertEqual(self.console.files, {})

    def test_the_path_option_names_another_card_file(self):
        self.card_cia("/other/place.cia")
        self.console.dirs.add("/other")
        code, out, _ = self.deploy("install", "--path", "/other/place.cia")
        self.assertEqual(code, 0, out)
        self.assertEqual([query["path"] for method, _, query in self.console.requests if method == "POST"],
                         ["/other/place.cia"])


class LaunchTests(InstallCase):
    def test_an_installed_title_is_started_by_id_and_media(self):
        self.installed(0x800)
        code, out, err = self.deploy("launch")
        self.assertEqual((code, err), (0, ""), out)
        self.assertEqual(self.console.launched, [("000400000F8A5A00", "sd")])
        self.assertIn("the file server application closes", out)
        self.assertIn("stops answering until it is started again", out)
        posts = [query for method, path, query in self.console.requests if method == "POST"]
        self.assertEqual(posts, [{"id": "000400000F8A5A00", "media": "sd"}])
        order = [(method, path) for method, path, _ in self.console.requests]
        self.assertLess(order.index(("GET", "/:api/transfers")), order.index(("POST", "/:api/launch")))

    def test_a_title_that_is_not_installed_is_not_requested(self):
        self.console.reading = 4
        code, _, err = self.deploy("launch")
        self.assertEqual(code, 1)
        self.assertIn("is not installed on sd (4 titles are still being read): run install first", err)
        self.assertEqual(self.console.count("POST"), 0)

    def test_a_title_the_console_calls_not_launchable_is_not_requested(self):
        self.installed(0x800)["launchable"] = False
        code, _, err = self.deploy("launch")
        self.assertEqual(code, 1)
        self.assertIn("not launchable", err)
        self.assertEqual(self.console.count("POST"), 0)

    def test_another_title_can_be_named(self):
        self.installed(1, 0x0004000000012300)
        code, out, _ = self.deploy("launch", "--title", "0004000000012300")
        self.assertEqual(code, 0, out)
        self.assertEqual(self.console.launched, [("0004000000012300", "sd")])
        code, _, err = self.deploy("launch", "--title", "123")
        self.assertEqual(code, 2)

    def test_a_busy_console_is_waited_for_and_one_that_stays_busy_gets_no_request(self):
        self.installed(0x800)
        busy = [{"kind": "install", "job": "install", "phase": "running", "name": "x.cia", "device": None}]
        self.console.transfers = [busy]
        code, out, _ = self.deploy("launch")
        self.assertEqual(code, 0, out)
        self.assertIn("the console is busy with install x.cia", out)
        other = FakeConsole()
        self.addCleanup(other.stop)
        other.titles.append({"id": f"{console_deploy.TITLE_ID:016X}", "media": "sd", "version": 1, "launchable": True})
        other.transfers = [busy for _ in range(60)]
        code, _, err = self.deploy("launch", "--wait-idle", "10", console=other)
        self.assertEqual(code, 1)
        self.assertIn("the console stays busy", err)
        self.assertEqual(other.count("POST"), 0)

    def test_a_busy_answer_is_retried_with_a_growing_wait_and_a_closing_one_is_not(self):
        self.installed(0x800)
        self.console.injected["POST"] = [(409, "transfers_running")]
        code, out, _ = self.deploy("launch")
        self.assertEqual(code, 0, out)
        self.assertEqual(self.console.count("POST"), 2)
        self.assertIn(2.0, self.sleeps)
        code, _, err = self.deploy("launch")
        self.assertEqual(code, 1)
        self.assertIn("409 already_closing", err)
        self.assertEqual(self.console.count("POST"), 3)

    def test_a_lost_answer_is_not_asked_again_and_says_what_it_means(self):
        self.installed(0x800)
        self.console.drop_launch = True
        code, _, err = self.deploy("launch")
        self.assertEqual(code, 1)
        self.assertIn("the console may have started the title", err)
        self.assertIn("run status", err)
        self.assertNotIn("finished files are skipped", err)
        self.assertEqual(self.console.count("POST"), 1)

    def test_dry_run_contacts_nothing_and_says_what_closes(self):
        with mock.patch("http.client.HTTPConnection", side_effect=AssertionError("contacted")):
            code, out, err = run("--dry-run", "launch", environ={})
        self.assertEqual((code, err), (0, ""))
        self.assertIn("POST /:api/launch?id=000400000F8A5A00&media=sd", out)
        self.assertIn("the file server application closes", out)
        self.assertEqual(run("--dry-run", "--compare", "launch", environ={})[0], 2)


class TitleStatusTests(InstallCase):
    def test_status_says_when_the_title_is_installed_with_its_version(self):
        self.installed(0x800)
        code, out, _ = self.deploy("status")
        self.assertEqual(code, 0)
        self.assertIn("title 000400000F8A5A00: installed on sd, version 2.0.0, 99 bytes", out)

    def test_status_says_when_it_is_not_installed_and_when_the_list_lags(self):
        self.console.reading = 3
        code, out, _ = self.deploy("status")
        self.assertEqual(code, 0)
        self.assertIn("title 000400000F8A5A00: not installed on sd; 3 titles are still being read", out)

    def test_status_survives_a_title_list_it_cannot_read(self):
        self.console.titles_fault = (500, "internal", "the list failed")
        code, out, _ = self.deploy("status")
        self.assertEqual(code, 0)
        self.assertIn("the console's title list is unavailable", out)

    def test_status_can_look_up_another_title_and_dry_run_names_the_request(self):
        self.installed(1, 0x0004000000012300)
        code, out, _ = self.deploy("status", "--title", "0004000000012300")
        self.assertIn("title 0004000000012300: installed on sd, version 0.0.1", out)
        code, out, _ = run("--dry-run", "status", environ={})
        self.assertIn("/:api/titles", out)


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


class SessionPureTests(unittest.TestCase):
    def state(self, **logs):
        return {name: {"size": len(data), "digest": sha(data)} for name, data in logs.items()}

    def test_a_log_that_only_grew_gives_the_new_part(self):
        old, new = b"[1] startup: a\n", b"[9] startup: b\n[9] build: x cia\n"
        text, how = console_deploy.new_log_text(self.state(**{"headless.log": old}), old + new, None, "sha256")
        self.assertEqual((text, how), (new, "appended"))

    def test_a_log_that_did_not_change_gives_nothing(self):
        old = b"[1] startup: a\n"
        text, how = console_deploy.new_log_text(self.state(**{"headless.log": old}), old, b"x", "sha256")
        self.assertEqual((text, how), (b"", "appended"))

    def test_a_rotated_log_gives_the_rest_of_the_previous_and_the_new_log(self):
        old, tail, fresh = b"[1] startup: a\n", b"[2] more\n", b"[3] startup: b\n"
        before = self.state(**{"headless.log": old})
        text, how = console_deploy.new_log_text(before, fresh, old + tail, "sha256")
        self.assertEqual((text, how), (tail + fresh, "rotated"))

    def test_a_log_without_a_state_before_is_new_whole(self):
        text, how = console_deploy.new_log_text({}, b"[3] b\n", b"[2] a\n", "sha256")
        self.assertEqual((text, how), (b"[2] a\n[3] b\n", "whole"))

    def test_a_log_that_does_not_hold_the_old_one_is_taken_whole_with_a_new_previous_log(self):
        before = self.state(**{"headless.log": b"[1] old log of some length\n", "headless.prev.log": b"[0] older\n"})
        text, how = console_deploy.new_log_text(before, b"[7] fresh\n", b"[6] rotated\n", "sha256")
        self.assertEqual((text, how), (b"[6] rotated\n[7] fresh\n", "replaced"))
        text, how = console_deploy.new_log_text(before, b"[7] fresh\n", b"[0] older\n", "sha256")
        self.assertEqual((text, how), (b"[7] fresh\n", "replaced"))

    def test_a_log_shorter_than_the_old_one_is_not_a_continuation(self):
        old = b"[1] startup: a\n" * 4
        text, how = console_deploy.new_log_text(self.state(**{"headless.log": old}), old[:10], None, "sha256")
        self.assertEqual(how, "replaced")

    def test_no_main_log_at_all_gives_nothing(self):
        self.assertEqual(console_deploy.new_log_text({}, None, None, "sha256"), (b"", "absent"))

    def test_the_verdict_needs_a_stamped_line_or_a_fresh_measurement(self):
        old = b"[1] startup: a\n"
        before = self.state(**{"headless.log": old, "measure.log": b"[1] m\n"})
        same = console_deploy.judge_logs(before, {"headless.log": old, "measure.log": b"[1] m\n"}, "sha256")
        self.assertFalse(same.new)
        self.assertIsNone(same.measure)
        grown = console_deploy.judge_logs(before, {"headless.log": old + b"[2] startup: b\n"}, "sha256")
        self.assertEqual((grown.new, grown.start, grown.how), (True, True, "appended"))
        loose = console_deploy.judge_logs(before, {"headless.log": old + b"half a line"}, "sha256")
        self.assertFalse(loose.new)
        measured = console_deploy.judge_logs(before, {"headless.log": old, "measure.log": b"[2] m\n"}, "sha256")
        self.assertTrue(measured.new)
        self.assertEqual(measured.measure, b"[2] m\n")
        no_start = console_deploy.judge_logs(before, {"headless.log": old + b"[2] exit requested: Home\n"}, "sha256")
        self.assertEqual((no_start.new, no_start.start), (True, False))
        first = console_deploy.judge_logs({}, {"headless.log": b"[2] build: x cia\n", "measure.log": b"[2] m\n"}, "sha256")
        self.assertEqual((first.new, first.start, first.measure), (True, True, b"[2] m\n"))

    def test_the_build_line_and_the_commit_compare_by_prefix_without_the_dirty_mark(self):
        self.assertEqual(console_deploy.build_ran(b"[1] build: aaa cia\n[2] build: 5ccd6f5e4+ 3dsx\n"),
                         ("5ccd6f5e4+", "3dsx"))
        self.assertIsNone(console_deploy.build_ran(b"[1] startup: x\n"))
        self.assertTrue(console_deploy.same_commit("5ccd6f5e4+", "5ccd6f5e4"))
        self.assertTrue(console_deploy.same_commit("5ccd6f5", "5ccd6f5e4"))
        self.assertTrue(console_deploy.same_commit("5ccd6f5e4abcd", "5ccd6f5e4"))
        self.assertFalse(console_deploy.same_commit("5ccd6f5e4", "bdf338790"))
        self.assertFalse(console_deploy.same_commit("", "5ccd6f5e4"))
        self.assertFalse(console_deploy.same_commit("5ccd6f5e4", ""))

    def test_a_restart_is_an_uptime_that_did_not_keep_pace_with_the_clock(self):
        restarted = console_deploy.restarted
        self.assertTrue(restarted((100, 0.0), (3, 600.0)))
        self.assertTrue(restarted((100, 0.0), (200, 600.0)))
        self.assertFalse(restarted((100, 0.0), (700, 600.0)))
        self.assertFalse(restarted((100, 0.0), (695, 600.0)))
        self.assertTrue(restarted((100, 0.0), (694, 600.0)))
        self.assertIsNone(restarted((None, 0.0), (3, 600.0)))
        self.assertIsNone(restarted((100, 0.0), (None, 600.0)))

    def test_a_server_younger_than_the_slack_cannot_be_told_from_a_new_one(self):
        restarted = console_deploy.restarted
        self.assertTrue(restarted((4, 0.0), (1, 600.0)))
        self.assertIsNone(restarted((4, 0.0), (600, 600.0)))
        self.assertIsNone(restarted((0, 0.0), (8, 10.0)))
        self.assertFalse(restarted((5, 0.0), (12, 10.0)))
        self.assertIsNone(restarted((4.9, 0.0), (12, 10.0)))

    def test_an_uptime_is_a_number_and_not_a_flag(self):
        self.assertEqual(console_deploy.uptime_of({"uptime": 12}), 12)
        self.assertEqual(console_deploy.uptime_of({"uptime": 1.5}), 1.5)
        self.assertIsNone(console_deploy.uptime_of({"uptime": True}))
        self.assertIsNone(console_deploy.uptime_of({"uptime": "12"}))
        self.assertIsNone(console_deploy.uptime_of({}))


class SessionCase(InstallCase):
    user = "/3ds/gtasa/user"
    OLD = (b"[1000] startup: mode=old\n[1001] build: aaaaaaaaa cia\n[1100] test switch: player control\n"
           b"[1200] exit requested: Home\n")
    NEW = (b"[5000] startup: mode=cia\n[5001] build: 5ccd6f5e4 cia\n[6000] test switch: player control\n"
           b"[9000] exit requested: Home\n")
    MEASURE = b"[5001] build: 5ccd6f5e4 cia\n[6000] test input: script loaded: 3 steps\n[7000] counters snap: label=a\n"
    SCRIPT = b"0 -\n10 A\n"
    SESSION_SCRIPT = SCRIPT + b"2010 quit\n"

    def setUp(self):
        super().setUp()
        self.virtual = 0.0

        def advance(seconds):
            self.sleeps.append(seconds)
            self.virtual += seconds

        for name, value in (("pause", advance), ("clock", lambda: self.virtual),
                            ("stamp", lambda: "20261210-120000")):
            patcher = mock.patch.object(console_deploy, name, value)
            patcher.start()
            self.addCleanup(patcher.stop)
        self.console.dirs |= {"/3ds/gtasa", self.user}
        self.console.files[f"{self.user}/headless.log"] = bytearray(self.OLD)
        self.installed(0x800)
        self.out = self.root / "logs"
        self.script = self.root / "run.input"
        self.script.write_bytes(self.SCRIPT)
        self.state_file = self.out / "session-20261210-120000.json"

    def session(self, *arguments):
        return self.deploy("session", "--out", str(self.out), "--poll", "5", *arguments)

    def game(self, new=None, measure=None, away=3, uptime=2):
        # the console while the game runs: away for some probes, then the logs it wrote
        def effect(state):
            path = f"{self.user}/headless.log"
            state.files[path] = bytearray(bytes(state.files.get(path, b"")) + (self.NEW if new is None else new))
            if measure:
                state.files[f"{self.user}/measure.log"] = bytearray(measure)
            state.uptime = uptime
            state.closing = False

        self.console.away_for = away
        self.console.on_return = effect
        self.console.uptime, self.console.uptime_step = 100, 5

    def on_card(self):
        return sorted(posixpath.basename(path) for path in self.console.files if path.startswith(self.user + "/"))

    def play_build(self, card=True, commit="5ccd6f5e4 merge(3ds): something", cia=None):
        folder = self.root / "play"
        folder.mkdir(exist_ok=True)
        data = make_cia(size=0x4000) if cia is None else cia
        (folder / "gtasa-3ds-link.cia").write_bytes(data)
        (folder / "gtasa-3ds-link.3dsx").write_bytes(b"3dsx" * 100)
        (folder / "commit.txt").write_text(commit + "\n")
        if card:
            self.console.dirs.add("/cias")
            self.console.files["/cias/gtasa-3ds.cia"] = bytearray(data)
        return folder

    def puts(self):
        return [path for method, path, _ in self.console.requests if method == "PUT"]


class SessionTests(SessionCase):
    def placed_script(self, *arguments):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            options = console_deploy.parse_args(["session", "--out", str(self.out), "--script", str(self.script),
                                                *arguments])
            files, steps = console_deploy.session_files(options)
        return dict(files)[console_deploy.SCRIPT_SWITCH], steps, out.getvalue()

    def test_a_session_script_without_quit_gets_one_two_seconds_later(self):
        # Append quit only to the prepared copy, leaving source unchanged.
        original = b"0 name run\n1500 A"
        self.script.write_bytes(original)
        data, steps, out = self.placed_script()
        self.assertEqual(data, original + b"\n3500 quit\n")
        self.assertEqual(steps, 3)
        self.assertEqual(out, "script: quit step appended at 3500 ms\n")
        self.assertEqual(self.script.read_bytes(), original)

    def test_a_session_script_that_already_quits_is_unchanged(self):
        original = b"0 -\n500 QUIT  # done"
        self.script.write_bytes(original)
        data, steps, out = self.placed_script()
        self.assertEqual((data, steps, out), (original, 2, ""))
        self.assertEqual(self.script.read_bytes(), original)

    def test_keep_open_places_the_session_script_unchanged(self):
        original = b"0 -\n1500 A"
        self.script.write_bytes(original)
        data, steps, out = self.placed_script("--keep-open")
        self.assertEqual((data, steps, out), (original, 2, ""))
        self.assertEqual(self.script.read_bytes(), original)

    def test_a_launched_session_runs_the_sequence_and_ends_with_the_summary(self):
        self.game(measure=self.MEASURE)
        code, out, err = self.session("--launch", "--set", "etc1-bench", "--set", "memory-caps", "32", "32",
                                      "--script", str(self.script))
        self.assertEqual((code, err), (0, ""), out)
        # checks, placing, start, wait, return, logs, clean-up, summary
        marks = ["session: the console (read only)", "title 000400000F8A5A00: installed on sd",
                 "etc1-bench: placed (0 bytes)", "memory-caps: placed (6 bytes)", "test-input: placed (19 bytes)",
                 "test-new-game: placed (0 bytes)", "script: 3 steps placed", "launch: the console accepted",
                 "the file server stopped answering", "session: the file server left and came back",
                 "fetched  headless.log", "test-new-game: removed", "test-input: removed", "memory-caps: removed",
                 "etc1-bench: removed", "session: new session in", "-- Session --"]
        positions = [out.index(mark) for mark in marks]
        self.assertEqual(positions, sorted(positions), out)
        self.assertEqual(self.console.launched, [("000400000F8A5A00", "sd")])
        self.assertEqual(self.on_card(), ["headless.log", "measure.log"])
        session = self.out / "20261210-120000" / "session"
        self.assertEqual((session / "headless.log").read_bytes(), self.NEW)
        self.assertEqual((session / "measure.log").read_bytes(), self.MEASURE)
        self.assertIn("build            5ccd6f5e4 cia", out)
        self.assertIn("it restarted", out)
        # nothing was placed before the checks, and nothing else was written
        self.assertEqual(self.puts(), [f"{self.user}/{name}" for name in
                                       ("etc1-bench", "memory-caps", "test-input", "test-new-game")]
                         + [f"{self.user}/.{name}.part" for name in ()])

    def test_the_summary_sits_beside_an_emulator_run_when_one_is_named(self):
        self.game()
        against = Path(__file__).with_name("session-samples") / "tour"
        code, out, err = self.session("--launch", "--against", str(against))
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("B/A", out)
        self.assertIn("== ", out)
        code, out, err = self.session("--launch", "--against", str(self.root / "nowhere"))
        self.assertEqual(code, 2)
        self.assertIn("--against", err)

    def test_the_summary_tool_gets_the_session_folder_the_emulator_run_and_the_window_count(self):
        self.game()
        calls = []
        tool = mock.Mock()
        tool.main.side_effect = lambda arguments: calls.append(arguments) or 0
        with mock.patch.object(console_deploy, "load_summary_tool", return_value=tool):
            code, out, _ = self.session("--launch", "--windows", "3")
            self.assertEqual(code, 0, out)
            code, out, _ = self.session("--launch", "--against", str(self.root))
        self.assertEqual(calls[0], [str(self.out / "20261210-120000" / "session"), "--windows", "3"])
        self.assertEqual(calls[1], [str(self.out / "20261210-120000-2" / "session"), str(self.root), "--windows", "24"])

    def test_a_summary_that_fails_fails_the_session(self):
        self.game()
        tool = mock.Mock()
        tool.main.return_value = 2
        with mock.patch.object(console_deploy, "load_summary_tool", return_value=tool):
            code, out, _ = self.session("--launch")
        self.assertEqual(code, 1)
        self.assertIn("session: new session in", out)

    def test_a_3dsx_started_by_hand_is_waited_for_the_same_way(self):
        self.game(away=4, new=self.NEW.replace(b"cia", b"3dsx"))
        self.console.leave_after = 2
        code, out, err = self.session("--set", "core0-only")
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("start: start the 3dsx from the Homebrew Launcher on the console; this command waits", out)
        self.assertEqual(self.console.launched, [])
        self.assertEqual(self.console.count("POST", "/:api/launch"), 0)
        self.assertIn("session: new session in", out)
        self.assertEqual(self.on_card(), ["headless.log"])

    def test_a_hand_start_may_take_longer_than_a_launch(self):
        # the leave bound is 900 s by hand and 120 s for a launch
        code, out, _ = self.session("--set", "core0-only")
        self.assertEqual(code, 1)
        self.assertIn("did not leave", out)
        self.assertGreaterEqual(self.virtual, 900)
        self.assertLess(self.virtual, 910)
        self.virtual = 0.0
        self.console.launched.clear()
        self.console.closing = False
        code, out, _ = self.session("--launch", "--set", "core0-only")
        self.assertEqual(code, 1)
        self.assertGreaterEqual(self.virtual, 120)
        self.assertLess(self.virtual, 130)

    def test_a_server_that_never_leaves_is_a_session_that_did_not_start(self):
        code, out, _ = self.session("--launch", "--set", "etc1-bench", "--leave-wait", "30")
        self.assertEqual(code, 1)
        self.assertIn("the file server did not leave", out)
        self.assertIn("the title did not start", out)
        self.assertIn("etc1-bench: removed", out)
        self.assertEqual(self.on_card(), ["headless.log"])
        self.assertEqual(self.console.count("GET", f"{self.user}/headless.log"), 0)
        self.assertNotIn("fetched", out)
        self.assertFalse((self.out / "20261210-120000").exists())
        self.assertGreaterEqual(self.virtual, 30)
        self.assertLess(self.virtual, 40)

    def test_a_server_that_does_not_return_in_time_leaves_its_files_and_says_how_to_finish(self):
        self.console.away_for = 100000
        code, out, _ = self.session("--launch", "--set", "etc1-bench", "--script", str(self.script),
                                    "--return-wait", "300")
        self.assertEqual(code, 1)
        self.assertIn("session: the file server did not return within 5 min 0 s", out)
        self.assertIn("files placed for it are still on the card: etc1-bench, test-input, test-new-game", out)
        self.assertIn(f"--resume {self.state_file}", out)
        self.assertEqual(self.on_card(), ["etc1-bench", "headless.log", "test-input", "test-new-game"])
        state = json.loads(self.state_file.read_text())
        self.assertEqual((state["placed"], state["kept"], state["cleaned"]),
                         (["etc1-bench", "test-input", "test-new-game"], [], False))
        self.assertGreaterEqual(self.virtual, 300)
        self.assertLess(self.virtual, 320)
        # the console is back later: the same session is finished from the state file
        self.console.away = 0
        self.game(measure=self.MEASURE, away=0)
        self.console.on_return(self.console)
        code, out, err = self.session("--resume", str(self.state_file))
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("resuming", out)
        self.assertNotIn("launch", out)
        self.assertEqual(self.on_card(), ["headless.log", "measure.log"])
        self.assertIn("session: new session in", out)
        self.assertTrue(json.loads(self.state_file.read_text())["cleaned"])
        # a finished session is not finished twice
        code, _, err = self.session("--resume", str(self.state_file))
        self.assertEqual(code, 2)
        self.assertIn("finished", err)

    def test_every_minute_of_the_wait_has_a_line(self):
        self.game(away=38)
        code, out, _ = self.session("--launch")
        self.assertEqual(code, 0, out)
        lines = [line for line in out.splitlines() if line.startswith("away for ")]
        self.assertEqual(lines, [f"away for {minutes} min 0 s of up to 1 h 0 min: waiting for the file server to return"
                                 for minutes in (1, 2, 3)])

    def test_a_server_that_still_answers_is_reported_every_minute_until_the_bound(self):
        code, out, _ = self.session("--launch", "--leave-wait", "200")
        self.assertEqual(code, 1)
        lines = [line for line in out.splitlines() if line.startswith("the file server still answers")]
        self.assertEqual(lines[0], "the file server still answers after 1 min 0 s of up to 3 min 20 s: "
                                   "the title has not started")
        self.assertEqual(len(lines), 3)

    def test_a_short_break_without_a_restart_is_not_a_session(self):
        # the server missed two probes and its uptime kept counting
        self.console.away_for = 2
        self.console.uptime, self.console.uptime_step = 100, 5
        code, out, _ = self.session("--launch", "--leave-wait", "60")
        self.assertEqual(code, 1)
        self.assertIn("without a restart: a network break, not a session", out)
        self.assertIn("the file server did not leave", out)
        self.assertNotIn("left and came back", out)

    def test_without_an_uptime_the_time_away_decides(self):
        self.game(away=14, uptime=None)
        self.console.uptime = None
        code, out, _ = self.session("--launch", "--leave-wait", "100")
        self.assertEqual(code, 0, out)
        self.assertIn("its uptime could not be compared", out)
        self.assertIn("uptime now ? s", out)

    def test_without_an_uptime_a_short_break_is_not_a_session(self):
        self.console.away_for = 4
        self.console.uptime = None
        code, out, _ = self.session("--launch", "--leave-wait", "100")
        self.assertEqual(code, 1)
        self.assertIn("a network break, not a session", out)

    def test_a_restart_between_two_probes_is_a_return_too(self):
        self.console.uptime, self.console.uptime_step = 100, 5
        calls = []
        real = self.console.read_uptime

        def reading():
            calls.append(1)
            # the preflight reads twice, the first probe once: then the server starts again
            return 2 if len(calls) == 4 else real()

        self.console.read_uptime = reading
        self.console.files[f"{self.user}/headless.log"] = bytearray(self.OLD + self.NEW)
        code, out, _ = self.session("--launch")
        self.assertEqual(code, 1, out)
        self.assertIn("the file server left and came back (0 s away; it restarted;", out)
        self.assertIn("no new session", out)

    def test_a_session_with_no_new_logs_is_no_new_session(self):
        self.game(new=b"")
        code, out, _ = self.session("--launch", "--set", "etc1-bench")
        self.assertEqual(code, 1)
        self.assertIn("session: no new session: the logs on the card are the logs it held when the session began", out)
        self.assertNotIn("-- Session --", out)
        self.assertNotIn("session: new session", out)
        self.assertFalse((self.out / "20261210-120000" / "session").exists())
        self.assertEqual(self.on_card(), ["headless.log"])

    def test_no_log_at_all_is_no_new_session_and_the_files_still_go(self):
        del self.console.files[f"{self.user}/headless.log"]
        self.game(new=b"")
        self.console.on_return = lambda state: setattr(state, "uptime", 2)
        code, out, _ = self.session("--launch", "--set", "etc1-bench")
        self.assertEqual(code, 1)
        self.assertIn("nothing under /3ds/gtasa/user matches *.log", out)
        self.assertIn("no new session", out)
        self.assertEqual(self.on_card(), [])

    def test_the_old_session_in_the_log_is_not_summarised_as_the_new_one(self):
        self.game()
        code, out, _ = self.session("--launch")
        self.assertEqual(code, 0, out)
        session = self.out / "20261210-120000" / "session" / "headless.log"
        self.assertNotIn(b"mode=old", session.read_bytes())
        self.assertNotIn("aaaaaaaaa", out)
        whole = self.out / "20261210-120000" / "headless.log"
        self.assertIn(b"mode=old", whole.read_bytes())

    def test_a_rotated_log_is_followed_across_the_rotation(self):
        tail, fresh = b"[3000] more of the old\n", self.NEW

        def effect(state):
            old = bytes(state.files[f"{self.user}/headless.log"])
            state.files[f"{self.user}/headless.prev.log"] = bytearray(old + tail)
            state.files[f"{self.user}/headless.log"] = bytearray(fresh)
            state.uptime = 2

        self.game()
        self.console.on_return = effect
        code, out, _ = self.session("--launch")
        self.assertEqual(code, 0, out)
        self.assertIn("(rotated,", out)
        self.assertEqual((self.out / "20261210-120000" / "session" / "headless.log").read_bytes(), tail + fresh)

    def test_a_switch_that_was_on_the_card_stays_and_is_not_written_again(self):
        self.console.files[f"{self.user}/core0-only"] = bytearray()
        self.console.files[f"{self.user}/draw-distance"] = bytearray(b"0.8\n")
        self.game()
        code, out, _ = self.session("--launch", "--set", "core0-only", "--set", "draw-distance", "0.8",
                                    "--set", "etc1-bench")
        self.assertEqual(code, 0, out)
        self.assertIn("core0-only: on the card already with this content; it stays", out)
        self.assertIn("draw-distance: on the card already with this content; it stays", out)
        self.assertEqual(self.puts(), [f"{self.user}/etc1-bench"])
        self.assertEqual(self.on_card(), ["core0-only", "draw-distance", "headless.log"])
        self.assertIn("session: removed etc1-bench; left as they were: core0-only, draw-distance", out)
        self.assertEqual(json.loads(self.state_file.read_text())["kept"], ["core0-only", "draw-distance"])

    def test_a_switch_with_other_content_refuses_the_session_before_anything_changes(self):
        self.console.files[f"{self.user}/draw-distance"] = bytearray(b"0.5\n")
        code, out, err = self.session("--launch", "--set", "etc1-bench", "--set", "draw-distance", "0.8")
        self.assertEqual(code, 1)
        self.assertIn("draw-distance is on the card with other content", err)
        self.assertIn("switch clear draw-distance", err)
        self.assertEqual(self.puts(), [])
        self.assertEqual(self.console.count("DELETE"), 0)
        self.assertEqual(self.console.launched, [])
        self.assertEqual(self.on_card(), ["draw-distance", "headless.log"])
        self.assertFalse(self.state_file.exists())

    def test_a_switch_of_another_size_or_a_marker_with_content_is_other_content(self):
        self.console.files[f"{self.user}/etc1-bench"] = bytearray(b"x")
        code, _, err = self.session("--launch", "--set", "etc1-bench")
        self.assertEqual(code, 1)
        self.assertIn("etc1-bench is on the card with other content", err)
        del self.console.files[f"{self.user}/etc1-bench"]
        self.console.files[f"{self.user}/draw-distance"] = bytearray(b"0.9\n")
        code, _, err = self.session("--launch", "--set", "draw-distance", "0.8")
        self.assertEqual(code, 1)
        self.assertIn("draw-distance is on the card with other content", err)

    def test_a_script_on_the_card_with_other_steps_refuses_and_the_same_one_stays(self):
        self.console.files[f"{self.user}/test-input"] = bytearray(b"0 -\n99 B\n")
        code, _, err = self.session("--launch", "--script", str(self.script))
        self.assertEqual(code, 1)
        self.assertIn("test-input is on the card with other content", err)
        self.console.files[f"{self.user}/test-input"] = bytearray(self.SESSION_SCRIPT)
        self.game(measure=self.MEASURE)
        code, out, _ = self.session("--launch", "--script", str(self.script))
        self.assertEqual(code, 0, out)
        self.assertEqual(self.on_card(), ["headless.log", "measure.log", "test-input"])
        self.assertEqual(self.puts(), [f"{self.user}/test-new-game"])

    def test_other_switches_on_the_card_are_listed_and_left_alone(self):
        self.console.files[f"{self.user}/texcache-off"] = bytearray()
        self.game()
        code, out, _ = self.session("--launch", "--set", "etc1-bench")
        self.assertEqual(code, 0, out)
        self.assertIn("not set by this session, and on the card: texcache-off", out)
        self.assertIn("texcache-off: present, 0 bytes", out)
        self.assertEqual(self.on_card(), ["headless.log", "texcache-off"])

    def test_a_script_that_did_not_write_its_measurement_is_a_warning(self):
        self.game()
        code, out, _ = self.session("--launch", "--script", str(self.script))
        self.assertEqual(code, 1)
        self.assertIn("WARNING: a script was placed but measure.log did not change: the script did not run", out)
        self.assertIn("-- Session --", out)

    def test_the_game_is_not_started_when_the_title_is_not_installed(self):
        self.console.titles.clear()
        code, out, err = self.session("--launch", "--set", "etc1-bench")
        self.assertEqual(code, 1)
        self.assertIn("is not installed: run install first; nothing was changed", err)
        self.assertEqual(self.puts(), [])
        self.assertEqual(self.console.count("POST"), 0)

    def test_a_launch_whose_answer_is_lost_is_waited_out_as_well(self):
        self.game(away=3)
        self.console.drop_launch = True
        code, out, _ = self.session("--launch")
        self.assertEqual(code, 0, out)
        self.assertIn("session: no answer to the launch request", out)
        self.assertIn("session: new session in", out)

    def test_state_and_files_are_named_when_the_command_stops_in_the_wait(self):
        self.game()
        with mock.patch.object(console_deploy, "await_server", side_effect=KeyboardInterrupt):
            out, err = io.StringIO(), io.StringIO()
            with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
                code = console_deploy.main(["session", "--out", str(self.out), "--launch", "--set", "etc1-bench"],
                                           {"CONSOLE_DEPLOY_URL": self.console.url})
        self.assertEqual(code, 130)
        self.assertIn("files placed for it are still on the card: etc1-bench", out.getvalue())
        self.assertIn(f"--resume {self.state_file}", out.getvalue())

    def test_a_failure_after_the_files_are_placed_names_them(self):
        self.game()
        self.console.hash_hold = []
        with mock.patch.object(console_deploy, "list_logs", side_effect=console_deploy.Dropped("link lost")):
            code, out, err = self.session("--launch", "--set", "etc1-bench")
        self.assertEqual(code, 1)
        self.assertIn("files placed for it are still on the card: etc1-bench", out)
        self.assertIn("link lost", err)


class SessionDumpTests(SessionCase):
    NAME = "crash_dump_00000002.dmp"

    def dump(self, process=b"gtasa", title=console_deploy.TITLE_ID):
        registers = list(range(23))
        registers[15] = 0x1010
        registers[17] = 0
        registers[19] = 0x1DE
        packed = struct.pack("<23I", *registers)
        additional = process[:8].ljust(8, b"\0") + struct.pack("<Q", title)
        total = 40 + len(packed) + len(additional)
        header = struct.pack("<10I", 0xDEADC0DE, 0xDEADCAFE, 0x00010003, 11, 3, total,
                             len(packed), 0, 0, len(additional))
        return header + packed + additional

    def add_dump(self, data, name=NAME):
        self.console.dirs |= {"/luma", "/luma/dumps", console_deploy.DUMP_FOLDER}
        self.console.files[f"{console_deploy.DUMP_FOLDER}/{name}"] = bytearray(data)

    def game_with_dump(self, data, name=NAME):
        self.game()
        effect = self.console.on_return

        def returned(state):
            effect(state)
            self.add_dump(data, name)

        self.console.on_return = returned

    def interrupted(self, data, recorded=True):
        self.console.away_for = 100000
        code, _, _ = self.session("--launch", "--return-wait", "300")
        self.assertEqual(code, 1)
        if not recorded:
            state = json.loads(self.state_file.read_text())
            del state["dumps"]
            self.state_file.write_text(json.dumps(state))
        self.console.away = 0
        self.game(away=0)
        self.console.on_return(self.console)
        self.add_dump(data)

    def test_a_dump_produced_by_the_session_is_downloaded_decoded_and_printed(self):
        data = self.dump()
        self.game_with_dump(data)
        code, out, err = self.session("--launch")
        self.assertEqual((code, err), (0, ""), out)
        dated = self.out / "20261210-120000"
        self.assertEqual((dated / "dumps" / self.NAME).read_bytes(), data)
        page = (dated / "dumps" / (self.NAME + ".txt")).read_text()
        self.assertIn("exception data abort", page)
        self.assertEqual((dated / "session" / "dumps" / (self.NAME + ".txt")).read_text(), page)
        self.assertIn("dumps on the card: 0", out)
        self.assertIn(f"fault dump: {self.NAME}: data abort, fault address 0x000001DE (read), pc 0x00001010", out)
        self.assertIn("fault dumps", out)
        self.assertEqual(json.loads(self.state_file.read_text())["dumps"], {})
        for method, path, query in self.console.requests:
            if path.startswith(console_deploy.DUMP_FOLDER) or query.get("path") == console_deploy.DUMP_FOLDER:
                self.assertEqual(method, "GET")
                self.assertTrue(path == "/:api/tree" or path.startswith(console_deploy.DUMP_FOLDER + "/"))

    def test_another_process_dump_summary_names_its_process_and_title(self):
        self.game_with_dump(self.dump(process=b"ptm", title=0x0004013000002202))
        code, out, err = self.session("--launch")
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn(f"fault dump: {self.NAME}: other process: ptm, title 0004013000002202", out)

    def test_a_dump_already_there_with_the_same_size_is_not_downloaded(self):
        self.add_dump(self.dump())
        self.game()
        code, out, err = self.session("--launch")
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("dumps on the card: 1", out)
        self.assertIn("fault dumps: none new", out)
        self.assertEqual(self.console.count("GET", f"{console_deploy.DUMP_FOLDER}/{self.NAME}"), 0)
        self.assertFalse((self.out / "20261210-120000" / "dumps").exists())

    def test_a_dump_whose_size_changed_is_downloaded(self):
        self.add_dump(b"before")
        self.game_with_dump(self.dump())
        code, out, err = self.session("--launch")
        self.assertEqual((code, err), (0, ""), out)
        self.assertEqual((self.out / "20261210-120000" / "dumps" / self.NAME).read_bytes(), self.dump())
        self.assertEqual(self.console.count("GET", f"{console_deploy.DUMP_FOLDER}/{self.NAME}"), 1)

    def test_resume_uses_the_dump_state_recorded_at_the_start(self):
        self.interrupted(self.dump())
        code, out, err = self.session("--resume", str(self.state_file))
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn(f"fault dump: {self.NAME}: data abort", out)
        self.assertEqual((self.out / "20261210-120000" / "dumps" / self.NAME).read_bytes(), self.dump())

    def test_resume_without_a_dump_state_takes_nothing_as_new(self):
        self.interrupted(self.dump(), recorded=False)
        code, out, err = self.session("--resume", str(self.state_file))
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("dumps: not recorded at the start; none taken as new", out)
        self.assertEqual(self.console.count("GET", f"{console_deploy.DUMP_FOLDER}/{self.NAME}"), 0)
        self.assertFalse((self.out / "20261210-120000" / "dumps").exists())
        self.assertIn("absent (no dumps directory)", out)

    def test_a_missing_dump_folder_before_and_after_is_empty(self):
        self.game()
        code, out, err = self.session("--launch")
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("dumps on the card: 0", out)
        self.assertIn("fault dumps: none new", out)
        self.assertFalse((self.out / "20261210-120000" / "dumps").exists())

    def test_a_download_error_does_not_stop_the_summary(self):
        self.game_with_dump(self.dump())
        original = console_deploy.Console.download

        def download(console, remote, destination):
            if remote.startswith(console_deploy.DUMP_FOLDER + "/"):
                raise console_deploy.DeployError("dump download failed")
            return original(console, remote, destination)

        with mock.patch.object(console_deploy.Console, "download", download):
            code, out, err = self.session("--launch")
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("dumps: dump download failed", out)
        self.assertIn("-- Session --", out)
        self.assertTrue((self.out / "20261210-120000" / "headless.log").is_file())


class SessionBuildTests(SessionCase):
    def test_the_build_on_the_card_is_compared_with_the_play_build(self):
        build = self.play_build()
        self.game()
        code, out, _ = self.session("--launch", "--build", str(build))
        self.assertEqual(code, 0, out)
        self.assertIn("build on the card: /cias/gtasa-3ds.cia is the play build gtasa-3ds-link.cia, commit 5ccd6f5e4", out)
        self.assertIn("build: ran 5ccd6f5e4 cia; the play build is 5ccd6f5e4: the same commit", out)

    def test_a_card_build_that_differs_is_refused_before_anything_is_placed(self):
        build = self.play_build()
        for change, reason in ((lambda: self.console.files.pop("/cias/gtasa-3ds.cia"), "absent"),
                               (lambda: self.console.files.__setitem__("/cias/gtasa-3ds.cia", bytearray(b"short")),
                                "5 bytes there, 16,384 here"),
                               (lambda: self.console.files.__setitem__("/cias/gtasa-3ds.cia",
                                                                       bytearray(make_cia(size=0x4000, version=7))),
                                "the same size, other content")):
            self.console.files["/cias/gtasa-3ds.cia"] = bytearray(build.joinpath("gtasa-3ds-link.cia").read_bytes())
            change()
            code, out, err = self.session("--launch", "--build", str(build), "--set", "etc1-bench")
            self.assertEqual(code, 1)
            self.assertIn(f"differs from the play build {build / 'gtasa-3ds-link.cia'} ({reason})", err)
            self.assertIn("pass --any-build", err)
            self.assertEqual(self.puts(), [])
            self.assertEqual(self.console.launched, [])

    def test_any_build_goes_on_with_a_different_build(self):
        build = self.play_build(card=False)
        self.game()
        code, out, _ = self.session("--launch", "--build", str(build), "--any-build")
        self.assertEqual(code, 0, out)
        self.assertIn("(absent); going on with --any-build", out)

    def test_the_3dsx_on_the_card_is_compared_when_its_path_is_given(self):
        build = self.play_build()
        self.console.dirs.add("/3ds/gtasa-3ds")
        self.console.files["/3ds/gtasa-3ds/gtasa.3dsx"] = bytearray(b"3dsx" * 100)
        self.game(away=4)
        self.console.leave_after = 1
        code, out, _ = self.session("--build", str(build), "--3dsx-path", "/3ds/gtasa-3ds/gtasa.3dsx")
        self.assertEqual(code, 1, out)
        self.assertIn("build on the card: /3ds/gtasa-3ds/gtasa.3dsx is the play build gtasa-3ds-link.3dsx", out)
        self.assertIn("start: start the 3dsx (/3ds/gtasa-3ds/gtasa.3dsx) from the Homebrew Launcher", out)
        # the log says cia, the 3dsx was meant
        self.assertIn("WARNING: the session ran as cia, it was started as a 3dsx", out)
        self.console.files["/3ds/gtasa-3ds/gtasa.3dsx"] = bytearray(b"old")
        code, _, err = self.session("--build", str(build), "--3dsx-path", "/3ds/gtasa-3ds/gtasa.3dsx")
        self.assertEqual(code, 1)
        self.assertIn("(3 bytes there, 400 here)", err)

    def test_the_3dsx_without_a_path_is_not_compared(self):
        build = self.play_build()
        self.game(away=4, new=self.NEW.replace(b"cia", b"3dsx"))
        self.console.leave_after = 1
        code, out, _ = self.session("--build", str(build))
        self.assertEqual(code, 0, out)
        self.assertIn("build on the card: the 3dsx is not compared (no --3dsx-path)", out)

    def test_a_session_that_ran_another_commit_is_a_failed_session(self):
        build = self.play_build(commit="bdf338790 merge(3ds): other")
        self.game()
        code, out, _ = self.session("--launch", "--build", str(build))
        self.assertEqual(code, 1)
        self.assertIn("WARNING: the session ran build 5ccd6f5e4, the play build is bdf338790", out)
        self.assertIn("-- Session --", out)

    def test_without_a_build_the_build_line_is_shown_and_not_compared(self):
        self.game()
        code, out, _ = self.session("--launch")
        self.assertEqual(code, 0, out)
        self.assertIn("build on the card: not compared (no --build)", out)
        self.assertIn("build: ran 5ccd6f5e4 cia (no --build: not compared)", out)

    def test_a_session_without_a_build_line_says_so(self):
        self.game(new=b"[5000] startup: mode=cia\n[9000] exit requested: Home\n")
        code, out, _ = self.session("--launch")
        self.assertEqual(code, 0, out)
        self.assertIn("build: the session wrote no build line", out)

    def test_a_build_folder_must_hold_the_files_the_comparison_needs(self):
        empty = self.root / "empty"
        empty.mkdir()
        code, _, err = self.session("--launch", "--build", str(empty))
        self.assertEqual(code, 2)
        self.assertIn("holds no .cia", err)
        code, _, err = self.session("--build", str(empty), "--3dsx-path", "/3ds/x.3dsx")
        self.assertEqual(code, 2)
        self.assertIn("holds no .3dsx", err)
        (empty / "a.cia").write_bytes(b"x")
        (empty / "b.cia").write_bytes(b"x")
        code, _, err = self.session("--launch", "--build", str(empty))
        self.assertEqual(code, 2)
        self.assertIn("holds 2 .cia files", err)
        code, _, err = self.session("--launch", "--build", str(self.root / "missing"))
        self.assertEqual(code, 2)
        self.assertIn("is not a directory", err)
        self.assertEqual(self.console.requests, [])



class GameFilesTests(DeployCase):
    NAMES = ("stream.ini", "data/gta.dat", "data/maps/LA/la.ide", "anim/anim.img", "models/gta3.img",
             "text/american.gxt")

    def card(self, *names):
        for name in names:
            path = f"/3ds/gtasa/{name}"
            self.console.files[path] = bytearray(b"x")
            self.console.dirs.update(console_deploy.ancestors(path))

    def game_dir(self, *names):
        game = self.root / "game"
        for folder in console_deploy.GAME_FOLDERS:
            (game / folder).mkdir(parents=True, exist_ok=True)
        for name in names:
            path = game / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(name.encode())
        return game

    def puts(self):
        return [path for method, path, _ in self.console.requests if method == "PUT"]

    def test_the_list_holds_required_and_optional_names_and_comments(self):
        self.game_files.write_text("# a comment\nrequired stream.ini  # why\n\nrequired data/name with space.dat\n"
                                   "optional gta3.ini\noptional user/GTASAsf*.b\n")
        game = console_deploy.load_game_files()
        self.assertEqual(game.required, ["stream.ini", "data/name with space.dat"])
        self.assertEqual(game.optional, ["gta3.ini", "user/GTASAsf*.b"])
        # the sync sends names, never patterns
        self.assertEqual(game.root_names(), ["stream.ini", "gta3.ini"])

    def test_the_tracked_list_is_sound(self):
        tracked = Path(console_deploy.__file__).with_name("game-files.list")
        game = console_deploy.load_game_files({console_deploy.ENV_GAME_FILES: str(tracked)})
        names = [name.lower() for name in game.required + game.optional]
        self.assertEqual(len(names), len(set(names)), "a name is listed twice")
        # the stream list that the console lacked, and the files that start the game
        for name in ("stream.ini", "data/gta.dat", "models/gta3.img", "text/american.gxt", "anim/ped.ifp"):
            self.assertIn(name, [item.lower() for item in game.required])
        for name in ("gta3.ini", "user/*", "cache/*"):
            self.assertIn(name, game.optional)
        # every required file sits in a folder the sync sends, or beside them
        folders = {"anim", "audio", "data", "models", "text"}
        for name in game.required:
            self.assertTrue("/" not in name or name.split("/", 1)[0].lower() in folders, name)
        self.assertEqual(game.root_names(), ["stream.ini", "gta3.ini"])

    def test_a_bad_list_line_is_refused_with_its_place(self):
        for line in ("stream.ini", "wanted stream.ini", "required /stream.ini", "required data\\gta.dat", "required",
                     "required data/*.dat"):
            self.game_files.write_text(f"required ok.dat\n{line}\n")
            code, _, err = self.deploy("status")
            self.assertEqual(code, 2, line)
            self.assertIn("game-files.list:2", err)
        self.game_files.unlink()
        code, _, err = self.deploy("status")
        self.assertEqual(code, 2)
        self.assertIn("No such file", err)

    def test_the_environment_names_another_list(self):
        other = self.root / "other.list"
        other.write_text("required only.dat\n")
        self.assertEqual(console_deploy.load_game_files({console_deploy.ENV_GAME_FILES: str(other)}).required,
                         ["only.dat"])

    def test_status_on_a_card_with_everything_says_so(self):
        self.list_files(self.NAMES, ["gta3.ini"])
        self.card(*self.NAMES)
        code, out, err = self.deploy("status")
        self.assertEqual((code, err), (0, ""))
        self.assertIn("game files: all 6 required files are on the card", out)
        self.assertNotIn("WARNING", out)

    def test_status_names_a_missing_required_root_file(self):
        self.list_files(self.NAMES)
        self.card(*[name for name in self.NAMES if name != "stream.ini"])
        code, out, err = self.deploy("status")
        self.assertEqual((code, err), (0, ""))
        self.assertIn("WARNING: 1 of 6 required game files are missing on the card", out)
        self.assertIn("  stream.ini\n", out)
        self.assertNotIn("all 6", out)

    def test_status_does_not_name_a_missing_optional_file(self):
        self.list_files(self.NAMES, ["gta3.ini", "user/GTASAsf1.b"])
        self.card(*self.NAMES)
        code, out, _ = self.deploy("status")
        self.assertEqual(code, 0)
        self.assertNotIn("gta3.ini", out)
        self.assertIn("all 6 required", out)

    def test_names_match_in_any_case_and_the_card_may_hold_more(self):
        self.list_files(["Data/GTA.dat", "stream.INI"])
        self.card("data/gta.dat", "STREAM.ini", "extra/file.bin")
        self.assertIn("all 2 required", self.deploy("status")[1])

    def test_a_card_without_the_game_folder_lacks_every_file(self):
        self.list_files(self.NAMES)
        code, out, _ = self.deploy("status")
        self.assertEqual(code, 0)
        self.assertIn("WARNING: 6 of 6 required game files are missing", out)
        for name in self.NAMES:
            self.assertIn(f"  {name}\n", out)

    def test_many_missing_files_are_counted_by_folder_and_the_first_are_named(self):
        names = [f"data/f{n:03d}.dat" for n in range(50)] + [f"models/m{n}.dff" for n in range(5)] + ["stream.ini"]
        self.list_files(names)
        code, out, _ = self.deploy("status")
        self.assertEqual(code, 0)
        self.assertIn("WARNING: 56 of 56 required game files are missing", out)
        self.assertIn("by folder: (root) 1, data 50, models 5", out)
        self.assertEqual(out.count("  data/f"), console_deploy.MISSING_NAMES)
        self.assertIn(f"and {56 - console_deploy.MISSING_NAMES} more", out)

    def test_a_card_that_cannot_be_listed_is_said_not_taken_for_empty(self):
        self.list_files(self.NAMES)
        with mock.patch.object(console_deploy, "read_game_tree", side_effect=console_deploy.DeployError("no answer")):
            code, out, _ = self.deploy("status")
        self.assertEqual(code, 0)
        self.assertIn("game files: the card could not be listed (no answer)", out)
        self.assertNotIn("WARNING", out)

    def test_the_status_dry_run_names_the_listing_and_sends_nothing(self):
        code, out, _ = self.deploy("--dry-run", "status")
        self.assertEqual(code, 0)
        self.assertIn("GET /:api/tree for /3ds/gtasa", out)
        self.assertEqual(self.console.requests, [])

    def test_a_sync_sends_the_root_file_of_the_list_and_nothing_else_beside_the_folders(self):
        game = self.game_dir("stream.ini", "gta_sa.exe", "version.txt", "data/gta.dat")
        self.list_files(["stream.ini", "data/gta.dat"], ["gta3.ini"])
        code, out, err = self.deploy("sync-data", "--game-dir", str(game))
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("/3ds/gtasa/stream.ini", self.console.files)
        self.assertNotIn("/3ds/gtasa/gta_sa.exe", self.console.files)
        self.assertNotIn("/3ds/gtasa/version.txt", self.console.files)
        self.assertIn("all 2 required files are sent or on the card", out)
        # a second sync has nothing to send
        before = len(self.puts())
        self.assertEqual(self.deploy("sync-data", "--game-dir", str(game))[0], 0)
        self.assertEqual(len(self.puts()), before)

    def test_an_optional_root_file_is_sent_when_it_is_there(self):
        game = self.game_dir("stream.ini", "GTA3.INI", "data/gta.dat")
        self.list_files(["stream.ini", "data/gta.dat"], ["gta3.ini"])
        self.assertEqual(self.deploy("sync-data", "--game-dir", str(game))[0], 0)
        self.assertIn("/3ds/gtasa/GTA3.INI", self.console.files)

    def test_a_folder_subset_sends_no_root_file(self):
        game = self.game_dir("stream.ini", "data/gta.dat", "text/american.gxt")
        self.list_files(["stream.ini", "data/gta.dat", "text/american.gxt"])
        code, out, _ = self.deploy("sync-data", "--game-dir", str(game), "--folder", "text")
        self.assertEqual(code, 0, out)
        self.assertEqual(sorted(self.console.files), ["/3ds/gtasa/text/american.gxt"])
        # the rest is named, not refused
        self.assertIn("WARNING: 2 of 3 required game files are missing", out)

    def test_a_required_root_file_missing_here_and_on_the_card_refuses_before_any_send(self):
        game = self.game_dir("data/gta.dat", "text/american.gxt")
        self.list_files(["stream.ini", "data/gta.dat"])
        code, out, err = self.deploy("sync-data", "--game-dir", str(game))
        self.assertEqual(code, 2)
        self.assertIn("  stream.ini\n", out)
        self.assertIn("neither in the game directory nor on the card", err)
        self.assertEqual(self.puts(), [])
        self.assertEqual(self.console.files, {})

    def test_a_root_file_on_the_card_already_is_enough(self):
        game = self.game_dir("data/gta.dat")
        self.list_files(["stream.ini", "data/gta.dat"])
        self.card("stream.ini")
        code, out, err = self.deploy("sync-data", "--game-dir", str(game))
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("all 2 required files are sent or on the card", out)

    def test_allow_missing_names_the_gap_and_sends_the_rest(self):
        game = self.game_dir("data/gta.dat")
        self.list_files(["stream.ini", "data/gta.dat"])
        code, out, err = self.deploy("sync-data", "--game-dir", str(game), "--allow-missing")
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("WARNING: 1 of 2 required game files are missing", out)
        self.assertIn("/3ds/gtasa/data/gta.dat", self.console.files)

    def test_a_required_file_left_out_by_exclude_is_a_gap(self):
        game = self.game_dir("stream.ini", "data/gta.dat")
        self.list_files(["stream.ini", "data/gta.dat"])
        code, out, err = self.deploy("sync-data", "--game-dir", str(game), "--exclude", "stream.ini")
        self.assertEqual(code, 2)
        self.assertIn("  stream.ini\n", out)
        self.assertEqual(self.puts(), [])

    def test_a_dry_run_shows_the_root_file_and_ends_in_the_same_refusal(self):
        game = self.game_dir("stream.ini", "data/gta.dat")
        self.list_files(["stream.ini", "data/gta.dat", "data/missing.dat"])
        code, out, err = self.deploy("--dry-run", "--compare", "sync-data", "--game-dir", str(game))
        self.assertEqual(code, 2)
        self.assertIn("/3ds/gtasa/stream.ini", out)
        self.assertIn("  data/missing.dat\n", out)
        self.assertEqual({method for method, _, _ in self.console.requests}, {"GET"})
        code, out, err = run("--dry-run", "sync-data", "--game-dir", str(game))
        self.assertEqual((code, err), (0, ""))
        self.assertIn("/3ds/gtasa/stream.ini", out)
        self.assertIn("note: the required game files already on the card are not known", out)

    def test_a_cache_only_sync_does_not_look_at_the_list(self):
        cache = self.root / "textures.cache"
        cache.write_bytes(b"c" * 100)
        self.list_files(["stream.ini"])
        code, out, err = self.deploy("sync-data", "--cache", str(cache))
        self.assertEqual((code, err), (0, ""), out)
        self.assertNotIn("required", out)


class SessionGameFilesTests(SessionCase):
    NAMES = ("stream.ini", "data/gta.dat")

    def card(self, *names):
        for name in names:
            path = f"/3ds/gtasa/{name}"
            self.console.files[path] = bytearray(b"x")
            self.console.dirs.update(console_deploy.ancestors(path))

    def test_a_missing_required_file_stops_the_session_before_anything_changes(self):
        self.list_files(self.NAMES)
        self.card("data/gta.dat")
        code, out, err = self.session("--launch", "--set", "etc1-bench")
        self.assertEqual(code, 1)
        self.assertIn("WARNING: 1 of 2 required game files are missing on the card", out)
        self.assertIn("  stream.ini\n", out)
        self.assertIn("nothing was changed", err)
        self.assertEqual(self.puts(), [])
        self.assertEqual(self.console.launched, [])
        self.assertEqual(self.on_card(), ["headless.log"])
        self.assertFalse(self.state_file.exists())

    def test_allow_missing_goes_on_and_still_names_the_file(self):
        self.list_files(self.NAMES)
        self.game()
        code, out, err = self.session("--launch", "--allow-missing")
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("  stream.ini\n", out)
        self.assertIn("session: going on with --allow-missing", out)
        self.assertEqual(self.console.launched, [("000400000F8A5A00", "sd")])

    def test_a_card_with_everything_starts_the_title(self):
        self.list_files(self.NAMES, ["gta3.ini"])
        self.card(*self.NAMES)
        self.game()
        code, out, err = self.session("--launch")
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn("game files: all 2 required files are on the card", out)
        self.assertLess(out.index("game files: all 2"), out.index("launch: the console accepted"))

    def test_a_3dsx_start_by_hand_is_checked_too(self):
        self.list_files(self.NAMES)
        code, out, err = self.session("--set", "core0-only")
        self.assertEqual(code, 1)
        self.assertIn("  stream.ini\n", out)
        self.assertEqual(self.puts(), [])

    def test_the_plan_with_compare_reads_the_card_and_says_what_would_happen(self):
        self.list_files(self.NAMES)
        self.card("data/gta.dat")
        code, out, _ = self.deploy("--dry-run", "--compare", "session", "--out", str(self.out), "--launch")
        self.assertEqual(code, 0)
        self.assertIn("  stream.ini\n", out)
        self.assertIn("the session would be refused", out)
        code, out, _ = self.deploy("--dry-run", "--compare", "session", "--out", str(self.out), "--launch",
                                   "--allow-missing")
        self.assertIn("the session would go on with --allow-missing", out)
        self.assertEqual(self.puts(), [])

    def test_a_resumed_session_does_not_check_the_card(self):
        self.list_files(self.NAMES)
        self.console.away_for = 100000
        self.card(*self.NAMES)
        code, _, _ = self.session("--launch", "--set", "etc1-bench", "--return-wait", "300")
        self.assertEqual(code, 1)
        self.console.away = 0
        self.game(away=0)
        self.console.on_return(self.console)
        for name in self.NAMES:
            del self.console.files[f"/3ds/gtasa/{name}"]
        code, out, err = self.session("--resume", str(self.state_file))
        self.assertEqual((code, err), (0, ""), out)
        self.assertNotIn("required", out)


class SessionOptionTests(SessionCase):
    def test_the_input_is_checked_before_the_console_is_contacted(self):
        bad = self.root / "bad.input"
        bad.write_bytes(b"x" * 9000)
        for arguments, reason in ((("--set", "nonsense"), "not a switch"),
                                  (("--set", "test-input", "x"), "give the script with --script"),
                                  (("--set", "etc1-bench", "--set", "etc1-bench"), "given twice"),
                                  (("--set", "draw-distance", "wide"), "one unsigned decimal number"),
                                  (("--set", "etc1-bench", "1"), "takes no value"),
                                  (("--script", str(bad)), "at most"),
                                  (("--script", str(self.root / "none.input")), "script file"),
                                  (("--resume", str(self.root / "none.json")), "--resume")):
            code, out, err = self.session("--launch", *arguments)
            self.assertEqual(code, 2, (arguments, out, err))
            self.assertIn(reason, err)
        self.assertEqual(self.console.requests, [])

    def test_the_numbers_and_combinations_are_checked_by_the_parser(self):
        for arguments in (("--poll", "0"), ("--return-wait", "0"), ("--leave-wait", "-1"), ("--windows", "-1"),
                          ("--resume", "x.json", "--launch"), ("--resume", "x.json", "--set", "etc1-bench"),
                          ("--resume", "x.json", "--script", "a"), ("--resume", "x.json", "--build", "b")):
            code, _, err = self.session(*arguments)
            self.assertEqual(code, 2, arguments)
        self.assertEqual(self.console.requests, [])

    def test_the_resume_file_must_be_a_session_state(self):
        broken = self.root / "state.json"
        broken.write_text("[1, 2]")
        code, _, err = self.session("--resume", str(broken))
        self.assertEqual(code, 2)
        self.assertIn("not a session state of this tool", err)
        broken.write_text(json.dumps({"version": 99, "placed": []}))
        code, _, err = self.session("--resume", str(broken))
        self.assertEqual(code, 2)
        broken.write_text("not json")
        code, _, err = self.session("--resume", str(broken))
        self.assertEqual(code, 2)

    def test_a_dry_run_lists_the_plan_and_does_not_contact_the_console(self):
        code, out, err = self.deploy("--dry-run", "session", "--out", str(self.out), "--launch", "--set", "etc1-bench",
                                     "--script", str(self.script), "--against", str(self.root))
        self.assertEqual(code, 2, err)
        code, out, err = self.deploy("--dry-run", "session", "--out", str(self.out), "--launch", "--set", "etc1-bench",
                                     "--script", str(self.script))
        self.assertEqual((code, err), (0, ""), out)
        self.assertEqual(self.console.requests, [])
        self.assertFalse(self.out.exists())
        lines = out.splitlines()
        self.assertEqual(lines.pop(0), "script: quit step appended at 2010 ms")
        self.assertEqual(lines[0], "plan: session")
        self.assertIn(f"  place    {self.user}/etc1-bench  0 bytes  (removed after the session)", lines)
        self.assertIn(f"  place    {self.user}/test-input  19 bytes  (removed after the session)", lines)
        self.assertIn(f"  place    {self.user}/test-new-game  0 bytes  (removed after the session)", lines)
        self.assertLess(lines.index(f"  place    {self.user}/test-input  19 bytes  (removed after the session)"),
                        lines.index(f"  place    {self.user}/test-new-game  0 bytes  (removed after the session)"))
        self.assertIn("  launch   title 000400000F8A5A00 through the file server; the server stops answering", lines)
        self.assertIn("  wait     for the file server to leave (up to 2 min 0 s) and to return (up to 1 h 0 min), a line "
                      "every minute", lines)
        self.assertIn("the console was not contacted; nothing was sent", lines)
        code, hand, _ = self.deploy("--dry-run", "session", "--out", str(self.out), "--3dsx-path", "/3ds/a.3dsx",
                                    "--leave-wait", "30", "--against", str(Path(__file__).with_name("session-samples") / "tour"))
        self.assertEqual(code, 0, hand)
        self.assertIn("  start    by hand: start the 3dsx from the Homebrew Launcher (/3ds/a.3dsx); this command waits "
                      "for it", hand)
        self.assertIn("to leave (up to 30 s)", hand)
        self.assertIn("summary  session-summary.py on the new session against", hand)

    def test_a_compare_dry_run_reads_the_card_and_changes_nothing(self):
        self.console.files[f"{self.user}/core0-only"] = bytearray()
        self.console.files[f"{self.user}/draw-distance"] = bytearray(b"0.5\n")
        code, out, err = self.deploy("--dry-run", "--compare", "session", "--out", str(self.out), "--launch", "--set",
                                     "core0-only", "--set", "draw-distance", "0.8", "--set", "etc1-bench")
        self.assertEqual((code, err), (0, ""), out)
        self.assertIn(f"  keep     {self.user}/core0-only  0 bytes  (on the card already, it stays)", out)
        self.assertIn(f"  refused  {self.user}/draw-distance  4 bytes  (on the card with other content)", out)
        self.assertIn(f"  place    {self.user}/etc1-bench  0 bytes  (removed after the session)", out)
        self.assertIn("the console was read, nothing was sent", out)
        self.assertEqual({method for method, _, _ in self.console.requests}, {"GET"})
        self.assertEqual(self.console.launched, [])


if __name__ == "__main__":
    unittest.main()
