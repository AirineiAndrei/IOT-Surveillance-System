#!/usr/bin/env python3
"""
camera_mock.py – simulates one or more ESP32 cameras for controller testing.

Each mock camera:
  • broadcasts a CameraAnnouncement UDP packet every 5 seconds
  • serves a minimal HTTP page on its configured port (simulates the camera's
    own web interface that the controller dashboard links to)

Usage examples
--------------
    # Defaults: 5 cameras from this host/IP (cam1..cam5, ports 8081..8085)
  python camera_mock.py

  # Custom single camera
  python camera_mock.py --id kitchen --port 8082 --battery 60

    # Three cameras spawned at once (cam1/8081, cam2/8082, cam3/8083)
    python camera_mock.py --count 3

    # Stop with Ctrl-C

Protocol
--------
The packet mirrors the C struct in lib/common/protocol.h (packed, LE):
  Offset  Size  Field
  ------  ----  ---------------------------
  0       2     magic        0xCAFE
  2       1     version      1
  3       16    camera_id    null-padded
  19      1     battery_pct  0-100 or 255=wired
  20      2     web_port
"""

import argparse
import socket
import struct
import threading
import time
import random
from http.server import BaseHTTPRequestHandler, HTTPServer

# ── Protocol constants (must match lib/common/protocol.h) ─────────────────────
CAMERA_ANNOUNCE_PORT  = 4210
CAMERA_ANNOUNCE_MAGIC = 0xCAFE
CAMERA_PROTO_VERSION  = 1
BATTERY_WIRED         = 255

BROADCAST_INTERVAL = 5  # seconds between announcements

# Packed layout: little-endian  u16 magic | u8 version | 16s id | u8 bat | u16 port
_PACK_FMT = "<HB16sBH"


def _make_packet(camera_id: str, battery_pct: int, web_port: int) -> bytes:
    id_bytes = camera_id.encode("ascii", errors="replace")[:15].ljust(16, b"\x00")
    return struct.pack(
        _PACK_FMT,
        CAMERA_ANNOUNCE_MAGIC,
        CAMERA_PROTO_VERSION,
        id_bytes,
        battery_pct,
        web_port,
    )


# ── UDP broadcaster ───────────────────────────────────────────────────────────
def _udp_broadcaster(camera_id: str, web_port: int, battery_ref: list,
                     bind_addr: str = ""):
    """Sends a broadcast announcement packet every BROADCAST_INTERVAL seconds."""
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
    # Binding to a specific interface IP ensures the broadcast goes out the
    # correct NIC (important on multi-interface machines / VMs).
    if bind_addr:
        sock.bind((bind_addr, 0))
        print(f"[{camera_id}] UDP broadcaster bound to {bind_addr} → 255.255.255.255:{CAMERA_ANNOUNCE_PORT}")
    else:
        print(f"[{camera_id}] UDP broadcaster → 255.255.255.255:{CAMERA_ANNOUNCE_PORT} (no interface bound)")
    try:
        while True:
            pkt = _make_packet(camera_id, battery_ref[0], web_port)
            sock.sendto(pkt, ("255.255.255.255", CAMERA_ANNOUNCE_PORT))
            bat = battery_ref[0]
            bat_str = "wired" if bat == BATTERY_WIRED else f"{bat}%"
            print(f"[{camera_id}] Announced  battery={bat_str}")
            if battery_ref[0] not in (BATTERY_WIRED, 0):
                battery_ref[0] = max(0, battery_ref[0] - random.randint(0, 1))
            time.sleep(BROADCAST_INTERVAL)
    finally:
        sock.close()


# ── HTTP web interface (mock camera UI) ───────────────────────────────────────
def _make_web_handler(camera_id: str, web_port: int, battery_ref: list):
    class _Handler(BaseHTTPRequestHandler):
        def do_GET(self):  # noqa: N802  (method name required by stdlib)
            bat = battery_ref[0]
            bat_str = "Wired / N/A" if bat == BATTERY_WIRED else f"{bat}%"
            html = f"""\
<!DOCTYPE html>
<html>
<head>
  <meta charset="utf-8">
  <title>{camera_id}</title>
  <meta http-equiv="refresh" content="5">
  <style>
    body  {{ font-family: sans-serif; margin: 2em;
             background: #0d1117; color: #cdd9e5; }}
    h1    {{ color: #58a6ff; }}
    .mock {{ background: #bf8700; color: #1c1c1c;
             padding: 3px 10px; border-radius: 12px;
             font-size: .8em; font-weight: 700; }}
    table {{ border-collapse: collapse; margin-top: 1em; }}
    td    {{ padding: 6px 14px; border-bottom: 1px solid #21262d; }}
    td:first-child {{ color: #8b949e; }}
  </style>
</head>
<body>
  <h1>{camera_id} &nbsp;<span class="mock">MOCK</span></h1>
  <p><em>This is a simulated camera web interface.</em></p>
  <table>
    <tr><td>Camera ID</td> <td><strong>{camera_id}</strong></td></tr>
    <tr><td>Web port</td>  <td>{web_port}</td></tr>
    <tr><td>Battery</td>   <td>{bat_str}</td></tr>
    <tr><td>Stream</td>    <td><em>[ live stream would appear here ]</em></td></tr>
  </table>
  <p style="color:#666;font-size:.85em">Auto-refreshes every 5 s</p>
</body>
</html>"""
            self.send_response(200)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.end_headers()
            self.wfile.write(html.encode("utf-8"))

        def log_message(self, fmt, *args):  # suppress default stderr noise
            print(f"[{camera_id}] HTTP {fmt % args}")

    return _Handler


# ── Per-camera runner ─────────────────────────────────────────────────────────
def _run_camera(camera_id: str, web_port: int, battery_start: int,
                bind_addr: str = ""):
    battery_ref = [battery_start]

    t = threading.Thread(
        target=_udp_broadcaster,
        args=(camera_id, web_port, battery_ref, bind_addr),
        daemon=True,
    )
    t.start()

    handler = _make_web_handler(camera_id, web_port, battery_ref)
    httpd   = HTTPServer(("", web_port), handler)
    print(f"[{camera_id}] Web interface at http://localhost:{web_port}")
    httpd.serve_forever()


# ── Entry point ───────────────────────────────────────────────────────────────
def main():
    parser = argparse.ArgumentParser(
        description="Mock ESP32 camera – UDP broadcasts + HTTP interface"
    )
    parser.add_argument("--id",      default="cam1", help="Camera ID (≤15 chars)")
    parser.add_argument("--port",    type=int, default=8081,
                        help="Camera web port (increments for --count > 1)")
    parser.add_argument("--battery", type=int, default=85,
                        help="Starting battery %% (0-100, or 255 for wired)")
    parser.add_argument("--count",   type=int, default=5,
                        help="Number of mock cameras to spawn (default: 5)")
    parser.add_argument("--bind",    default="",
                        help="Local interface IP to send broadcasts from "
                             "(e.g. 192.168.1.42).  Auto-detected when omitted.")
    args = parser.parse_args()

    threads = []
    for i in range(args.count):
        if args.count == 1:
            cam_id = args.id
        else:
            base   = args.id.rstrip("0123456789") or args.id
            cam_id = f"{base}{i + 1}"

        web_port = args.port + i
        battery  = max(0, min(255, args.battery - i * 5))

        t = threading.Thread(
            target=_run_camera,
            args=(cam_id, web_port, battery, args.bind),
            daemon=True,
        )
        t.start()
        threads.append(t)

    print(f"Running {args.count} mock camera(s) from same host/IP.  Press Ctrl-C to stop.")
    try:
        while True:
            time.sleep(1)
    except KeyboardInterrupt:
        print("\nStopping.")


if __name__ == "__main__":
    main()
