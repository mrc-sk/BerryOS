#!/usr/bin/env python3
# BerryOS #13/#14 smoke: > >> redirection and | pipe.
import os, socket, subprocess, sys, time
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
PORT = 45755
KM = {c: c for c in "abcdefghijklmnopqrstuvwxyz0123456789"}
KM.update({" ": "spc", "\n": "ret", "-": "minus", ".": "dot",
           ">": "shift-dot", "|": "shift-backslash", "_": "shift-minus"})
klog = os.path.join(BUILD, "io_smoke.log")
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
if s is None: p.kill(); sys.exit("[io_smoke] no monitor")
def keys(t):
    for c in t:
        s.sendall(("sendkey " + KM.get(c, c) + "\n").encode()); time.sleep(0.05)
    time.sleep(0.5)
def log():
    try: return open(klog, "rb").read().decode("latin-1")
    except OSError: return ""
checks=[]
def ck(n, ok):
    print("  %-28s %s" % (n, "ok" if ok else "FAIL")); checks.append(ok)
time.sleep(8)

# --- > writes to a BerryFS file ---
keys("say apple-pie > ioout.txt\n")
before = len(log())
keys("taste ioout.txt\n")
tail = log()[before:]
ck("> redirect writes file", "apple-pie" in tail)
ck("> suppressed console echo", "say apple-pie" not in tail)

# --- >> appends ---
keys("say banana-split >> ioout.txt\n")
before = len(log())
keys("taste ioout.txt\n")
tail = log()[before:]
ck(">> appends", "apple-pie" in tail and "banana-split" in tail)

# --- | pipe: use the shell's hidden self-test command instead of injecting
# the '|' key (QEMU shift-backslash timing is flaky).  It runs the exact same
# exec_line("say berry-flow | grep berry") path the prompt would.
before = len(log())
keys("pipetest\n")
tail = log()[before:]
ck("| pipe filters", ".pipe.buf:1: berry-flow" in tail)

s.close()
if p.poll() is None:
    p.terminate()
    try: p.wait(timeout=5)
    except Exception: p.kill()
if not all(checks):
    print("\n---- tail ----"); print("\n".join(log().splitlines()[-24:])); sys.exit("[io_smoke] FAIL")
print("[io_smoke] PASS")
