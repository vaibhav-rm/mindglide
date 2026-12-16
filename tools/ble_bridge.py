#!/usr/bin/env python3
"""Expose NeuroExplorer BLE telemetry as a local Server-Sent Events stream.

Run on the laptop (Windows Python, with bleak installed) while the browser
connects to http://127.0.0.1:8765/stream. This bypasses Web Bluetooth, which
can drop the link on Windows when notifications are enabled.

    python tools/ble_bridge.py
    python tools/ble_bridge.py --address 18:7A:88:7A:73:26
    python tools/ble_bridge.py --name NeuroExplorer --port 8765
"""

import argparse
import asyncio
import queue
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

from bleak import BleakClient, BleakScanner

FFE1 = "0000ffe1-0000-1000-8000-00805f9b34fb"
DEFAULT_ADDRESS = "18:7A:88:7A:73:26"

_subscribers = set()
_subscribers_lock = threading.Lock()


def broadcast(line):
    with _subscribers_lock:
        dead = []
        for q in _subscribers:
            try:
                q.put_nowait(line)
            except queue.Full:
                dead.append(q)
        for q in dead:
            _subscribers.discard(q)
    print(line, flush=True)


class StreamHandler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def do_GET(self):
        if self.path == "/health":
            body = b"ok\n"
            self.send_response(200)
            self.send_header("Content-Type", "text/plain")
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Access-Control-Allow-Origin", "*")
            self.end_headers()
            self.wfile.write(body)
            return
        if self.path.split("?", 1)[0] != "/stream":
            body = b"not found\n"
            self.send_response(404)
            self.send_header("Content-Type", "text/plain")
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Access-Control-Allow-Origin", "*")
            self.end_headers()
            self.wfile.write(body)
            return

        self.send_response(200)
        self.send_header("Content-Type", "text/event-stream")
        self.send_header("Cache-Control", "no-cache")
        self.send_header("Connection", "keep-alive")
        self.send_header("Access-Control-Allow-Origin", "*")
        self.end_headers()

        q = queue.Queue(maxsize=256)
        with _subscribers_lock:
            _subscribers.add(q)
        try:
            while True:
                try:
                    line = q.get(timeout=5.0)
                    self.wfile.write(f"data: {line}\n\n".encode("utf-8"))
                    self.wfile.flush()
                except queue.Empty:
                    self.wfile.write(b": keepalive\n\n")
                    self.wfile.flush()
        except (BrokenPipeError, ConnectionResetError, OSError):
            pass
        finally:
            with _subscribers_lock:
                _subscribers.discard(q)

    def log_message(self, *args):
        pass


def start_http(port):
    server = ThreadingHTTPServer(("127.0.0.1", port), StreamHandler)
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    return server


async def scan_for(name, timeout):
    print(f"scanning for {name}...", flush=True)
    try:
        found = await BleakScanner.discover(timeout=timeout, return_adv=True)
        entries = list(found.values())
    except TypeError:
        devices = await BleakScanner.discover(timeout=timeout)
        entries = [(d, None) for d in devices]
    for device, adv in entries:
        local = getattr(adv, "local_name", None) if adv else None
        label = local or device.name or ""
        if name.lower() in label.lower():
            print(f"found {device.address} {label}", flush=True)
            return device.address
    return None


async def connect_loop(args):
    buf = ""

    def on_data(_characteristic, data):
        nonlocal buf
        buf += data.decode("utf-8", "replace")
        while "\n" in buf:
            line, buf = buf.split("\n", 1)
            line = line.strip()
            if line:
                broadcast(line)

    while True:
        address = None if args.scan else args.address
        if not address:
            address = await scan_for(args.name, args.scan_timeout)
        if not address:
            print("device not found; retrying in 3 s", flush=True)
            await asyncio.sleep(3)
            continue

        disconnected = asyncio.Event()

        def on_disconnect(_client):
            print("disconnected", flush=True)
            disconnected.set()

        try:
            print(f"connecting {address}...", flush=True)
            async with BleakClient(
                address, timeout=20.0, disconnected_callback=on_disconnect
            ) as client:
                print("connected", flush=True)
                await client.start_notify(FFE1, on_data)
                print("notifications on", flush=True)
                await disconnected.wait()
        except Exception as exc:
            print(f"{type(exc).__name__}: {exc}", flush=True)
            await asyncio.sleep(3)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--address", default=DEFAULT_ADDRESS)
    parser.add_argument("--name", default="NeuroExplorer")
    parser.add_argument("--scan", action="store_true", help="scan by name instead of using --address")
    parser.add_argument("--port", type=int, default=8765)
    parser.add_argument("--scan-timeout", type=float, default=6.0)
    args = parser.parse_args()

    start_http(args.port)
    print(f"bridge: http://127.0.0.1:{args.port}/stream", flush=True)
    try:
        asyncio.run(connect_loop(args))
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
