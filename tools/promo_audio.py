#!/usr/bin/env python3
"""Generate BerryOS 1.0 promo audio: per-scene Mandarin narration (edge-TTS)
+ a royalty-free synthesized background music bed.  Output to build/promo_audio/.

The narration text here is the single source of truth, also reused by the
Bilibili copy.  Change VOICE / RATE to tweak delivery.
"""
import asyncio, os, struct, math, wave, json
import numpy as np
import edge_tts

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
OUT = os.path.join(BUILD, "promo_audio")
os.makedirs(OUT, exist_ok=True)
VOICE = "zh-CN-YunxiNeural"
RATE = "+8%"

# (id, narration) -- narration is on-screen subtitle AND spoken voice
SCENES = [
    ("00_intro", "从引导扇区到桌面，从键盘输入到中文候选框，BerryOS 1.0，是一套真正能装、能跑、能写代码的中文操作系统。"),
    ("01_desktop", "开机进入 Bui 桌面。图标、任务栏、可拖拽窗口、右键菜单、半透明与动画效果，全部由内核直接绘制，不依赖任何图形库。"),
    ("02_terminal", "内置 shell 支持管道、重定向、通配符、变量、别名与历史回放。这一轮还补齐了 for 循环、unless 分支和 else 判断，写脚本一样顺手。"),
    ("03_office", "办公套件开箱即用。Writer 写文档，Sheets 存表格并支持单元格求和，Slides 逐页演示，文件都以纯文本存在自己的 BerryFS 文件系统里。"),
    ("04_snake", "学习工作之余，Canvas 上能直接跑贪吃蛇。键盘钩子接管方向键，得分用小金块显示，游戏和 shell 互不干扰。"),
    ("05_ime", "中文输入是重点。拼音输入框下面就是候选条，三百多个音节加常用同音字，数字键选字、空格上屏，候选框用纯 CPU 画的半立体卡片。"),
    ("06_update", "系统更新走 BUPZ 二进制包。带校验和，用户改一个字节就会被拒装；装完自动弹出更新说明和十五秒倒计时，可以立即重启，也可以稍后再说。"),
    ("07_summary", "安装器、文件权限、锁屏、多工作区、图片查看、计算器、设备管理器。所有代码、所有工具链、所有截图，都是真实可用的。BerryOS，把它装进虚拟机，亲自试试。"),
]

async def gen_tts():
    for sid, text in SCENES:
        mp3 = os.path.join(OUT, sid + ".mp3")
        if os.path.exists(mp3):
            os.remove(mp3)
        comm = edge_tts.Communicate(text, VOICE, rate=RATE)
        await comm.save(mp3)
        print("  tts:", sid, flush=True)

def gen_bgm():
    """Use the developer-supplied track when present; otherwise fall back to
    the synthesized pad.  Output is always OUT/bgm.wav for the muxer."""
    import shutil, subprocess, imageio_ffmpeg
    supplied = r"G:\Users\Administrator\Downloads\gr0za-promo-promo-music-648020.mp3"
    wav = os.path.join(OUT, "bgm.wav")
    if os.path.isfile(supplied):
        ff = imageio_ffmpeg.get_ffmpeg_exe()
        subprocess.run([ff, "-y", "-v", "error", "-i", supplied,
                        "-ar", "48000", "-ac", "2", wav], check=True)
        print("  bgm: supplied track ->", wav, flush=True)
        return
    sr = 24000
    bpm = 72
    beat = 60.0 / bpm
    # 16 bars-ish, long enough to loop under narration
    dur = 200.0
    t = np.arange(int(sr * dur)) / sr
    # chord progression (root freqs), each 4 beats
    chords = [(220.0, 277.18, 329.63),   # Am-ish
              (174.61, 220.0, 261.63),   # F
              (196.0, 246.94, 293.66),   # G
              (164.81, 207.65, 246.94)]  # E-ish
    bar = beat * 4
    n = len(t)
    sig = np.zeros(n)
    for i in range(0, int(dur/bar)+1):
        f = chords[i % len(chords)]
        a, b = int(i*bar*sr), min(int((i+1)*bar*sr), n)
        if a >= n: break
        seg = t[a:b] - i*bar
        env = np.minimum(seg/0.8, 1.0) * np.minimum((bar-seg)/1.2, 1.0)
        env = np.clip(env, 0, 1)
        for k, hz in enumerate(f):
            amp = 0.06/(k+1)
            sig[a:b] += amp*env*(np.sin(2*np.pi*hz*seg) + 0.3*np.sin(2*np.pi*hz*2*seg))
    # soft low pulse on the beat
    for i in range(int(dur/beat)):
        a, b = int(i*beat*sr), min(int((i+0.25)*beat*sr), n)
        if a >= n: break
        env = np.sin(np.linspace(0, np.pi, b-a))
        sig[a:b] += 0.035*env*np.sin(2*np.pi*110*t[a:b])
    sig = np.tanh(sig*1.3)
    sig = (sig/max(0.001, np.max(np.abs(sig)))*0.5*32767).astype(np.int16)
    wav = os.path.join(OUT, "bgm.wav")
    with wave.open(wav, "wb") as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(sr)
        w.writeframes(sig.tobytes())
    print("  bgm:", wav, dur, "s", flush=True)

if __name__ == "__main__":
    asyncio.run(gen_tts())
    gen_bgm()
    with open(os.path.join(OUT, "scenes.json"), "w", encoding="utf-8") as f:
        json.dump([{"id": s, "text": t} for s, t in SCENES], f, ensure_ascii=False, indent=2)
    print("[promo_audio] done")
