#!/usr/bin/env python3
# BerryOS #1.0 smoke: edition installer, EULA gate, feature gating, persistence.
import os, socket, subprocess, sys, time
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
KM = {c: c for c in "abcdefghijklmnopqrstuvwxyz0123456789"}
KM.update({" ": "spc", "\n": "ret"})
checks=[]
def ck(n, ok):
    print("  %-26s %s" % (n, "ok" if ok else "FAIL")); checks.append(ok)

def boot(port, klog):
    p = subprocess.Popen([QEMU, "-cpu", "max", "-m", "256",
        "-drive", "file=%s,format=raw,if=ide" % os.path.join(BUILD, "disk.img"),
        "-boot", "c", "-vga", "std", "-display", "none",
        "-monitor", "tcp:127.0.0.1:%d,server,nowait" % port,
        "-debugcon", "file:%s" % klog, "-no-reboot"],
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    s = None
    for _ in range(150):
        try:
            s = socket.create_connection(("127.0.0.1", port), timeout=1.0); break
        except OSError: time.sleep(0.1)
    if s is None: p.kill(); sys.exit("[install_smoke] no monitor")
    time.sleep(8)
    return p, s

def keys(s, t):
    for c in t:
        s.sendall(("sendkey " + KM.get(c, c) + "\n").encode()); time.sleep(0.10)
    s.sendall(b"sendkey ret\n"); time.sleep(0.7)

def log(path):
    try: return open(path, "rb").read().decode("utf-8", errors="replace")
    except OSError: return ""

tag = str(int(time.time() * 1000))
l1 = os.path.join(BUILD, "install_smoke_%s.log" % tag)
p, s = boot(45970, l1)
for cmd in ("wizard", "license", "install s en", "ver", "features"):
    keys(s, cmd)
t = log(l1)
ck("no kernel panic", "PANIC" not in t)
ck("setup wizard", "installation wizard" in t.lower() or "安装向导" in t)
ck("EULA shown", "EULA" in t or "许可协议" in t)
ck("S installed", "S" in t and "Installation" not in t)
ck("S English only", "Edition: S (light)" in t)
ck("S gates features", "设备管理器=关" in t)
s.close(); p.terminate(); p.wait(timeout=5)

# reboot: state must persist
l2 = os.path.join(BUILD, "install_smoke2_%s.log" % tag)
p, s = boot(45971, l2)
keys(s, "ver")
ck("persists across reboot", "Edition: S (light)" in log(l2))
s.close(); p.terminate(); p.wait(timeout=5)

# restore Pro so other smoke tests run in the full system
l3 = os.path.join(BUILD, "install_smoke3_%s.log" % tag)
p, s = boot(45972, l3)
for cmd in ("lang en", "agree", "install p en", "features"):
    keys(s, cmd)
t = log(l3)
ck("Pro installed", "Pro" in t)
ck("Pro all features", "设备管理器=开" in t and "系统更新=开" in t)
s.close(); p.terminate(); p.wait(timeout=5)

if not all(checks):
    sys.exit("[install_smoke] FAIL")
print("[install_smoke] PASS")
