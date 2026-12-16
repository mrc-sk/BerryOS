#!/usr/bin/env python3
# BerryOS #48/#49 smoke: CMOS date + integer calc + two seeded .bppg apps.
import os, socket, subprocess, sys, time
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
PORT = 45791
KM = {c: c for c in "abcdefghijklmnopqrstuvwxyz0123456789"}
KM.update({" ": "spc", "\n": "ret", "-": "minus", "*": "shift-8",
           "+": "shift-equal", "/": "slash"})
klog = os.path.join(BUILD, "clockcalc_smoke_%d.log" % int(time.time() * 1000))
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
if s is None: p.kill(); sys.exit("[clock_calc_smoke] no monitor")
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
keys("bas\n")
ck("clock.bppg on BerryFS", "clock.bppg" in log())
ck("calc.bppg on BerryFS", "calc.bppg" in log())
keys("date\n")
ck("date reads CMOS clock", "2026-" in log())
keys("calc 12 + 30\n")
ck("calc addition", "= 42" in log())
keys("calc 6 * 7\n")
ck("calc multiplication", log().count("= 42") >= 2)
keys("calc 99 / 4\n")
ck("calc truncation", "= 24" in log())
s.close()
if p.poll() is None:
    p.terminate()
    try: p.wait(timeout=5)
    except Exception: p.kill()
if not all(checks):
    print("\n".join(log().splitlines()[-14:])); sys.exit("[clock_calc_smoke] FAIL")
print("[clock_calc_smoke] PASS")
