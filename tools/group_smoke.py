#!/usr/bin/env python3
# BerryOS #04 smoke: two Terminals share one taskbar button; click cycles.
import os, socket, subprocess, sys, time
from PIL import Image, ImageChops
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
PORT = 45811
KM = {c: c for c in "abcdefghijklmnopqrstuvwxyz0123456789"}
KM.update({" ": "spc", "\n": "ret"})
cap = os.path.join(BUILD, "group_smoke.cur.ppm")
klog = os.path.join(BUILD, "group_smoke_%d.log" % int(time.time() * 1000))
p = subprocess.Popen([QEMU, "-cpu", "max", "-m", "256",
    "-drive", "file=%s,format=raw,if=ide" % os.path.join(BUILD, "disk.img"),
    "-boot", "c", "-vga", "std", "-display", "none",
    "-monitor", "tcp:127.0.0.1:%d,server,nowait" % PORT,
    "-debugcon", "file:%s" % klog, "-no-reboot"],
    stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
s = None
for _ in range(150):
    try:
        s = socket.create_connection(("127.0.0.1", PORT), timeout=1.0); break
    except OSError: time.sleep(0.1)
if s is None: p.kill(); sys.exit("[group_smoke] no monitor")
def mon(c, w=0.1): s.sendall((c + "\n").encode()); time.sleep(w)
def keys(t):
    for c in t: mon("sendkey " + KM.get(c, c), 0.05)
    time.sleep(0.5)
def log():
    try: return open(klog, "rb").read().decode("latin-1")
    except OSError: return ""
def locate():
    time.sleep(0.3); mon("screendump %s" % cap.replace("\\", "/"), 0.5)
    im = Image.open(cap).convert("RGB")
    d = ImageChops.difference(im, Image.new("RGB", im.size, (0, 0, 0)))
    r, g, b = d.split()
    mask = ImageChops.lighter(ImageChops.lighter(r, g), b).convert("L")
    bb = mask.point(lambda v: 255 if v == 0 else 0).getbbox()
    return ((bb[0] + bb[2]) // 2, (bb[1] + bb[3]) // 2) if bb else None
checks=[]
def ck(n, ok):
    print("  %-26s %s" % (n, "ok" if ok else "FAIL")); checks.append(ok)
time.sleep(8)
keys("pane newterm\n")
keys("pane newterm\n")
ck("two Terminals opened", log().count("opened another Terminal") >= 2)
cur = locate()
if cur:
    # first taskbar button centre at x~230, y = 1024-17 (TASKBAR_H=34)
    mon("mouse_move %d %d" % (230 - cur[0], (1024 - 17) - cur[1]), 0.5)
mon("mouse_button 1", 0.3); mon("mouse_button 0", 0.3)
ck("group button cycles focus", "[WM] group cycle Terminal" in log())
s.close()
if p.poll() is None:
    p.terminate()
    try: p.wait(timeout=5)
    except Exception: p.kill()
if not all(checks):
    print("\n".join(log().splitlines()[-12:])); sys.exit("[group_smoke] FAIL")
print("[group_smoke] PASS")
