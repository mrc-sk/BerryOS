#!/usr/bin/env python3
# BerryOS #26 smoke: `df` reports BerryFS block usage and reacts to writes.
import os
import socket
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
PORT = 45741
KM = {c: c for c in "abcdefghijklmnopqrstuvwxyz0123456789"}
KM.update({" ": "spc", "\n": "ret", ".": "dot", "-": "minus"})
klog = os.path.join(BUILD, "df_smoke.log")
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
    p.kill(); sys.exit("[df_smoke] no QEMU monitor")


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
keys("df\n")
first = [l for l in log().splitlines() if "df: BerryFS" in l]
ok1 = bool(first) and "KiB used" in first[-1]
# Grow usage, then verify df reflects it.  Use a unique name per run: a fixed
# name would overwrite an existing inode and the block count would not change.
import time as _t
tag = str(int(_t.time()) % 100000)
for i in range(4):
    keys("plant dfp%s%d.txt %s-payload-%d\n" % (tag, i, tag, i))
keys("df\n")
all_df = [l for l in log().splitlines() if "df: BerryFS" in l]
def kib(line):
    # "df: BerryFS 10 / 2048 KiB used (...)" -> the number right after BerryFS
    try: return int(line.split("BerryFS")[1].split()[0])
    except Exception: return -1
ok2 = len(all_df) >= 2 and kib(all_df[-1]) > kib(all_df[0])

print("  %-26s %s" % ("df reports usage", "ok" if ok1 else "FAIL"))
print("  %-26s %s" % ("df changes after write", "ok" if ok2 else "FAIL"))
print("  first :", first[-1] if first else "(none)")
print("  second:", all_df[-1] if len(all_df) >= 2 else "(none)")
sock.close()
if p.poll() is None:
    p.terminate()
    try: p.wait(timeout=5)
    except Exception: p.kill()
if not (ok1 and ok2):
    sys.exit("[df_smoke] FAIL")
print("[df_smoke] PASS")
