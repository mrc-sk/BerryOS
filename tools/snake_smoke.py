#!/usr/bin/env python3
# BerryOS #50 smoke: Snake renders on the Canvas and Q exits cleanly.
import os, socket, subprocess, sys, time
from PIL import Image
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
PORT = 45891
KM = {c: c for c in "abcdefghijklmnopqrstuvwxyz0123456789"}
KM.update({" ": "spc", "\n": "ret"})
klog = os.path.join(BUILD, "snake_smoke_%d.log" % int(time.time() * 1000))
cap = os.path.join(BUILD, "snake_smoke.ppm")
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
if s is None: p.kill(); sys.exit("[snake_smoke] no monitor")
def mon(c, w=0.1): s.sendall((c + "\n").encode()); time.sleep(w)
def keys(t, w=0.1):
    for c in t: mon("sendkey " + KM.get(c, c), w)
def log():
    try: return open(klog, "rb").read().decode("latin-1")
    except OSError: return ""
checks=[]
def ck(n, ok):
    print("  %-26s %s" % (n, "ok" if ok else "FAIL")); checks.append(ok)
time.sleep(8)
keys("play")
mon("sendkey ret", 2.0)
mon("screendump " + cap.replace("\\", "/"), 1.0)
try:
    im = Image.open(cap).convert("RGB")
    green = sum(1 for y in range(180, 750) for x in range(250, 1010)
                if (lambda c: c[1] > 120 and c[0] < 150 and c[2] < 160)(im.getpixel((x, y))))
    ck("snake rendered", green > 100)
except Exception as e:
    print("  screenshot error:", e); ck("snake rendered", False)
for k in ("d", "w", "a", "s"):
    mon("sendkey " + k, 0.3)
mon("sendkey q", 2.0)
t = log()
ck("Q exits cleanly", "game over" in t)
ck("no kernel panic", "PANIC" not in t)
s.close()
if p.poll() is None:
    p.terminate()
    try: p.wait(timeout=5)
    except Exception: p.kill()
if not all(checks):
    print("\n".join(log().splitlines()[-12:])); sys.exit("[snake_smoke] FAIL")
print("[snake_smoke] PASS")
