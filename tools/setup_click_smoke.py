#!/usr/bin/env python3
# End-to-end: boot ISO+disk -> click the graphical installer -> verify the
# chosen edition was really written to the disk (survives a reboot).
import os, re, socket, subprocess, sys, time
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
TARGET = os.path.join(BUILD, "setup_click_target.img")
KM = {c: c for c in "abcdefghijklmnopqrstuvwxyz0123456789"}
KM.update({" ": "spc", "\n": "ret"})
checks=[]
def ck(n, ok, extra=""):
    print("  %-30s %s%s" % (n, "ok" if ok else "FAIL", extra)); checks.append(ok)

def boot(port, klog):
    args = [QEMU, "-cpu", "max", "-m", "256", "-vga", "std", "-display", "none",
            "-cdrom", os.path.join(BUILD, "berryos.iso"),
            "-drive", "file=%s,format=raw,if=ide" % TARGET,
            "-boot", "d", "-no-reboot",
            "-monitor", "tcp:127.0.0.1:%d,server,nowait" % port,
            "-debugcon", "file:%s" % klog]
    p = subprocess.Popen(args, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    s = None
    for _ in range(150):
        try: s = socket.create_connection(("127.0.0.1", port), timeout=1.0); break
        except OSError: time.sleep(0.1)
    if s is None: p.kill(); sys.exit("[setup_click_smoke] no monitor")
    time.sleep(10)
    return p, s

def mon(s, cmd, w=0.15):
    s.sendall((cmd + "\n").encode()); time.sleep(w)

def keys(s, t):
    for c in t: mon(s, "sendkey " + KM.get(c, c), 0.08)
    mon(s, "sendkey ret", 0.4)

def log(path):
    try: return open(path, "rb").read().decode("utf-8", errors="replace")
    except OSError: return ""

def stop(p, s):
    s.close()
    if p.poll() is None:
        p.terminate()
        try: p.wait(timeout=5)
        except Exception: p.kill()

# Start from a clean copy of the released disk.
import shutil
shutil.copyfile(os.path.join(BUILD, "disk.img"), TARGET)
tag = str(int(time.time()*1000))
k1 = os.path.join(BUILD, "setup_click_1_%s.log" % tag)
p, s = boot(46050, k1)
t = log(k1)
m = re.search(r"\[SETUP\] client at ([0-9a-f]+),([0-9a-f]+)", t)
ck("installer window opened", bool(m))
if not m:
    stop(p, s); sys.exit("[setup_click_smoke] FAIL")
cx, cy = int(m.group(1), 16), int(m.group(2), 16)
print("  client origin: (%d, %d)" % (cx, cy))

# The mouse starts at the centre of a 1280x1024 framebuffer.  Track it so
# every click is an exact relative move.
cur = [640, 512]
def move_to(x, y):
    mon(s, "mouse_move %d %d" % (x - cur[0], y - cur[1]), 0.35)
    cur[0], cur[1] = x, y
def click():
    mon(s, "mouse_button 1", 0.20)
    mon(s, "mouse_button 0", 0.12)

# 1) Click the S card (first card): client (24..736, 150..246).
move_to(cx + 200, cy + 198); click()
# 2) Tick the EULA checkbox (Pro needs it; harmless for S).
move_to(cx + 35, cy + 469); click()
# 3) Click Install (client 24..204, 500..544).
move_to(cx + 110, cy + 522); click()
time.sleep(1.0)

t = log(k1)
ck("click install reached kernel", "Install clicked" in t)
ck("installed edition S", "edition 0000000000000001" in t, " (log: %s)" % (
    [l for l in t.splitlines() if "Install clicked" in l][-1:] or "none"))
ck("install succeeded", "rc=0000000000000000" in t or "rc=0" in t.lower())
stop(p, s)

# Reboot from the DISK (not the ISO) and read the persisted edition.
k2 = os.path.join(BUILD, "setup_click_2_%s.log" % tag)
args = [QEMU, "-cpu", "max", "-m", "256", "-vga", "std", "-display", "none",
        "-drive", "file=%s,format=raw,if=ide" % TARGET, "-boot", "c", "-no-reboot",
        "-monitor", "tcp:127.0.0.1:46051,server,nowait", "-debugcon", "file:%s" % k2]
p2 = subprocess.Popen(args, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
s2 = None
for _ in range(150):
    try: s2 = socket.create_connection(("127.0.0.1", 46051), timeout=1.0); break
    except OSError: time.sleep(0.1)
if s2 is None: p2.kill(); sys.exit("[setup_click_smoke] no monitor (disk)")
time.sleep(8)
keys(s2, "ver")
t2 = log(k2)
print("  ver:", [l for l in t2.splitlines() if "Edition:" in l or "版本:" in l])
ck("edition persisted across reboot", "Edition: S (light)" in t2 or "S 轻量版" in t2)
stop(p2, s2)

if not all(checks): sys.exit("[setup_click_smoke] FAIL")
print("[setup_click_smoke] PASS")
