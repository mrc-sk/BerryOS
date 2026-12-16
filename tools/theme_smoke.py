#!/usr/bin/env python3
# BerryOS #38 smoke: theme show / save / load round-trip.
import os, socket, subprocess, sys, time
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
PORT = 45767
KM = {c: c for c in "abcdefghijklmnopqrstuvwxyz0123456789"}
KM.update({" ": "spc", "\n": "ret", "-": "minus", ".": "dot"})
klog = os.path.join(BUILD, "theme_smoke.log")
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
if s is None: p.kill(); sys.exit("[theme_smoke] no monitor")
def keys(t):
    for c in t:
        s.sendall(("sendkey " + KM.get(c, c) + "\n").encode()); time.sleep(0.05)
    time.sleep(0.5)
def log():
    try: return open(klog, "rb").read().decode("latin-1")
    except OSError: return ""
checks=[]
def ck(n, ok):
    print("  %-26s %s" % (n, "ok" if ok else "FAIL")); checks.append(ok)
time.sleep(8)
before = len(log())
keys("theme show\n")
t = log()[before:]
ck("show prints 8 theme lines", t.count("theme ") >= 8)
keys("theme save mytheme.theme\n")
ck("save writes file", "saved theme to mytheme.theme" in log())
before = len(log())
keys("taste mytheme.theme\n")
t = log()[before:]
ck("file has theme keys", "theme accent" in t and "theme wall" in t)
before = len(log())
keys("theme load mytheme.theme\n")
t = log()[before:]
ck("load applies 8 lines", t.count("[SET] theme ") >= 8)
ck("load reports success", "loaded theme from mytheme.theme" in t)
s.close()
if p.poll() is None:
    p.terminate()
    try: p.wait(timeout=5)
    except Exception: p.kill()
if not all(checks):
    print("\n".join(log().splitlines()[-16:])); sys.exit("[theme_smoke] FAIL")
print("[theme_smoke] PASS")
