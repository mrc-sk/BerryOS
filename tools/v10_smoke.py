#!/usr/bin/env python3
# BerryOS 1.0 smoke: Office trio, package manager, BUP updates, power, managers.
import os, socket, subprocess, sys, time
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
PORT = 46000
KM = {c: c for c in "abcdefghijklmnopqrstuvwxyz0123456789"}
KM.update({" ": "spc", "\n": "ret"})
klog = os.path.join(BUILD, "v10_smoke_%d.log" % int(time.time() * 1000))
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
if s is None: p.kill(); sys.exit("[v10_smoke] no monitor")
def mon(c, w=0.09): s.sendall((c + "\n").encode()); time.sleep(w)
def keys(t):
    for c in t: mon("sendkey " + KM.get(c, c))
    mon("sendkey ret", 0.5)
def log():
    try: return open(klog, "rb").read().decode("utf-8", errors="replace")
    except OSError: return ""
checks=[]
def ck(n, ok):
    print("  %-26s %s" % (n, "ok" if ok else "FAIL")); checks.append(ok)
time.sleep(8)
# ensure Pro so gated features are available
for cmd in ("agree", "install p en", "ver", "features",
            "taskmgr", "devmgr", "perfmon",
            "doc new doc1 hellooffice", "doc read doc1",
            "sheet set s1 a1 42", "sheet get s1 a1", "slide add p1 slideone", "slide show p1 1",
            "pkg list", "pkg install write", "pkg installed",
            "update check", "update get 1", "update install 1", "update rollback"):
    keys(cmd)
t = log()
ck("no kernel panic", "PANIC" not in t)
ck("version 1.0", "BerryOS 1.0" in t)
ck("task manager", "任务管理器" in t)
ck("device manager", "设备管理器" in t)
ck("performance monitor", "性能管理器" in t)
ck("writer", "doc:" in t and "hellooffice" in t)
ck("sheets", "a1=42" in t)
ck("slides", "幻灯片 1" in t and "slideone" in t)
ck("package install", "已安装 write" in t)
ck("BUP download", "BUP 更新包" in t)
ck("BUP install", "安装更新包" in t)
ck("BUP rollback keeps backup", "已保留系统备份" in t and "已撤回" in t)
s.close()
if p.poll() is None:
    p.terminate()
    try: p.wait(timeout=5)
    except Exception: p.kill()
if not all(checks):
    print("\n".join(log().splitlines()[-15:])); sys.exit("[v10_smoke] FAIL")
print("[v10_smoke] PASS")
