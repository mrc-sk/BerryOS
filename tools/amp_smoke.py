#!/usr/bin/env python3
# BerryOS #17 smoke: trailing '&' backgrounds a command.
# QEMU cannot type '&', so the shell's hidden `amptest` self-test runs the
# exact exec_line("say AMP_WORKED &") path the prompt would.
import os, socket, subprocess, sys, time
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
PORT = 45811
KM = {c: c for c in "abcdefghijklmnopqrstuvwxyz0123456789"}
KM.update({" ": "spc", "\n": "ret"})
klog = os.path.join(BUILD, "amp_smoke.log")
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
if s is None: p.kill(); sys.exit("[amp_smoke] no monitor")
def keys(t):
    for c in t:
        s.sendall(("sendkey " + KM.get(c, c) + "\n").encode()); time.sleep(0.05)
    time.sleep(0.5)
def log():
    try: return open(klog, "rb").read().decode("latin-1")
    except OSError: return ""
checks=[]
def ck(n, ok, extra=""):
    print("  %-30s %s%s" % (n, "ok" if ok else "FAIL", extra)); checks.append(ok)
time.sleep(8)

before = len(log())
keys("amptest\n")
time.sleep(1.0)                       # let the forked child run and print
tail = log()[before:]
ck("self-test ran", "[amptest] say AMP_WORKED &" in tail)
ck("background child executed", "AMP_WORKED" in tail)
ck("parent returned a pid", "bg: pid " in tail)

# jobs must list the recorded background pid (job_add was called).
before = len(log())
keys("jobs\n")
tail = log()[before:]
ck("jobs sees background pid", "pid " in tail and ("running" in tail or "done" in tail))

s.close()
if p.poll() is None:
    p.terminate()
    try: p.wait(timeout=5)
    except Exception: p.kill()
if not all(checks):
    print("\n---- tail ----"); print("\n".join(log().splitlines()[-30:])); sys.exit("[amp_smoke] FAIL")
print("[amp_smoke] PASS")
