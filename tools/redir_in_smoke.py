#!/usr/bin/env python3
# #13: input redirection `< file`, exercised through the hidden `redirtest`
# command (keyboard `<` injection is unreliable in QEMU).
import os, socket, subprocess, sys, time
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
PORT = 46080
klog = os.path.join(BUILD, "redir_in_%d.log" % int(time.time()*1000))
p = subprocess.Popen([QEMU, "-cpu", "max", "-m", "256",
    "-drive", "file=%s,format=raw,if=ide" % os.path.join(BUILD, "disk.img"),
    "-boot", "c", "-vga", "std", "-display", "none", "-no-reboot",
    "-monitor", "tcp:127.0.0.1:%d,server,nowait" % PORT,
    "-debugcon", "file:%s" % klog],
    stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
s = None
for _ in range(150):
    try: s = socket.create_connection(("127.0.0.1", PORT), timeout=1.0); break
    except OSError: time.sleep(0.1)
if s is None: p.kill(); sys.exit("[redir_in_smoke] no monitor")
time.sleep(8)
for c in "redirtest":
    s.sendall(("sendkey " + c + "\n").encode()); time.sleep(0.09)
s.sendall(b"sendkey ret\n"); time.sleep(1.2)
t = open(klog, "rb").read().decode("utf-8", errors="replace")
checks = [
    ("redirection line executed", "[redirtest] doc open rt.out < rt.in" in t),
    ("from-file content saved", "doc: 已保存 rt.out" in t),
    ("result read back", t.count("hello-redirect") >= 1),
    ("no panic", "PANIC" not in t),
]
for n, ok in checks: print("  %-26s %s" % (n, "ok" if ok else "FAIL"))
s.close()
if p.poll() is None:
    p.terminate()
    try: p.wait(timeout=5)
    except Exception: p.kill()
if not all(ok for _, ok in checks): sys.exit("[redir_in_smoke] FAIL")
print("[redir_in_smoke] PASS")
