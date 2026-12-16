#!/usr/bin/env python3
# BerryOS #34: install extra wallpapers into the raw disk's BWPX slots.
# Run after build.ps1 (which writes slot 0).  Idempotent.
import os, struct, sys
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DISK = os.path.join(ROOT, "build", "disk.img")
ASSETS = os.path.join(ROOT, "tools", "assets")
WALL_LBA = 16384
SLOT_SECTORS = 512
MAGIC = b"BWPX"
FILES = ["wallpaper2.png", "wallpaper3.png", "wallpaper4.png"]

def main():
    if not os.path.isfile(DISK):
        sys.exit("[slideshow] missing disk.img")
    with open(DISK, "r+b") as f:
        for slot, name in enumerate(FILES, start=1):
            path = os.path.join(ASSETS, name)
            if not os.path.isfile(path):
                sys.exit("[slideshow] missing " + path)
            png = open(path, "rb").read()
            if png[:8] != b"\x89PNG\r\n\x1a\n":
                sys.exit("[slideshow] not a PNG: " + path)
            w, h = struct.unpack_from(">I", png, 16)[0], struct.unpack_from(">I", png, 20)[0]
            blob = MAGIC + struct.pack("<III", len(png), w, h) + png
            if len(blob) > SLOT_SECTORS * 512:
                sys.exit("[slideshow] too large for one slot: " + path)
            off = (WALL_LBA + slot * SLOT_SECTORS) * 512
            f.seek(off)
            f.write(blob)
            f.flush()
            print("[slideshow] slot %d <- %s (%dx%d, %d bytes)" % (slot, name, w, h, len(blob)))
    print("[slideshow] done")

if __name__ == "__main__":
    main()
