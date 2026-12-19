#!/usr/bin/env python3
"""View the Brick's screen on this laptop over USB (view only, like scrcpy without input).

The Brick encodes its screen with its hardware H.264 encoder (fbcast); this script forwards
the stream into mpv. Needs adb (Brick plugged in) and mpv. Close the mpv window or Ctrl-C to stop.
fbcast's per-second stats (fps, kB/frame, timings) print in this terminal.
Usage: brick-screen.py [fps=60] [kbps=8000]
"""
import os
import socket
import struct
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
PORT = 5005
FPS = sys.argv[1] if len(sys.argv) > 1 else "60"
KBPS = sys.argv[2] if len(sys.argv) > 2 else "8000"
QUIET = {"stdout": subprocess.DEVNULL, "stderr": subprocess.DEVNULL}


def recv_exact(s, n):
    buf = bytearray()
    while len(buf) < n:
        chunk = s.recv(n - len(buf))
        if not chunk:
            raise EOFError
        buf += chunk
    return buf


subprocess.run(["adb", "push", os.path.join(HERE, "fbcast"), "/tmp/fbcast"], check=True, stdout=subprocess.DEVNULL)
subprocess.run(["adb", "shell", "killall fbcast"], **QUIET)
subprocess.run(["adb", "forward", f"tcp:{PORT}", f"tcp:{PORT}"], check=True, stdout=subprocess.DEVNULL)
# cedarc logs INFO/WARNING lines; keep only fbcast's own output
device = subprocess.Popen(["adb", "shell", f"/tmp/fbcast {PORT} {FPS} {KBPS} 2>&1 | grep -v cedarc"])
mpv = None
try:
    # adb forward accepts the connection even before fbcast listens, then drops it: retry until the header arrives
    for _ in range(50):
        try:
            s = socket.create_connection(("127.0.0.1", PORT))
            w, h = struct.unpack("<HH", recv_exact(s, 4))
            break
        except (OSError, EOFError):
            time.sleep(0.1)
    else:
        sys.exit("fbcast did not answer")

    mpv = subprocess.Popen(
        ["mpv", "--really-quiet", "--no-cache", "--untimed", "--profile=low-latency", f"--title=Brick {w}x{h}",
         "--demuxer-lavf-format=h264", "--demuxer-lavf-probesize=32", "-"],
        stdin=subprocess.PIPE)
    while True:
        (n,) = struct.unpack("<I", recv_exact(s, 4))
        mpv.stdin.write(recv_exact(s, n))
        mpv.stdin.flush()
        s.sendall(b"\x01")  # ack: fbcast keeps at most 4 frames unacknowledged
except (BrokenPipeError, EOFError, KeyboardInterrupt):
    pass
finally:
    device.terminate()
    subprocess.run(["adb", "shell", "killall fbcast"], **QUIET)
    subprocess.run(["adb", "forward", "--remove", f"tcp:{PORT}"], **QUIET)
    if mpv:
        mpv.terminate()
