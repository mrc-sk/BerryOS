#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
#
# Smoke test for: virtual workspaces + tile (pane ws/tile), .bppg def/end
# custom commands (/sysinfo2), and the settings panel (control.bppg + def).
# All assertions come from the debugcon transcript; keys are typed with the
# QEMU monitor so real scan codes travel through the PS/2 driver.
import os
import socket
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = os.environ.get("QEMU", r"C:\Program Files\qemu\qemu-system-x86_64.exe")
PORT = 45713
KEYMAP = {c: c for c in "abcdefghijklmnopqrstuvwxyz0123456789"}
KEYMAP.update({c: "shift-" + c.lower() for c in "ABCDEFGHIJKLMNOPQRSTUVWXYZ"})
KEYMAP.update({" ": "spc", "\n": "ret", "-": "minus", "/": "slash",
               "?": "shift-slash", ".": "dot"})


def main():
    img = os.path.join(BUILD, "disk.img")
    if not os.path.isfile(img):
        sys.exit("[features_smoke] missing disk.img")
    klog = os.path.join(BUILD, "features_smoke.log")
    if os.path.exists(klog):
        os.remove(klog)
    errf = open(os.path.join(BUILD, "features_smoke.err"), "wb")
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
        sys.exit("[features_smoke] no QEMU monitor")

    def mon(cmd, wait=0.05):
        sock.sendall((cmd + "\n").encode()); time.sleep(wait)

    def log():
        try:
            with open(klog, "rb") as f:
                return f.read().decode("latin-1")
        except OSError:
            return ""

    def keys(text):
        for ch in text:
            mon("sendkey " + KEYMAP.get(ch, ch), 0.05)
        time.sleep(0.5)

    results = []
    def check(name, ok, detail=""):
        print("  %-28s %s%s" % (name, "ok" if ok else "FAIL", detail))
        results.append(ok)

    time.sleep(8)
    # ---- 1. def/end: control.bppg registers /sysinfo2 at load time ----
    # The package may already exist on disk from a prior run (def_flush never
    # overwrites), so assert the program loaded rather than the one-time log.
    check("control.bppg loaded", "app loaded: control.bppg" in log())
    before = len(log())
    keys("/sysinfo2\n")
    tail = log()[before:]
    check("/sysinfo2 runs", "system info via a .bppg command" in tail or "MiB free" in tail,
          "" if tail else "")

    # ---- 2. workspace switch + tile via shell ----
    keys("pane ws 2\n")
    check("pane ws 2", "switched to workspace 2" in log())
    keys("pane\n")
    check("workspace 2 listed", "workspace 0000000000000002" in log()
          or "workspace 2" in log())
    keys("pane open Basket\n")
    keys("pane tile\n")
    check("pane tile", "tiled (" in log())   # output is "tiled (<layout>) windows..."
    keys("pane ws 1\n")
    check("pane ws 1", "switched to workspace 1" in log())

    # ---- 3. settings panel app exists ----
    keys("pane\n")
    check("Control app present", "Control" in log())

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
        print("---- [BPPG]/pane lines ----")
        print("\n".join(l for l in log().splitlines()
                         if "[BPPG]" in l or "workspace" in l or "switched" in l
                         or "tiled" in l or "sysinfo" in l))
        sys.exit("[features_smoke] FAIL")
    print("[features_smoke] PASS")


if __name__ == "__main__":
    main()
