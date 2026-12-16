#!/usr/bin/env python3
# BerryOS #29 smoke: uproot -> trash -> restore keeps file content intact.
import os, socket, subprocess, sys, time
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
PORT = 45749
KM = {c: c for c in "abcdefghijklmnopqrstuvwxyz0123456789"}
KM.update({" ": "spc", "\n": "ret", "-": "minus", ".": "dot"})
klog = os.path.join(BUILD, "trash_smoke.log")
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
if s is None: p.kill(); sys.exit("[trash_smoke] no monitor")
def keys(t):
    for c in t:
        s.sendall(("sendkey " + KM[c] + "\n").encode()); time.sleep(0.05)
    time.sleep(0.5)
def log():
    try: return open(klog, "rb").read().decode("latin-1")
    except OSError: return ""
checks=[]
def ck(n, ok):
    print("  %-26s %s" % (n, "ok" if ok else "FAIL")); checks.append(ok)
time.sleep(8)
keys("plant trsfile.txt alpha-beta-gamma\n")
keys("taste trsfile.txt\n")
ck("file created", "alpha-beta-gamma" in log())
keys("uproot trsfile.txt\n")
ck("uproot renames", "uprooted trsfile.txt -> tr.trsfile.txt" in log())
keys("trash\n")
ck("trash lists", "tr.trsfile.txt" in log())
keys("taste trsfile.txt\n")
tail = log().split("uprooted trsfile.txt")[-1]
ck("gone from original", "no such file" in tail)
keys("restore trsfile.txt\n")
ck("restore works", "restored trsfile.txt" in log())
keys("taste trsfile.txt\n")
tail2 = log().split("restored trsfile.txt")[-1]
ck("content intact after restore", "alpha-beta-gamma" in tail2)
s.close()
if p.poll() is None:
    p.terminate()
    try: p.wait(timeout=5)
    except Exception: p.kill()
if not all(checks):
    print("\n".join(log().splitlines()[-16:])); sys.exit("[trash_smoke] FAIL")
print("[trash_smoke] PASS")
