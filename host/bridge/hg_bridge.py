#!/usr/bin/env python3
"""hg_bridge - show the QNX car on the dashboard.

hg_gateway on QNX speaks plain TCP (command lines in, JSON lines out). A web
browser can't open a raw TCP socket, so I sit in between on your PC and
speak exactly what hg_hostd speaks:

    GET  /         the dashboard (host/dashboard)
    GET  /events   the QNX car's JSON lines as Server-Sent Events
    POST /cmd      one command line, sent on to QNX (needs X-HG: 1)

    python3 host/bridge/hg_bridge.py --qnx 192.168.56.101
    then open http://localhost:8080

Standard library only. I listen on 127.0.0.1 unless told otherwise.
"""
import argparse
import json
import os
import queue
import re
import socket
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

HERE = os.path.dirname(os.path.abspath(__file__))
WEB_DIR = os.path.normpath(os.path.join(HERE, "..", "dashboard"))
TYPES = {".html": "text/html; charset=utf-8",
         ".js": "text/javascript; charset=utf-8",
         ".css": "text/css; charset=utf-8",
         ".svg": "image/svg+xml", ".png": "image/png"}
SAFE_NAME = re.compile(r"^[a-z0-9_-][a-z0-9_.-]*$")
CMD_MAX = 200


class Gateway:
    """One TCP link to hg_gateway, re-made whenever it drops."""

    def __init__(self, host, port):
        self.host, self.port = host, port
        self.sock = None
        self.send_lock = threading.Lock()
        self.subs_lock = threading.Lock()
        self.subs = set()
        self.hello = None          # replayed to every browser that joins
        self.recorder = None       # the recorder's last status, replayed too
        threading.Thread(target=self._run, daemon=True).start()

    def subscribe(self):
        q = queue.Queue(maxsize=2000)
        with self.subs_lock:
            for line in (self.hello, self.recorder):
                if line:
                    q.put_nowait(line)
            self.subs.add(q)
        return q

    def unsubscribe(self, q):
        with self.subs_lock:
            self.subs.discard(q)

    def _publish(self, line):
        with self.subs_lock:
            if '"ev":"hello"' in line:
                self.hello = line
            elif '"ev":"recorder"' in line:
                self.recorder = line
            for q in list(self.subs):
                try:
                    q.put_nowait(line)
                except queue.Full:
                    self.subs.discard(q)   # that browser fell asleep

    def _status(self, text):
        self._publish(json.dumps({"t": 0, "ev": "error", "why": text}))

    def send(self, line):
        with self.send_lock:
            if self.sock is None:
                return False
            try:
                self.sock.sendall((line + "\n").encode("ascii"))
                return True
            except OSError:
                return False

    def _run(self):
        while True:
            try:
                s = socket.create_connection((self.host, self.port), timeout=5)
                s.settimeout(None)
                s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                with self.send_lock:
                    self.sock = s
                print(f"hg_bridge: connected to QNX at {self.host}:{self.port}")
                buf = b""
                while True:
                    data = s.recv(65536)
                    if not data:
                        break
                    buf += data
                    while b"\n" in buf:
                        raw, buf = buf.split(b"\n", 1)
                        line = raw.decode("utf-8", "replace").strip()
                        if line:
                            self._publish(line)
            except OSError as e:
                print(f"hg_bridge: QNX not reachable ({e}); retrying",
                      file=sys.stderr)
            with self.send_lock:
                if self.sock is not None:
                    self.sock.close()
                self.sock = None
            self._status("Lost the QNX car. Reconnecting...")
            time.sleep(2)


class RecorderLink:
    """I listen to hg_recorder.py on QNX and pass its news to the browsers.

    When the recorder disappears (it crashed, or someone killed it to prove
    a point) I say so at once, so the dashboard shows it going offline
    while the car carries on without it.
    """

    def __init__(self, gw, host, port):
        self.gw, self.host, self.port = gw, host, port
        threading.Thread(target=self._run, daemon=True).start()

    def _run(self):
        was_up = False
        while True:
            try:
                with socket.create_connection((self.host, self.port), timeout=5) as s:
                    s.settimeout(None)
                    was_up = True
                    print(f"hg_bridge: recorder connected at {self.host}:{self.port}")
                    buf = b""
                    while True:
                        data = s.recv(65536)
                        if not data:
                            break
                        buf += data
                        while b"\n" in buf:
                            raw, buf = buf.split(b"\n", 1)
                            line = raw.decode("utf-8", "replace").strip()
                            if line:
                                self.gw._publish(line)
            except OSError:
                pass
            if was_up:
                was_up = False
                print("hg_bridge: recorder went offline", file=sys.stderr)
                self.gw._publish(json.dumps(
                    {"t": 0, "ev": "recorder", "status": "offline"},
                    separators=(",", ":")))
            time.sleep(1)


def make_handler(gw):
    class Handler(BaseHTTPRequestHandler):
        server_version = "hg_bridge"

        def log_message(self, fmt, *args):
            pass   # keep the console quiet

        def _reply(self, code, body, ctype="application/json"):
            data = body.encode("utf-8")
            self.send_response(code)
            self.send_header("Content-Type", ctype)
            self.send_header("Content-Length", str(len(data)))
            self.send_header("Cache-Control", "no-store")
            self.send_header("X-Content-Type-Options", "nosniff")
            self.end_headers()
            self.wfile.write(data)

        def do_GET(self):
            path = self.path.split("?", 1)[0]
            if path == "/events":
                return self._events()
            name = "index.html" if path == "/" else path[1:]
            ext = os.path.splitext(name)[1]
            if not SAFE_NAME.match(name) or ".." in name or ext not in TYPES:
                return self._reply(404, "not found\n", "text/plain")
            try:
                with open(os.path.join(WEB_DIR, name), "rb") as f:
                    data = f.read()
            except OSError:
                return self._reply(404, "not found\n", "text/plain")
            self.send_response(200)
            self.send_header("Content-Type", TYPES[ext])
            self.send_header("Content-Length", str(len(data)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(data)

        def _events(self):
            self.send_response(200)
            self.send_header("Content-Type", "text/event-stream")
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            q = gw.subscribe()
            try:
                while True:
                    try:
                        line = q.get(timeout=15)
                        self.wfile.write(f"data: {line}\n\n".encode("utf-8"))
                    except queue.Empty:
                        self.wfile.write(b": keep-alive\n\n")
                    self.wfile.flush()
            except OSError:
                pass
            finally:
                gw.unsubscribe(q)

        def do_POST(self):
            if self.path != "/cmd":
                return self._reply(404, '{"ok":false,"why":"not found"}')
            if self.headers.get("X-HG") != "1":
                return self._reply(403, '{"ok":false,"why":"missing X-HG"}')
            try:
                n = int(self.headers.get("Content-Length", "-1"))
            except ValueError:
                n = -1
            if n < 1 or n > CMD_MAX:
                return self._reply(400, '{"ok":false,"why":"length"}')
            raw = self.rfile.read(n)
            try:
                line = raw.decode("ascii").strip()
            except UnicodeDecodeError:
                return self._reply(400, '{"ok":false,"why":"ASCII only"}')
            if "\n" in line or "\r" in line or not line:
                return self._reply(400, '{"ok":false,"why":"one line"}')
            if not gw.send(line):
                return self._reply(503, '{"ok":false,"why":"QNX not connected"}')
            # QNX checks the command; a rejection comes back as an "error" line.
            return self._reply(200, '{"ok":true}')

    return Handler


def main():
    ap = argparse.ArgumentParser(description="Dashboard bridge to QNX")
    ap.add_argument("--qnx", required=True, help="QNX target address")
    ap.add_argument("--qnx-port", type=int, default=7070)
    ap.add_argument("--recorder-port", type=int, default=7071,
                    help="hg_recorder.py on QNX (0 = don't connect)")
    ap.add_argument("--port", type=int, default=8080)
    ap.add_argument("--addr", default="127.0.0.1")
    args = ap.parse_args()

    gw = Gateway(args.qnx, args.qnx_port)
    if args.recorder_port:
        RecorderLink(gw, args.qnx, args.recorder_port)
    srv = ThreadingHTTPServer((args.addr, args.port), make_handler(gw))
    srv.daemon_threads = True
    print(f"hg_bridge: open http://localhost:{args.port} in your browser")
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
