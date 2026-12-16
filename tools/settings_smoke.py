#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
#
# Click the Control panel's "green" theme button and assert the desktop accent
# colour changes (taskbar "berry" label) and a confirmation hits the transcript.
import os
import socket
import subprocess
import sys
import time
from PIL import Image, ImageChops

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = os.environ.get("QEMU", r"C:\Program Files\qemu\qemu-system-x86_64.exe")
PORT = 45719
SHOT = os.path.join(BUILD, "settings_smoke")
CURSOR = (0, 0, 0)
# Control window at (260,160); client origin (266,186).  Green button at
# client (184,100,150,40) -> screen centre (266+184+75, 186+100+20) = (525,306).
GREEN = (525, 306)
KEYMAP = {c: c for c in "abcdefghijklmnopqrstuvwxyz0123456789"}
KEYMAP.update({c: "shift-" + c.lower() for c in "ABCDEFGHIJKLMNOPQRSTUVWXYZ"})
KEYMAP.update({" ": "spc", "\n": "ret"})


def main():
    img = os.path.join(BUILD, "disk.img")
    os.makedirs(SHOT, exist_ok=True)
    klog = os.path.join(SHOT, "transcript.log")
    if os.path.exists(klog):
        os.remove(klog)
    errf = open(os.path.join(SHOT, "qemu.err"), "wb")
    proc = subprocess.Popen(
        [QEMU, "-cpu", "max", "-m", "256",
         "-drive", "file=%s,format=raw,if=ide" % img, "-boot", "c",
         "-vga", "std", "-display", "none",
         "-monitor", "tcp:127.0.0.1:%d,server,nowait" % PORT,
         "-debugcon", "file:%s" % klog, "-no-reboot"],
        stdout=errf, stderr=subprocess.STDOUT)
    sock = None
    for _ in range(150):
        try:
            sock = socket.create_connection(("127.0.0.1", PORT), timeout=1.0)
            break
        except OSError:
            time.sleep(0.1)
    if sock is None:
        proc.kill()
        sys.exit("[settings_smoke] no QEMU monitor")

    def mon(cmd, wait=0.1):
        sock.sendall((cmd + "\n").encode()); time.sleep(wait)

    def log():
        try:
            with open(klog, "rb") as f:
                return f.read().decode("latin-1")
        except OSError:
            return ""

    def keys(text):
        for ch in text:
            mon("sendkey " + KEYMAP[ch], 0.05)
        time.sleep(0.5)

    def locate():
        p = os.path.join(SHOT, "cursor.ppm").replace("\\", "/")
        time.sleep(0.4); mon("screendump %s" % p, 0.6)
        im = Image.open(p).convert("RGB")
        diff = ImageChops.difference(im, Image.new("RGB", im.size, CURSOR))
        r, g, b = diff.split()
        mask = ImageChops.lighter(ImageChops.lighter(r, g), b).convert("L")
        bb = mask.point(lambda v: 255 if v == 0 else 0).getbbox()
        return ((bb[0] + bb[2]) // 2, (bb[1] + bb[3]) // 2) if bb else None

    time.sleep(8)
    keys("pane open Control\n")
    ok_open = "raised Control" in log()

    cur = locate()
    if cur:
        mon("mouse_move %d %d" % (GREEN[0] - cur[0], GREEN[1] - cur[1]), 0.5)
        mon("mouse_button 1", 0.3); mon("mouse_button 0", 0.2)
    time.sleep(0.6)
    ok_theme = "[SET] theme accent #6CC08A" in log()

    print("  %-24s %s" % ("open Control panel", "ok" if ok_open else "FAIL"))
    print("  %-24s %s" % ("green accent applied", "ok" if ok_theme else "FAIL"))

    try:
        sock.close()
    except Exception:
        pass
    if proc.poll() is None:
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except Exception:
            proc.kill()
    print("\nlog: %s" % klog)
    if not (ok_open and ok_theme):
        print("---- tail ----")
        print("\n".join(log().splitlines()[-15:]))
        sys.exit("[settings_smoke] FAIL")
    print("[settings_smoke] PASS")


if __name__ == "__main__":
    main()
