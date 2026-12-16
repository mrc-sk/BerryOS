const pptxgen = require("pptxgenjs");

const pres = new pptxgen();
pres.layout = "LAYOUT_16x9";
pres.author = "mrc-sk";
pres.title = "BerryOS 介绍";

const DARK = "2A1A2E";
const BERRY = "8E3B5C";
const BERRY2 = "B5567A";
const TEAL = "2BB7B3";
const CREAM = "F7F3F0";
const CARD = "FFFFFF";
const INK = "2A1A2E";
const MUTED = "7A6B72";
const LIGHT = "F4E9EE";
const HEAD = "Trebuchet MS";
const BODY = "Calibri";
const MONO = "Consolas";

const makeShadow = () => ({ type: "outer", color: "000000", blur: 6, offset: 2, angle: 135, opacity: 0.15 });

function titleBar(slide, text, sub) {
  slide.addText(text, { x: 0.6, y: 0.35, w: 9, h: 0.7, fontSize: 32, bold: true, color: INK, fontFace: HEAD, margin: 0 });
  if (sub) slide.addText(sub, { x: 0.6, y: 1.0, w: 9, h: 0.4, fontSize: 13, color: MUTED, fontFace: BODY, margin: 0 });
}

function badge(slide, x, y, d, letter, color) {
  slide.addShape(pres.shapes.OVAL, { x, y, w: d, h: d, fill: { color }, line: { type: "none" } });
  slide.addText(letter, { x, y, w: d, h: d, align: "center", valign: "middle", fontSize: 18, bold: true, color: "FFFFFF", fontFace: HEAD, margin: 0 });
}

// ---------- P1 封面 ----------
let s = pres.addSlide();
s.background = { color: DARK };
s.addShape(pres.shapes.OVAL, { x: 7.3, y: 3.0, w: 4.5, h: 4.5, fill: { color: BERRY, transparency: 70 }, line: { type: "none" } });
s.addShape(pres.shapes.OVAL, { x: 8.6, y: -1.2, w: 3.2, h: 3.2, fill: { color: TEAL, transparency: 80 }, line: { type: "none" } });
s.addText("BerryOS", { x: 0.8, y: 1.5, w: 8.5, h: 1.3, fontSize: 60, bold: true, color: "FFFFFF", fontFace: HEAD, margin: 0 });
s.addText("自研混合内核 · 图形化操作系统", { x: 0.8, y: 2.85, w: 8.5, h: 0.5, fontSize: 22, color: TEAL, fontFace: HEAD, margin: 0 });
s.addShape(pres.shapes.ROUNDED_RECTANGLE, { x: 0.8, y: 3.55, w: 1.3, h: 0.45, fill: { color: BERRY }, line: { type: "none" }, rectRadius: 0.08 });
s.addText("v0.0.1", { x: 0.8, y: 3.55, w: 1.3, h: 0.45, align: "center", valign: "middle", fontSize: 14, bold: true, color: "FFFFFF", fontFace: BODY, margin: 0 });
s.addText("作者：mrc-sk · imjumping", { x: 0.8, y: 4.4, w: 8, h: 0.4, fontSize: 14, color: LIGHT, fontFace: BODY, margin: 0 });
s.addText("x86_64 / ARM64 / RISC-V   ·   自研 bootloader   ·   自研 GPU 图形栈", { x: 0.8, y: 4.85, w: 9, h: 0.4, fontSize: 12, color: MUTED, fontFace: BODY, margin: 0 });

// ---------- P2 什么是 BerryOS ----------
s = pres.addSlide();
s.background = { color: CREAM };
titleBar(s, "什么是 BerryOS", "A self-built hybrid-kernel, graphical OS");
s.addText([
  { text: "BerryOS 是一个从零自研的操作系统，采用混合内核架构。", options: { bullet: true, breakLine: true, paraSpaceAfter: 10 } },
  { text: "目标同时支持三大架构：x86_64（当前主力）、ARM64、RISC-V。", options: { bullet: true, breakLine: true, paraSpaceAfter: 10 } },
  { text: "内核核心（M1）已全部完成并验证：中断、内存、调度、系统调用。", options: { bullet: true, breakLine: true, paraSpaceAfter: 10 } },
  { text: "规划自研 GPU 直驱图形栈与混合窗口管理器，提供图形化体验。", options: { bullet: true } },
], { x: 0.6, y: 1.6, w: 5.0, h: 3.4, fontSize: 14, color: INK, fontFace: BODY, valign: "top" });

const stats = [
  { n: "3", l: "目标架构" },
  { n: "100Hz", l: "系统时钟 (PIT)" },
  { n: "ring-3", l: "用户态特权级" },
  { n: "ELF", l: "二进制格式" },
];
const sx = [5.8, 7.7], sy = [1.6, 3.25], sw = 1.8, sh = 1.55;
stats.forEach((st, i) => {
  const x = sx[i % 2], y = sy[Math.floor(i / 2)];
  s.addShape(pres.shapes.RECTANGLE, { x, y, w: sw, h: sh, fill: { color: CARD }, line: { type: "none" }, shadow: makeShadow() });
  s.addShape(pres.shapes.RECTANGLE, { x, y, w: 0.08, h: sh, fill: { color: TEAL }, line: { type: "none" } });
  s.addText(st.n, { x: x + 0.15, y: y + 0.2, w: sw - 0.25, h: 0.7, fontSize: 30, bold: true, color: BERRY, fontFace: HEAD, margin: 0 });
  s.addText(st.l, { x: x + 0.15, y: y + 0.95, w: sw - 0.25, h: 0.5, fontSize: 12, color: MUTED, fontFace: BODY, margin: 0 });
});

// ---------- P3 核心特性 ----------
s = pres.addSlide();
s.background = { color: CREAM };
titleBar(s, "核心特性", "Six highlights of the BerryOS design");
const feats = [
  { t: "混合内核", d: "核心在内核态，部分服务可运行于用户态", c: BERRY, l: "H" },
  { t: "多架构", d: "x86_64 / ARM64 / RISC-V 统一设计", c: TEAL, l: "M" },
  { t: "自研引导", d: "实模式→保护模式→长模式，2MB 页表", c: BERRY, l: "B" },
  { t: "用户态 libc", d: "最小 libc + int 0x80 系统调用", c: TEAL, l: "U" },
  { t: "GPU 图形栈", d: "内核帧缓冲 + 独立 compositor", c: BERRY, l: "G" },
  { t: "自研 FS", d: "BerryFS 简单文件系统", c: TEAL, l: "F" },
];
const fx = [0.6, 3.65, 6.7], fy = [1.5, 3.35], fw = 2.8, fh = 1.7;
feats.forEach((f, i) => {
  const x = fx[i % 3], y = fy[Math.floor(i / 3)];
  s.addShape(pres.shapes.RECTANGLE, { x, y, w: fw, h: fh, fill: { color: CARD }, line: { type: "none" }, shadow: makeShadow() });
  badge(s, x + 0.18, y + 0.2, 0.55, f.l, f.c);
  s.addText(f.t, { x: x + 0.85, y: y + 0.2, w: fw - 1.0, h: 0.55, fontSize: 16, bold: true, color: INK, fontFace: HEAD, valign: "middle", margin: 0 });
  s.addText(f.d, { x: x + 0.2, y: y + 0.85, w: fw - 0.4, h: 0.75, fontSize: 12, color: MUTED, fontFace: BODY, valign: "top", margin: 0 });
});

// ---------- P4 系统架构 ----------
s = pres.addSlide();
s.background = { color: CREAM };
titleBar(s, "系统架构", "Layered design from user space to hardware");
const layers = [
  { t: "用户态  ·  用户程序 / 自研 libc", c: TEAL },
  { t: "系统调用  ·  int 0x80 调用门 (DPL=3)", c: BERRY2 },
  { t: "内核态  ·  MM / Sched / Syscall / Driver / FS", c: BERRY },
  { t: "硬件  ·  CPU · 内存 · 磁盘(ATA) · 显示(VBE)", c: DARK },
];
let ly = 1.5;
const lw = 8.8, lx = 0.6, lh = 0.6;
layers.forEach((L, i) => {
  s.addShape(pres.shapes.RECTANGLE, { x: lx, y: ly, w: lw, h: lh, fill: { color: L.c }, line: { type: "none" } });
  s.addText(L.t, { x: lx + 0.2, y: ly, w: lw - 0.4, h: lh, valign: "middle", fontSize: 14, bold: true, color: "FFFFFF", fontFace: HEAD, margin: 0 });
  if (i < 3) {
    s.addShape(pres.shapes.DOWN_ARROW, { x: lx + lw / 2 - 0.1, y: ly + lh + 0.02, w: 0.2, h: 0.16, fill: { color: MUTED }, line: { type: "none" } });
  }
  ly += lh + 0.2;
});
s.addText([
  { text: "内核子系统（M1 已完成并验证）", options: { bold: true, breakLine: true, color: BERRY, fontSize: 13, paraSpaceAfter: 4 } },
  { text: "MM：伙伴系统 + slab + 2MB 大页分页", options: { bullet: true, breakLine: true } },
  { text: "Sched：M:N 混合，实时+公平，100Hz 抢占", options: { bullet: true, breakLine: true } },
  { text: "Syscall：int 0x80 调用门 + ELF64 加载", options: { bullet: true, breakLine: true } },
  { text: "Driver / FS：ATA、帧缓冲、BerryFS", options: { bullet: true } },
], { x: 0.6, y: 4.7, w: 8.8, h: 0.8, fontSize: 12, color: INK, fontFace: BODY, valign: "top", margin: 0 });

// ---------- P5 内核子系统 ----------
s = pres.addSlide();
s.background = { color: CREAM };
titleBar(s, "内核子系统（M1 已完成并验证）", "Memory · Scheduling · User mode & syscalls");
const subs = [
  { t: "内存管理", c: BERRY, items: ["伙伴系统 pmm（order 0..10）", "slab 分配器 kmalloc/kfree", "分页：2MB 大页 + map_page", "ELF64 加载器"] },
  { t: "调度器", c: TEAL, items: ["M:N 混合线程模型", "实时 + 公平两级队列", "PIT 100Hz 时间片抢占", "任务上下文切换"] },
  { t: "用户态 & 系统调用", c: BERRY2, items: ["int 0x80 调用门 (DPL=3)", "ring-3 进程 + TSS rsp0", "最小 libc（sys_write 等）", "C 用户程序经 libc 验证"] },
];
const cx = [0.6, 3.65, 6.7], cw = 2.8, cy = 1.5, ch = 3.6;
subs.forEach((sub, i) => {
  const x = cx[i];
  s.addShape(pres.shapes.RECTANGLE, { x, y: cy, w: cw, h: ch, fill: { color: CARD }, line: { type: "none" }, shadow: makeShadow() });
  s.addShape(pres.shapes.RECTANGLE, { x, y: cy, w: cw, h: 0.55, fill: { color: sub.c }, line: { type: "none" } });
  s.addText(sub.t, { x: x + 0.15, y: cy, w: cw - 0.3, h: 0.55, valign: "middle", fontSize: 15, bold: true, color: "FFFFFF", fontFace: HEAD, margin: 0 });
  s.addText(sub.items.map((it) => ({ text: it, options: { bullet: true, breakLine: true, paraSpaceAfter: 8 } })), { x: x + 0.2, y: cy + 0.75, w: cw - 0.4, h: ch - 0.9, fontSize: 12, color: INK, fontFace: BODY, valign: "top", margin: 0 });
});

// ---------- P6 启动流程 ----------
s = pres.addSlide();
s.background = { color: CREAM };
titleBar(s, "启动流程：两种引导方式", "raw 硬盘/USB 与 El Torito ISO 双路径");
const lw2 = 4.3, lx2 = 0.6, ly2 = 1.5, lh2 = 3.6;
s.addShape(pres.shapes.RECTANGLE, { x: lx2, y: ly2, w: lw2, h: lh2, fill: { color: CARD }, line: { type: "none" }, shadow: makeShadow() });
s.addShape(pres.shapes.RECTANGLE, { x: lx2, y: ly2, w: lw2, h: 0.6, fill: { color: BERRY }, line: { type: "none" } });
s.addText("raw 硬盘 / USB（两级引导）", { x: lx2 + 0.15, y: ly2, w: lw2 - 0.3, h: 0.6, valign: "middle", fontSize: 14, bold: true, color: "FFFFFF", fontFace: HEAD, margin: 0 });
s.addText([
  { text: "LBA 0：精简 MBR + 分区表", options: { bullet: true, breakLine: true, paraSpaceAfter: 8 } },
  { text: "读 stage2 到 0x7000 并跳转", options: { bullet: true, breakLine: true, paraSpaceAfter: 8 } },
  { text: "LBA 1：stage2 读内核到 0x7E00", options: { bullet: true, breakLine: true, paraSpaceAfter: 8 } },
  { text: "进入长模式，拷贝到 0x100000", options: { bullet: true, breakLine: true, paraSpaceAfter: 8 } },
  { text: "qemu -hda disk.img 或 dd 到 USB", options: { bullet: true } },
], { x: lx2 + 0.2, y: ly2 + 0.75, w: lw2 - 0.4, h: lh2 - 0.9, fontSize: 12, color: INK, fontFace: BODY, valign: "top", margin: 0 });

const rx2 = 5.1;
s.addShape(pres.shapes.RECTANGLE, { x: rx2, y: ly2, w: lw2, h: lh2, fill: { color: CARD }, line: { type: "none" }, shadow: makeShadow() });
s.addShape(pres.shapes.RECTANGLE, { x: rx2, y: ly2, w: lw2, h: 0.6, fill: { color: TEAL }, line: { type: "none" } });
s.addText("El Torito no-emulation ISO", { x: rx2 + 0.15, y: ly2, w: lw2 - 0.3, h: 0.6, valign: "middle", fontSize: 14, bold: true, color: "FFFFFF", fontFace: HEAD, margin: 0 });
s.addText([
  { text: "BIOS 载入 boot@0x7C00 + kernel@0x7E00", options: { bullet: true, breakLine: true, paraSpaceAfter: 8 } },
  { text: "无需 int 0x13 读盘，规避几何坑", options: { bullet: true, breakLine: true, paraSpaceAfter: 8 } },
  { text: "VBE 切 1024x768x32 帧缓冲", options: { bullet: true, breakLine: true, paraSpaceAfter: 8 } },
  { text: "启用 PAE + 长模式，拷贝内核", options: { bullet: true, breakLine: true, paraSpaceAfter: 8 } },
  { text: "兼容 SeaBIOS / VMware / Bochs / 物理机", options: { bullet: true } },
], { x: rx2 + 0.2, y: ly2 + 0.75, w: lw2 - 0.4, h: lh2 - 0.9, fontSize: 12, color: INK, fontFace: BODY, valign: "top", margin: 0 });

// ---------- P7 构建与运行 ----------
s = pres.addSlide();
s.background = { color: CREAM };
titleBar(s, "构建与运行", "Build, run and verify in QEMU");
const bw = 4.3, bx = 0.6, by = 1.5, bh = 3.6;
s.addShape(pres.shapes.RECTANGLE, { x: bx, y: by, w: bw, h: bh, fill: { color: DARK }, line: { type: "none" }, shadow: makeShadow() });
s.addText("构建", { x: bx + 0.2, y: by + 0.15, w: bw - 0.4, h: 0.45, fontSize: 16, bold: true, color: TEAL, fontFace: HEAD, margin: 0 });
s.addText([
  "./build.ps1            # 构建镜像",
  "./build.ps1 -Run       # 构建并启动",
  "make run               # 若 make 在 PATH",
  "python tools/make_iso.py  # 生成 ISO",
  "./build.ps1 -Vmdk      # VMware 硬盘",
].join("\n"), { x: bx + 0.2, y: by + 0.7, w: bw - 0.4, h: bh - 0.9, fontSize: 11, color: LIGHT, fontFace: MONO, valign: "top", margin: 0 });

const rx = 5.1;
s.addShape(pres.shapes.RECTANGLE, { x: rx, y: by, w: bw, h: bh, fill: { color: DARK }, line: { type: "none" }, shadow: makeShadow() });
s.addText("运行 / 验证", { x: rx + 0.2, y: by + 0.15, w: bw - 0.4, h: 0.45, fontSize: 16, bold: true, color: TEAL, fontFace: HEAD, margin: 0 });
s.addText([
  "qemu -hda build/disk.img",
  "qemu -drive ...berryos.iso -boot d",
  "python tools/check_vga.py",
  "python tools/screenshot.py",
  "# 或双击 run.bat",
].join("\n"), { x: rx + 0.2, y: by + 0.7, w: bw - 0.4, h: bh - 0.9, fontSize: 11, color: LIGHT, fontFace: MONO, valign: "top", margin: 0 });

// ---------- P8 项目结构 ----------
s = pres.addSlide();
s.background = { color: DARK };
s.addText("项目结构", { x: 0.6, y: 0.35, w: 9, h: 0.7, fontSize: 32, bold: true, color: "FFFFFF", fontFace: HEAD, margin: 0 });
s.addText("src / user / tools 的模块化布局", { x: 0.6, y: 1.0, w: 9, h: 0.4, fontSize: 13, color: MUTED, fontFace: BODY, margin: 0 });
const tree = [
  "BerryOS/",
  "├─ src/kernel/",
  "│  ├─ arch/x86_64/  GDT IDT 中断 定时",
  "│  ├─ mm/          pmm slab paging elf",
  "│  ├─ sched/       调度器",
  "│  ├─ syscall/     系统调用",
  "│  ├─ drivers/     键盘 ATA fbcon",
  "│  └─ fs/          BerryFS",
  "├─ src/boot/       自写引导器",
  "├─ user/           用户态 + libc",
  "└─ tools/          构建/验证脚本",
].join("\n");
s.addShape(pres.shapes.RECTANGLE, { x: 0.6, y: 1.5, w: 5.2, h: 3.6, fill: { color: "1F1B2E" }, line: { color: "3A2F44", width: 1 } });
s.addText(tree, { x: 0.8, y: 1.65, w: 4.9, h: 3.3, fontSize: 11, color: "C9B8D4", fontFace: MONO, valign: "top", margin: 0 });

const chips = [
  { t: "boot.S", d: "实模式→长模式引导" },
  { t: "pmm.c / slab.c", d: "物理内存管理" },
  { t: "sched.c", d: "M:N 混合调度" },
  { t: "user/lib/", d: "最小 libc" },
];
let cyc = 1.6;
chips.forEach((c) => {
  s.addShape(pres.shapes.RECTANGLE, { x: 6.1, y: cyc, w: 3.4, h: 0.78, fill: { color: "34263E" }, line: { type: "none" } });
  s.addText(c.t, { x: 6.25, y: cyc + 0.08, w: 3.1, h: 0.32, fontSize: 13, bold: true, color: TEAL, fontFace: MONO, margin: 0 });
  s.addText(c.d, { x: 6.25, y: cyc + 0.4, w: 3.1, h: 0.3, fontSize: 11, color: LIGHT, fontFace: BODY, margin: 0 });
  cyc += 0.9;
});

// ---------- P9 路线图 ----------
s = pres.addSlide();
s.background = { color: CREAM };
titleBar(s, "路线图：M0 – M5", "From bootloader to GPU-accelerated delivery");
const ms = [
  { m: "M0", t: "启动流程", d: "混合内核启动", done: true },
  { m: "M1", t: "内核核心", d: "MM/Sched/Syscall", done: true },
  { m: "M2", t: "用户态", d: "libc / init", done: true },
  { m: "M3", t: "图形点亮", d: "帧缓冲+compositor", done: false },
  { m: "M4", t: "桌面闭环", d: "WM/GUI/FS", done: false },
  { m: "M5", t: "GPU 交付", d: "直驱/SDK/文档", done: false },
];
const n = ms.length;
const startX = 0.9, endX = 8.7, cyy = 2.5, d = 0.8;
const step = (endX - startX) / (n - 1);
s.addShape(pres.shapes.LINE, { x: startX + d / 2, y: cyy + d / 2, w: (endX - startX) - d, h: 0, line: { color: BERRY, width: 2, dashType: "dash" } });
ms.forEach((m, i) => {
  const x = startX + i * step;
  const col = m.done ? TEAL : BERRY2;
  s.addShape(pres.shapes.OVAL, { x, y: cyy, w: d, h: d, fill: { color: col }, line: { color: "FFFFFF", width: 2 }, shadow: makeShadow() });
  s.addText(m.m, { x, y: cyy, w: d, h: d, align: "center", valign: "middle", fontSize: 16, bold: true, color: "FFFFFF", fontFace: HEAD, margin: 0 });
  s.addText(m.t, { x: x - 0.4, y: cyy + d + 0.12, w: d + 0.8, h: 0.35, align: "center", fontSize: 13, bold: true, color: INK, fontFace: HEAD, margin: 0 });
  s.addText(m.d, { x: x - 0.5, y: cyy + d + 0.47, w: d + 1.0, h: 0.6, align: "center", fontSize: 10, color: MUTED, fontFace: BODY, margin: 0 });
});
s.addText([
  { text: "已完成：", options: { bold: true, color: TEAL } },
  { text: "M0 / M1 / M2        ", options: { color: INK } },
  { text: "规划中：", options: { bold: true, color: BERRY2 } },
  { text: "M3 / M4 / M5", options: { color: INK } },
], { x: 0.6, y: 4.6, w: 9, h: 0.5, fontSize: 13, fontFace: BODY, align: "center", margin: 0 });

// ---------- P10 许可证与展望 ----------
s = pres.addSlide();
s.background = { color: DARK };
s.addShape(pres.shapes.OVAL, { x: -1.0, y: 3.2, w: 4, h: 4, fill: { color: BERRY, transparency: 75 }, line: { type: "none" } });
s.addText("许可证与展望", { x: 0.6, y: 0.5, w: 9, h: 0.8, fontSize: 34, bold: true, color: "FFFFFF", fontFace: HEAD, margin: 0 });
s.addText([
  { text: "许可证：AGPL-3.0-or-later", options: { bold: true, color: TEAL, breakLine: true, paraSpaceAfter: 8 } },
  { text: "附加非商业使用限制条款（商用需书面授权）", options: { bullet: true, breakLine: true, paraSpaceAfter: 4 } },
  { text: "非商业用途可自由修改、使用与分发", options: { bullet: true, breakLine: true, paraSpaceAfter: 4 } },
  { text: "所有源文件含 SPDX-License-Identifier", options: { bullet: true } },
], { x: 0.6, y: 1.6, w: 5.2, h: 3, fontSize: 13, color: LIGHT, fontFace: BODY, valign: "top", margin: 0 });
s.addText([
  { text: "展望", options: { bold: true, color: TEAL, fontSize: 16, breakLine: true, paraSpaceAfter: 8 } },
  { text: "持续完善多架构启动、GPU 直驱图形栈、", options: { breakLine: true, paraSpaceAfter: 3 } },
  { text: "中文输入法与 SDK / 文档 / 镜像交付。", options: { breakLine: true, paraSpaceAfter: 12 } },
  { text: "github.com/mrc-sk/BerryOS", options: { bold: true, color: "FFFFFF", fontSize: 14 } },
], { x: 6.0, y: 1.6, w: 3.5, h: 3, fontSize: 13, color: LIGHT, fontFace: BODY, valign: "top", margin: 0 });
s.addText("谢谢观看  ·  BerryOS", { x: 0.6, y: 4.7, w: 9, h: 0.6, fontSize: 18, bold: true, color: BERRY2, fontFace: HEAD, margin: 0 });

pres.writeFile({ fileName: "BerryOS.pptx" }).then((f) => console.log("written:", f));
