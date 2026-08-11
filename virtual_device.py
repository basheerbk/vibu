#!/usr/bin/env python3
"""Demo of claude-nod device discovery.

Mirrors both sides of the UDP-beacon protocol:
  * the ESP32's sendBeacon()            -> broadcasts {"svc":"claude-nod",...}
  * the Mac's src/main/discovery.ts     -> listens, keeps a live registry, prunes stale

Usage:
  python3 virtual_device.py            # self-contained demo (own port 19992):
                                       #   finder + fake device; device drops so you
                                       #   see it discovered, then go offline
  python3 virtual_device.py --device   # ONLY broadcast on 19192 — makes a fake device
                                       #   appear in the REAL app (open Devices)
  python3 virtual_device.py --finder   # ONLY listen on 19192 — see devices on the net

Options: --name, --id, --ip, --port
"""
import argparse
import json
import socket
import threading
import time

APP_PORT = 19192   # the real app's discovery port (src/main/discovery.ts)
DEMO_PORT = 19992  # isolated port for the self-contained demo (avoids the running app)
BEACON_INTERVAL = 2.0  # ESP32 firmware uses 5s
STALE_SECONDS = 6.0    # app uses 15s; shorter here for a snappy demo


def local_ip() -> str:
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        s.connect(("8.8.8.8", 80))
        return s.getsockname()[0]
    except OSError:
        return "127.0.0.1"
    finally:
        s.close()


def beacon_bytes(dev: dict) -> bytes:
    return json.dumps(
        {"svc": "claude-nod", "id": dev["id"], "name": dev["name"], "ip": dev["ip"], "port": dev["port"]}
    ).encode()


def run_device(stop: threading.Event, dev: dict, port: int, targets: list) -> None:
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
    print(f"[device] {dev['name']} ({dev['id']}) beaconing every {BEACON_INTERVAL:g}s -> udp/{port}")
    while not stop.is_set():
        data = beacon_bytes(dev)
        for t in targets:
            try:
                sock.sendto(data, t)
            except OSError:
                pass
        stop.wait(BEACON_INTERVAL)
    sock.close()
    print(f"[device] {dev['name']} stopped beaconing")


def run_finder(stop: threading.Event, port: int, host: str, reuse: bool) -> None:
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    if reuse:
        sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        if hasattr(socket, "SO_REUSEPORT"):
            try:
                sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEPORT, 1)
            except OSError:
                pass
    try:
        sock.bind((host, port))
    except OSError as e:
        print(f"[finder] cannot bind udp/{port}: {e}")
        return
    sock.settimeout(0.5)
    print(f"[finder] listening on udp/{port} (offline after {STALE_SECONDS:g}s of silence)")

    devices: dict[str, dict] = {}  # id -> {name, ip, last}
    while not stop.is_set():
        try:
            data, addr = sock.recvfrom(2048)
            try:
                b = json.loads(data.decode())
            except (ValueError, UnicodeDecodeError):
                b = None
            if b and b.get("svc") == "claude-nod" and b.get("id"):
                did = b["id"]
                ip = b.get("ip") or addr[0]
                if did not in devices:
                    print(f"[finder] + discovered {b.get('name', did)} @ {ip}  ({did})")
                devices[did] = {"name": b.get("name", did), "ip": ip, "last": time.time()}
        except socket.timeout:
            pass

        now = time.time()
        for did in list(devices):
            if now - devices[did]["last"] > STALE_SECONDS:
                d = devices.pop(did)
                print(f"[finder] - {d['name']} went offline")
    sock.close()


def main() -> None:
    ap = argparse.ArgumentParser(description="claude-nod discovery demo")
    ap.add_argument("--device", action="store_true", help="only broadcast (feed the real app)")
    ap.add_argument("--finder", action="store_true", help="only listen")
    ap.add_argument("--name", default="nod-DEMO")
    ap.add_argument("--id", default="DE:AD:BE:EF:00:01")
    ap.add_argument("--ip", default=None, help="ip to advertise (default: this machine)")
    ap.add_argument("--port", type=int, default=None)
    args = ap.parse_args()

    dev = {"id": args.id, "name": args.name, "ip": args.ip or local_ip(), "port": 80}
    stop = threading.Event()
    threads: list[threading.Thread] = []

    try:
        if args.device and not args.finder:
            port = args.port or APP_PORT
            print(f"[demo] broadcasting {dev['name']} on udp/{port} — open the app's Devices panel")
            targets = [("255.255.255.255", port), ("127.0.0.1", port)]
            threads.append(threading.Thread(target=run_device, args=(stop, dev, port, targets)))
        elif args.finder and not args.device:
            port = args.port or APP_PORT
            threads.append(threading.Thread(target=run_finder, args=(stop, port, "", True)))
        else:
            # Self-contained demo on an isolated loopback port (won't fight the app).
            port = args.port or DEMO_PORT
            print("=== claude-nod discovery demo ===")
            print(f"finder + fake device on udp/{port}. discovered -> device stops -> offline.\n")
            dev_stop = threading.Event()
            threads.append(threading.Thread(target=run_finder, args=(stop, port, "127.0.0.1", False)))
            threads.append(
                threading.Thread(target=run_device, args=(dev_stop, dev, port, [("127.0.0.1", port)]))
            )

            def timeline() -> None:
                time.sleep(8)
                print("\n[demo] --- device unplugged (stops beaconing) ---\n")
                dev_stop.set()
                time.sleep(STALE_SECONDS + 2)
                print("\n[demo] done.\n")
                stop.set()

            threading.Thread(target=timeline, daemon=True).start()

        for t in threads:
            t.start()
        while any(t.is_alive() for t in threads):
            time.sleep(0.3)
    except KeyboardInterrupt:
        print("\nstopping...")
    finally:
        stop.set()
        for t in threads:
            t.join(timeout=1)


if __name__ == "__main__":
    main()
