#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
#
# Copyright (C) mrc-sk and imjumping
#
# Generate the high-resolution desktop wallpaper as a real RGB PNG.
#
# Unlike the old 256x160 paletted image (which had to fit BerryFS's 4096-byte
# cap), this wallpaper is stored on the DISK in a dedicated region (LBA 16384,
# see below) and loaded by the kernel with ATA reads.  Size is no longer
# constrained: we render a full 1024x640 24-bit PNG with layered radial glows,
# a horizon gradient and fine dithering for a much richer look.
import io
import os
import sys

try:
    from PIL import Image
except ImportError:
    sys.exit("[make_wallpaper] Pillow is required (use Python 3.14)")

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "tools", "assets", "wallpaper.pngx")

# Must match WALL_LBA in src/kernel/drivers/png.c.  LBA 16384 = 8 MiB into the
# 16 MiB disk, safely past BerryFS (sector 4096 .. ~8192).
WALL_LBA = 16384
WALL_HDR = 16                      # magic(4) + len(4) + w(4) + h(4)
W, H = 1024, 640


def render():
    im = Image.new("RGB", (W, H))
    px = im.load()
    # Three light sources for a believable atmospheric gradient.
    lights = [(0.72, 0.38, 0.55, (46, 74, 120)),   # main cool glow, upper right
              (0.18, 0.70, 0.40, (18, 30, 58)),    # faint lower-left fill
              (0.50, 1.05, 0.70, (22, 40, 66))]    # horizon band below the frame
    for y in range(H):
        fy = y / (H - 1)
        base_r, base_g, base_b = 9 + 11 * fy, 15 + 17 * fy, 28 + 26 * fy
        for x in range(W):
            fx = x / (W - 1)
            r = g = b = 0.0
            for lx, ly, spread, (lr, lg, lb) in lights:
                d = ((fx - lx) ** 2 + (fy - ly) ** 2) / (spread * spread)
                wgt = max(0.0, 1.0 - d) ** 2
                r += lr * wgt; g += lg * wgt; b += lb * wgt
            # Deterministic 4x4 dither breaks up banding without RNG state.
            dith = ((x & 3) + ((y & 3) << 2)) - 7
            px[x, y] = (
                min(255, int(base_r + r + dith * 0.4)),
                min(255, int(base_g + g + dith * 0.4)),
                min(255, int(base_b + b + dith * 0.4)),
            )
    return im


def main():
    im = render()
    buf = io.BytesIO()
    im.save(buf, format="PNG", optimize=True, compress_level=9)
    data = buf.getvalue()
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, "wb") as f:
        f.write(data)
    print("[make_wallpaper] wrote %s (%d bytes, %dx%d RGB PNG)"
          % (OUT, len(data), W, H))
    sectors = (WALL_HDR + len(data) + 511) // 512
    print("[make_wallpaper] disk layout: LBA %d, header %d + png %d = %d sectors"
          % (WALL_LBA, WALL_HDR, len(data), sectors))


if __name__ == "__main__":
    main()
