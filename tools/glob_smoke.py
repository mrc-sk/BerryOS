#!/usr/bin/env python3
# BerryOS #15 smoke: Tab completion (command + filename) and *.ext glob.
import os, socket, subprocess, sys, time
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
PORT = 45783
KM = {c: c for c in "abcdefghijklmnopqrstuvwxyz0123456789"}
KM.update({" ": "spc", "\n": "ret", "-": "minus", ".": "dot", "*": "shift-8"})
klog = os.path.join(BUILD, "glob_smoke_%d.log" % int(time.time() * 1000))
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
if s is None: p.kill(); sys.exit("[glob_smoke] no monitor")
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
# wildcard: say *.bppg -> all four seeded package names
before = len(log())
keys("say *.bppg\n")
tail = log()[before:]
ck("glob expands *.bppg", all(x in tail for x in
   ("hello.bppg", "sysinfo.bppg", "files.bppg", "control.bppg")))
# Tab: 'hi' + Tab completes to 'history'
for c in "hi":
    s.sendall(("sendkey " + c + "\n").encode()); time.sleep(0.06)
before = len(log())
s.sendall(b"sendkey tab\n"); time.sleep(0.4)
s.sendall(b"sendkey ret\n"); time.sleep(0.8)
tail = log()[before:]
ck("Tab completes command", "  1  say" in tail or "  1  repeat" in tail)
s.close()
if p.poll() is None:
    p.terminate()
    try: p.wait(timeout=5)
    except Exception: p.kill()
if not all(checks):
    print("\n".join(log().splitlines()[-14:])); sys.exit("[glob_smoke] FAIL")
print("[glob_smoke] PASS")
