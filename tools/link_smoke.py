#!/usr/bin/env python3
# BerryOS #23/#25 smoke: directories (full-path names) and symlink following.
import os, socket, subprocess, sys, time
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
PORT = 45849
KM = {c: c for c in "abcdefghijklmnopqrstuvwxyz0123456789"}
KM.update({" ": "spc", "\n": "ret", "-": "minus", "/": "slash"})
klog = os.path.join(BUILD, "link_smoke_%d.log" % int(time.time() * 1000))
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
if s is None: p.kill(); sys.exit("[link_smoke] no monitor")
def keys(t):
    for c in t:
        s.sendall(("sendkey " + KM.get(c, c) + "\n").encode()); time.sleep(0.05)
    s.sendall(b"sendkey ret\n"); time.sleep(0.7)
def log():
    try: return open(klog, "rb").read().decode("latin-1")
    except OSError: return ""
checks=[]
def ck(n, ok):
    print("  %-26s %s" % (n, "ok" if ok else "FAIL")); checks.append(ok)
time.sleep(8)
keys("mkdir work")
keys("plant work/note hello-subdir")
keys("taste work/note")
keys("ls work")
keys("plant linktarget hello-link")
keys("ln -s linktarget mylink")
keys("taste mylink")
keys("file mylink")
keys("file work")
t = log()
ck("no kernel panic", "PANIC" not in t)
ck("nested path write/read", "hello-subdir" in t.split("taste work/note")[-1])
ck("directory listing", "note (" in t.split("ls work")[-1])
ck("symlink usable", "taste mylink" in t and "hello-link" in t)
ck("symlink followed", "hello-link" in t.split("taste mylink")[-1].split("file mylink")[0])
ck("symlink typed", "symbolic link" in t)
ck("directory typed", "directory" in t)
s.close()
if p.poll() is None:
    p.terminate()
    try: p.wait(timeout=5)
    except Exception: p.kill()
if not all(checks):
    print("\n".join(log().splitlines()[-14:])); sys.exit("[link_smoke] FAIL")
print("[link_smoke] PASS")
