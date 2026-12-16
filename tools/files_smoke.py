#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
#
# Smoke test for the .bppg file manager: open the Files app, click its "list"
# button, and assert the :run action actually executed `bas` in the shell.
# The proof is in the debugcon transcript: "woven packages" / a basket listing
# appears after the injected command, and the button echoes "+ bas".
import os
import socket
import subprocess
import sys
import time
from PIL import Image, ImageChops

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = os.environ.get("QEMU", r"C:\Program Files\qemu\qemu-system-x86_64.exe")
PORT = 45641
SHOT = os.path.join(BUILD, "files_smoke")
CURSOR = (0, 0, 0)
# Files window 240,150,760,560; client origin (246,176); "list" button at
# client (26,78,164,44) -> screen center (246+26+82, 176+78+22) = (354, 276).
LIST_BTN = (354, 276)
KEYMAP = {c: c for c in "abcdefghijklmnopqrstuvwxyz0123456789"}
KEYMAP.update({c: "shift-" + c.lower() for c in "ABCDEFGHIJKLMNOPQRSTUVWXYZ"})
KEYMAP.update({" ": "spc", "\n": "ret"})


def main():
    img = os.path.join(BUILD, "disk.img")
    if not os.path.isfile(img):
        sys.exit("[files_smoke] missing disk.img")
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
        sys.exit("[files_smoke] no QEMU monitor")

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

    time.sleep(6)
    keys("pane open Files\n")
    ok_open = "raised Files" in log()

    cur = locate()
    if cur:
        mon("mouse_move %d %d" % (LIST_BTN[0] - cur[0], LIST_BTN[1] - cur[1]), 0.5)
        mon("mouse_button 1", 0.3); mon("mouse_button 0", 0.2)
    time.sleep(1.0)
    tail = log()
    # Opening the app runs `bas` once from its run script.  Clicking the
    # "list" button injects another `bas` via :run, so a SECOND basket
    # listing in the transcript is proof the button executed the command.
    # (The "+ bas" echo goes to the on-screen tcon, not the debugcon log.)
    n_list = tail.count("woven packages")
    ok_run = n_list >= 2
    ok_list = "selftest.txt" in tail or "hello.bppg" in tail

    print("  %-22s %s" % ("open Files app", "ok" if ok_open else "FAIL"))
    print("  %-22s %s" % (":run button ran bas", "ok" if ok_run else "FAIL")
          + " (%d listings)" % n_list)
    print("  %-22s %s" % ("basket content shown", "ok" if ok_list else "FAIL"))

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
    if not (ok_open and ok_run and ok_list):
        print("---- tail ----")
        print("\n".join(tail.splitlines()[-20:]))
        sys.exit("[files_smoke] FAIL")
    print("[files_smoke] PASS")


if __name__ == "__main__":
    main()
