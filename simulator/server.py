#!/usr/bin/env python3
"""BirdieNet live simulator.

Runs the BirdieNet state machines and protocol against a small museum model and
streams the result to the browser. Standard library only.

    python3 simulator/server.py --port 12000
"""

from __future__ import annotations

import argparse
import json
import math
import os
import random
import signal
import struct
import sys
import threading
import time
from collections import deque
from datetime import datetime, timedelta
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import urlparse

ROOT = os.path.dirname(os.path.abspath(__file__))
STATIC_DIR = os.path.join(ROOT, "static")

# ---------------------------------------------------------------- protocol


def crc16_ccitt(data: bytes) -> int:
    crc = 0xFFFF
    for byte in data:
        crc ^= byte << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def encode_frame(
    packet_type: int,
    src: int,
    dst: int,
    seq: int,
    data1: int,
    data2: int,
    uptime_s: int,
    epoch: int,
) -> bytes:
    body = struct.pack(
        "<HBBBBHhhII",
        0x4843,
        2,
        packet_type,
        src,
        dst,
        seq & 0xFFFF,
        max(-32768, min(32767, int(data1))),
        max(-32768, min(32767, int(data2))),
        uptime_s,
        epoch,
    )
    return body + struct.pack("<H", crc16_ccitt(body))


def legacy_packet(packet_type: int, node: int, count: int) -> bytes:
    """The 2005 4-byte packet: 7-bit fields with odd parity."""

    def parity(value: int) -> int:
        bits = 0
        while value:
            bits ^= value & 1
            value >>= 1
        return bits ^ 1

    def add(value: int) -> int:
        value &= 0x7F
        return value | (parity(value) << 7)

    count &= 0x3FFF
    return bytes(
        [
            add(packet_type),
            add(node),
            add((count & 0x3F80) >> 7),
            add(count & 0x7F),
        ]
    )


def hex_bytes(data: bytes) -> str:
    return " ".join(f"{b:02X}" for b in data)


# ---------------------------------------------------------------- model

QUIET_S = 120
SING_S = 600
SLEEP_S = 1800
BUCKET_S = 30
BUCKET_MAX = 15
CROSS_WINDOW_S = 0.3
CROSS_HOLD_S = 5.0
CORRIDOR_M = 3.0


class DirectionalCounter:
    """Python mirror of hci::DirectionalCounter."""

    def __init__(self) -> None:
        self.state = "no_motion"
        self.count = 0
        self._since = 0.0
        self._last = 0.0

    def reset(self) -> None:
        self.count = 0
        self.state = "no_motion"

    def update(self, a: bool, b: bool, now: float) -> None:
        if now - self._last > 1.0:
            self.state = "no_motion"
        self._last = now

        if self.state == "no_motion":
            if a and not b:
                self.state, self._since = "possible_forward", now
            elif b and not a:
                self.state, self._since = "possible_backward", now
        elif self.state == "possible_forward":
            if now - self._since > CROSS_WINDOW_S:
                self.state = "no_motion"
            elif b:
                self.state, self._since = "forwards", now
        elif self.state == "possible_backward":
            if now - self._since > CROSS_WINDOW_S:
                self.state = "no_motion"
            elif a:
                self.state, self._since = "backwards", now
        elif self.state == "forwards":
            if (not a and not b) or now - self._since > CROSS_HOLD_S:
                if not a and not b:
                    self.count += 1
                self.state = "no_motion"
        elif self.state == "backwards":
            if (not a and not b) or now - self._since > CROSS_HOLD_S:
                if not a and not b:
                    self.count -= 1
                self.state = "no_motion"


class Node:
    def __init__(self, node_id: int, name: str) -> None:
        self.id = node_id
        self.name = name
        self.counter = DirectionalCounter()
        self.visitors: list[dict] = []
        self.in_total = 0
        self.out_total = 0
        self.a = False
        self.b = False
        self.battery_mv = random.randint(3900, 4200)
        self.cross_times: deque[float] = deque(maxlen=600)

    @property
    def occupancy(self) -> int:
        return max(0, self.counter.count)

    @property
    def field_motion(self) -> bool:
        return any(0.2 <= visitor["p"] < 0.8 for visitor in self.visitors)

    def spawn(self, direction: int, speed: float) -> None:
        duration = max(1.2, CORRIDOR_M / max(0.2, speed))
        self.visitors.append({"p": 0.0, "dir": direction, "dur": duration, "speed": speed})

    def step(self, dt: float, now: float) -> None:
        a = b = False
        for visitor in self.visitors:
            visitor["p"] += dt / visitor["dur"]
            p = visitor["p"]
            if visitor["dir"] > 0:
                a |= 0.2 <= p < 0.5
                b |= 0.5 <= p < 0.8
            else:
                b |= 0.2 <= p < 0.5
                a |= 0.5 <= p < 0.8

        self.a, self.b = a, b
        before = self.counter.count
        self.counter.update(a, b, now)
        delta = self.counter.count - before
        if delta > 0:
            self.in_total += delta
            self.cross_times.append(now)
        elif delta < 0:
            self.out_total += -delta
            self.cross_times.append(now)

        remaining = []
        for visitor in self.visitors:
            if visitor["p"] < 1.0:
                remaining.append(visitor)
        self.visitors = remaining
        while self.cross_times and now - self.cross_times[0] > 60.0:
            self.cross_times.popleft()


class Birdie:
    def __init__(self) -> None:
        self.state = "quiet"
        self.no_motion_s = 0.0
        self.song_s = 0.0
        self.sleep_s = 0.0
        self.triggers = 0
        self.bucket_acc = 0
        self.bucket_timer = 0.0
        self.buckets: deque[int] = deque(maxlen=120)
        self.total_buckets = 0
        self.prev_motion = False
        self.forced_motion_until = 0.0
        self.ignore_motion_until = 0.0

    def motion(self, now: float, field_motion: bool) -> bool:
        if now < self.forced_motion_until:
            return True
        if now < self.ignore_motion_until:
            return False
        return field_motion

    def step(self, dt: float, now: float, motion: bool, hour: int) -> list[str]:
        events: list[str] = []
        if motion and not self.prev_motion:
            self.triggers += 1
            self.bucket_acc = min(BUCKET_MAX, self.bucket_acc + 1)
        self.prev_motion = motion

        if self.state == "quiet":
            if motion:
                self.no_motion_s = 0.0
            else:
                self.no_motion_s += dt
            if self.no_motion_s >= QUIET_S:
                self.state = "singing"
                self.song_s = 0.0
                events.append("birdie starts singing after 2 quiet minutes")
        elif self.state == "singing":
            self.song_s += dt
            if motion:
                self.state = "quiet"
                self.no_motion_s = 0.0
                events.append("motion detected, birdie stops singing")
            elif self.song_s >= SING_S:
                self.state = "sleeping"
                self.sleep_s = 0.0
                events.append("birdie sang for 10 minutes and went to sleep")
        elif self.state == "sleeping":
            if motion:
                self.state = "quiet"
                self.no_motion_s = 0.0
                events.append("motion wakes the birdie")
            else:
                self.sleep_s += dt

        self.bucket_timer += dt
        if self.bucket_timer >= BUCKET_S:
            self.bucket_timer -= BUCKET_S
            if 10 <= hour < 17:
                self.buckets.append(min(BUCKET_MAX, self.bucket_acc))
                self.total_buckets += 1
            self.bucket_acc = 0
        return events

    def force_sing(self, now: float) -> None:
        self.state = "singing"
        self.song_s = 0.0
        self.forced_motion_until = 0.0
        self.ignore_motion_until = now + 15.0

    def poke_motion(self, now: float) -> None:
        self.forced_motion_until = now + 2.0
        self.ignore_motion_until = 0.0
        self.no_motion_s = 0.0


class Tempo:
    KEYS = ("slowH", "midH", "fastH", "fastL", "midL", "slowL")

    def __init__(self) -> None:
        self.samples: deque[tuple[float, str]] = deque(maxlen=2000)
        self.report = {key: 0 for key in self.KEYS}
        self.score = 0
        self.band = "slow"

    def step(self, dt: float, now: float, nodes: list[Node]) -> None:
        for node in nodes:
            for visitor in node.visitors:
                if not (0.1 <= visitor["p"] < 0.9):
                    continue
                speed = visitor["speed"]
                if speed < 0.6:
                    bucket = "slowH" if visitor["dir"] > 0 else "slowL"
                elif speed < 1.2:
                    bucket = "midH" if visitor["dir"] > 0 else "midL"
                else:
                    bucket = "fastH" if visitor["dir"] > 0 else "fastL"
                if random.random() < dt * 2.0:
                    self.samples.append((now, bucket))

        # A little ambient PIR noise keeps the display alive in empty moments.
        if random.random() < dt * 0.8:
            self.samples.append((now, random.choice(["slowH", "slowL"])))

        cutoff = now - 30.0
        while self.samples and self.samples[0][0] < cutoff:
            self.samples.popleft()

        counts = {key: 0 for key in self.KEYS}
        for _, bucket in self.samples:
            counts[bucket] += 1
        self.report = counts

        total = sum(counts.values())
        if total:
            weighted = (
                0.4 * (counts["slowH"] + counts["slowL"])
                + 1.2 * (counts["midH"] + counts["midL"])
                + 2.4 * (counts["fastH"] + counts["fastL"])
            )
            self.score = int(max(0, min(100, round(100 * weighted / (2.4 * total)))))
        else:
            self.score = 0
        self.band = "fast" if self.score >= 66 else "medium" if self.score >= 33 else "slow"


class Simulator:
    def __init__(self, seed: int | None = None) -> None:
        self.random = random.Random(seed)
        random.seed(seed)
        self.lock = threading.RLock()
        self.running = True
        self.speed = 10.0
        self.arrival_rate = 5.0  # visitors per simulated minute, per zone
        self.site = "cornell-museum"
        self.start_wall = datetime(2026, 12, 11, 13, 58, 0)
        self.sim_time = 0.0
        self.uptime_s = 0
        self.seq = 0
        self.nodes = [
            Node(1, "Gallery A"),
            Node(2, "Gallery B"),
            Node(3, "Gallery C"),
        ]
        self.birdie = Birdie()
        self.tempo = Tempo()
        self.events: deque[dict] = deque(maxlen=80)
        self.history: deque[dict] = deque(maxlen=240)
        self.last_history = -1.0
        self._stop = threading.Event()
        self._thread = threading.Thread(target=self._run, daemon=True)
        self.log("system", "simulator started; 3 nodes, 1 birdie, 1 tempo indicator")

    # -- lifecycle -------------------------------------------------
    def start(self) -> None:
        self._thread.start()

    def stop(self) -> None:
        self._stop.set()

    def _run(self) -> None:
        last = time.monotonic()
        while not self._stop.is_set():
            now = time.monotonic()
            dt_real = min(now - last, 0.25)
            last = now
            with self.lock:
                if self.running:
                    self._step(dt_real * self.speed)
            time.sleep(0.1)

    # -- simulation ------------------------------------------------
    def clock(self) -> datetime:
        return self.start_wall + timedelta(seconds=self.sim_time)

    def log(self, kind: str, text: str) -> None:
        self.events.appendleft(
            {"t": self.clock().strftime("%H:%M:%S"), "kind": kind, "text": text}
        )

    def _poisson(self, mean: float) -> int:
        if mean <= 0:
            return 0
        limit = math.exp(-mean)
        k = 0
        p = 1.0
        while True:
            p *= random.random()
            if p <= limit:
                return k
            k += 1

    def _step(self, dt: float) -> None:
        # Integrate in 50 ms slices so the 300 ms crossing window is resolved
        # even at 60x simulation speed.
        remaining = dt
        while remaining > 0:
            slice_dt = min(0.05, remaining)
            self._advance(slice_dt)
            remaining -= slice_dt

    def _advance(self, dt: float) -> None:
        if dt <= 0:
            return
        self.sim_time += dt
        self.uptime_s = int(self.sim_time)

        for node in self.nodes:
            mean = self.arrival_rate * dt / 60.0
            arrivals = self._poisson(mean)
            for _ in range(arrivals):
                occupancy = node.occupancy
                p_out = occupancy / (occupancy + 6.0)
                direction = -1 if random.random() < p_out else 1
                roll = random.random()
                if roll < 0.25:
                    speed = random.uniform(0.30, 0.60)
                elif roll < 0.80:
                    speed = random.uniform(0.60, 1.20)
                else:
                    speed = random.uniform(1.20, 2.20)
                node.spawn(direction, speed)
                if random.random() < 0.35:
                    self.log(
                        "cross",
                        f"{node.name}: visitor {'enters' if direction > 0 else 'leaves'} "
                        f"at {speed:.1f} m/s",
                    )
            node.step(dt, self.sim_time)

        motion = self.birdie.motion(self.sim_time, self.nodes[0].field_motion)
        for event in self.birdie.step(dt, self.sim_time, motion, self.clock().hour):
            self.log("birdie", event)

        self.tempo.step(dt, self.sim_time, self.nodes)

        if self.sim_time - self.last_history >= 5.0:
            self.last_history = self.sim_time
            occupancy = sum(node.occupancy for node in self.nodes)
            flow = sum(len(node.cross_times) for node in self.nodes)
            self.history.append(
                {
                    "t": self.clock().strftime("%H:%M:%S"),
                    "occupancy": occupancy,
                    "flow": flow,
                    "tempo": self.tempo.score,
                }
            )

    # -- actions ---------------------------------------------------
    def inject(self, count: int, zone: int | None = None) -> int:
        with self.lock:
            targets = [self.nodes[zone - 1]] if zone and 1 <= zone <= len(self.nodes) else self.nodes
            added = 0
            for _ in range(max(0, min(50, count))):
                node = random.choice(targets)
                node.spawn(1, random.uniform(0.5, 1.8))
                added += 1
            self.log("action", f"injected {added} visitor(s) into {targets[0].name if len(targets) == 1 else 'all zones'}")
            return added

    def discover(self) -> None:
        with self.lock:
            self.log("action", "base station discovery: 3 nodes replied")
            self.seq += 1

    def count_nodes(self) -> None:
        with self.lock:
            total = sum(node.occupancy for node in self.nodes)
            self.log("action", f"base station polled all nodes: {total} people present")
            self.seq += 1

    def reset_nodes(self) -> None:
        with self.lock:
            for node in self.nodes:
                node.counter.reset()
                node.in_total = 0
                node.out_total = 0
                node.visitors.clear()
            self.log("action", "base station reset all node counts")
            self.seq += 1

    def control(self, payload: dict) -> None:
        with self.lock:
            if "running" in payload:
                self.running = bool(payload["running"])
                self.log("action", "simulation " + ("resumed" if self.running else "paused"))
            if "speed" in payload:
                self.speed = max(0.5, min(120.0, float(payload["speed"])))
                self.log("action", f"time scale set to {self.speed:g}x")
            if "arrival_rate" in payload:
                self.arrival_rate = max(0.0, min(60.0, float(payload["arrival_rate"])))
            if payload.get("birdie") == "sing":
                self.birdie.force_sing(self.sim_time)
                self.log("birdie", "birdie forced to sing")
            if payload.get("birdie") == "motion":
                self.birdie.poke_motion(self.sim_time)
                self.log("birdie", "motion injected at the birdie")

    # -- snapshot --------------------------------------------------
    def snapshot(self, include_history: bool = True) -> dict:
        with self.lock:
            occupancy = sum(node.occupancy for node in self.nodes)
            in_total = sum(node.in_total for node in self.nodes)
            out_total = sum(node.out_total for node in self.nodes)
            rate = float(sum(len(node.cross_times) for node in self.nodes))

            busiest = max(self.nodes, key=lambda node: node.occupancy)
            self.seq += 1
            frame = encode_frame(
                5,
                busiest.id,
                0,
                self.seq,
                busiest.occupancy,
                busiest.battery_mv,
                self.uptime_s,
                int(time.time()),
            )
            legacy = legacy_packet(5, busiest.id, busiest.occupancy)

            data = {
                "site": self.site,
                "now": self.clock().strftime("%H:%M:%S"),
                "date": self.clock().strftime("%a %d %b"),
                "sim_time": round(self.sim_time, 1),
                "running": self.running,
                "speed": self.speed,
                "arrival_rate": self.arrival_rate,
                "totals": {
                    "occupancy": occupancy,
                    "in": in_total,
                    "out": out_total,
                    "rate_per_min": round(rate, 1),
                },
                "nodes": [
                    {
                        "id": node.id,
                        "name": node.name,
                        "occupancy": node.occupancy,
                        "in": node.in_total,
                        "out": node.out_total,
                        "a": node.a,
                        "b": node.b,
                        "state": node.counter.state,
                        "battery_mv": node.battery_mv,
                    }
                    for node in self.nodes
                ],
                "birdie": {
                    "state": self.birdie.state,
                    "no_motion_s": int(self.birdie.no_motion_s),
                    "song_s": int(self.birdie.song_s),
                    "triggers": self.birdie.triggers,
                    "buckets": self.birdie.total_buckets,
                    "recent_buckets": list(self.birdie.buckets)[-40:],
                },
                "tempo": {
                    **self.tempo.report,
                    "score": self.tempo.score,
                    "band": self.tempo.band,
                },
                "events": list(self.events)[:30],
                "frame": {
                    "type": "AckCount",
                    "type_id": 5,
                    "src": busiest.id,
                    "dst": 0,
                    "seq": self.seq,
                    "data1": busiest.occupancy,
                    "data2": busiest.battery_mv,
                    "uptime_s": self.uptime_s,
                    "epoch": int(time.time()),
                    "hex": hex_bytes(frame),
                    "size": len(frame),
                },
                "legacy": {
                    "type": "ACK_CNT_PKT",
                    "type_id": 5,
                    "node": busiest.id,
                    "count": busiest.occupancy,
                    "hex": hex_bytes(legacy),
                    "size": len(legacy),
                },
            }
            if include_history:
                data["history"] = list(self.history)
            return data


# ---------------------------------------------------------------- HTTP

SIM = Simulator()
SSE_SLOTS = threading.Semaphore(16)
STATIC_TYPES = {
    ".html": "text/html; charset=utf-8",
    ".js": "application/javascript; charset=utf-8",
    ".css": "text/css; charset=utf-8",
    ".svg": "image/svg+xml",
    ".png": "image/png",
    ".ico": "image/x-icon",
}


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    server_version = "BirdieNet/2.0"

    def log_message(self, fmt: str, *args) -> None:  # keep the console clean
        pass

    def _send(self, status: int, content_type: str, body: bytes) -> None:
        self.send_response(status)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.end_headers()
        self.wfile.write(body)

    def _json(self, payload: dict, status: int = 200) -> None:
        self._send(status, "application/json", json.dumps(payload).encode())

    def _serve_static(self, name: str) -> None:
        safe = os.path.basename(name)
        path = os.path.join(STATIC_DIR, safe)
        if not os.path.isfile(path):
            self._send(404, "text/plain", b"not found")
            return
        ext = os.path.splitext(safe)[1].lower()
        with open(path, "rb") as handle:
            body = handle.read()
        self._send(200, STATIC_TYPES.get(ext, "application/octet-stream"), body)

    def do_GET(self) -> None:  # noqa: N802
        path = urlparse(self.path).path
        if path in ("/", "/index.html"):
            self._serve_static("index.html")
        elif path.startswith("/static/"):
            self._serve_static(path[len("/static/") :])
        elif path == "/api/state":
            self._json(SIM.snapshot())
        elif path == "/api/health":
            self._json({"ok": True, "sim_time": SIM.sim_time})
        elif path == "/favicon.ico":
            self._send(204, "image/x-icon", b"")
        elif path == "/events":
            self._stream_events()
        else:
            self._send(404, "text/plain", b"not found")

    def do_POST(self) -> None:  # noqa: N802
        path = urlparse(self.path).path
        length = int(self.headers.get("Content-Length", "0") or 0)
        raw = self.rfile.read(length) if length else b"{}"
        try:
            payload = json.loads(raw or b"{}")
        except json.JSONDecodeError:
            self._json({"error": "invalid json"}, 400)
            return

        if path == "/api/inject":
            added = SIM.inject(int(payload.get("count", 1)), payload.get("zone"))
            self._json({"added": added})
        elif path == "/api/control":
            SIM.control(payload)
            self._json({"ok": True})
        elif path == "/api/discover":
            SIM.discover()
            self._json({"ok": True})
        elif path == "/api/count":
            SIM.count_nodes()
            self._json({"ok": True})
        elif path == "/api/reset":
            SIM.reset_nodes()
            self._json({"ok": True})
        else:
            self._send(404, "text/plain", b"not found")

    def _stream_events(self) -> None:
        if not SSE_SLOTS.acquire(blocking=False):
            self._send(503, "text/plain", b"too many streams")
            return
        self.send_response(200)
        self.send_header("Content-Type", "text/event-stream; charset=utf-8")
        self.send_header("Cache-Control", "no-cache, no-transform")
        self.send_header("Connection", "keep-alive")
        self.send_header("X-Accel-Buffering", "no")
        self.end_headers()
        try:
            last_full = 0.0
            while True:
                now = time.monotonic()
                full = now - last_full >= 1.0
                if full:
                    last_full = now
                payload = json.dumps(SIM.snapshot(include_history=full), separators=(",", ":"))
                self.wfile.write(f"data: {payload}\n\n".encode())
                self.wfile.flush()
                time.sleep(0.5)
        except (BrokenPipeError, ConnectionResetError, OSError):
            pass
        finally:
            SSE_SLOTS.release()


class Server(ThreadingHTTPServer):
    daemon_threads = True
    allow_reuse_address = True


def main() -> int:
    parser = argparse.ArgumentParser(description="BirdieNet live simulator")
    parser.add_argument("--host", default="0.0.0.0")
    parser.add_argument("--port", type=int, default=12000)
    parser.add_argument("--seed", type=int, default=None)
    args = parser.parse_args()

    global SIM
    SIM = Simulator(args.seed)
    SIM.start()

    httpd = Server((args.host, args.port), Handler)
    print(f"BirdieNet simulator on http://{args.host}:{args.port}", flush=True)
    print("Press Ctrl+C to stop.", flush=True)

    def shutdown(_signum, _frame):
        SIM.stop()
        httpd.shutdown()

    signal.signal(signal.SIGINT, shutdown)
    signal.signal(signal.SIGTERM, shutdown)
    try:
        httpd.serve_forever(poll_interval=0.2)
    finally:
        SIM.stop()
        httpd.server_close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
