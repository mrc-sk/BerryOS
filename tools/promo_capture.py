#!/usr/bin/env python3
"""Capture BerryOS promo screenshots, one QEMU session PER SCENE so input
state (IME/game/modal) never leaks between scenes.  -> build/promo_shots/*.png
"""
import os, shutil, socket, subprocess, sys, time
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
SHOTS = os.path.join(BUILD, "promo_shots")
os.makedirs(SHOTS, exist_ok=True)
QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
BASE_DISK = os.path.join(BUILD, "disk.img")

class Sess:
    def __init__(self, port):
        self.disk = os.path.join(BUILD, "promo_%d.img" % port)
        self.log = os.path.join(BUILD, "promo_%d.log" % port)
        for f in (self.disk, self.log):
            if os.path.exists(f): os.remove(f)
        shutil.copyfile(BASE_DISK, self.disk)
        self.p = subprocess.Popen([QEMU, "-cpu", "max", "-m", "256",
            "-drive", "file=%s,format=raw,if=ide" % self.disk,
            "-boot", "c", "-vga", "std", "-display", "none",
            "-monitor", "tcp:127.0.0.1:%d,server,nowait" % port,
            "-debugcon", "file:%s" % self.log, "-no-reboot"],
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.s = None
        for _ in range(150):
            try:
                self.s = socket.create_connection(("127.0.0.1", port), timeout=1.0); break
            except OSError: time.sleep(0.1)
        if self.s is None: self.p.kill(); sys.exit("[promo] no monitor %d" % port)
        time.sleep(8)
    def mon(self, c, w=0.12): self.s.sendall((c+"\n").encode()); time.sleep(w)
    def key(self, c, w=0.06): self.mon("sendkey "+c, w)
    def typ(self, t, w=0.05):
        KM={" ":"spc"}
        for c in t: self.key(KM.get(c,c), w)
    def enter(self, w=0.4): self.key("ret", w)
    def shot(self, name):
        raw = os.path.join(SHOTS, name+".ppm")
        self.mon("screendump "+raw.replace("\\","/"), 0.9)
        if os.path.exists(raw):
            Image.open(raw).convert("RGB").save(os.path.join(SHOTS, name+".png"))
            print("  shot:", name, flush=True)
        else: print("  MISSING:", name, flush=True)
    def close(self):
        try: self.s.close()
        except Exception: pass
        if self.p.poll() is None:
            self.p.terminate()
            try: self.p.wait(timeout=5)
            except Exception: self.p.kill()

def main():
    # scene 1: desktop
    x = Sess(46210); x.shot("01_desktop"); x.close()
    # scene 2: terminal commands
    x = Sess(46211)
    x.typ("ver"); x.enter(); x.typ("roots"); x.enter()
    x.typ("repeat 3 say berry-loop"); x.enter(); time.sleep(0.4)
    x.shot("02_terminal"); x.close()
    # scene 3: office
    x = Sess(46212)
    x.typ("doc new promo hello-berryos"); x.enter()
    x.typ("sheet set s1 a1 42"); x.enter(); time.sleep(0.3)
    x.shot("03_office"); x.close()
    # scene 4: snake (capture early, before game over)
    x = Sess(46213)
    x.typ("play"); x.enter(); time.sleep(0.5)
    x.shot("04_snake"); x.close()
    # scene 5: IME candidates
    x = Sess(46214)
    x.typ("ime on"); x.enter()
    for c in "shi": x.key(c, 0.09)
    time.sleep(0.5); x.shot("05_ime_candidates"); x.close()
    # scene 6: BUPZ update dialog
    x = Sess(46215)
    x.typ("update get 1"); x.enter(0.5)
    x.typ("update install 1"); x.enter(0.8)
    time.sleep(1.0); x.shot("06_update_dialog"); x.close()
    print("[promo] done ->", SHOTS)

if __name__ == "__main__":
    main()
