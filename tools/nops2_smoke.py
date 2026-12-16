#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
#
# Boot a BerryOS image built with `build.ps1 -NoPS2` and assert the kernel
# survives a machine with NO PS/2 controller.  QEMU always provides an i8042,
# so -DNO_PS2 forces mouse.c down the absent-controller branch: the old code
# hung forever there, before the disk driver, BerryFS or the desktop started.
#
# The check needs no keyboard/mouse input -- it only reads the debugcon log:
#   1. "[M4] PS/2 controller absent"  -> the no-PS2 branch was actually taken
#   2. "[BFS] mounted"                 -> boot got PAST mouse_init to the disk
#   3. "berry>"                        -> the desktop shell came up
#
# Usage:  python tools/nops2_smoke.py
import os
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = os.environ.get("QEMU", r"C:\Program Files\qemu\qemu-system-x86_64.exe")
PORT = 45621

CHECKS = [
    ("no-PS2 branch",  "[M4] PS/2 controller absent"),
    ("disk reached",   "[BFS] mounted"),
    ("shell up",       "berry>"),
]


def main():
    img = os.path.join(BUILD, "disk.img")
    if not os.path.isfile(img):
        sys.exit("[nops2_smoke] missing %s (build with build.ps1 -NoPS2 first)" % img)
    if not os.path.isfile(QEMU):
        sys.exit("[nops2_smoke] QEMU not found: %s" % QEMU)

    os.makedirs(BUILD, exist_ok=True)
    klog = os.path.join(BUILD, "nops2_smoke.log")
    if os.path.exists(klog):
        os.remove(klog)
    errf = open(os.path.join(BUILD, "nops2_smoke.err"), "wb")

    cmd = [QEMU, "-cpu", "max", "-m", "256",
           "-drive", "file=%s,format=raw,if=ide" % img, "-boot", "c",
           "-vga", "std", "-display", "none",
           "-monitor", "tcp:127.0.0.1:%d,server,nowait" % PORT,
           "-debugcon", "file:%s" % klog, "-no-reboot"]
    proc = subprocess.Popen(cmd, stdout=errf, stderr=subprocess.STDOUT)
    time.sleep(12)
    if proc.poll() is None:
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except Exception:
            proc.kill()

    if not os.path.exists(klog):
        sys.exit("[nops2_smoke] no debugcon output -- the VM never booted")
    with open(klog, "r", errors="replace") as f:
        log = f.read()

    ok = True
    for name, needle in CHECKS:
        hit = needle in log
        print("  %-15s %s" % (name, "ok" if hit else "FAIL"))
        ok = ok and hit

    print("\nlog: %s" % klog)
    if not ok:
        print("---- log tail ----")
        print("\n".join(log.splitlines()[-25:]))
        sys.exit("[nops2_smoke] FAIL")
    print("[nops2_smoke] PASS -- boot survives a machine with no PS/2 controller")


if __name__ == "__main__":
    main()
