#!/usr/bin/env python3
"""PulseGuard host watchdog (measured, not simulated numbers).

Runs the same supervision logic as the QNX target on the host:
worker threads heartbeat into shared state, a scanner thread checks
deadlines every 50 ms, a missed heartbeat is detected, the worker is
respawned, and both latencies are measured with time.monotonic().
It serves the identical JSON shape the QNX target serves from
pulseguard.c, so the host CLI works unchanged against either.

Endpoints:
  GET /status           -> full state JSON
  GET /kill/<worker>    -> stop that worker's heartbeats (demo crash);
                           the watchdog detects and respawns it
"""
import json
import threading
import time
from http.server import BaseHTTPRequestHandler, HTTPServer

WORKERS = [("sensor-reader", 0.100), ("control-loop", 0.100), ("telemetry", 0.200)]
SCAN_S = 0.050
DEADLINE_FACTOR = 3  # missed if silent for 3 heartbeat periods


class Worker:
    def __init__(self, name, period_s):
        self.name = name
        self.period_s = period_s
        self.deadline_s = period_s * DEADLINE_FACTOR
        self.heartbeats = 0
        self.last_beat = time.monotonic()
        self.jitter_ms = []
        self.restarts = 0
        self.alive = True
        self.thread = None
        self.skip_jitter = True

    def run(self):
        next_beat = time.monotonic()
        while self.alive:
            now = time.monotonic()
            gap_ms = (now - self.last_beat) * 1000.0
            if self.heartbeats and not self.skip_jitter:
                self.jitter_ms = (self.jitter_ms + [abs(gap_ms - self.period_s * 1000.0)])[-120:]
            self.skip_jitter = False
            self.heartbeats += 1
            self.last_beat = now
            next_beat += self.period_s
            time.sleep(max(0.0, next_beat - time.monotonic()))

    def start(self):
        self.alive = True
        self.skip_jitter = True
        self.last_beat = time.monotonic()
        self.thread = threading.Thread(target=self.run, daemon=True)
        self.thread.start()


class Watchdog:
    def __init__(self):
        self.lock = threading.Lock()
        self.start = time.monotonic()
        self.workers = {name: Worker(name, period) for name, period in WORKERS}
        self.restart_log = []
        for w in self.workers.values():
            w.start()
        threading.Thread(target=self.scan, daemon=True).start()

    def scan(self):
        while True:
            time.sleep(SCAN_S)
            now = time.monotonic()
            with self.lock:
                for w in self.workers.values():
                    age_s = now - w.last_beat
                    if age_s > w.deadline_s:
                        t0 = time.monotonic()
                        w.alive = False
                        if w.thread:
                            w.thread.join(timeout=1.0)
                        w.start()
                        restart_ms = (time.monotonic() - t0) * 1000.0
                        w.restarts += 1
                        self.restart_log.append({
                            "worker": w.name,
                            "detected_after_ms": round(age_s * 1000.0),
                            "restarted_in_ms": round(restart_ms, 1),
                            "at_s": round(now - self.start, 1),
                        })

    def kill(self, name):
        with self.lock:
            w = self.workers.get(name)
            if w and w.alive:
                w.alive = False  # heartbeats stop; watchdog must notice
                return True
            return False

    def status(self):
        now = time.monotonic()
        with self.lock:
            workers = []
            for w in self.workers.values():
                j = w.jitter_ms
                workers.append({
                    "name": w.name,
                    "state": "running" if w.alive else "missed-heartbeat",
                    "heartbeats": w.heartbeats,
                    "last_beat_age_ms": round((now - w.last_beat) * 1000.0),
                    "jitter_mean_ms": round(sum(j) / len(j), 3) if j else 0.0,
                    "jitter_max_ms": round(max(j), 3) if j else 0.0,
                    "restarts": w.restarts,
                })
            return {
                "service": "pulseguard",
                "target": "host watchdog (measured; QNX 8.0 target serves identical JSON)",
                "uptime_s": round(now - self.start, 1),
                "workers": workers,
                "restart_log": self.restart_log[-10:],
            }


WD = Watchdog()


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_GET(self):
        if self.path == "/status":
            body = json.dumps(WD.status()).encode()
            code = 200
        elif self.path.startswith("/kill/"):
            name = self.path[len("/kill/"):]
            ok = WD.kill(name)
            body = json.dumps({"killed": name if ok else None}).encode()
            code = 200 if ok else 404
        else:
            body = b"{}"
            code = 404
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.end_headers()
        self.wfile.write(body)


if __name__ == "__main__":
    print("PulseGuard host watchdog on http://127.0.0.1:8765/status")
    HTTPServer(("127.0.0.1", 8765), Handler).serve_forever()
