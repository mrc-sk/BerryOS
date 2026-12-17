#!/usr/bin/env python3
"""Compose the BerryOS 1.0 promo video.

Pipeline: Pillow renders each frame (real BerryOS screenshot with a slow
Ken-Burns push, a title band, and a subtitle), imageio-ffmpeg encodes frames
to H.264; narration (edge-TTS mp3) and a synthesized BGM wav are mixed in.
Output: build/BerryOS-1.0-promo.mp4
"""
import json, os, re, subprocess, sys
import numpy as np
from PIL import Image, ImageDraw, ImageFont
import imageio_ffmpeg

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
SHOTS = os.path.join(BUILD, "promo_shots")
AUD = os.path.join(BUILD, "promo_audio")
OUT = os.path.join(BUILD, "BerryOS-1.0-promo.mp4")
FF = imageio_ffmpeg.get_ffmpeg_exe()
W, H, FPS = 1280, 720, 20

FONT_BD = r"C:\Windows\Fonts\msyhbd.ttc"
FONT_RG = r"C:\Windows\Fonts\msyh.ttc"
def font(path, size): return ImageFont.truetype(path, size)

# scene config: (audio_id, screenshot, big title, subtitle/topics, accent)
SCENES = [
    ("00_intro",   None,                  "BerryOS 1.0",
     "一套能装 · 能跑 · 能写代码的中文操作系统", "#7FD1A6"),
    ("01_desktop", "01_desktop.png",      "Bui 桌面",
     "图标 / 任务栏 / 拖拽窗口 / 右键菜单 / 半透明动画", "#6FA8DC"),
    ("02_terminal", "02_terminal.png",    "Shell 与脚本",
     "管道 · 重定向 · 通配符 · 变量 · for/unless/else", "#9BD770"),
    ("03_office",  "03_office.png",       "办公套件",
     "Writer 文档  /  Sheets 表格  /  Slides 演示", "#E0A96D"),
    ("04_snake",   "04_snake.png",        "Canvas 小游戏",
     "贪吃蛇 · 键盘钩子 · 得分显示", "#D98A8A"),
    ("05_ime",     "05_ime_candidates.png", "中文输入法",
     "拼音候选框 · 数字选字 · 纯 CPU 半立体渲染", "#7FC8C8"),
    ("06_update",  "06_update_dialog.png", "BUPZ 系统更新",
     "二进制校验包 · 更新说明 · 倒计时重启 / 稍后", "#8FB8E0"),
    ("07_summary", "01_desktop.png",      "实现情况",
     "安装器 · 文件权限 · 锁屏 · 多工作区 · 设备管理器", "#7FD1A6"),
]

def audio_dur(name):
    p = subprocess.run([FF, "-i", os.path.join(AUD, name + ".mp3")],
                       capture_output=True, text=True)
    m = re.search(r"Duration: (\d+):(\d+):(\d+\.\d+)", p.stderr)
    if not m: return 10.0
    return int(m.group(1))*3600 + int(m.group(2))*60 + float(m.group(3))

def load_shot(name):
    if not name: return None
    return Image.open(os.path.join(SHOTS, name)).convert("RGB")

def hexrgb(s): return tuple(int(s[i:i+2], 16) for i in (1, 3, 5))

def fit_contain(img, w, h):
    """Scale the whole 4:3 screenshot to fit inside 16:9, no cropping, so all
    on-screen text stays readable.  Returns the image at native target size;
    caller pastes it centred on a dark backdrop."""
    iw, ih = img.size
    scale = min(w/iw, h/ih)
    nw, nh = int(iw*scale), int(ih*scale)
    return img.resize((nw, nh), Image.LANCZOS)

def render():
    # build timeline: intro hold, each scene = audio dur + tail, outro hold
    tl = []
    t = 1.2  # short lead-in
    for sid, shot, title, sub, accent in SCENES:
        d = audio_dur(sid)
        scenelen = d + 0.8       # brief beat after the voice, then flip the page
        tl.append({"sid": sid, "shot": shot, "title": title, "sub": sub,
                   "accent": accent, "start": t, "dur": scenelen, "vo": d})
        t += scenelen
    total = t + 1.5
    print("[video] total %.1fs @ %dfps = %d frames" % (total, FPS, int(total*FPS)), flush=True)

    shots = {s["shot"]: load_shot(s["shot"]) for s in tl if s["shot"]}
    proc = subprocess.Popen(
        [FF, "-y", "-f", "rawvideo", "-vcodec", "rawvideo",
         "-s", "%dx%d" % (W, H), "-pix_fmt", "rgb24", "-r", str(FPS),
         "-i", "-", "-c:v", "libx264", "-preset", "veryfast",
         "-pix_fmt", "yuv420p", "-r", str(FPS),
         os.path.join(BUILD, "_promo_video_only.mp4")],
        stdin=subprocess.PIPE, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    fbd = font(FONT_BD, 54); fmd = font(FONT_BD, 30); frg = font(FONT_RG, 24)
    fsmall = font(FONT_RG, 20)
    nframes = int(total*FPS)
    for fi in range(nframes):
        tm = fi/FPS
        # locate current scene
        cur = None
        for s in tl:
            if s["start"] <= tm < s["start"]+s["dur"]:
                cur = s; break
        img = Image.new("RGB", (W, H), (8, 12, 20))
        dr = ImageDraw.Draw(img)
        if cur:
            local = tm - cur["start"]
            prog = min(1.0, local/cur["dur"])
            acc = hexrgb(cur["accent"])
            # background: real screenshot (full 4:3, centred) with a slow push
            if cur["shot"] and shots[cur["shot"]]:
                img = Image.new("RGB", (W, H), (9, 14, 23))
                # place the whole screenshot centred, scaled to full height
                sh = shots[cur["shot"]]
                iw, ih = sh.size
                basew = int(H * iw / ih)          # 900 for a 1280x1024 shot
                z = 1.0 + 0.02*prog               # gentle Ken Burns (PPT-like, steady)
                nw, nh = int(basew*z), int(H*z)
                b2 = sh.resize((nw, nh), Image.LANCZOS)
                ox = int((nw-basew)*0.5*(0.5+0.5*prog)); oy = int((nh-H)*0.5)
                tile = b2.crop((ox, oy, ox+basew, oy+H))
                px = (W-basew)//2
                img.paste(tile, (px, 0))
                dr = ImageDraw.Draw(img, "RGBA")
                # side rails with accent glow
                dr.rectangle((0, 0, px-6, H), fill=(7, 11, 18, 255))
                dr.rectangle((W-px+6, 0, W, H), fill=(7, 11, 18, 255))
                dr.line((px-8, 0, px-8, H), fill=acc+(160,), width=2)
                dr.line((W-px+8, 0, W-px+8, H), fill=acc+(160,), width=2)
                # translucent title / caption bands over the shot
                dr.rectangle((0, 0, W, 132), fill=(6, 10, 18, 205))
                dr.rectangle((0, H-96, W, H), fill=(6, 10, 18, 215))
            else:
                dr = ImageDraw.Draw(img, "RGBA")
                # title card: subtle vertical gradient
                for yy in range(H):
                    k = yy/H
                    dr.line((0, yy, W, yy), fill=(int(8+12*k), int(12+20*k), int(24+30*k), 255))
                dr.rectangle((W//2-120, H//2-120, W//2+120, H//2+120), outline=acc, width=2)
            # accent bar + scene index
            dr.rectangle((0, 0, W, 6), fill=acc)
            idx = tl.index(cur)+1
            dr.text((40, 24), "BERRYOS 1.0", font=font(FONT_BD, 22), fill=acc)
            dr.text((W-160, 24), "%02d / %02d" % (idx, len(tl)), font=fsmall, fill=(160,175,195))
            # title
            dr.text((40, 58), cur["title"], font=fbd, fill=(245, 248, 252))
            # subtitle / topics (bottom band)
            if cur["shot"]:
                dr.text((40, H-92), cur["sub"], font=fmd, fill=acc)
                dr.text((40, H-52), "真实系统截图 · 内核直接绘制 · 无 GPU 依赖",
                        font=fsmall, fill=(190, 202, 218))
            else:
                tw = dr.textbbox((0,0), cur["sub"], font=frg)[2]
                dr.text(((W-tw)//2, H//2+150), cur["sub"], font=frg, fill=(200,214,232))
                dr.text(((W-360)//2, H//2+230), "从零构建 · AGPL 开源 · Gitee: Berrywing/BerryOS",
                        font=fsmall, fill=(150,170,195))
            # fade in/out edges of scene
            fade = 1.0
            if local < 0.15: fade = local/0.15
            elif local > cur["dur"]-0.25: fade = max(0, (cur["dur"]-local)/0.25)
            if fade < 1.0:
                img = Image.blend(Image.new("RGB",(W,H),(6,9,15)), img, fade)
        else:
            # between-scene black hold
            pass
        proc.stdin.write(img.tobytes())
        if fi % 200 == 0: print("  frame %d/%d" % (fi, nframes), flush=True)
    proc.stdin.close()
    rc = proc.wait()
    print("[video] encode rc=%d" % rc, flush=True)
    return tl, total

def mux(tl, total):
    # 48 kHz stereo mix: narration (mono, duplicated to both channels) placed
    # at each scene's start, plus the supplied stereo BGM bed underneath.
    import wave
    sr = 48000
    n = int(total*sr)
    mix = np.zeros((n, 2), dtype=np.float64)
    for s in tl:
        mp3 = os.path.join(AUD, s["sid"]+".mp3")
        raw = subprocess.run([FF, "-v", "error", "-i", mp3, "-f", "s16le",
                              "-ac", "2", "-ar", str(sr), "-"],
                             capture_output=True).stdout
        a = np.frombuffer(raw, dtype=np.int16).astype(np.float64)/32768.0
        a = a.reshape(-1, 2)
        st = int(s["start"]*sr)
        en = min(n, st+len(a))
        mix[st:en] += a[:en-st]
    bwav = os.path.join(AUD, "bgm.wav")
    with wave.open(bwav, "rb") as w:
        b = np.frombuffer(w.readframes(w.getnframes()), dtype=np.int16).astype(np.float64)/32768.0
        b = b.reshape(-1, w.getnchannels())
        if b.shape[1] == 1: b = np.repeat(b, 2, axis=1)
    b = b[:n]
    mix += b*0.25
    mix = np.tanh(mix*1.1)
    pcm = (mix*0.9*32767).astype(np.int16).tobytes()
    wavpath = os.path.join(BUILD, "_promo_audio_mix.wav")
    with wave.open(wavpath, "wb") as w:
        w.setnchannels(2); w.setsampwidth(2); w.setframerate(sr); w.writeframes(pcm)
    subprocess.run([FF, "-y", "-i", os.path.join(BUILD, "_promo_video_only.mp4"),
                    "-i", wavpath, "-c:v", "copy", "-c:a", "aac", "-b:a", "192k",
                    "-shortest", OUT],
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    print("[video] mux ->", OUT, os.path.getsize(OUT), "bytes", flush=True)

if __name__ == "__main__":
    tl, total = render()
    mux(tl, total)
