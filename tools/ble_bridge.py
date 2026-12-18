#!/usr/bin/env python3
"""Expose NeuroExplorer telemetry as a local Server-Sent Events stream.

Run on the laptop while the browser connects to http://127.0.0.1:8765/stream.
This bypasses Web Bluetooth, which can drop the link on Windows when
notifications are enabled. Pass --pair to attempt Windows bonding after
connecting (off by default).

The default source is the BLE module (`NeuroExplorer`, FFE0/FFE1). If the
headset uses a Classic HC-05 instead, pair it in Windows and pass its SPP COM
port with --eeg-com; that mode does not use BLE at all.

    python tools/ble_bridge.py
    python tools/ble_bridge.py --address 18:7A:88:7A:73:26
    python tools/ble_bridge.py --name NeuroExplorer --port 8765
    python tools/ble_bridge.py --eeg-com COM10 --hand-com COM11
    python tools/ble_bridge.py --eeg-com COM10 --eeg-baud 38400 --hand-com COM11

While running it also serves the web pages, so opening
http://127.0.0.1:8765/eeg/ shows the live EEG monitor and auto-connects
to the stream. If the script was copied elsewhere,
pass --root <project folder>.
"""

import argparse
import asyncio
import json
import os
import queue
import re
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlparse

try:
    from bleak import BleakClient, BleakScanner
except ImportError:  # BLE is optional when --eeg-com uses Classic SPP
    BleakClient = None
    BleakScanner = None

try:
    import serial
    from serial.tools import list_ports
except ImportError:  # pyserial is only needed for the robot-hand endpoint
    serial = None
    list_ports = None

FFE1 = "0000ffe1-0000-1000-8000-00805f9b34fb"
DEFAULT_ADDRESS = "18:7A:88:7A:73:26"

CONNECT_TIMEOUT = 20.0
NOTIFY_TIMEOUT = 10.0
DATA_TIMEOUT = 8.0
CLEANUP_TIMEOUT = 5.0
RETRY_DELAY = 2.0
MAX_RETRY_DELAY = 8.0

HAND_CMD_RE = re.compile(
    r"^(?:[OF?]|T [1-5]|S [1-5] (?:100|[1-9]?\d)|"
    r"P (?:(?:100|[1-9]?\d) ){4}(?:100|[1-9]?\d))$"
)
HAND = {
    "port": None,
    "baud": 9600,
    "serial": None,
    "last_command": None,
    "last_report": None,
    "last_error": None,
}
HAND_LOCK = threading.Lock()

EEG = {
    "port": None,
    "baud": 38400,
    "serial": None,
    "connected": False,
    "last_error": None,
}


def list_hand_ports():
    if list_ports is None:
        return []
    try:
        return [
            {
                "device": p.device,
                "description": p.description or "",
                "hwid": p.hwid or "",
            }
            for p in list_ports.comports()
        ]
    except Exception:
        return []


def close_hand():
    s = HAND["serial"]
    HAND["serial"] = None
    if s is not None:
        try:
            s.close()
        except Exception:
            pass


def open_hand():
    if HAND["serial"] is not None:
        return HAND["serial"]
    if serial is None:
        raise RuntimeError(
            "pyserial is not installed; run: python -m pip install pyserial"
        )
    if not HAND["port"]:
        raise RuntimeError(
            "no hand COM port configured; restart the bridge with --hand-com COMx"
        )
    s = serial.Serial(
        HAND["port"], HAND["baud"], timeout=0.25, write_timeout=1.0
    )
    HAND["serial"] = s
    return s


def hand_command(cmd):
    cmd = " ".join(str(cmd).strip().split())
    if not HAND_CMD_RE.match(cmd):
        raise ValueError("invalid hand command")
    with HAND_LOCK:
        try:
            s = open_hand()
            if hasattr(s, "reset_input_buffer"):
                try:
                    s.reset_input_buffer()
                except Exception:
                    pass
            s.write((cmd + "\r\n").encode("ascii"))
            s.flush()
            reply = ""
            deadline = time.monotonic() + 0.6
            while time.monotonic() < deadline:
                line = s.readline()
                if isinstance(line, bytes):
                    line = line.decode("ascii", "replace")
                line = str(line).strip()
                if not line:
                    continue
                reply = line
                if line.startswith("P") or line.startswith("ERR"):
                    break
            HAND["last_command"] = cmd
            HAND["last_report"] = reply
            HAND["last_error"] = None
            return reply
        except Exception as exc:
            HAND["last_error"] = f"{type(exc).__name__}: {exc}"
            close_hand()
            raise


def hand_status():
    s = HAND["serial"]
    return {
        "ok": True,
        "configured": bool(HAND["port"]),
        "port": HAND["port"],
        "baud": HAND["baud"],
        "pyserial": serial is not None,
        "connected": bool(s is not None and getattr(s, "is_open", True)),
        "last_command": HAND["last_command"],
        "last_report": HAND["last_report"],
        "last_error": HAND["last_error"],
        "ports": list_hand_ports(),
    }


def eeg_serial_loop(port, baud):
    print(f"eeg:      {port} @ {baud} (Bluetooth SPP)", flush=True)
    while True:
        eeg_serial = None
        try:
            eeg_serial = serial.Serial(port, baud, timeout=1.0)
            EEG["serial"] = eeg_serial
            EEG["connected"] = True
            EEG["last_error"] = None
            print("eeg: connected", flush=True)
            buf = ""
            while True:
                data = eeg_serial.read(256)
                if not data:
                    continue
                buf += data.decode("utf-8", "replace")
                while "\n" in buf:
                    line, buf = buf.split("\n", 1)
                    line = line.strip()
                    if line:
                        broadcast(line)
        except Exception as exc:
            EEG["connected"] = False
            EEG["last_error"] = f"{type(exc).__name__}: {exc}"
            print(f"eeg: {EEG['last_error']}; retrying in 3 s", flush=True)
            time.sleep(3)
        finally:
            EEG["serial"] = None
            if eeg_serial is not None:
                try:
                    eeg_serial.close()
                except Exception:
                    pass


def start_eeg_serial(port, baud):
    thread = threading.Thread(
        target=eeg_serial_loop, args=(port, baud), daemon=True
    )
    thread.start()
    return thread
ROOT = Path(__file__).resolve().parent.parent
WEB_ROOT = ROOT
PAGES = {}


def _build_pages(root):
    return {
        "/eeg": root / "eeg" / "index.html",
        "/eeg/": root / "eeg" / "index.html",
        "/game": root / "game" / "index.html",
        "/game/": root / "game" / "index.html",
    }


def configure_root(explicit=None):
    global ROOT, WEB_ROOT, PAGES
    candidates = []
    if explicit:
        candidates.append(Path(explicit))
    candidates.extend([
        Path.cwd(),
        Path(__file__).resolve().parent.parent,
        Path(__file__).resolve().parent,
    ])
    chosen = None
    for candidate in candidates:
        try:
            if (candidate / "eeg" / "index.html").is_file():
                chosen = candidate.resolve()
                break
        except OSError:
            continue
    if chosen is None:
        chosen = Path(explicit).resolve() if explicit else Path(__file__).resolve().parent.parent
    ROOT = chosen
    WEB_ROOT = chosen
    PAGES = _build_pages(chosen)
    return chosen


configure_root()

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

    def _send_json(self, status, payload):
        body = json.dumps(payload).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Access-Control-Allow-Origin", "*")
        self.end_headers()
        self.wfile.write(body)

    def _not_found(self):
        body = b"not found\n"
        self.send_response(404)
        self.send_header("Content-Type", "text/plain")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Access-Control-Allow-Origin", "*")
        self.end_headers()
        self.wfile.write(body)

    def _send_page(self, path, route):
        try:
            body = path.read_bytes()
        except OSError:
            body = (
                f"not found: {route}\n"
                f"Bridge web root: {WEB_ROOT}\n"
                "Run the bridge from the project folder, or pass "
                "--root <folder containing eeg/index.html>.\n"
            ).encode("utf-8")
            self.send_response(404)
            self.send_header("Content-Type", "text/plain; charset=utf-8")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            return
        self.send_response(200)
        self.send_header("Content-Type", "text/html; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-cache")
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        route = self.path.split("?", 1)[0]
        if route == "/hand/status":
            self._send_json(200, hand_status())
            return
        if route == "/hand":
            cmd = parse_qs(urlparse(self.path).query).get("cmd", [""])[0]
            try:
                reply = hand_command(cmd)
            except ValueError as exc:
                self._send_json(400, {"ok": False, "error": str(exc)})
                return
            except Exception as exc:
                self._send_json(503, {"ok": False, "error": str(exc)})
                return
            self._send_json(200, {"ok": True, "cmd": cmd, "reply": reply})
            return
        if route == "/health":
            body = b"ok\n"
            self.send_response(200)
            self.send_header("Content-Type", "text/plain")
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Access-Control-Allow-Origin", "*")
            self.end_headers()
            self.wfile.write(body)
            return
        if route in ("/", "/signal", "/signal/", "/ecg", "/ecg/"):
            self.send_response(302)
            self.send_header("Location", "/eeg/")
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        if route in PAGES:
            self._send_page(PAGES[route], route)
            return
        if route != "/stream":
            self._not_found()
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

    def handle_one_request(self):
        # Browsers close EventSource/page connections without a clean shutdown;
        # that is normal and should not print a server traceback.
        try:
            super().handle_one_request()
        except (ConnectionError, OSError):
            self.close_connection = True

    def do_OPTIONS(self):
        self.send_response(204)
        self.send_header("Access-Control-Allow-Origin", "*")
        self.send_header("Access-Control-Allow-Methods", "GET, POST, OPTIONS")
        self.send_header("Access-Control-Allow-Headers", "Content-Type")
        self.send_header("Content-Length", "0")
        self.end_headers()

    def log_message(self, *args):
        pass


def start_http(port):
    server = ThreadingHTTPServer(("127.0.0.1", port), StreamHandler)
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    return server


async def scan_for(name, timeout):
    if BleakScanner is None:
        print("BLE unavailable: install bleak or use --eeg-com", flush=True)
        return None
    print(f"scanning for {name}...", flush=True)
    try:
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
    except Exception as exc:
        print(f"scan failed: {type(exc).__name__}: {exc}", flush=True)
    return None


async def connect_loop(args):
    if BleakClient is None:
        print("BLE unavailable: install bleak or use --eeg-com", flush=True)
        return
    buf = ""
    last_data = time.monotonic()

    def on_data(_characteristic, data):
        nonlocal buf, last_data
        last_data = time.monotonic()
        buf += data.decode("utf-8", "replace")
        while "\n" in buf:
            line, buf = buf.split("\n", 1)
            line = line.strip()
            if line:
                broadcast(line)

    retry_delay = RETRY_DELAY
    fast_failures = 0
    consecutive_failures = 0
    use_scan = bool(args.scan)
    while True:
        if use_scan:
            address = await scan_for(args.name, args.scan_timeout)
        else:
            address = args.address
        if not address:
            print("device not found; retrying in 3 s", flush=True)
            await asyncio.sleep(3)
            continue

        disconnected = asyncio.Event()

        def on_disconnect(_client):
            print("disconnected", flush=True)
            disconnected.set()

        client = None
        connected_at = time.monotonic()
        try:
            print(f"connecting {address}...", flush=True)
            client = BleakClient(
                address, timeout=CONNECT_TIMEOUT, disconnected_callback=on_disconnect
            )
            await asyncio.wait_for(client.connect(), timeout=CONNECT_TIMEOUT)
            connected_at = time.monotonic()
            print("connected", flush=True)
            last_data = time.monotonic()
            if args.pair:
                try:
                    if hasattr(client, "pair"):
                        await asyncio.wait_for(client.pair(), timeout=NOTIFY_TIMEOUT)
                        print("paired", flush=True)
                except Exception as exc:
                    print(f"pair skipped: {type(exc).__name__}: {exc}", flush=True)
            await asyncio.wait_for(
                client.start_notify(FFE1, on_data), timeout=NOTIFY_TIMEOUT
            )
            print("notifications on", flush=True)
            last_data = time.monotonic()
            while not disconnected.is_set():
                try:
                    await asyncio.wait_for(disconnected.wait(), timeout=2.0)
                except asyncio.TimeoutError:
                    if time.monotonic() - last_data > DATA_TIMEOUT:
                        print(
                            f"no data for {DATA_TIMEOUT:g} s; reconnecting",
                            flush=True,
                        )
                        break
            if time.monotonic() - connected_at < 15.0:
                fast_failures += 1
                consecutive_failures += 1
                retry_delay = min(retry_delay * 1.5, MAX_RETRY_DELAY)
                if fast_failures == 3:
                    print(
                        "link keeps dropping; power-cycle the Arduino/Bluetooth "
                        "module if this continues",
                        flush=True,
                    )
            else:
                fast_failures = 0
                consecutive_failures = 0
                use_scan = bool(args.scan)
                retry_delay = RETRY_DELAY
        except asyncio.TimeoutError:
            print("timed out; reconnecting", flush=True)
            fast_failures += 1
            consecutive_failures += 1
            retry_delay = min(retry_delay * 1.5, MAX_RETRY_DELAY)
        except asyncio.CancelledError:
            raise
        except Exception as exc:
            print(f"{type(exc).__name__}: {exc}", flush=True)
            fast_failures += 1
            consecutive_failures += 1
            retry_delay = min(retry_delay * 1.5, MAX_RETRY_DELAY)
        finally:
            if client is not None:
                try:
                    await asyncio.wait_for(
                        client.disconnect(), timeout=CLEANUP_TIMEOUT
                    )
                except BaseException:
                    pass
        if consecutive_failures >= 2 and not use_scan:
            use_scan = True
            print(
                f"connection keeps failing; scanning for {args.name} to recover",
                flush=True,
            )
        await asyncio.sleep(retry_delay)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--address", default=DEFAULT_ADDRESS)
    parser.add_argument("--name", default="NeuroExplorer")
    parser.add_argument("--scan", action="store_true", help="scan by name instead of using --address")
    parser.add_argument("--port", type=int, default=8765)
    parser.add_argument("--scan-timeout", type=float, default=6.0)
    parser.add_argument("--pair", action="store_true", help="attempt pairing after connecting")
    parser.add_argument("--root", default=None,
                        help="project folder containing the eeg/ page")
    parser.add_argument("--eeg-com", default=os.environ.get("NEURO_EEG_COM"),
                        help="HC-05 Classic SPP COM port for EEG telemetry, "
                             "e.g. COM10 (or set NEURO_EEG_COM); disables BLE")
    parser.add_argument("--eeg-baud", type=int, default=38400,
                        help="EEG SPP serial baud (default 38400)")
    parser.add_argument("--hand-com", default=os.environ.get("NEURO_HAND_COM"),
                        help="HC-05 Bluetooth SPP COM port, e.g. COM5 "
                             "(or set NEURO_HAND_COM)")
    parser.add_argument("--hand-baud", type=int, default=9600,
                        help="robot-hand serial baud (default 9600)")
    parser.add_argument("--list-ports", action="store_true",
                        help="list serial ports and exit")
    args = parser.parse_args()

    if args.list_ports:
        ports = list_hand_ports()
        if not ports:
            print("no serial ports found (is pyserial installed?)")
        for p in ports:
            print(f"{p['device']:<10} {p['description']}  {p['hwid']}")
        return

    HAND["port"] = args.hand_com
    HAND["baud"] = args.hand_baud

    root = configure_root(args.root)
    start_http(args.port)
    print(f"bridge:   http://127.0.0.1:{args.port}/stream", flush=True)
    print(f"eeg:      http://127.0.0.1:{args.port}/eeg/", flush=True)
    print(f"game:     http://127.0.0.1:{args.port}/game/", flush=True)
    if args.eeg_com:
        if serial is None:
            print("eeg:      pyserial is required for --eeg-com", flush=True)
            return
        EEG["port"] = args.eeg_com
        EEG["baud"] = args.eeg_baud
        start_eeg_serial(args.eeg_com, args.eeg_baud)
    else:
        print(f"eeg:      BLE {args.name} / {args.address}", flush=True)
    if args.hand_com:
        print(f"hand:     {args.hand_com} @ {args.hand_baud} (opens on first command)", flush=True)
    else:
        print("hand:     not configured; pass --hand-com COMx to control the robot hand", flush=True)
    print(f"web root: {root}", flush=True)
    try:
        if args.eeg_com:
            while True:
                time.sleep(1)
        else:
            asyncio.run(connect_loop(args))
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
