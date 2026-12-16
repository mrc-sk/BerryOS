#!/usr/bin/env python3
# #20: alias persistence across reboot via BerryFS .aliases.
import os, socket, subprocess, sys, time
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
KM = {c: c for c in "abcdefghijklmnopqrstuvwxyz0123456789"}
KM.update({" ": "spc", "\n": "ret"})
checks=[]
def ck(n, ok):
    print("  %-28s %s" % (n, "ok" if ok else "FAIL")); checks.append(ok)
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
    p.kill(); sys.exit("[alias_persist_smoke] no monitor")
def keys(s, t):
    for c in t: s.sendall(("sendkey " + KM.get(c, c) + "\n").encode()); time.sleep(0.08)
    s.sendall(b"sendkey ret\n"); time.sleep(0.4)
def stop(p, s):
    s.close()
    if p.poll() is None:
        p.terminate()
        try: p.wait(timeout=5)
        except Exception: p.kill()

tag = str(int(time.time()*1000))
k1 = os.path.join(BUILD, "alias_p1_%s.log" % tag)
p, s = boot(46090, k1); time.sleep(8)
keys(s, "alias ll bas")
keys(s, "basket")
t = open(k1, errors="replace").read()
ck("alias created", "alias ll -> bas" in t)
ck("persisted file on BerryFS", "aliases.txt" in t)
stop(p, s)

k2 = os.path.join(BUILD, "alias_p2_%s.log" % tag)
p, s = boot(46091, k2); time.sleep(8)
keys(s, "alias")
t2 = open(k2, errors="replace").read()
ck("alias restored after reboot", "ll = bas" in t2)
ck("no panic", "PANIC" not in t2)
stop(p, s)
if not all(checks): sys.exit("[alias_persist_smoke] FAIL")
print("[alias_persist_smoke] PASS")
