#!/usr/bin/env python3
# BerryOS #45/#46/#47 smoke: HID report parsers (keyboard/mouse/touchpad/pad).
import os, socket, subprocess, sys, time
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
PORT = 45930
KM = {c: c for c in "abcdefghijklmnopqrstuvwxyz0123456789"}
KM.update({" ": "spc", "\n": "ret"})
klog = os.path.join(BUILD, "hid_smoke_%d.log" % int(time.time() * 1000))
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
if s is None: p.kill(); sys.exit("[hid_smoke] no monitor")
def log():
    try: return open(klog, "rb").read().decode("latin-1")
    except OSError: return ""
checks=[]
def ck(n, ok):
    print("  %-26s %s" % (n, "ok" if ok else "FAIL")); checks.append(ok)
time.sleep(8)
for c in "usbtest":
    s.sendall(("sendkey " + KM.get(c, c) + "\n").encode()); time.sleep(0.08)
s.sendall(b"sendkey ret\n"); time.sleep(0.8)
t = log()
ck("no kernel panic", "PANIC" not in t)
ck("keyboard report", "[HID] keyboard 0000000000000005:0000000000000004" in t)
ck("mouse report", "[HID] mouse 0000000000000001:00000000fffffff6" in t)
ck("touchpad pinch zoom", "[HID] touchpad 0000000000000002" in t)
ck("gamepad axes+buttons", "[HID] gamepad 0000000000000000:0000000000000001:0000000000000008" in t)
s.close()
if p.poll() is None:
    p.terminate()
    try: p.wait(timeout=5)
    except Exception: p.kill()
if not all(checks):
    print("\n".join(log().splitlines()[-12:])); sys.exit("[hid_smoke] FAIL")
print("[hid_smoke] PASS")
