#!/usr/bin/env python3
# BerryOS #03/#10 smoke: drag a window to the left edge -> snap; F11 toggles.
import os, socket, subprocess, sys, time
from PIL import Image, ImageChops
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
PORT = 45771
SHOT = os.path.join(BUILD, "snap_smoke")
os.makedirs(SHOT, exist_ok=True)
klog = os.path.join(SHOT, "transcript.log")
if os.path.exists(klog): os.remove(klog)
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
if s is None: p.kill(); sys.exit("[snap_smoke] no monitor")
def mon(c, w=0.1): s.sendall((c + "\n").encode()); time.sleep(w)
def log():
    try: return open(klog, "rb").read().decode("latin-1")
    except OSError: return ""
def locate():
    path = os.path.join(SHOT, "cur.ppm").replace("\\", "/")
    time.sleep(0.3); mon("screendump %s" % path, 0.5)
    im = Image.open(path).convert("RGB")
    d = ImageChops.difference(im, Image.new("RGB", im.size, (0, 0, 0)))
    r, g, b = d.split()
    mask = ImageChops.lighter(ImageChops.lighter(r, g), b).convert("L")
    bb = mask.point(lambda v: 255 if v == 0 else 0).getbbox()
    return ((bb[0] + bb[2]) // 2, (bb[1] + bb[3]) // 2) if bb else None
def move_to(target):
    cur = locate()
    if cur: mon("mouse_move %d %d" % (target[0] - cur[0], target[1] - cur[1]), 0.5)
checks=[]
def ck(n, ok):
    print("  %-26s %s" % (n, "ok" if ok else "FAIL")); checks.append(ok)
time.sleep(8)
# F11 first (no mouse needed)
mon("sendkey f11", 0.4); mon("sendkey f11", 0.4)
ck("F11 fullscreen toggle", log().count("[WM] fullscreen toggle") >= 2)
# Snap: Terminal starts near (180,60); title bar y~72. Drag it to the left edge.
before = len(log())
move_to((600, 72))
mon("mouse_button 1", 0.3)
move_to((4, 72))
mon("mouse_button 0", 0.3)
time.sleep(0.6)
tail = log()[before:]
ck("drag to left edge snaps", "[WM] snap left" in tail)
s.close()
if p.poll() is None:
    p.terminate()
    try: p.wait(timeout=5)
    except Exception: p.kill()
if not all(checks):
    print("\n".join(log().splitlines()[-12:])); sys.exit("[snap_smoke] FAIL")
print("[snap_smoke] PASS")
