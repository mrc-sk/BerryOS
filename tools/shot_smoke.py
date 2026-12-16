#!/usr/bin/env python3
# BerryOS #37 smoke: screenshot writes a valid PNG into the disk wallpaper slot.
import io, os, socket, subprocess, sys, time
from PIL import Image
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
PORT = 45827
KM = {c: c for c in "abcdefghijklmnopqrstuvwxyz0123456789"}
KM.update({" ": "spc", "\n": "ret"})
klog = os.path.join(BUILD, "shot_smoke_%d.log" % int(time.time() * 1000))
disk = os.path.join(BUILD, "disk.img")
p = subprocess.Popen([QEMU, "-cpu", "max", "-m", "256",
    "-drive", "file=%s,format=raw,if=ide" % disk,
    "-boot", "c", "-vga", "std", "-display", "none",
    "-monitor", "tcp:127.0.0.1:%d,server,nowait" % PORT,
    "-debugcon", "file:%s" % klog, "-no-reboot"],
    stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
s = None
for _ in range(150):
    try:
        s = socket.create_connection(("127.0.0.1", PORT), timeout=1.0); break
    except OSError: time.sleep(0.1)
if s is None: p.kill(); sys.exit("[shot_smoke] no monitor")
def keys(t, wait=0.08):
    for c in t:
        s.sendall(("sendkey " + KM.get(c, c) + "\n").encode()); time.sleep(wait)
    s.sendall(b"sendkey ret\n")
def log():
    try: return open(klog, "rb").read().decode("latin-1")
    except OSError: return ""
checks=[]
def ck(n, ok):
    print("  %-26s %s" % (n, "ok" if ok else "FAIL")); checks.append(ok)
time.sleep(8)
keys("shot 0 0 320 200")
time.sleep(3.0)                      # encoding 192 KB on 100 Hz PIT needs time
t = log()
line = [l for l in t.splitlines() if l.startswith("shot:")]
ck("shot reports bytes", bool(line) and "bytes -> disk slot" in line[-1])
keys("pane wall", 0.06)
time.sleep(1.0)
ck("wallpaper reloads", "wallpaper reloaded from disk" in log())
s.close()
if p.poll() is None:
    p.terminate()
    try: p.wait(timeout=5)
    except Exception: p.kill()
# Inspect the PNG that was written into the wallpaper slot on disk.
blob = open(disk, "rb").read()[16384 * 512 + 16:]  # skip the 16-byte BWPX header
try:
    im = Image.open(io.BytesIO(blob))
    ck("PNG signature + size", im.size == (320, 200) and im.mode == "RGB")
    im.verify()
    ck("PNG decodes cleanly", True)
except Exception as e:
    print("  PNG error:", e)
    ck("PNG signature + size", False)
    ck("PNG decodes cleanly", False)
if not all(checks):
    print("\n".join(log().splitlines()[-12:])); sys.exit("[shot_smoke] FAIL")
print("[shot_smoke] PASS")
