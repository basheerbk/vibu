"""Minimal UDP discovery-beacon listener for debugging Vibu's broadcast.

Binds to 0.0.0.0:19191 and prints every packet received, so we can tell
whether the ESP32's broadcast is even reaching this machine (network/
firewall issue) versus a bug in whatever app is supposed to consume it.

Usage:  python beacon_listener.py
Stop:   Ctrl+C
"""

import socket
import datetime

PORT = 19191

sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
sock.bind(("0.0.0.0", PORT))

print(f"Listening for UDP broadcasts on 0.0.0.0:{PORT} ... (Ctrl+C to stop)")

while True:
    data, addr = sock.recvfrom(4096)
    ts = datetime.datetime.now().strftime("%H:%M:%S")
    print(f"[{ts}] from {addr[0]}:{addr[1]}  {data.decode(errors='replace')}")
