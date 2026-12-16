#!/usr/bin/env python3
# BerryOS #16 smoke: Up recalls the previous command line; executing it again.
import os, socket, subprocess, sys, time
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
PORT = 45751
KM = {c: c for c in "abcdefghijklmnopqrstuvwxyz0123456789"}
KM.update({" ": "spc", "\n": "ret", "-": "minus", ".": "dot", "!": "shift-1"})
klog = os.path.join(BUILD, "history_smoke.log")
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
if s is None: p.kill(); sys.exit("[history_smoke] no monitor")
def cmd(c, w=0.1): s.sendall((c + "\n").encode()); time.sleep(w)
def keys(t):
    for c in t: cmd("sendkey " + KM[c], 0.05)
    time.sleep(0.5)
def log():
    try: return open(klog, "rb").read().decode("latin-1")
    except OSError: return ""
checks=[]
def ck(n, ok):
    print("  %-26s %s" % (n, "ok" if ok else "FAIL")); checks.append(ok)
time.sleep(8)
keys("roots\n")
keys("season\n")
keys("history\n")
hlog = log()
ck("history lists commands", "roots" in hlog and "season" in hlog and "1  " in hlog)
# Replay entry 1 (roots) via !1 -> banner should appear again.
before = len(log())
keys("!1\n")
tail = log()[before:]
ck("!N replays entry", "BerryOS 1.0" in tail)
s.close()
if p.poll() is None:
    p.terminate()
    try: p.wait(timeout=5)
    except Exception: p.kill()
if not all(checks):
    print("\n---- tail ----"); print("\n".join(log().splitlines()[-20:])); sys.exit("[history_smoke] FAIL")
print("[history_smoke] PASS")
