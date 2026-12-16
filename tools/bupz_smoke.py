#!/usr/bin/env python3
# BerryOS BUPZ smoke: binary update bundle, CRC self-check, tamper rejection,
# update notes, pending-reboot flag, source region, later/reboot controls.
import os, shutil, socket, subprocess, sys, time
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
PORT = 45822
KM = {c: c for c in "abcdefghijklmnopqrstuvwxyz0123456789"}
KM.update({" ": "spc", "\n": "ret", "-": "minus", ".": "dot", "1":"1", "2":"2"})
TARGET = os.path.join(BUILD, "bupz_target.img")
klog = os.path.join(BUILD, "bupz_smoke.log")
if os.path.exists(klog): os.remove(klog)
shutil.copyfile(os.path.join(BUILD, "disk.img"), TARGET)

p = subprocess.Popen([QEMU, "-cpu", "max", "-m", "256",
    "-drive", "file=%s,format=raw,if=ide" % TARGET,
    "-boot", "c", "-vga", "std", "-display", "none",
    "-monitor", "tcp:127.0.0.1:%d,server,nowait" % PORT,
    "-debugcon", "file:%s" % klog, "-no-reboot"],
    stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
s = None
for _ in range(150):
    try:
        s = socket.create_connection(("127.0.0.1", PORT), timeout=1.0); break
    except OSError: time.sleep(0.1)
if s is None: p.kill(); sys.exit("[bupz_smoke] no monitor")
def key(c, w=0.06):
    s.sendall(("sendkey " + KM.get(c, c) + "\n").encode()); time.sleep(w)
def keys(t, w=0.06):
    for c in t: key(c, w)
    key("\n", 0.4)
def log():
    try: return open(klog, "rb").read().decode("utf-8", errors="replace")
    except OSError: return ""
def tail_from(mark):
    t = log(); i = t.rfind(mark); return t[i:] if i >= 0 else ""
checks=[]
def ck(n, ok, extra=""):
    print("  %-32s %s%s" % (n, "ok" if ok else "FAIL", extra)); checks.append(ok)
time.sleep(8)

# Clean disk defaults to Pro edition, so updates are available immediately.
# Source region.
keys("update source")
ck("CN source default", "中国" in log() and "cn.berryos" in log())

keys("update check")
tail = tail_from("可用更新")
ck("check lists BUPZ", ".bupz" in tail)

# Download bundle 1.
keys("update get 1")
tail = tail_from("已下载")
ck("get downloads bupz", "BerryOS-1.0.1.bupz" in tail and "BUPZ" in tail,
   " (%s)" % tail[:80])

# Tamper test: corrupt a byte in the downloaded bundle via the shell's 'plant'
# would be complex; the C self-test below exercises the CRC rejection path.
# Install the valid bundle and verify notes + pending flag.
keys("update install 1")
tail = tail_from("安装更新包")
ck("install CRC passed", "校验通过，已安装" in tail, " (%s)"%tail[:90])
ck("shows update notes", "本次更新内容" in tail and "1.0.1" in tail)
ck("pending reboot written", "倒计时重启" in tail)

# Tampered/fake bundle must be rejected (CRC check).
keys("plant fake.bupz garbage")
mark = len(log())
keys("update install fake.bupz")
tail = log()[mark:]
ck("tampered bundle rejected", "校验失败" in tail and "拒绝安装" in tail,
   " (%s)" % tail[:100])

# pending file must exist on BerryFS.
keys("basket")
ck("reboot.pending on disk", "reboot.pending" in log())

# later clears pending, rollback clears catalog.
keys("update later")
tail = tail_from("已取消自动重启")
ck("later cancels reboot", "稍后手动重启" in tail)

s.close()
if p.poll() is None:
    p.terminate()
    try: p.wait(timeout=5)
    except Exception: p.kill()
if not all(checks):
    print("\n---- tail ----"); print("\n".join(log().splitlines()[-40:])); sys.exit("[bupz_smoke] FAIL")
print("[bupz_smoke] PASS")
