#!/usr/bin/env python3
# BerryOS #20 smoke: define, use, list and remove a command alias.
import os
import socket
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
PORT = 45743
KM = {c: c for c in "abcdefghijklmnopqrstuvwxyz0123456789"}
KM.update({" ": "spc", "\n": "ret", "-": "minus"})
klog = os.path.join(BUILD, "alias_smoke.log")
if os.path.exists(klog):
    os.remove(klog)
p = subprocess.Popen(
    [QEMU, "-cpu", "max", "-m", "256",
     "-drive", "file=%s,format=raw,if=ide" % os.path.join(BUILD, "disk.img"),
     "-boot", "c", "-vga", "std", "-display", "none",
     "-monitor", "tcp:127.0.0.1:%d,server,nowait" % PORT,
     "-debugcon", "file:%s" % klog, "-no-reboot"],
    stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
sock = None
for _ in range(150):
    try:
        sock = socket.create_connection(("127.0.0.1", PORT), timeout=1.0)
        break
    except OSError:
        time.sleep(0.1)
if sock is None:
    p.kill(); sys.exit("[alias_smoke] no QEMU monitor")


def keys(text):
    for ch in text:
        sock.sendall(("sendkey " + KM[ch] + "\n").encode()); time.sleep(0.05)
    time.sleep(0.5)


def log():
    try:
        with open(klog, "rb") as f:
            return f.read().decode("latin-1")
    except OSError:
        return ""


time.sleep(8)
keys("alias ll bas\n")
ok_def = "alias ll -> bas" in log()
keys("ll\n")
ok_use = "no aliases" not in log() and ("hello.bppg" in log() or "control.bppg" in log())
keys("alias\n")
ok_list = "ll = bas" in log()
keys("unalias ll\n")
ok_del = "removed alias ll" in log()
keys("ll\n")
ok_gone = "unknown: ll" in log()

for name, ok in [("define alias", ok_def), ("use alias", ok_use),
                 ("list aliases", ok_list), ("remove alias", ok_del),
                 ("removed name unknown", ok_gone)]:
    print("  %-24s %s" % (name, "ok" if ok else "FAIL"))
sock.close()
if p.poll() is None:
    p.terminate()
    try: p.wait(timeout=5)
    except Exception: p.kill()
if all([ok_def, ok_use, ok_list, ok_del, ok_gone]):
    print("[alias_smoke] PASS")
else:
    print("\n".join(log().splitlines()[-12:]))
    sys.exit("[alias_smoke] FAIL")
