#!/usr/bin/env python3
# BerryOS 2.5D update dialog smoke: install a BUPZ bundle -> desktop detects
# reboot.pending -> shows the 2.5D modal -> click "later" dismisses it.
# Verifies the dialog is real (screenshot has a bright card region) and the
# modal click is handled.
import os, shutil, socket, subprocess, sys, time
from PIL import Image
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
PORT = 46097
KM = {" ": "spc", "\n": "ret"}
TARGET = os.path.join(BUILD, "upd_ui_target.img")
klog = os.path.join(BUILD, "update_ui_smoke.log")
shot = os.path.join(BUILD, "update_ui.ppm")
for f in (klog, shot):
    if os.path.exists(f): os.remove(f)
shutil.copyfile(os.path.join(BUILD, "disk.img"), TARGET)

p = subprocess.Popen([QEMU, "-cpu", "max", "-m", "256",
    "-drive", "file=%s,format=raw,if=ide" % TARGET,
    "-boot", "c", "-vga", "std", "-display", "none",
    "-monitor", "tcp:127.0.0.1:%d,server,nowait" % PORT,
    "-debugcon", "file:%s" % klog, "-no-reboot"],
    stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
s = None
for _ in range(150):
    try: s = socket.create_connection(("127.0.0.1", PORT), timeout=1.0); break
    except OSError: time.sleep(0.1)
if s is None: p.kill(); sys.exit("[update_ui_smoke] no monitor")
def mon(c, w=0.15): s.sendall((c + "\n").encode()); time.sleep(w)
def key(c, w=0.06): mon("sendkey " + KM.get(c, c), w)
def keys(t):
    for c in t: key(c)
    key("\n", 0.4)
def log():
    try: return open(klog, "rb").read().decode("utf-8", errors="replace")
    except OSError: return ""
checks=[]
def ck(n, ok, extra=""):
    print("  %-30s %s%s" % (n, "ok" if ok else "FAIL", extra)); checks.append(ok)
time.sleep(8)

keys("update get 1")
keys("update install 1")
# dialog appears within ~1s (poll throttled to 10 Hz)
for _ in range(30):
    if "[UPDATE] pending detected" in log(): break
    time.sleep(0.1)
ck("dialog detected pending", "[UPDATE] pending detected" in log())
ck("no panic", "PANIC" not in log())

# capture the 2.5D dialog and check the card region is brighter than the corner
mon("screendump " + shot.replace("\\", "/"), 1.0)
try:
    im = Image.open(shot).convert("RGB")
    corner = im.getpixel((20, 20))
    card = im.getpixel((640, 312))       # inside the card, above the text
    lum = lambda c: c[0]+c[1]+c[2]
    ck("2.5D card rendered", lum(card) > lum(corner) + 30,
       " card=%s corner=%s" % (card, corner))
except Exception as e:
    ck("2.5D card rendered", False, " (%s)" % e)

# click "later": screen centre of card x=(1280-720)/2=280, y=(984-400)/2=292
# later button client (570..700,340..384) -> screen (850..980, 632..676)
mon("mouse_move 275 142", 0.3)           # from (640,512) to (915,654): +275,+142
mon("mouse_button 1", 0.2); mon("mouse_button 0", 0.15)
time.sleep(0.5)
ck("later dismisses dialog", "[UPDATE] later" in log())

s.close()
if p.poll() is None:
    p.terminate()
    try: p.wait(timeout=5)
    except Exception: p.kill()
if not all(checks):
    print("\n---- tail ----"); print("\n".join(log().splitlines()[-30:])); sys.exit("[update_ui_smoke] FAIL")
print("[update_ui_smoke] PASS")
