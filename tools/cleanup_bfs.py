#!/usr/bin/env python3
# Clear smoke-test leftovers from BerryFS so inode slots stay available.
# Removes dfp*.txt, dfprobe.txt and old permtest* files.  Keeps seed files.
import os, struct, sys
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DISK = os.path.join(ROOT, "build", "disk.img")
SB = 4096
INODE = SB + 1
NAME_SZ = 24
INODE_SZ = 64

def main():
    if not os.path.isfile(DISK):
        sys.exit("[cleanup_bfs] no disk.img")
    d = bytearray(open(DISK, "rb").read())
    removed = []
    BITMAP = SB + 9
    keep_blocks = set()
    for i in range(64):
        off = INODE * 512 + i * INODE_SZ
        name = bytes(d[off:off + NAME_SZ]).rstrip(b"\x00").decode("latin-1")
        raw = bytes(d[off:off + INODE_SZ])
        if (name.startswith("dfp") or name.startswith("permtest")
                or name.startswith("linktarget") or name.startswith("mylink")
                or name.startswith("work/") or name in ("docs", "docs2", "snap1",
                                                       "aliases.txt", "passwd",
                                                       "selftest.txt", "bp.sysinfo2",
                                                       "s9", "p9", "ioout.txt",
                                                       ".pipe.buf", "gtest.txt",
                                                       "bp.smoke",
                                                       # Installer state: a clean
                                                       # disk must boot into the
                                                       # un-installed wizard.
                                                       "agreed", "edition",
                                                       "lang", "installed")):
            d[off:off + INODE_SZ] = b"\x00" * INODE_SZ
            removed.append(name)
        elif name:
            size = struct.unpack_from("<I", raw, 24)[0]
            nblk = (size + 511) // 512
            blocks = [struct.unpack_from("<I", raw, 32 + b * 4)[0]
                      for b in range(min(nblk, 8))]
            # A seed file whose data blocks were clobbered by earlier tests is
            # useless; drop the inode so the kernel re-plants it at boot.
            if name.endswith(".bppg") and blocks:
                first = blocks[0]
                p = (SB + 10 + first) * 512
                if first == 0 or not any(d[p:p + min(size, 512)]):
                    d[off:off + INODE_SZ] = b"\x00" * INODE_SZ
                    removed.append(name + "(clobbered)")
                    continue
            for block in blocks:
                if block: keep_blocks.add(block)
    # Rebuild the bitmap from the inodes we kept, so fsck sees no leaks.
    # Bitmap is ONE sector (4096 bits = 4096 blocks); clearing 8 sectors
    # would wipe the data area starting at BITMAP+1.
    d[BITMAP * 512:(BITMAP + 1) * 512] = b"\x00" * 512
    for block in keep_blocks:
        if block < 4096:
            d[BITMAP * 512 + block // 8] |= 1 << (block % 8)
    open(DISK, "wb").write(d)
    print("[cleanup_bfs] removed %d inodes: %s" % (len(removed), ", ".join(removed[:8])))

if __name__ == "__main__":
    main()
