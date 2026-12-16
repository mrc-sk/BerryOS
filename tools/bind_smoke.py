#!/usr/bin/env python3
# BerryOS #21 smoke: bind Ctrl+K to a command, fire it, unbind.
import os, socket, subprocess, sys, time
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
PORT = 45779
KM = {c: c for c in "abcdefghijklmnopqrstuvwxyz0123456789"}
KM.update({" ": "spc", "\n": "ret", "-": "minus"})
klog = os.path.join(BUILD, "bind_smoke_%d.log" % int(time.time() * 1000))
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
if s is None: p.kill(); sys.exit("[bind_smoke] no monitor")
def keys(t):
    for c in t:
        s.sendall(("sendkey " + KM.get(c, c) + "\n").encode()); time.sleep(0.08)
    time.sleep(0.7)
def log():
    try: return open(klog, "rb").read().decode("latin-1")
    except OSError: return ""
checks=[]
def ck(n, ok):
    print("  %-26s %s" % (n, "ok" if ok else "FAIL")); checks.append(ok)
time.sleep(8)
keys("bind k say bound-fired\n")
ck("bind reports", "bound ctrl+k = say bound-fired" in log())
keys("bind\n")
ck("bind lists", "ctrl+k = say bound-fired" in log())
before = len(log())
s.sendall(b"sendkey ctrl-k\n"); time.sleep(1.2)
ck("Ctrl+K fires command", "bound-fired" in log()[before:])
keys("unbind k\n")
ck("unbind reports", "unbound ctrl+k" in log())
before = len(log())
s.sendall(b"sendkey ctrl-k\n"); time.sleep(1.2)
ck("no fire after unbind", "bound-fired" not in log()[before:])
s.close()
if p.poll() is None:
    p.terminate()
    try: p.wait(timeout=5)
    except Exception: p.kill()
if not all(checks):
    print("\n".join(log().splitlines()[-14:])); sys.exit("[bind_smoke] FAIL")
print("[bind_smoke] PASS")
