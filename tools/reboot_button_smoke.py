#!/usr/bin/env python3
# Completion-page reboot button: boot ISO+disk, click through the installer,
# wait for the five steps to finish, click "reboot" and verify the machine
# actually resets (a second kernel boot banner appears in the debug log).
import os, re, shutil, socket, subprocess, sys, time
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
TARGET = os.path.join(BUILD, "reboot_btn_target.img")
BOOTING = "BerryOS 1.0 -- hybrid kernel booting"
checks = []

def ck(n, ok, extra=""):
    print("  %-32s %s%s" % (n, "ok" if ok else "FAIL", extra)); checks.append(ok)

def log(path):
    try: return open(path, "rb").read().decode("utf-8", errors="replace")
    except OSError: return ""

shutil.copyfile(os.path.join(BUILD, "disk.img"), TARGET)
tag = str(int(time.time()*1000))
klog = os.path.join(BUILD, "reboot_btn_%s.log" % tag)
args = [QEMU, "-cpu", "max", "-m", "256", "-vga", "std", "-display", "none",
        "-cdrom", os.path.join(BUILD, "berryos.iso"),
        "-drive", "file=%s,format=raw,if=ide" % TARGET,
        "-boot", "d",
        "-monitor", "tcp:127.0.0.1:46060,server,nowait",
        "-debugcon", "file:%s" % klog]
p = subprocess.Popen(args, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
s = None
for _ in range(150):
    try: s = socket.create_connection(("127.0.0.1", 46060), timeout=1.0); break
    except OSError: time.sleep(0.1)
if s is None:
    p.kill(); sys.exit("[reboot_btn_smoke] no monitor")
time.sleep(9)

def mon(cmd, w=0.15):
    s.sendall((cmd + "\n").encode()); time.sleep(w)

t = log(klog)
m = re.search(r"\[SETUP\] client at ([0-9a-f]+),([0-9a-f]+)", t)
ck("installer window opened", bool(m))
if not m:
    s.close(); p.kill(); sys.exit("[reboot_btn_smoke] FAIL")
cx, cy = int(m.group(1), 16), int(m.group(2), 16)

cur = [640, 512]
def move_to(x, y):
    mon("mouse_move %d %d" % (x-cur[0], y-cur[1]), 0.35); cur[:] = [x, y]
def click():
    mon("mouse_button 1", 0.20); mon("mouse_button 0", 0.12)

# S card, EULA, Install (selection-page coordinates, unchanged by the layout fix)
move_to(cx+200, cy+198); click()
move_to(cx+35,  cy+469); click()
move_to(cx+110, cy+522); click()
t = log(klog)
ck("install committed", "installed edition" in t or "Install clicked" in t)

# Wait for the kernel's completion marker (step 5, ~200 ticks at 100 Hz).
done = False
for _ in range(150):
    t = log(klog)
    if "progress complete, reboot ready=0000000000000001" in t:
        done = True; break
    time.sleep(0.1)
ck("progress reached completion", done)

boots_before = log(klog).count(BOOTING)
# Click the reboot button: client (24..204, 492..536) -> centre (110, 514).
move_to(cx+110, cy+514); click()

# Wait for a cold reset: either a second boot banner, or the QEMU process exits
# (when a -no-reboot style config is used).  Unbounded-wait guard: 15 s cap.
rebooted = False
for _ in range(75):
    t = log(klog)
    if "[SETUP] Reboot clicked" in t:
        if t.count(BOOTING) > boots_before or p.poll() is not None:
            rebooted = True; break
    time.sleep(0.2)
ck("reboot button fired", "[SETUP] Reboot clicked" in log(klog))
ck("machine actually reset", rebooted)

s.close()
if p.poll() is None:
    p.terminate()
    try: p.wait(timeout=5)
    except Exception: p.kill()

print("[reboot_btn_smoke] %s" % ("PASS" if all(checks) else "FAIL"))
sys.exit(0 if all(checks) else 1)
