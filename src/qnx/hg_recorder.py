#!/usr/bin/env python3
"""hg_recorder.py - I am the car's evidence recorder, running on QNX.

I sit beside the guard, never in its way. I listen to everything the car
says through hg_gateway, and I do three quiet jobs:

  1. I sign every alert with HMAC-SHA256, so the insurer and the police can
     prove later that it really came from this car and was not changed.
  2. I keep the evidence in SQLite on the car's own disk: every alert,
     every mode change and the best evidence seen so far.
  3. I write the important moments to slogger2, QNX's system log, so
     anyone with `slog2info` can watch the hijack unfold.
  4. When the car has stopped, I write the full incident report: why the
     car knew, the timeline, the evidence and every signed alert. It goes
     to the owner, the insurer and the tracker by WhatsApp and email, and
     the owner takes it to the police to open a case.

I am not on the safety path. If I crash, or someone kills me, the C guard
keeps going and the car still stops safely. QNX keeps us in separate
processes, so my bad day can never become the owner's bad day.

    python3 hg_recorder.py                     run beside hg_gateway
    python3 hg_recorder.py --verify            check every stored signature
    python3 hg_recorder.py --report            print the latest incident report
    python3 hg_recorder.py --gateway HOST:PORT --data DIR --port 7071

The dashboard bridge connects to my port (7071) to show signatures, the
evidence count and whether I am alive.
"""
import argparse
import ctypes
import ctypes.util
import hashlib
import hmac
import json
import os
import socket
import sqlite3
import sys
import threading
import time

DEFAULT_DATA = "/data/var/hijackguard"
KEY_BYTES = 32


# ---- slogger2 ---------------------------------------------------------------

class Slog2:
    """I am the voice that writes into QNX's system log.

    On QNX I load libslog2 and register a buffer called "hg_recorder".
    Anywhere else (a PC test run) I quietly fall back to printing.
    """
    CRITICAL, WARNING, NOTICE, INFO = 1, 3, 4, 5

    class _BufCfg(ctypes.Structure):
        _fields_ = [("buffer_name", ctypes.c_char_p), ("num_pages", ctypes.c_int)]

    class _SetCfg(ctypes.Structure):
        pass

    _SetCfg._fields_ = [("num_buffers", ctypes.c_int),
                        ("buffer_set_name", ctypes.c_char_p),
                        ("verbosity_level", ctypes.c_uint8),
                        ("buffer_config", _BufCfg * 4),
                        ("max_retries", ctypes.c_uint32)]

    def __init__(self):
        self.lib = None
        self.handle = ctypes.c_void_p()
        self._keep = []   # ctypes strings must outlive the registration
        try:
            self.lib = ctypes.CDLL("libslog2.so.1")
        except OSError:
            return
        name = b"hg_recorder"
        self._keep.append(name)
        cfg = self._SetCfg()
        cfg.num_buffers = 1
        cfg.buffer_set_name = name
        cfg.verbosity_level = self.INFO
        cfg.buffer_config[0].buffer_name = name
        cfg.buffer_config[0].num_pages = 8
        cfg.max_retries = 0
        self.lib.slog2_register.argtypes = [ctypes.POINTER(self._SetCfg),
                                            ctypes.POINTER(ctypes.c_void_p),
                                            ctypes.c_uint32]
        self.lib.slog2c.argtypes = [ctypes.c_void_p, ctypes.c_uint16,
                                    ctypes.c_uint8, ctypes.c_char_p]
        if self.lib.slog2_register(ctypes.byref(cfg), ctypes.byref(self.handle), 0) != 0:
            self.lib = None

    @property
    def real(self):
        return self.lib is not None

    def log(self, severity, text):
        if self.lib is not None:
            self.lib.slog2c(self.handle, 0, severity, text.encode("utf-8", "replace"))
        print(f"hg_recorder: {text}", flush=True)


# ---- the signing key -----------------------------------------------------

def load_key(data_dir):
    """I keep the car's secret signing key next to the evidence.

    The first time I run I make a fresh random key and lock it so only my
    user can read it. In a real car this key would live in the secure chip,
    the same one that guards the fingerprint template.
    """
    path = os.path.join(data_dir, "hmac.key")
    if not os.path.exists(path):
        fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
        with os.fdopen(fd, "wb") as f:
            f.write(os.urandom(KEY_BYTES))
    with open(path, "rb") as f:
        key = f.read()
    if len(key) != KEY_BYTES:
        raise SystemExit(f"hg_recorder: {path} is damaged; move it away to make a new key")
    return key


def canonical(obj):
    """I write an alert the same way every time, so its signature is stable."""
    return json.dumps(obj, sort_keys=True, separators=(",", ":"), ensure_ascii=True)


def sign(key, payload):
    return hmac.new(key, payload.encode("ascii"), hashlib.sha256).hexdigest()


# ---- the evidence store --------------------------------------------------

SCHEMA = """
CREATE TABLE IF NOT EXISTS alerts (
    id INTEGER PRIMARY KEY, car_t REAL, kind TEXT, sev TEXT, status TEXT,
    recipients TEXT, lat REAL, lon REAL, payload TEXT, sig TEXT, saved_at REAL);
CREATE TABLE IF NOT EXISTS events (
    id INTEGER PRIMARY KEY, car_t REAL, ev TEXT, detail TEXT, saved_at REAL);
CREATE TABLE IF NOT EXISTS evidence (
    id INTEGER PRIMARY KEY, car_t REAL, mode TEXT, outside_people INTEGER,
    outside_faces INTEGER, masked INTEGER, cabin_faces INTEGER, audio_s INTEGER,
    plate TEXT, car_colour TEXT, clothing TEXT, lat REAL, lon REAL, saved_at REAL);
"""


class Store:
    """I am the car's evidence locker: SQLite on the car's own disk."""

    def __init__(self, data_dir):
        self.db = sqlite3.connect(os.path.join(data_dir, "evidence.db"))
        self.db.executescript(SCHEMA)
        self.db.commit()

    def rows(self):
        c = self.db.cursor()
        return sum(c.execute(f"SELECT COUNT(*) FROM {t}").fetchone()[0]
                   for t in ("alerts", "events", "evidence"))

    def add_alert(self, m, payload, sig):
        self.db.execute(
            "INSERT INTO alerts (car_t, kind, sev, status, recipients, lat, lon,"
            " payload, sig, saved_at) VALUES (?,?,?,?,?,?,?,?,?,?)",
            (m.get("raised"), m.get("kind"), m.get("sev"), m.get("status"),
             ",".join(m.get("to", [])), m.get("lat"), m.get("lon"), payload, sig,
             time.time()))
        self.db.commit()

    def add_event(self, m, detail):
        self.db.execute("INSERT INTO events (car_t, ev, detail, saved_at) VALUES (?,?,?,?)",
                        (m.get("t"), m.get("ev"), detail, time.time()))
        self.db.commit()

    def alerts(self):
        return [{"kind": k, "raised": t, "to": (to or "").split(","), "sig": sig}
                for k, t, to, sig in self.db.execute(
                    "SELECT kind, car_t, recipients, sig FROM alerts"
                    " WHERE kind != 'LOCATION' ORDER BY id")]

    def timeline(self):
        return [{"t": t, "what": d} for t, d in self.db.execute(
            "SELECT car_t, detail FROM events ORDER BY id")]

    def add_evidence(self, state):
        e = state.get("evidence") or {}
        self.db.execute(
            "INSERT INTO evidence (car_t, mode, outside_people, outside_faces, masked,"
            " cabin_faces, audio_s, plate, car_colour, clothing, lat, lon, saved_at)"
            " VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?)",
            (state.get("t"), state.get("mode"), e.get("outside_people"),
             e.get("outside_faces"), e.get("masked"), e.get("cabin_faces"),
             e.get("audio_s"), e.get("plate"), e.get("car_colour"), e.get("clothing"),
             state.get("lat"), state.get("lon"), time.time()))
        self.db.commit()


# ---- telling the dashboard -----------------------------------------------

class Announcer:
    """I let the dashboard bridge listen to me on my own port."""

    def __init__(self, port):
        self.clients = []
        self.lock = threading.Lock()
        self.srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self.srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.srv.bind(("0.0.0.0", port))
        self.srv.listen(4)
        self.hello = None
        threading.Thread(target=self._accept, daemon=True).start()

    def _accept(self):
        while True:
            c, _ = self.srv.accept()
            c.settimeout(2)
            with self.lock:
                if self.hello:
                    try:
                        c.sendall(self.hello)
                    except OSError:
                        c.close()
                        continue
                self.clients.append(c)

    def say(self, obj, remember=False):
        line = (json.dumps(obj, separators=(",", ":")) + "\n").encode("utf-8")
        with self.lock:
            if remember:
                self.hello = line
            for c in list(self.clients):
                try:
                    c.sendall(line)
                except OSError:
                    c.close()
                    self.clients.remove(c)


# ---- the recorder --------------------------------------------------------

class Recorder:
    def __init__(self, args):
        os.makedirs(args.data, exist_ok=True)
        self.data = args.data
        self.key = load_key(args.data)
        self.store = Store(args.data)
        self.slog = Slog2()
        self.out = Announcer(args.port)
        self.gateway = args.gateway
        self.last_mode = None
        self.key_id = hashlib.sha256(self.key).hexdigest()[:8]
        self.signed = 0

    def status(self, state):
        self.out.say({"t": 0, "ev": "recorder", "status": state,
                      "key_id": self.key_id, "rows": self.store.rows(),
                      "slog2": self.slog.real, "pid": os.getpid()},
                     remember=(state == "online"))

    def on_alert(self, m):
        # I keep only the facts of the alert, then seal them.
        fact = {k: m[k] for k in ("raised", "kind", "sev", "text", "to", "lat", "lon",
                                  "why", "channels", "evidence") if k in m}
        payload = canonical(fact)
        sig = sign(self.key, payload)
        self.store.add_alert(m, payload, sig)
        self.signed += 1
        if m.get("kind") != "LOCATION":
            sev = Slog2.CRITICAL if m.get("sev") == "CRITICAL" else Slog2.WARNING
            self.slog.log(sev, f"ALERT {m.get('kind')} at t={m.get('raised')}s "
                               f"-> {','.join(m.get('to', []))} [{m.get('status')}] "
                               f"sig={sig[:16]}")
        self.out.say({"t": m.get("t", 0), "ev": "signed", "kind": m.get("kind"),
                      "raised": m.get("raised"), "sig": sig, "alg": "HMAC-SHA256",
                      "key_id": self.key_id, "rows": self.store.rows()})
        if m.get("kind") == "INCIDENT_REPORT":
            self.write_report(m)

    def write_report(self, m):
        """The car has stopped: I put the whole story in one sealed report."""
        folder = os.path.join(self.data, "reports")
        os.makedirs(folder, exist_ok=True)
        n = len([f for f in os.listdir(folder) if f.endswith(".json")]) + 1
        report = {
            "case": f"HG-{self.key_id}-{n:04d}",
            "car_t": m.get("raised"),
            "why": m.get("why", []),
            "where": {"lat": m.get("lat"), "lon": m.get("lon")},
            "evidence": m.get("evidence", {}),
            "timeline": self.store.timeline(),
            "alerts": self.store.alerts(),
            "sent_to": m.get("to", []),
            "channels": m.get("channels", []),
            "key_id": self.key_id,
            "alg": "HMAC-SHA256",
        }
        report["sig"] = sign(self.key, canonical(report))
        base = os.path.join(folder, f"incident-{n:04d}")
        with open(base + ".json", "w", encoding="utf-8") as f:
            json.dump(report, f, indent=1)
        with open(base + ".txt", "w", encoding="utf-8") as f:
            f.write(message(report))
        self.slog.log(Slog2.CRITICAL, f"INCIDENT REPORT {report['case']} -> "
                                      f"{','.join(report['sent_to'])} by "
                                      f"{' and '.join(report['channels'])}")
        self.out.say({"t": m.get("t", 0), "ev": "report", "case": report["case"],
                      "why": report["why"], "channels": report["channels"],
                      "sent_to": report["sent_to"], "sig": report["sig"]})

    def on_mode(self, m):
        detail = f"{m.get('from')} -> {m.get('to')} ({m.get('reason')})"
        self.store.add_event(m, detail)
        sev = Slog2.CRITICAL if m.get("to") in ("SAFE_STOP", "IMMOBILISED") else Slog2.NOTICE
        self.slog.log(sev, f"MODE {detail} at t={m.get('t')}s")
        self.out.say({"t": m.get("t", 0), "ev": "stored", "what": "mode",
                      "rows": self.store.rows()})

    def on_state(self, m):
        # I save the evidence each time the guard changes its mind, not every
        # 100 ms: the moments that matter, without filling the disk.
        if m.get("mode") != self.last_mode:
            self.last_mode = m.get("mode")
            self.store.add_evidence(m)
            self.out.say({"t": m.get("t", 0), "ev": "stored", "what": "evidence",
                          "rows": self.store.rows()})

    def handle(self, m):
        ev = m.get("ev")
        if ev == "alert" and m.get("kind"):
            self.on_alert(m)
        elif ev == "mode":
            self.on_mode(m)
        elif ev == "state":
            self.on_state(m)
        elif ev in ("announce", "spray", "boxin_warning", "violation"):
            self.store.add_event(m, m.get("text") or m.get("why") or ev)
            if ev == "violation":
                self.slog.log(Slog2.CRITICAL, f"SAFETY RULE BROKEN: {m.get('why')}")
        elif ev == "hello":
            self.last_mode = None
            self.slog.log(Slog2.INFO, f"car (re)started on {m.get('platform')}")

    def run(self):
        host, port = self.gateway.rsplit(":", 1)
        self.slog.log(Slog2.NOTICE, f"recorder up, key {self.key_id}, "
                                    f"slogger2={'yes' if self.slog.real else 'no'}")
        self.status("online")
        while True:
            try:
                with socket.create_connection((host, int(port)), timeout=5) as s:
                    s.settimeout(None)
                    self.slog.log(Slog2.INFO, f"listening to the car at {self.gateway}")
                    buf = b""
                    while True:
                        data = s.recv(65536)
                        if not data:
                            break
                        buf += data
                        while b"\n" in buf:
                            raw, buf = buf.split(b"\n", 1)
                            try:
                                self.handle(json.loads(raw))
                            except (ValueError, sqlite3.Error) as e:
                                self.slog.log(Slog2.WARNING, f"skipped a line: {e}")
            except OSError as e:
                self.slog.log(Slog2.WARNING, f"car not reachable ({e}); retrying")
            time.sleep(2)


# ---- the report the owner reads -------------------------------------------

def message(r):
    """The WhatsApp/email text: short, plain, and enough for a police case."""
    e = r.get("evidence", {})
    where = r.get("where", {})
    lines = [
        f"HijackGuard incident report {r['case']}",
        "",
        "Your car was hijacked. It has been stopped safely, far from you, "
        "and immobilised. The doors are unlocked.",
    ]
    if where.get("lat") is not None:
        lines.append(f"Where it stopped: https://maps.google.com/?q={where['lat']},{where['lon']}")
    lines += [
        "",
        "Why the car knew: " + ", ".join(r.get("why", [])) + ".",
        "",
        "Evidence: "
        f"{e.get('outside_faces', 0)} face(s) outside, {e.get('masked', 0)} in balaclavas, "
        f"{e.get('armed', 0)} armed; {e.get('cabin_faces', 0)} face images in the cabin; "
        f"{e.get('audio_s', 0)} s of cabin audio; getaway car "
        f"{(e.get('plate') or 'not read')} {e.get('car_colour') or ''}".rstrip() + "; "
        f"clothing: {e.get('clothing') or 'not seen'}.",
        "",
        "Timeline:",
    ]
    lines += [f"  {t['t']:>6}s  {t['what']}" for t in r.get("timeline", []) if t.get("t") is not None]
    lines += [
        "",
        f"Sent to you, your insurer and your tracker by {' and '.join(r.get('channels', []))}.",
        f"Every alert in this report is signed ({r['alg']}, key {r['key_id']}).",
        "Take this report to the police to open a case.",
    ]
    return "\n".join(lines) + "\n"


def latest_report(data_dir):
    folder = os.path.join(data_dir, "reports")
    names = sorted(f for f in os.listdir(folder) if f.endswith(".txt")) if os.path.isdir(folder) else []
    if not names:
        print("No incident report yet.")
        return 1
    with open(os.path.join(folder, names[-1]), encoding="utf-8") as f:
        print(f.read(), end="")
    return 0


# ---- checking the locker -------------------------------------------------

def verify(data_dir):
    """I re-check every stored alert. One changed byte and I will say so."""
    key = load_key(data_dir)
    db = sqlite3.connect(os.path.join(data_dir, "evidence.db"))
    good = bad = 0
    for row_id, kind, payload, sig in db.execute(
            "SELECT id, kind, payload, sig FROM alerts ORDER BY id"):
        if hmac.compare_digest(sign(key, payload), sig):
            good += 1
        else:
            bad += 1
            print(f"  TAMPERED: alert #{row_id} ({kind})")
    print(f"{good} alert(s) verified, {bad} tampered")
    return 0 if bad == 0 else 1


def main():
    ap = argparse.ArgumentParser(description="HijackGuard evidence recorder")
    ap.add_argument("--gateway", default="127.0.0.1:7070")
    ap.add_argument("--data", default=DEFAULT_DATA)
    ap.add_argument("--port", type=int, default=7071)
    ap.add_argument("--verify", action="store_true")
    ap.add_argument("--report", action="store_true", help="print the latest incident report")
    args = ap.parse_args()
    if args.verify:
        sys.exit(verify(args.data))
    if args.report:
        sys.exit(latest_report(args.data))
    try:
        Recorder(args).run()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
