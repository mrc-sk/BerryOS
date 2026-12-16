#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
#
# BerryOS feature wizard -- 50 questions, then one long C-style spec blob.
#
# Usage:
#   python tools/feature_wizard.py              # interactive, 50 questions
#   python tools/feature_wizard.py --demo       # accept every recommendation
#   python tools/feature_wizard.py --out x.h    # also save the blob to a file
#
# Answer y / n / ENTER (accept recommendation) / 1-3 (priority) / a / q.
# When you are done, copy the ENTIRE generated block and paste it to the AI.
# The AI reads it as a wish list, picks what is feasible, and implements it.
import argparse
import datetime
import os
import sys
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_OUT = os.path.join(ROOT, "build", "feature_request.h")

# (id, category, title, description, recommended, depends, implementation hint)
FEATURES = [
    # ---- desktop / window manager --------------------------------------
    (1, "desktop", "虚拟桌面从 3 扩到 9",
     "WS_MAX 目前是 3，Ctrl+1/2/3 切换；扩到 9 需要多键绑定与任务栏分页。",
     False, "desktop_wm", "改 WS_MAX=9，热键扩到 Ctrl+1..9 或改用 pane ws <n>。"),
    (2, "desktop", "窗口平铺布局预设",
     "pane tile 现在是等分列；增加左右/四宫格/主次等预设。",
     True, "desktop_wm", "win_tile() 加 layout 参数，DESK_CTL_TILE 传布局枚举。"),
    (3, "desktop", "窗口吸附半屏 (Snap)",
     "拖窗口到屏幕左右边缘自动占半屏，类似 Windows Snap。",
     True, "desktop_wm", "do_drag() 松开时检测 mx<16 或 mx>scr_w-16，重设 w->x/y/w/h。"),
    (4, "desktop", "任务栏按钮分组/合并",
     "同一应用的多个窗口合并成一个任务栏按钮，点击弹出列表。",
     False, "desktop_wm", "draw_taskbar() 按 kind 聚合；需要新的弹出菜单绘制。"),
    (5, "desktop", "桌面图标拖放重排",
     "现在图标列优先自动排布；允许拖到任意网格位置并持久化。",
     True, "desktop_wm", "icon_box() 改为读 g_app[i].gx/gy，存进 desk.bde 或 BerryFS。"),
    (6, "desktop", "右键上下文菜单",
     "在桌面/图标/窗口标题栏右键弹出菜单（打开/关闭/属性）。",
     True, "desktop_wm", "mouse_get_buttons() 需暴露右键状态；新增菜单绘制与命中。"),
    (7, "desktop", "窗口视觉特效",
     "阴影/圆角/半透明标题栏，需要 per-pixel alpha 混合。",
     False, "framebuffer", "fb 目前直接写 RGB；半透明要加 blend 版本 fill/frame。"),
    (8, "desktop", "窗口过渡动画",
     "打开/最小化/关闭时缩放或淡入淡出（需要定时器驱动的动画帧）。",
     False, "desktop_wm,timer", "desk 主循环加动画状态机，避免阻塞 shell。"),
    (9, "desktop", "多显示器支持",
     "VBE 只给一块 framebuffer；多屏需要驱动层重构。",
     False, "framebuffer", "先做 virtio-gpu 多 scanout，改动很大。"),
    (10, "desktop", "窗口全屏模式 (F11)",
     "选中窗口占满屏幕（无标题栏/任务栏），再按 F11 恢复。",
     True, "desktop_wm", "w->fullscreen 标志；draw_window 与 client_of 走分支。"),
    (11, "desktop", "窗口透明度调节",
     "每个窗口独立 alpha，Alt+滚轮调节。",
     False, "framebuffer", "需要整窗 blit 时做 alpha 混合，性能敏感。"),
    (12, "desktop", "屏保 / 锁屏",
     "空闲 N 分钟黑屏/显示 BerryOS 字标，任意键唤醒。",
     False, "desktop_wm,timer", "用 timer_ticks() 计时，空闲时切 g_screensaver 状态。"),

    # ---- shell ---------------------------------------------------------
    (13, "shell", "管道 `|`",
     "把前一个命令的输出接到后一个命令的输入。",
     True, "shell", "exec_line() 拆分 |，用内存环形缓冲替代 stdin/stdout。"),
    (14, "shell", "输入输出重定向",
     "支持 `>`, `>>`, `<` 接 BerryFS 文件。",
     True, "shell,berryfs", "exec_line() 解析重定向符，dup 语义用 sys_dup2。"),
    (15, "shell", "通配符与文件名补全",
     "`*.txt` 展开；Tab 补全命令与文件路径。",
     True, "shell,berryfs", "read_line() 里处理 Tab；用 bfs_ls 匹配前缀。"),
    (16, "shell", "命令历史上下箭头",
     "↑/↓ 翻历史命令，history 列出。",
     True, "shell,keyboard", "keyboard 需把 ↑/↓ 扫描码映射成特殊键并暴露给 read_line。"),
    (17, "shell", "后台任务与 jobs",
     "`cmd &` 后台运行，jobs/fg/bg 管理。",
     False, "scheduler", "sched_fork 已有；需要任务组与前台终端归属。"),
    (18, "shell", "环境变量 $VAR",
     "set/show/展开 $HOME 之类变量。",
     True, "shell", "exec_line() 展开 $name，CMDS 加 set/unset。"),
    (19, "shell", "脚本控制流",
     "if/else/for/while 的 shell 级脚本语法。",
     False, "shell", "扩展 .bppg 的 def/end 语法，加块解析。"),
    (20, "shell", "命令别名 alias",
     "alias ll='bas' 之类快捷方式，持久化到 BerryFS。",
     True, "shell", "find_cmd() 查别名表；别名表存 al.bfs。"),
    (21, "shell", "全局快捷键绑定",
     "bind Ctrl+K=某命令，配合已有的 keyboard 热键钩子。",
     True, "keyboard,shell", "keyboard_set_hotkey 扩成表；绑定写 BerryFS。"),
    (22, "shell", "彩色文件列表",
     "bas 按扩展名着色（目录/程序/文本不同色）。",
     True, "shell,tcon", "tcon_puts 加颜色参数；bas 解析 bfs_ls 条目。"),

    # ---- filesystem -----------------------------------------------------
    (23, "fs", "多级子目录",
     "现在 BerryFS 是扁平的 64 inode；加目录层级。",
     True, "berryfs", "inode 加 parent/type 字段，路径解析支持 '/'。"),
    (24, "fs", "文件权限与用户",
     "rw 位 + uid/gid，open 时检查。",
     False, "berryfs", "inode 加 mode/uid，sys_open 返回 EACCES。"),
    (25, "fs", "符号链接",
     "ln -s，路径解析时跟随链接。",
     False, "berryfs", "inode type=SYMLINK，存目标路径字符串。"),
    (26, "fs", "磁盘用量统计",
     "df 显示已用/剩余块数，du 显示文件占用。",
     True, "berryfs", "已有 pmm 统计思路；bfs_statfs() 读 bitmap。"),
    (27, "fs", "文件搜索 find/grep",
     "按名字找文件、按内容找行。",
     True, "berryfs,shell", "遍历 bfs_ls + bfs_read，正则先用 Simple 前缀/子串匹配。"),
    (28, "fs", "文本编辑器 edit",
     "在 shell 里创建/修改 BerryFS 文本文件（行编辑）。",
     True, "berryfs,shell", "复用 weave 的行编辑器，加文件路径参数。"),
    (29, "fs", "回收站与恢复",
     "uproot 改成移到 .trash 而非直接删除，加 restore。",
     True, "berryfs", "uproot 重写名到 .trash/，restore 反向。"),
    (30, "fs", "文件系统检查修复",
     "fsck 扫描 inode/bitmap 不一致并修复。",
     False, "berryfs", "离线扫描工具，校验 bitmap 与 inode blocks 引用。"),

    # ---- graphics -------------------------------------------------------
    (31, "graphics", "中文点阵字库显示",
     "tcon/bui 目前只有 8x8 ASCII；加 12x12/16x16 中文字模。",
     True, "font,berryfs", "字库存盘，按需加载；UTF-8 解码到码点再查字模。"),
    (32, "graphics", "中文输入法",
     "拼音输入；需要输入法的候选字 UI 与 UTF-8 落地。",
     False, "graphics,shell", "先做显示，再做输入法；候选框用 Bui 绘制。"),
    (33, "graphics", "图片查看器",
     "PNG 解码器已有；加一个 .bppg 图片浏览器（缩放/翻页）。",
     True, "png,desktop", "png_load_disk/bfs 读图，画进窗口 Canvas。"),
    (34, "graphics", "壁纸幻灯片",
     "多张 .pngx 轮播，间隔可设。",
     True, "png,desktop", "磁盘上多留几个 BWPX 扇区，定时器切换 + prescale。"),
    (35, "graphics", "终端透明背景",
     "Terminal 窗口客户区半透明显示壁纸。",
     False, "framebuffer", "需要 alpha-blended tcon blit。"),
    (36, "graphics", "高 DPI / 界面缩放",
     "UI 元素按缩放系数放大，适配 4K。",
     False, "bui", "bui_cell/TEXT_SCALE 改为全局 scale 乘数。"),
    (37, "graphics", "截图工具",
     "把当前 framebuffer 存成 PNG 到 BerryFS。",
     True, "framebuffer,png", "已有 screendump（QEMU 侧）；内核侧需 PNG 编码器。"),
    (38, "graphics", "主题导入导出",
     "control.bppg 的配色存成 .theme 文件，可分享。",
     True, "desktop,berryfs", "序列化 g_desk.th 到文本，theme 命令加载。"),

    # ---- system core ----------------------------------------------------
    (39, "system", "多核 SMP 调度",
     "AP 启动 + per-CPU 调度队列；锁与临界区要重新审。",
     False, "smp,scheduler", "先 PIC/APIC 初始化，cli/sti 换成自旋锁。"),
    (40, "system", "用户态驱动模型",
     "把 ATA/鼠标等移到用户态，内核只留 IPC。",
     False, "syscall", "架构级重构，风险最高。"),
    (41, "system", "动态链接库 .so",
     "用户程序共享代码，减小镜像。",
     False, "elf,user", "需要 ELF 动态段解析与重定位。"),
    (42, "system", "内存保护与 COW",
     "fork 后共享页，写时复制；现在 fork 是全拷贝。",
     True, "pmm,scheduler", "PTE 标只读 + 缺页异常处理时复制。"),
    (43, "system", "系统调用跟踪/调试",
     "strace 类工具，记录 syscall 参数与返回值。",
     False, "syscall", "syscall_dispatch 加环形日志缓冲。"),
    (44, "system", "休眠与电源管理",
     "ACPI S3 挂起到内存，定时唤醒。",
     False, "acpi", "需要实模式跳转与寄存器保存，风险高。"),

    # ---- input ----------------------------------------------------------
    (45, "input", "USB HID 键鼠驱动",
     "摆脱 PS/2 依赖；真机 USB Legacy 关闭时也能用。",
     True, "usb", "实现 xHCI + HID 报告解析，功能大但价值高。"),
    (46, "input", "触摸板手势",
     "双指滚动/缩放，需要 I2C/PS2 触摸板协议。",
     False, "input", "先收 USB HID 触摸板报告。"),
    (47, "input", "游戏手柄",
     "USB 手柄输入，配小游戏用。",
     False, "usb", "HID 游戏杆报告解析。"),

    # ---- apps -----------------------------------------------------------
    (48, "app", "时钟/日历应用",
     "桌面时钟窗口，显示 CMOS RTC 时间与日历。",
     True, "rtc,desktop", "读 CMOS 寄存器，bui 画数字钟。"),
    (49, "app", "计算器",
     "四则运算 .bppg，按钮 + 显示。",
     True, "app", "纯 .bppg + :say，练手项目。"),
    (50, "app", "小游戏（贪吃蛇/俄罗斯方块）",
     "Canvas 窗口 + 键盘钩子驱动的经典小游戏。",
     True, "app,canvas,keyboard", "用 SYS_GFX_* 画网格，方向键改 keyboard 钩子。"),
]

PRIO_NAME = {1: "FE_LOW", 2: "FE_MED", 3: "FE_HIGH"}


def ask(i, f):
    fid, cat, title, desc, rec, dep, hint = f
    print("\n[%02d/50] [%s] %s" % (i, cat, title))
    print("        %s" % desc)
    print("        recommended=%s  depends=%s" % ("y" if rec else "n", dep or "-"))
    while True:
        try:
            s = input("        y/n/Enter=recommended/1-3=priority/a=all/q=quit: ").strip().lower()
        except EOFError:
            s = "q"
        if s in ("", "y", "n", "1", "2", "3", "a", "q", "yes", "no"):
            return s
        print("        (y/n/1/2/3/a/q)")


def collect(args):
    chosen = []
    for i, f in enumerate(FEATURES, 1):
        if args.demo:
            ans = "y" if f[4] else "n"
        else:
            ans = ask(i, f)
        if ans == "q":
            break
        if ans == "a":
            for g in FEATURES[i - 1:]:
                chosen.append((g, 3 if g[4] else 2, g[4]))
            break
        if ans in ("n", "no"):
            continue
        if ans in ("1", "2", "3"):
            chosen.append((f, int(ans), True))
        else:                                    # "", y, yes
            chosen.append((f, 2, f[4]))
    return chosen


def render(chosen):
    ids = [f[0] for f, _, _ in chosen]
    sig = zlib.crc32((",".join(map(str, ids)) + "|berryos").encode()) & 0xFFFFFFFF
    today = datetime.datetime.now().strftime("%Y-%m-%d %H:%M")
    L = []
    A = L.append
    A("/* =======================================================================")
    A(" * BERRYOS FEATURE REQUEST PACK  v1.0")
    A(" * Generated : %s" % today)
    A(" * Selected  : %d / 50 features" % len(chosen))
    A(" * Checksum  : %08x   (do NOT edit the numbers: a truncated copy fails)" % sig)
    A(" *")
    A(" * HOW TO USE -- copy this ENTIRE block and paste it to the AI, then say:")
    A(" *     'build these'.  The AI reads this as a wish list, picks what is")
    A(" *     feasible in the current kernel, and implements it.  Priority is")
    A(" *     FE_HIGH=3 / FE_MED=2 / FE_LOW=1; dependencies are advisory.")
    A(" *")
    A(" * This is a SPECIFICATION, not compiled source: struct fields are text")
    A(" * hints for the AI, not linked into the kernel.")
    A(" * =================================================================== */")
    A("#ifndef BERRYOS_FEATURE_PACK_H")
    A("#define BERRYOS_FEATURE_PACK_H")
    A("")
    A("enum fe_priority { FE_LOW = 1, FE_MED = 2, FE_HIGH = 3 };")
    A("")
    A("struct feature_request {")
    A("    int          id;          /* 1..50, matches the wizard question */")
    A("    const char*  category;    /* desktop/shell/fs/graphics/system/input/app */")
    A("    const char*  name;        /* short feature name */")
    A("    enum fe_priority priority;/* 3=highest */")
    A("    const char*  depends;     /* comma-separated prerequisites */")
    A("    const char*  hint;        /* implementation hint for the AI */")
    A("};")
    A("")
    A("static const struct feature_request berryos_feature_pack[] = {")
    cur = None
    for f, prio, _ in chosen:
        fid, cat, title, desc, rec, dep, hint = f
        if cat != cur:
            A("")
            A("    /* ---- %s --------------------------------------------------- */" % cat.upper())
            cur = cat
        A("    /* [%02d] %s */" % (fid, desc))
        A("    { %2d, \"%s\", \"%s\", PRIO(%d), \"%s\", \"%s\" }," %
          (fid, cat, title.replace('"', ''), prio, dep or "-", hint.replace('"', '')))
    A("};")
    A("")
    A("#define PRIO(x) ((enum fe_priority)(x))")
    A("#define FEATURE_PACK_COUNT  %d" % len(chosen))
    A("#define FEATURE_PACK_SIG    0x%08xu" % sig)
    A("")
    A("/* AI-side instruction (plain text, ignore while compiling):")
    A(" *   1. Read every entry above; group by dependency.")
    A(" *   2. Implement FE_HIGH first, then FE_MED, then FE_LOW.")
    A(" *   3. For each implemented feature, add a smoke test and update README.")
    A(" *   4. Skip entries that need a hardware driver you cannot test in QEMU;")
    A(" *      say so explicitly instead of faking it.")
    A(" *   5. Keep the existing desktop / shell / BerryFS interfaces intact.")
    A(" */")
    A("#endif /* BERRYOS_FEATURE_PACK_H */")
    # fix: PRIO macro must be defined before the array uses it
    text = "\n".join(L)
    text = text.replace(
        "static const struct feature_request berryos_feature_pack[] = {",
        "#define PRIO(x) ((enum fe_priority)(x))\n\n"
        "static const struct feature_request berryos_feature_pack[] = {")
    text = text.replace("\n#define PRIO(x) ((enum fe_priority)(x))\n#define FEATURE_PACK_COUNT",
                        "\n#define FEATURE_PACK_COUNT")
    return text


def main():
    ap = argparse.ArgumentParser(description="BerryOS 50-question feature wizard")
    ap.add_argument("--demo", action="store_true", help="accept all recommendations, no input")
    ap.add_argument("--out", default=DEFAULT_OUT,
                    help="where to save the generated block (default: build/feature_request.h)")
    ap.add_argument("--no-pause", action="store_true",
                    help="do not wait for Enter before exiting (for scripts)")
    args = ap.parse_args()

    print("BerryOS feature wizard -- 50 questions")
    print("y=yes  n=no  Enter=recommended  1/2/3=yes with priority  a=all recommended  q=quit")
    chosen = collect(args)
    blob = render(chosen)

    # ALWAYS save.  Printing a 120-line blob to a console that disappears on
    # exit was the original "where did it go?" bug -- a file cannot vanish.
    out = args.out
    if not os.path.isabs(out):
        out = os.path.join(os.getcwd(), out)
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with open(out, "w", encoding="utf-8") as f:
        f.write(blob + "\n")

    print("\n" + "=" * 74)
    print("DONE -- %d / 50 selected." % len(chosen))
    print("Saved to: %s" % out)
    print("Open that file, copy its WHOLE content, and paste it to the AI.")
    print("(It is also printed below in case you want to scroll back.)")
    print("=" * 74)
    print(blob)
    print("=" * 74)
    print("Saved to: %s" % out)

    # Keep the window open when double-clicked from Explorer / run from a
    # terminal that closes on exit.  Skipped under --demo / --no-pause so
    # scripts and pipes never block.
    if not args.demo and not args.no_pause:
        try:
            input("\nPress Enter to exit...")
        except EOFError:
            pass


if __name__ == "__main__":
    main()
