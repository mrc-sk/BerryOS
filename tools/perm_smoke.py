#!/usr/bin/env python3
# BerryOS #24 smoke: chmod ro blocks writes without destroying the file.
import os, socket, subprocess, sys, time
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
PORT = 45835
KM = {c: c for c in "abcdefghijklmnopqrstuvwxyz0123456789"}
KM.update({" ": "spc", "\n": "ret"})
klog = os.path.join(BUILD, "perm_smoke_%d.log" % int(time.time() * 1000))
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
if s is None: p.kill(); sys.exit("[perm_smoke] no monitor")
def keys(t):
    for c in t:
        s.sendall(("sendkey " + KM.get(c, c) + "\n").encode()); time.sleep(0.05)
    s.sendall(b"sendkey ret\n"); time.sleep(0.7)
def log():
    try: return open(klog, "rb").read().decode("latin-1")
    except OSError: return ""
checks=[]
def ck(n, ok):
    print("  %-26s %s" % (n, "ok" if ok else "FAIL")); checks.append(ok)
time.sleep(8)
# Reclaim two inodes from earlier smoke tests.
for name in ("dfp793610", "dfp793611"):
    keys("uproot " + name)
keys("plant permsmoke hello")
ck("file created", "planted permsmoke" in log())
keys("chmod permsmoke ro")
ck("chmod applied", "permsmoke -> ro" in log())
before = log()
keys("plant permsmoke world")
ck("write denied", "plant: open failed" in log()[len(before):])
keys("taste permsmoke")
ck("content preserved", "hello" in log().split("taste permsmoke")[-1])
keys("chmod permsmoke rw")
ck("chmod restores rw", "permsmoke -> rw" in log())
s.close()
if p.poll() is None:
    p.terminate()
    try: p.wait(timeout=5)
    except Exception: p.kill()
if not all(checks):
    print("\n".join(log().splitlines()[-14:])); sys.exit("[perm_smoke] FAIL")
print("[perm_smoke] PASS")
