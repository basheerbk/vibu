#!/usr/bin/env python3
"""Virtual claude-nod device — the client side of discovery only.

Broadcasts the same UDP beacon the ESP32 firmware's sendBeacon() sends, so the
real claude-nod app discovers it (Devices panel). No hardware needed.

Usage:
  python3 virtual_device.py                 # beacon as nod-DEMO
  python3 virtual_device.py --name kitchen --id 3C:84:27:AB:CD:EF
  python3 virtual_device.py --ip 10.0.0.5   # advertise a specific ip
"""
import argparse
import json
import socket
import time

DISCOVERY_PORT = 19192  # the app's discovery port (src/main/discovery.ts)
BEACON_INTERVAL = 5.0   # matches the ESP32 firmware


def local_ip() -> str:
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        s.connect(("8.8.8.8", 80))
        return s.getsockname()[0]
    except OSError:
        return "127.0.0.1"
    finally:
        s.close()


def main() -> None:
    ap = argparse.ArgumentParser(description="virtual claude-nod device (beacon client)")
    ap.add_argument("--name", default="nod-DEMO")
    ap.add_argument("--id", default="DE:AD:BE:EF:00:01")
    ap.add_argument("--ip", default=None, help="ip to advertise (default: this machine)")
    ap.add_argument("--port", type=int, default=DISCOVERY_PORT)
    args = ap.parse_args()

    beacon = json.dumps(
        {
            "svc": "claude-nod",
            "id": args.id,
            "name": args.name,
            "ip": args.ip or local_ip(),
            "port": 80,
        }
    ).encode()

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
    # Subnet broadcast reaches devices on the LAN; loopback reaches the app on this box.
    targets = [("255.255.255.255", args.port), ("127.0.0.1", args.port)]

    print(f"beaconing {args.name} ({args.id}) every {BEACON_INTERVAL:g}s -> udp/{args.port}")
    print("open the app's Devices panel; Ctrl-C to stop")
    try:
        while True:
            for t in targets:
                try:
                    sock.sendto(beacon, t)
                except OSError:
                    pass
            time.sleep(BEACON_INTERVAL)
    except KeyboardInterrupt:
        print("\nstopped")
    finally:
        sock.close()


if __name__ == "__main__":
    main()