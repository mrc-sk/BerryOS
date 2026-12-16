#!/usr/bin/env python3
# BerryOS #06 smoke: right-click opens a context menu; left-click runs an item.
import os, socket, subprocess, sys, time
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
PORT = 45799
klog = os.path.join(BUILD, "menu_smoke_%d.log" % int(time.time() * 1000))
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
if s is None: p.kill(); sys.exit("[menu_smoke] no monitor")
def mon(c, w=0.1): s.sendall((c + "\n").encode()); time.sleep(w)
def log():
    try: return open(klog, "rb").read().decode("latin-1")
    except OSError: return ""
checks=[]
def ck(n, ok):
    print("  %-26s %s" % (n, "ok" if ok else "FAIL")); checks.append(ok)
time.sleep(8)
mon("mouse_button 2", 0.3); mon("mouse_button 0", 0.3)
time.sleep(0.3)
ck("right-click opens menu", "[MENU] open" in log())
mon("mouse_button 1", 0.3); mon("mouse_button 0", 0.3)
time.sleep(0.3)
t = log()
ck("left-click invokes item", t.count("[MENU]") >= 2)
s.close()
if p.poll() is None:
    p.terminate()
    try: p.wait(timeout=5)
    except Exception: p.kill()
if not all(checks):
    print("\n".join(log().splitlines()[-12:])); sys.exit("[menu_smoke] FAIL")
print("[menu_smoke] PASS")
