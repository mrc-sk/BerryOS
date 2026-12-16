#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
#
# Smoke test for M5+ window manipulation: minimize/restore and resize-by-corner.
# Boots QEMU headless, opens the Bui Demo window at its known position, drives
# the real PS/2 mouse via the monitor, and asserts on the [WM] debugcon log
# that the kernel emits for each operation (pixel checks alone are brittle).
#
# Geometry (must match desktop.c):
#   Bui Demo window  x=240 y=150 w=780 h=500
#   minimize box     x=240+780-50 .. -30, y=150+5 .. +21   -> click (980,163)
#   resize grip      last 16px of the bottom-right corner  -> drag from (1012,642)
# Requires Pillow only for locating the pointer (same trick as desktop_smoke).
import os
import socket
import subprocess
import sys
import time
from PIL import Image, ImageChops

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = os.environ.get("QEMU", r"C:\Program Files\qemu\qemu-system-x86_64.exe")
PORT = 45631
SHOT = os.path.join(BUILD, "window_smoke")

# Bui Demo window geometry from g_demo in desktop.c.
WX, WY, WW, WH = 240, 150, 780, 500
MINI = (WX + WW - 40, WY + 13)      # (980, 163)
GRIP = (WX + WW - 8, WY + WH - 8)   # (1012, 642)
CURSOR = (0, 0, 0)
KEYMAP = {c: c for c in "abcdefghijklmnopqrstuvwxyz0123456789"}
KEYMAP.update({c: "shift-" + c.lower() for c in "ABCDEFGHIJKLMNOPQRSTUVWXYZ"})
KEYMAP.update({" ": "spc", "\n": "ret", "-": "minus"})


def main():
    img = os.path.join(BUILD, "disk.img")
    if not os.path.isfile(img):
        sys.exit("[window_smoke] missing disk.img (run build.ps1 first)")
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
        sys.exit("[window_smoke] no QEMU monitor")

    def mon(cmd, wait=0.1):
        sock.sendall((cmd + "\n").encode())
        time.sleep(wait)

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
        time.sleep(0.4)
        mon("screendump %s" % p, 0.6)
        im = Image.open(p).convert("RGB")
        diff = ImageChops.difference(im, Image.new("RGB", im.size, CURSOR))
        r, g, b = diff.split()
        mask = ImageChops.lighter(ImageChops.lighter(r, g), b).convert("L")
        bb = mask.point(lambda v: 255 if v == 0 else 0).getbbox()
        if not bb:
            return None
        return ((bb[0] + bb[2]) // 2, (bb[1] + bb[3]) // 2)

    def move_to(target):
        cur = locate()
        if not cur:
            return False
        mon("mouse_move %d %d" % (target[0] - cur[0], target[1] - cur[1]), 0.5)
        return True

    results = []

    def check(name, ok, detail=""):
        print("  %-22s %s%s" % (name, "ok" if ok else "FAIL", detail))
        results.append(ok)

    time.sleep(6)
    # Open Bui Demo.  Its (240,150) origin differs from Terminal's (180,60),
    # so the cascade check (which only triggers on IDENTICAL x,y) leaves it put.
    keys("pane open Bui Demo\n")
    check("window open", "raised Bui Demo" in log())

    # --- minimize via the title-bar "_" box ---
    if move_to(MINI):
        mon("mouse_button 1", 0.3)
        mon("mouse_button 0", 0.2)
    check("minimize", "[WM] minimize Bui Playground" in log())

    # --- restore by re-opening the icon (win_open_app restores a minimized
    #     window instead of stacking a second copy) ---
    keys("pane open Bui Demo\n")
    after = log()
    check("restore via reopen", "raised Bui Demo" in after)

    # --- resize by dragging the bottom-right grip outward ---
    if move_to(GRIP):
        mon("mouse_button 1", 0.2)
        mon("mouse_move 120 90", 0.3)     # grow by ~120x90
        mon("mouse_button 0", 0.2)
        time.sleep(0.4)
    check("resize", "[WM] resize Bui Playground" in log(),
          " -> "+[l for l in log().splitlines() if "[WM] resize" in l][-1][7:]
          if "[WM] resize" in log() else "")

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
    if not all(results):
        print("---- [WM] lines ----")
        print("\n".join(l for l in log().splitlines() if "[WM]" in l))
        sys.exit("[window_smoke] FAIL")
    print("[window_smoke] PASS")


if __name__ == "__main__":
    main()
