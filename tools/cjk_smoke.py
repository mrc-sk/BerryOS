#!/usr/bin/env python3
# BerryOS #31/#32 smoke: 12x12 CJK glyphs render; pinyin commits UTF-8.
import os, socket, subprocess, sys, time
from PIL import Image
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
PORT = 45920
KM = {c: c for c in "abcdefghijklmnopqrstuvwxyz0123456789"}
KM.update({" ": "spc", "\n": "ret"})
klog = os.path.join(BUILD, "cjk_smoke_%d.log" % int(time.time() * 1000))
cap = os.path.join(BUILD, "cjk_smoke.ppm")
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
if s is None: p.kill(); sys.exit("[cjk_smoke] no monitor")
def mon(c, w=0.09): s.sendall((c + "\n").encode()); time.sleep(w)
def keys(t):
    for c in t: mon("sendkey " + KM.get(c, c))
def log():
    try: return open(klog, "rb").read()
    except OSError: return b""
checks=[]
def ck(n, ok):
    print("  %-26s %s" % (n, "ok" if ok else "FAIL")); checks.append(ok)
time.sleep(8)
keys("hanzi"); mon("sendkey ret", 1.5)
mon("screendump " + cap.replace("\\", "/"), 1.0)
t = log()
ck("cjk command", b"67 glyphs" in t)
ck("no kernel panic", b"PANIC" not in t)
try:
    im = Image.open(cap).convert("RGB")
    green = sum(1 for y in range(160, 260) for x in range(250, 700)
                if im.getpixel((x, y)) == (0x9B, 0xD7, 0x70))
    ck("glyphs rendered", green > 100)
except Exception as e:
    print("  image error:", e); ck("glyphs rendered", False)
keys("ime"); mon("sendkey ret", 0.8)
ck("IME toggled", b"IME on" in log())
keys("hao"); mon("sendkey spc", 0.5)
ck("pinyin -> UTF-8", b"\xe5\xa5\xbd" in log())   # 好
s.close()
if p.poll() is None:
    p.terminate()
    try: p.wait(timeout=5)
    except Exception: p.kill()
if not all(checks):
    print("\n".join(log().decode("latin-1").splitlines()[-12:])); sys.exit("[cjk_smoke] FAIL")
print("[cjk_smoke] PASS")
