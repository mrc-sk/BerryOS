#!/usr/bin/env python3
# BerryOS #07/#08/#11/#35/#36 smoke: effects commands + visible framebuffer change.
import os, socket, subprocess, sys, time
from PIL import Image
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
PORT = 45901
KM = {c: c for c in "abcdefghijklmnopqrstuvwxyz0123456789"}
KM.update({" ": "spc", "\n": "ret"})
klog = os.path.join(BUILD, "fx_smoke_%d.log" % int(time.time() * 1000))
before = os.path.join(BUILD, "fx_before.ppm"); after = os.path.join(BUILD, "fx_after.ppm")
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
if s is None: p.kill(); sys.exit("[fx_smoke] no monitor")
def mon(c, w=0.1): s.sendall((c + "\n").encode()); time.sleep(w)
def keys(t):
    for c in t: mon("sendkey " + KM.get(c, c), 0.06)
    mon("sendkey ret", 1.5)
def log():
    try: return open(klog, "rb").read().decode("latin-1")
    except OSError: return ""
checks=[]
def ck(n, ok):
    print("  %-26s %s" % (n, "ok" if ok else "FAIL")); checks.append(ok)
time.sleep(8)
mon("screendump " + before.replace("\\", "/"), 1.0)
for cmd in ("pane alpha 100", "pane talpha 120", "pane scale 3"): keys(cmd)
mon("screendump " + after.replace("\\", "/"), 1.0)
t = log()
ck("no kernel panic", "PANIC" not in t)
ck("alpha applied", "alpha = 100" in t)
ck("terminal alpha applied", "talpha = 120" in t)
ck("scale applied", "scale = 3" in t)
try:
    a = Image.open(before).convert("RGB"); b = Image.open(after).convert("RGB")
    diff = sum(1 for y in range(0, 700, 7) for x in range(0, 1200, 7)
               if a.getpixel((x, y)) != b.getpixel((x, y)))
    ck("framebuffer changed", diff > 200)
except Exception as e:
    print("  image error:", e); ck("framebuffer changed", False)
s.close()
if p.poll() is None:
    p.terminate()
    try: p.wait(timeout=5)
    except Exception: p.kill()
if not all(checks):
    print("\n".join(log().splitlines()[-12:])); sys.exit("[fx_smoke] FAIL")
print("[fx_smoke] PASS")
