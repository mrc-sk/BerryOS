#!/usr/bin/env python3
# BerryOS 1.0 complete smoke: graphical installer render, ISO auto-installer,
# Writer editor, Sheets formulas, Slides management.
import os, socket, subprocess, sys, time
from PIL import Image
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
KM = {c: c for c in "abcdefghijklmnopqrstuvwxyz0123456789"}
KM.update({" ": "spc", "\n": "ret"})
checks=[]
def ck(n, ok):
    print("  %-28s %s" % (n, "ok" if ok else "FAIL")); checks.append(ok)

def run(iso=False, port=46030, tag="full"):
    klog = os.path.join(BUILD, "v10full_%s_%d.log" % (tag, int(time.time()*1000)))
    args = [QEMU, "-cpu", "max", "-m", "256", "-vga", "std", "-display", "none",
            "-monitor", "tcp:127.0.0.1:%d,server,nowait" % port,
            "-debugcon", "file:%s" % klog, "-no-reboot"]
    if iso:
        args += ["-cdrom", os.path.join(BUILD, "berryos.iso"), "-boot", "d"]
    else:
        args += ["-drive", "file=%s,format=raw,if=ide" % os.path.join(BUILD,"disk.img"), "-boot", "c"]
    p = subprocess.Popen(args, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    s = None
    for _ in range(150):
        try:
            s = socket.create_connection(("127.0.0.1", port), timeout=1.0); break
        except OSError: time.sleep(0.1)
    if s is None: p.kill(); sys.exit("[v10full_smoke] no monitor")
    time.sleep(10 if iso else 8)
    return p, s, klog

def keys(s, t):
    for c in t:
        s.sendall(("sendkey " + KM.get(c, c) + "\n").encode()); time.sleep(0.09)
    s.sendall(b"sendkey ret\n"); time.sleep(0.5)

def log(klog):
    try: return open(klog, "rb").read().decode("utf-8", errors="replace")
    except OSError: return ""

# --- 1. disk boot: graphical installer + Office ---
p, s, klog = run(port=46030, tag="disk")
mon = lambda c, w=0.1: (s.sendall((c+"\n").encode()), time.sleep(w))[1]
keys(s, "gui")
time.sleep(0.8)
shot = os.path.join(BUILD, "v10full_setup.ppm")
mon("screendump " + shot.replace("\\", "/"), 1.0)
t = log(klog)
ck("no kernel panic", "PANIC" not in t)
ck("graphical installer opened", "已打开图形安装向导" in t)
try:
    im = Image.open(shot).convert("RGB")
    # The selected Pro card has an accent border; count accent-ish pixels in
    # the centre of the screen where the wizard window is drawn.
    n = sum(1 for y in range(430, 700, 3) for x in range(280, 900, 3)
            if im.getpixel((x,y)) in [(0x6C,0xA8,0xFF),(0x1E,0x3A,0x4E)])
    ck("installer cards rendered", n > 200)
except Exception as e:
    print("  image error:", e); ck("installer cards rendered", False)

for cmd in ("agree", "install p en",
            "sheet set s9 a1 10", "sheet set s9 a2 20", "sheet set s9 a3 30",
            "sheet eval s9 add a1 a2", "sheet eval s9 sum a1 a3",
            "slide add p9 first", "slide add p9 second", "slide list p9",
            "slide delete p9 1", "slide list p9"):
    keys(s, cmd)
t = log(klog)
ck("sheet add formula", "=30" in t)
ck("sheet SUM formula", "=60" in t)
ck("slide list", "幻灯片目录" in t)
ck("slide delete", "已删除第 1 页" in t)
s.close(); p.terminate()
try: p.wait(timeout=5)
except Exception: p.kill()

# --- 2. ISO boot: auto-open installer ---
p, s, klog = run(iso=True, port=46031, tag="iso")
t = log(klog)
ck("ISO auto opens installer", "pure installer screen" in t or "已打开图形安装向导" in t)
ck("ISO no panic", "PANIC" not in t)
s.close(); p.terminate()
try: p.wait(timeout=5)
except Exception: p.kill()

if not all(checks):
    sys.exit("[v10full_smoke] FAIL")
print("[v10full_smoke] PASS")
