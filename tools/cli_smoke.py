#!/usr/bin/env python3
# BerryOS batch smoke: #18 vars, #27 find/grep, #26b du.
import os
import socket
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
PORT = 45747
KM = {c: c for c in "abcdefghijklmnopqrstuvwxyz0123456789"}
KM.update({" ": "spc", "\n": "ret", "-": "minus", ".": "dot", ":": "shift-semicolon"})
KM.update({c: "shift-" + c.lower() for c in "ABCDEFGHIJKLMNOPQRSTUVWXYZ"})
KM["$"] = "shift-4"
klog = os.path.join(BUILD, "cli_smoke.log")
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
    p.kill(); sys.exit("[cli_smoke] no QEMU monitor")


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


checks = []
def check(name, ok, detail=""):
    print("  %-28s %s%s" % (name, "ok" if ok else "FAIL", detail))
    checks.append(ok)

time.sleep(8)

# ---- #18 variables ----
keys("set WHO berryos\n")
check("set defines", "set WHO" in log())
keys("say hello $WHO\n")
check("$VAR expands", "hello berryos" in log())
keys("alias\n")                                  # sanity: still works
check("alias intact", "no aliases" in log() or "= " in log())
keys("unset WHO\n")
keys("say hello $WHO\n")
check("$VAR empty after unset", "hello " in log() and "hello berryos" not in log().split("unset WHO")[-1])

# ---- #27 find / grep ----
keys("find bppg\n")
check("find names", "hello.bppg" in log() or "control.bppg" in log())
keys("plant gtest.txt alpha-BERRY-beta\n")
keys("grep berry gtest.txt\n")
check("grep matches", "gtest.txt:1:" in log() and "alpha-BERRY-beta" in log())

# ---- #26b du ----
keys("du\n")
du_lines = [l for l in log().splitlines() if l.startswith("du:")]
check("du totals", bool(du_lines) and "files," in du_lines[-1] and "KiB total" in du_lines[-1])

sock.close()
if p.poll() is None:
    p.terminate()
    try: p.wait(timeout=5)
    except Exception: p.kill()
if not all(checks):
    print("\n---- tail ----")
    print("\n".join(log().splitlines()[-20:]))
    sys.exit("[cli_smoke] FAIL")
print("[cli_smoke] PASS")
