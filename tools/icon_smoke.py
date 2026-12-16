#!/usr/bin/env python3
# BerryOS #05 smoke: drag a desktop icon to a new grid cell and persist it.
import os, socket, subprocess, sys, time
from PIL import Image, ImageChops
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
klog = os.path.join(BUILD, "icon_smoke_%d.log" % int(time.time() * 1000))
cap = os.path.join(BUILD, "icon_smoke.cur.ppm")

def boot(port):
    p = subprocess.Popen([QEMU, "-cpu", "max", "-m", "256",
        "-drive", "file=%s,format=raw,if=ide" % os.path.join(BUILD, "disk.img"),
        "-boot", "c", "-vga", "std", "-display", "none",
        "-monitor", "tcp:127.0.0.1:%d,server,nowait" % port,
        "-debugcon", "file:%s" % klog, "-no-reboot"],
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    s = None
    for _ in range(150):
        try:
            s = socket.create_connection(("127.0.0.1", port), timeout=1.0); break
        except OSError: time.sleep(0.1)
    if s is None: p.kill(); sys.exit("[icon_smoke] no monitor")
    time.sleep(8)
    return p, s

def mon(s, c, w=0.1): s.sendall((c + "\n").encode()); time.sleep(w)
def log():
    try: return open(klog, "rb").read().decode("latin-1")
    except OSError: return ""

def locate(s):
    mon(s, "screendump " + cap.replace("\\", "/"), 0.5)
    im = Image.open(cap).convert("RGB")
    d = ImageChops.difference(im, Image.new("RGB", im.size, (0, 0, 0)))
    r, g, b = d.split()
    mask = ImageChops.lighter(ImageChops.lighter(r, g), b).convert("L")
    bb = mask.point(lambda v: 255 if v == 0 else 0).getbbox()
    return ((bb[0] + bb[2]) // 2, (bb[1] + bb[3]) // 2) if bb else None

checks=[]
def ck(n, ok):
    print("  %-26s %s" % (n, "ok" if ok else "FAIL")); checks.append(ok)

p, s = boot(45817)
cur = locate(s)
if cur:
    mon(s, "mouse_move %d %d" % (72 - cur[0], 92 - cur[1]), 0.4)
    mon(s, "mouse_button 1", 0.3)              # press first icon
    mon(s, "mouse_move 336 220", 0.4)          # drag to cell (2,1)
    mon(s, "mouse_button 0", 0.4)              # drop
t = log()
ck("icon moved", "[ICON] moved Terminal" in t)
ck("position saved", "icon positions saved" in t)
ck("no accidental open", "win_open_app" not in t and "[WM] open" not in t)
s.close(); p.terminate(); p.wait(timeout=5)

# Second boot: persistence is restored from icons.pos on BerryFS.
p, s = boot(45819)
ck("position restored on reboot", "icon positions loaded" in log())
s.close(); p.terminate(); p.wait(timeout=5)

if not all(checks):
    print("\n".join(log().splitlines()[-12:])); sys.exit("[icon_smoke] FAIL")
print("[icon_smoke] PASS")
