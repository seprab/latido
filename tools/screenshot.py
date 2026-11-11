#!/usr/bin/env python3
"""Turns the last "SHOT begin ... SHOT end" block in a serial log into a PNG.
Send "shot" to the device first (echo shot > logs/hijo.log.cmd).
Usage: screenshot.py logs/hijo.log out.png   (needs Pillow)"""
import base64, re, sys
from PIL import Image

lines = open(sys.argv[1], errors="replace").read().splitlines()
start = max(i for i, l in enumerate(lines) if "SHOT begin" in l)
end = next(i for i in range(start, len(lines)) if "SHOT end" in lines[i])
want = int(lines[start].split()[-1])
chunks = [m.group(1) for l in lines[start + 1:end] for m in [re.search(r"S:([A-Za-z0-9+/]{4,96})", l)] if m]
rle = b"".join(base64.b64decode(c[: len(c) // 4 * 4]) for c in chunks)
if len(rle) != want: print(f"warning: got {len(rle)} of {want} bytes (log lines interleaved?)")
pixels = []
for i in range(0, len(rle) - 2, 3):
    pixels += [(rle[i + 1] << 8) | rle[i + 2]] * (rle[i] + 1)
w, h = 320, 240
pixels = (pixels + [0] * (w * h))[: w * h]
img = Image.new("RGB", (w, h))
img.putdata([((v >> 11) << 3, ((v >> 5) & 63) << 2, (v & 31) << 3) for v in pixels])
img.save(sys.argv[2])
print(f"saved {sys.argv[2]}")
