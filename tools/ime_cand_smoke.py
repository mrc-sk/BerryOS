#!/usr/bin/env python3
# BerryOS #32 smoke: pinyin candidate UI.
#  - type a pinyin -> candidate strip renders (screenshot has a bright card)
#  - press digit 2 -> second homophone selected
#  - Space -> commits the SELECTED glyph (not the first), as UTF-8 in the log
import os, socket, shutil, subprocess, sys, time
from PIL import Image
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
PORT = 46101
KM = {" ": "spc"}
TARGET = os.path.join(BUILD, "ime_cand_target.img")
klog = os.path.join(BUILD, "ime_cand_smoke.log")
shot = os.path.join(BUILD, "ime_cand.ppm")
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
if s is None: p.kill(); sys.exit("[ime_cand_smoke] no monitor")
def mon(c, w=0.12): s.sendall((c + "\n").encode()); time.sleep(w)
def key(c, w=0.1): mon("sendkey " + KM.get(c, c), w)
def txt(t):
    for c in t: key(c)
def logb():
    try: return open(klog, "rb").read()
    except OSError: return b""
checks=[]
def ck(n, ok, extra=""):
    print("  %-30s %s%s" % (n, "ok" if ok else "FAIL", extra)); checks.append(ok)
time.sleep(8)

txt("ime on"); key("ret", 0.4)
ck("ime enabled", b"IME on" in logb())

# "shi": candidates 1是 2时 3事 ...; type slowly so every letter lands
txt("shi")
time.sleep(0.6)
mon("screendump " + shot.replace("\\", "/"), 1.0)
try:
    im = Image.open(shot).convert("RGB")
    # candidate strip sits above taskbar, centred around x=640
    strip = im.getpixel((640, 950))
    ck("candidate strip rendered", sum(strip) > 60, " px=%s" % (strip,))
except Exception as e:
    ck("candidate strip rendered", False, " (%s)" % e)

# Press '2' -> select second candidate (时 = E6 97 B6), then Space to commit.
# Note: commit is the SPACE key (sc 0x39), not Enter -- Enter would fall through
# to the shell and submit an empty command line.
before = len(logb())
key("2", 0.2)
key("spc", 0.5)          # Space commits in the IME
out = logb()[before:]
shi_shi = "时".encode("utf-8")   # second candidate
shi_shi_first = "是".encode("utf-8")  # first candidate
ck("digit selected 2nd candidate", shi_shi in out and shi_shi_first not in out,
   " (%r)" % out[-40:])
ck("no panic", b"PANIC" not in logb())

s.close()
if p.poll() is None:
    p.terminate()
    try: p.wait(timeout=5)
    except Exception: p.kill()
if not all(checks):
    print("\n---- tail ----"); print(logb()[-500:].decode("utf-8", errors="replace")); sys.exit("[ime_cand_smoke] FAIL")
print("[ime_cand_smoke] PASS")
