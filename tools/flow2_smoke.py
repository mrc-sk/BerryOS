#!/usr/bin/env python3
# BerryOS #19 smoke: block control flow -- for loops with #VAR# substitution,
# ifexists/unless with else branches.  Uses the hidden `flowtest2` self-test
# because QEMU cannot type '#'/'&' reliably.
import os, socket, subprocess, sys, time
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
PORT = 45830
KM = {c: c for c in "abcdefghijklmnopqrstuvwxyz0123456789"}
KM.update({" ": "spc", "\n": "ret"})
klog = os.path.join(BUILD, "flow2_smoke.log")
if os.path.exists(klog): os.remove(klog)
p = subprocess.Popen([QEMU, "-cpu", "max", "-m", "256",
    "-drive", "file=%s,format=raw,if=ide" % os.path.join(BUILD, "disk.img"),
    "-boot", "c", "-vga", "std", "-display", "none",
    "-monitor", "tcp:127.0.0.1:%d,server,nowait" % PORT,
    "-debugcon", "file:%s" % klog, "-no-reboot"],
    stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
s = None
for _ in range(150):
    try: s = socket.create_connection(("127.0.0.1", PORT), timeout=1.0); break
    except OSError: time.sleep(0.1)
if s is None: p.kill(); sys.exit("[flow2_smoke] no monitor")
def keys(t):
    for c in t:
        s.sendall(("sendkey " + KM.get(c, c) + "\n").encode()); time.sleep(0.05)
    time.sleep(0.5)
def log():
    try: return open(klog, "rb").read().decode("utf-8", errors="replace")
    except OSError: return ""
checks=[]
def ck(n, ok, extra=""):
    print("  %-28s %s%s" % (n, "ok" if ok else "FAIL", extra)); checks.append(ok)
time.sleep(8)

mark = len(log())
keys("flowtest2\n")
time.sleep(0.5)
tail = log()[mark:]
# Each [flowtest2] header echoes the command; the following line is its output.
ck("for loop 3 iterations", "f-1" in tail and "f-2" in tail and "f-3" in tail,
   " (%s)" % [l for l in tail.splitlines() if l.startswith("f-")])
ck("ifexists true -> then", "\r\nyes\r\n" in tail)
ck("ifexists false -> else", "\r\nno\r\n" in tail)
ck("unless absent -> body", "\r\nabsent\r\n" in tail)
ck("unless exists -> else", "\r\npresent\r\n" in tail)
ck("no panic", "PANIC" not in tail)

s.close()
if p.poll() is None:
    p.terminate()
    try: p.wait(timeout=5)
    except Exception: p.kill()
if not all(checks):
    print("\n---- tail ----"); print("\n".join(tail.splitlines()[-30:])); sys.exit("[flow2_smoke] FAIL")
print("[flow2_smoke] PASS")
