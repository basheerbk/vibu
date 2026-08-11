"""Scan the local /24 subnet for Vibu's ESP32 by HTTP-probing port 19191
on every host and checking for its specific /health signature
(`"device":"vibu"`). Much faster/more reliable than guessing IPs by hand.

Usage: python find_vibu.py [subnet-prefix, default 192.168.5]
"""

import sys
import urllib.request
from concurrent.futures import ThreadPoolExecutor

prefix = sys.argv[1] if len(sys.argv) > 1 else "192.168.5"
PORT = 19191
TIMEOUT = 1.5

def check(i):
    ip = f"{prefix}.{i}"
    url = f"http://{ip}:{PORT}/health"
    try:
        with urllib.request.urlopen(url, timeout=TIMEOUT) as resp:
            body = resp.read(500).decode(errors="replace")
            if '"device":"vibu"' in body:
                return (ip, body)
            elif resp.status == 200:
                print(f"  (found a non-vibu server at {ip}: {body[:120]})")
    except Exception:
        pass
    return None

print(f"Scanning {prefix}.1-254 on port {PORT} ...")
found = []
with ThreadPoolExecutor(max_workers=64) as ex:
    for result in ex.map(check, range(1, 255)):
        if result:
            found.append(result)

if found:
    for ip, body in found:
        print(f"FOUND Vibu at {ip} -> {body}")
else:
    print("No device with Vibu's /health signature responded on this subnet.")
