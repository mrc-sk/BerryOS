#!/usr/bin/env python3
# #12: lock screen end-to-end.  Set a PIN -> idle lock -> wrong PIN stays
# locked -> correct PIN unlocks -> PIN persists across reboot.
import os, socket, subprocess, sys, time
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
KM = {c: c for c in "abcdefghijklmnopqrstuvwxyz0123456789"}
KM.update({" ": "spc", "\n": "ret"})
checks=[]
def ck(n, ok, extra=""):
    print("  %-28s %s%s" % (n, "ok" if ok else "FAIL", extra)); checks.append(ok)

def boot(port, klog):
    args = [QEMU, "-cpu", "max", "-m", "256",
        "-drive", "file=%s,format=raw,if=ide" % os.path.join(BUILD, "disk.img"),
        "-boot", "c", "-vga", "std", "-display", "none", "-no-reboot",
        "-monitor", "tcp:127.0.0.1:%d,server,nowait" % port,
        "-debugcon", "file:%s" % klog]
    p = subprocess.Popen(args, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    for _ in range(150):
        try: return p, socket.create_connection(("127.0.0.1", port), timeout=1.0)
        except OSError: time.sleep(0.1)
    p.kill(); sys.exit("[lock_smoke] no monitor")
def keys(s, t, gap=0.08):
    for c in t: s.sendall(("sendkey " + KM.get(c, c) + "\n").encode()); time.sleep(gap)
    s.sendall(b"sendkey ret\n"); time.sleep(0.4)
def log(f):
    try: return open(f, "rb").read().decode("utf-8", errors="replace")
    except OSError: return ""
def stop(p, s):
    s.close()
    if p.poll() is None:
        p.terminate()
        try: p.wait(timeout=5)
        except Exception: p.kill()

tag = str(int(time.time()*1000))
# ---- phase 1: set PIN, lock, wrong PIN, correct PIN ----
k1 = os.path.join(BUILD, "lock1_%s.log" % tag)
p, s = boot(46110, k1); time.sleep(8)
keys(s, "passwd off")
keys(s, "passwd 1234")
ck("PIN set", "锁屏密码已设置" in log(k1))
keys(s, "pane ss 2")
time.sleep(3)
t = log(k1)
ck("idle locks the screen", "[SS] locked" in t or "[LOCK] engaged" in t)

# Wrong PIN: 9999 then Enter.  Must NOT unlock.
for c in "9999": s.sendall(("sendkey " + c + "\n").encode()); time.sleep(0.08)
s.sendall(b"sendkey ret\n"); time.sleep(0.8)
t = log(k1)
ck("wrong PIN rejected", "[LOCK] bad password" in t and "[LOCK] unlocked" not in t)

# Correct PIN: 1234 then Enter.
for c in "1234": s.sendall(("sendkey " + c + "\n").encode()); time.sleep(0.08)
s.sendall(b"sendkey ret\n"); time.sleep(0.8)
t = log(k1)
ck("correct PIN unlocks", "[LOCK] unlocked" in t)
ck("no panic (phase 1)", "PANIC" not in t)
stop(p, s)

# ---- phase 2: PIN persists across reboot ----
k2 = os.path.join(BUILD, "lock2_%s.log" % tag)
p, s = boot(46111, k2); time.sleep(8)
keys(s, "passwd")
ck("PIN persisted across reboot", "已设置" in log(k2))
stop(p, s)

if not all(checks): sys.exit("[lock_smoke] FAIL")
print("[lock_smoke] PASS")
