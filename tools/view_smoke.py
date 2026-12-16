#!/usr/bin/env python3
# BerryOS #33 smoke: shot -> view round trip.  A saved framebuffer PNG is
# decoded from its BWPX disk slot and blitted into the Canvas window.
import os, socket, subprocess, sys, time
from PIL import Image
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
PORT = 45928
KM = {c: c for c in "abcdefghijklmnopqrstuvwxyz0123456789"}
KM.update({" ": "spc", "\n": "ret"})
klog = os.path.join(BUILD, "view_smoke_%d.log" % int(time.time() * 1000))
cap = os.path.join(BUILD, "view_smoke.ppm")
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
if s is None: p.kill(); sys.exit("[view_smoke] no monitor")
def mon(c, w=0.12): s.sendall((c + "\n").encode()); time.sleep(w)
def keys(t):
    for c in t: mon("sendkey " + KM.get(c, c))
    mon("sendkey ret", 1.5)
def log():
    try: return open(klog, "rb").read().decode("latin-1")
    except OSError: return ""
checks=[]
def ck(n, ok):
    print("  %-26s %s" % (n, "ok" if ok else "FAIL")); checks.append(ok)
time.sleep(8)
keys("shot")
keys("view 0")
mon("screendump " + cap.replace("\\", "/"), 1.0)
t = log()
ck("shot wrote slot", "bytes -> disk slot" in t)
ck("view decoded slot", "view: slot 0 on Canvas" in t)
ck("no kernel panic", "PANIC" not in t)
try:
    im = Image.open(cap).convert("RGB")
    n = sum(1 for y in range(170, 640, 4) for x in range(250, 1000, 4)
            if im.getpixel((x, y)) not in [(12, 18, 24), (16, 24, 32)])
    ck("image blitted to Canvas", n > 200)
except Exception as e:
    print("  image error:", e); ck("image blitted to Canvas", False)
s.close()
if p.poll() is None:
    p.terminate()
    try: p.wait(timeout=5)
    except Exception: p.kill()
if not all(checks):
    print("\n".join(log().splitlines()[-12:])); sys.exit("[view_smoke] FAIL")
print("[view_smoke] PASS")
