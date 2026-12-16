#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
#
# Build-time packer for desk.bde -- BerryOS's desktop definition file.
#
# desk.bde is a PACKED BINARY system file: the kernel parses structs directly,
# there is no text form on disk, and the source definition below is NOT shipped
# in the image.  Opening desk.bde in a text editor shows binary garbage.
# Layout is documented in src/kernel/drivers/bde.h; keep both in sync.
import os
import struct
import sys
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "tools", "assets", "desk.bde")

MAGIC = 0x32454442          # "BDE2" LE
VERSION = 1
HDR = 40
ICON = 24
AK = {"term": 1, "files": 2, "bui": 3, "about": 4, "bppg": 5, "canvas": 6}

# ---- the desktop definition (build-time source, not shipped) ------------
# Only built-in kinds here.  *.bppg apps from BerryFS are appended by the
# kernel's apps_build() after these, exactly as before.
ICONS = [
    ("term",   ">", 0x2F4A6E, "Terminal"),
    ("files",  "=", 0x6E5A2F, "Basket"),
    ("bui",    "B", 0x2F6E5A, "Bui Demo"),
    ("about",  "i", 0x6E2F4A, "About"),
    ("canvas", "#", 0x3E3E70, "Canvas"),
]
FILEMGR = (300, 170, 640, 480)      # x, y, w, h of the Basket window
WALL_LBA = 16384


def main():
    pool = bytearray()
    offs = []
    for kind, glyph, tint, name in ICONS:
        offs.append(len(pool))
        pool += name.encode("ascii")

    pool_off = HDR + ICON * len(ICONS)
    blob = bytearray(pool_off + len(pool))

    # Header (10 u32 = 40 bytes), must match bde.h:
    #   magic, version, nicon, pool_off, pool_len,
    #   fm_x, fm_y, fm_w, fm_h, crc   (crc is #10 at byte offset 36)
    struct.pack_into("<10I", blob, 0,
                     MAGIC, VERSION, len(ICONS), pool_off, len(pool),
                     FILEMGR[0], FILEMGR[1], FILEMGR[2], FILEMGR[3], 0)  # crc=0

    for i, (kind, glyph, tint, name) in enumerate(ICONS):
        struct.pack_into("<6I", blob, HDR + i * ICON,
                         AK[kind], ord(glyph), tint, offs[i], len(name), 0)
    blob[pool_off:pool_off + len(pool)] = pool

    crc = zlib.crc32(bytes(blob)) & 0xFFFFFFFF
    struct.pack_into("<I", blob, 9 * 4, crc)     # crc is field #10 at offset 36

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, "wb") as f:
        f.write(blob)
    print("[make_deskbde] wrote %s (%d bytes: %d icons, pool %d)"
          % (OUT, len(blob), len(ICONS), len(pool)))
    print("[make_deskbde] non-text bytes: %d/%d (looks like binary garbage in a text editor)"
          % (sum(1 for b in blob if b < 9 or b > 126), len(blob)))


if __name__ == "__main__":
    main()
