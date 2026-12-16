/* SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * Copyright (C) mrc-sk and imjumping
 *
 * This program is free software: you can redistribute it and/or modify it under
 * the terms of the GNU Affero General Public License as published by the Free
 * Software Foundation, either version 3 of the License, or (at your option)
 * any later version. See LICENSE for the full license text and the additional
 * non-commercial restriction terms that apply to this software.
 */
#include "berryos.h"
#include "fb.h"
#include "fbcon.h"
#include "tcon.h"
#include "desktop.h"
#include "png.h"
#include "ime.h"              /* #32 */
#include "hid.h"              /* #45/#46/#47 */
#include "dev.h"              /* #1.0: device manager */

/* =====================================================================
 * Syscall dispatch (M1 stage-4 "call gate").
 *
 * A user program enters the kernel with `int $0x80` (vector 128, trap
 * gate with DPL=3).  The interrupt stub saves all GPRs into struct regs;
 * we use the SysV-like convention:
 *   rax = syscall number, rdi/rsi/rdx = args, rax = return value.
 * =================================================================== */

static void serial_u64(uint64_t v){
    char buf[24];
    int i = 23;
    buf[i--] = 0;
    if (v == 0) buf[i--] = '0';
    while (v){
        buf[i--] = '0' + (v % 10);
        v /= 10;
    }
    serial_puts(&buf[i + 1]);
}

static uint64_t sys_write(uint64_t fd, const char* buf, uint64_t len){
    uint64_t i;
    (void)fd;   /* stdout only: the serial log, plus the screen */
    for (i = 0; i < len; i++){
        serial_putc(buf[i]);
        /* The screen has two possible owners.  With the desktop running, text
         * goes into the terminal surface and the desktop paints it into the
         * Terminal window -- that is what made the shell movable/closable.
         * Without a desktop (text mode, or no VBE mode) it still goes to the
         * framebuffer console the old way. */
        if (desktop_active()) tcon_putc((char)buf[i]);
        else                  fbcon_putc((char)buf[i]);
    }
    return len;
}

static uint64_t sys_getpid(void){
    return sched_self_id();
}

static void sys_exit(uint64_t code){
    serial_puts("[sys] user process exiting, code ");
    serial_u64(code);
    serial_puts("\r\n");
    sched_exit((int)code);   /* become a zombie, wake parent, switch */
    for (;;) hlt();           /* unreachable */
}

static uint64_t sys_fork(struct regs* r){
    return (uint64_t)sched_fork(r);
}

static uint64_t sys_wait(uint64_t pid){
    return (uint64_t)sched_wait((int)pid);
}

/* Replace the current process's user image with an embedded ELF (idx 0 = init,
 * idx 1 = worker).  We rewrite the saved iret frame so that, when the syscall
 * returns, the CPU drops back into ring 3 at the new program's entry point. */
static uint64_t sys_exec(struct regs* r, uint64_t idx){
    const unsigned char* img;
    uint64_t len;
    uint64_t entry;
    uint64_t phys;
    int i;

    if (idx == 1){ img = user_elf_worker_bin; len = user_elf_worker_len; }
    else        { img = user_elf_init_bin;   len = user_elf_init_len; }
    (void)len;

    /* Discard the old user image (keep the page directory itself). */
    free_user_space(sched_current_cr3());

    /* Load the new image into the current (still active) page tables. */
    if (elf_load(img, &entry) != 0){
        serial_puts("[sys] exec: ELF load failed\r\n");
        return ~0ULL;
    }

    /* Fresh, zeroed user stack. */
    for (i = 0; i < USER_STACK_PAGES; i++){
        phys = pmm_alloc_page();
        if (!phys) return ~0ULL;
        { uint64_t* p = (uint64_t*)phys; int k; for (k = 0; k < 512; k++) p[k] = 0; }
        map_page(USER_STACK_VADDR + (uint64_t)i * PAGE_SIZE, phys, 6);
    }

    /* Build a clean ring-3 entry frame on the trap stack. */
    r->rax = 0; r->rbx = 0; r->rcx = 0; r->rdx = 0;
    r->rsi = 0; r->rdi = 0; r->rbp = 0;
    r->r8 = r->r9 = r->r10 = r->r11 = r->r12 = r->r13 = r->r14 = r->r15 = 0;
    r->rip    = entry;
    r->cs     = USER_CS;
    r->rflags = RFLAGS_IF;
    r->rsp    = USER_STACK_VADDR + (uint64_t)USER_STACK_PAGES * PAGE_SIZE;
    r->ss     = USER_SS;
    return 0;
}

/* M3: read a line from the keyboard.  Blocks the calling task (via the
 * scheduler) until a full line is available in the keyboard ring buffer. */
static uint64_t sys_read(uint64_t fd, char* buf, uint64_t len){
    int got = 0;
    (void)fd;
    keyboard_set_waiter((int)sched_self_id());
    while (got < (int)len){
        int c;
        if (!keyboard_available()){
            sched_self_block();
            sched_yield();
            continue;
        }
        c = keyboard_dequeue();
        if (c < 0) continue;
        buf[got++] = (char)c;
        if (c == '\n') break;   /* end of line */
    }
    keyboard_set_waiter(0);
    return (uint64_t)got;
}

/* M4+: paint a rectangle from user space.
 * uargs points at a 5-long user struct {x,y,w,h,color}.
 *
 * Where "the screen" is depends on who owns it:
 *   - no desktop  -> the framebuffer, whole screen (the original behaviour)
 *   - desktop, focused window is the Canvas  -> its offscreen surface
 *   - desktop, anything else focused -> nowhere.  Drawing over the desktop
 *     because a program asked for pixels would be worse than doing nothing,
 *     and the Canvas window is one "pane open Canvas" away. */
static int gfx_target(void){
    int x, y, w, h;
    if (!desktop_active()) return 0;
    return desktop_canvas(&x, &y, &w, &h) ? 1 : -1;
}

static uint64_t sys_gfx_fill(uint64_t uargs){
    const long* a = (const long*)uargs;
    int ix = (int)a[0], iy = (int)a[1], iw = (int)a[2], ih = (int)a[3];
    uint32_t color = (uint32_t)a[4];
    int t = gfx_target();
    if (t < 0) return 0;
    if (t == 1){
        desktop_canvas_fill(ix, iy, iw, ih, color);
        return 0;
    }
    if (ix < 0){ iw += ix; ix = 0; }
    if (iy < 0){ ih += iy; iy = 0; }
    if (ix + iw > (int)fb_width())  iw = (int)fb_width()  - ix;
    if (iy + ih > (int)fb_height()) ih = (int)fb_height() - iy;
    if (iw <= 0 || ih <= 0) return 0;
    fb_fill_rect(ix, iy, iw, ih, color);
    return 0;
}

/* M4+: draw a string (scaled 2x for readability).
 * uargs points at {x,y,fg,bg,strptr}. */
static uint64_t sys_gfx_text(uint64_t uargs){
    const long* a = (const long*)uargs;
    const char* s = (const char*)a[4];
    char buf[256];
    int i, x, y, t;
    if (!s) return 0;
    for (i = 0; i < 255 && s[i]; i++) buf[i] = s[i];
    buf[i] = 0;
    x = (int)a[0];
    y = (int)a[1];
    t = gfx_target();
    if (t < 0) return 0;
    if (t == 1){
        desktop_canvas_text(x, y, (uint32_t)a[2], (uint32_t)a[3], buf);
        return 0;
    }
    fb_draw_string_scaled((uint32_t)x, (uint32_t)y, (uint32_t)a[2], (uint32_t)a[3], buf, 2);
    return 0;
}

/* M4+: clear the target surface to a solid colour. */
static uint64_t sys_gfx_clear(uint64_t color){
    int t = gfx_target();
    if (t < 0) return 0;
    if (t == 1){ desktop_canvas_clear((uint32_t)color); return 0; }
    fb_fill_rect(0, 0, fb_width(), fb_height(), (uint32_t)color);
    return 0;
}

/* ---- shell introspection (so the shell can report on the machine) ----
 * out[0] = total physical bytes, out[1] = free bytes.  User pointers are
 * directly readable/writable here: user space lives in the same page tables
 * the syscall runs under (see sys_gfx_fill). */
static uint64_t sys_meminfo(uint64_t* out){
    if (!out) return ~0ULL;
    out[0] = pmm_total();
    out[1] = pmm_free_bytes();
    return 0;
}

static uint64_t sys_tasks(char* buf, uint64_t n){
    return (uint64_t)sched_tasks(buf, (unsigned long)n);
}

/* System ticks since boot (PIT runs at 100 Hz). */
static uint64_t sys_uptime(void){
    return timer_ticks();
}

/* BerryFS usage: out[0]=total blocks, out[1]=used blocks. */
static uint64_t sys_fsstat(uint64_t* out){
    unsigned long total = 0, used = 0;
    if (!out) return ~0ULL;
    bfs_statfs(&total, &used);
    out[0] = total;
    out[1] = used;
    return 0;
}

/* #43: compact hex formatter for the trace ring (no libc in kernel). */
static void trace_hex(char* out, int cap, uint64_t v){
    static const char H[] = "0123456789ABCDEF";
    int p = 0, i;
    for (i = 60; i >= 0; i -= 4) out[p++] = H[(v >> i) & 0xF];
    out[p] = 0; (void)cap;
}

/* #43: lightweight syscall trace.  A fixed ring of preformatted lines;
 * off by default so the normal boot path pays only one flag test. */
#define TRACE_MAX 32
#define TRACE_LINE 64
static char  g_trace[TRACE_MAX][TRACE_LINE];
static int   g_trace_n, g_trace_w, g_trace_on;

static void trace_put(uint64_t no, uint64_t a, uint64_t b, uint64_t c, uint64_t ret){
    char* dst = g_trace[g_trace_w];
    int p = 0, i;
    const char* s = "sys ";
    for (i = 0; s[i] && p < TRACE_LINE - 1; i++) dst[p++] = s[i];
    /* decimal syscall number */
    { char t[24]; trace_hex(t, sizeof(t), no);
      for (i = 0; t[i] && p < TRACE_LINE - 1; i++) dst[p++] = t[i]; }
    { const char* q = "("; for (i = 0; *q && p < TRACE_LINE - 1; i++, q++) dst[p++] = *q; }
    { uint64_t v[3]; int k;
      v[0] = a; v[1] = b; v[2] = c;
      for (k = 0; k < 3; k++){
          char t[24]; trace_hex(t, sizeof(t), v[k]);
          for (i = 0; t[i] && p < TRACE_LINE - 1; i++) dst[p++] = t[i];
          if (k < 2 && p < TRACE_LINE - 1) dst[p++] = ',';
      } }
    { const char* q = ")="; for (i = 0; *q && p < TRACE_LINE - 1; i++, q++) dst[p++] = *q; }
    { char t[24]; trace_hex(t, sizeof(t), ret);
      for (i = 0; t[i] && p < TRACE_LINE - 1; i++) dst[p++] = t[i]; }
    dst[p] = 0;
    g_trace_w = (g_trace_w + 1) % TRACE_MAX;
    if (g_trace_n < TRACE_MAX) g_trace_n++;
}

/* op: 0=off, 1=on, 2=read (buf receives all lines, n=capacity) */
static uint64_t sys_trace_ctl(uint64_t op, char* buf, uint64_t n){
    if (op == 0){ g_trace_on = 0; return 0; }
    if (op == 1){ g_trace_n = 0; g_trace_w = 0; g_trace_on = 1; return 0; }
    if (op == 2 && buf){
        int i; unsigned long p = 0;
        /* oldest first */
        int start = (g_trace_n < TRACE_MAX) ? 0 : g_trace_w;
        for (i = 0; i < g_trace_n; i++){
            int idx = (start + i) % TRACE_MAX;
            const char* s = g_trace[idx];
            while (*s && p + 1 < n) buf[p++] = (char)*s++;
            if (p + 2 < n){ buf[p++] = '\r'; buf[p++] = '\n'; }
        }
        if (p < n) buf[p] = 0;
        return (uint64_t)p;
    }
    return ~0ULL;
}

/* #48: read the MC146818 CMOS real-time clock.  Returns six BCD bytes
 * packed low-to-high: sec, min, hour, day, month, year (full 4-digit year
 * reconstructed from the century register). */
static uint64_t sys_rtc(void){
    static const unsigned char regs[6] = {0, 2, 4, 7, 8, 9};
    uint64_t v = 0;
    int i, century;
    for (i = 0; i < 6; i++){
        outb(0x70, (uint8_t)(regs[i] | 0x80));
        v |= ((uint64_t)inb(0x71)) << (i * 8);
    }
    outb(0x70, 0x32 | 0x80);
    century = inb(0x71);
    { int hi = ((century >> 4) & 0xF) * 10 + (century & 0xF);
      v |= ((uint64_t)hi) << 48; }
    return v;
}

/* #21: bind/read Ctrl+letter shortcuts.  rdi=letter(0..25),
 * rsi=command string (bind) or output buffer (get), rdx=get capacity. */
static uint64_t sys_keybind(uint64_t letter, char* s, uint64_t cap){
    if (cap > 0 && !s) return ~0ULL;
    if (cap > 0) return (uint64_t)keyboard_get_bind((int)letter, s, (int)cap);
    return (uint64_t)keyboard_bind((int)letter, (const char*)s);
}

void syscall_dispatch(struct regs* r){
    uint64_t no = r->rax, a = r->rdi, b = r->rsi, c = r->rdx;
    int traced = g_trace_on && no != SYS_TRACE;
    switch (r->rax){
        case SYS_WRITE:
            r->rax = sys_write(r->rdi, (const char*)r->rsi, r->rdx);
            break;
        case SYS_GETPID:
            r->rax = sys_getpid();
            break;
        case SYS_EXIT:
            sys_exit(r->rdi);
            break;   /* unreachable */
        case SYS_FORK:
            r->rax = sys_fork(r);
            break;
        case SYS_WAIT:
            r->rax = sys_wait(r->rdi);
            break;
        case SYS_EXEC:
            r->rax = sys_exec(r, r->rdi);
            break;
        case SYS_READ:
            r->rax = sys_read(r->rdi, (char*)r->rsi, r->rdx);
            break;
        case SYS_CLEAR:
            if (desktop_active()) tcon_clear();
            else                  fbcon_clear();
            vga_clear();
            r->rax = 0;
            break;
        case SYS_OPEN:   r->rax = bfs_open((const char*)r->rdi, (long)r->rsi); break;
        case SYS_FWRITE: r->rax = bfs_write((long)r->rdi, (const void*)r->rsi, (unsigned long)r->rdx); break;
        case SYS_FREAD:  r->rax = bfs_read((long)r->rdi, (void*)r->rsi, (unsigned long)r->rdx); break;
        case SYS_CLOSE:  r->rax = bfs_close((long)r->rdi); break;
        case SYS_LS:     r->rax = bfs_ls((char*)r->rdi, (unsigned long)r->rsi); break;
        case SYS_MKFS:
            /* Report failure when there is no disk to format, so the shell can
             * say so rather than claiming success. */
            if (!bfs_mounted()){ r->rax = ~0ULL; break; }
            bfs_format();
            r->rax = 0;
            break;
        case SYS_UNLINK: r->rax = bfs_unlink((const char*)r->rdi); break;
        case SYS_RENAME: r->rax = bfs_rename((const char*)r->rdi, (const char*)r->rsi); break;
        case SYS_GFX_FILL:
            r->rax = sys_gfx_fill(r->rdi);
            break;
        case SYS_GFX_TEXT:
            r->rax = sys_gfx_text(r->rdi);
            break;
        case SYS_GFX_CLEAR:
            r->rax = sys_gfx_clear(r->rdi);
            break;
        case SYS_FSSTAT:
            r->rax = sys_fsstat((uint64_t*)r->rdi); break;
        case SYS_MEMINFO:
            r->rax = sys_meminfo((uint64_t*)r->rdi);
            break;
        case SYS_TASKS:
            r->rax = sys_tasks((char*)r->rdi, r->rsi);
            break;
        case SYS_UPTIME:
            r->rax = sys_uptime();
            break;
        case SYS_DESKTOP:
            /* rdi = op, rsi = name/scratch buffer, rdx = its size.  Lets the
             * shell drive the window manager ("pane open Terminal") without
             * the kernel knowing anything about the command vocabulary. */
            r->rax = (uint64_t)desktop_ctl((int)r->rdi, (char*)r->rsi, r->rdx);
            break;
        case SYS_TRACE:
            r->rax = sys_trace_ctl(r->rdi, (char*)r->rsi, r->rdx);
            break;
        case SYS_KEYBIND:
            r->rax = sys_keybind(r->rdi, (char*)r->rsi, r->rdx);
            break;
        case SYS_RTC:
            r->rax = sys_rtc();
            break;
        case SYS_SHOT:
            { long* a = (long*)r->rdi;
              r->rax = (uint64_t)png_snap_to_disk((int)a[0], (int)a[1],
                                                  (int)a[2], (int)a[3]); }
            break;
        case SYS_CHMOD:
            r->rax = (uint64_t)bfs_chmod((char*)r->rdi, (long)r->rsi);
            break;
        case SYS_SYMLINK:
            r->rax = (uint64_t)bfs_symlink((char*)r->rdi, (char*)r->rsi);
            break;
        case SYS_MKDIR:
            r->rax = (uint64_t)bfs_mkdir((char*)r->rdi);
            break;
        case SYS_TYPE:
            r->rax = (uint64_t)bfs_type((char*)r->rdi);
            break;
        case SYS_LS_DIR:
            r->rax = (uint64_t)bfs_ls_dir((char*)r->rdi, (char*)r->rsi, r->rdx);
            break;
        case SYS_GAME:
            if (r->rdi == 0){ keyboard_game_start(); r->rax = 0; }
            else if (r->rdi == 1) r->rax = (uint64_t)keyboard_game_dir();
            else { keyboard_game_stop(); r->rax = 0; }
            break;
        case SYS_YIELD:
            sched_yield(); r->rax = 0;
            break;
        case SYS_IME:
            if (r->rdi == 2) r->rax = (uint64_t)ime_active();
            else { ime_set(r->rdi != 0); r->rax = 0; }
            break;
        case SYS_HID:
            hid_selftest(); r->rax = 0;
            break;
        case SYS_CPUINFO:
            { uint32_t a, b, c, d;
              __asm__ volatile ("cpuid" : "=a"(a),"=b"(b),"=c"(c),"=d"(d) : "a"(1u), "c"(0u));
              r->rax = (b >> 16) & 0xFF;   /* logical processor count */
              if (r->rax == 0) r->rax = 1;
            }
            break;
        case SYS_CONFIG:
            if (r->rdi == 0) r->rax = (uint64_t)syscfg_edition();
            else if (r->rdi == 1) r->rax = (uint64_t)syscfg_lang();
            else if (r->rdi == 2) r->rax = (uint64_t)syscfg_set_edition((int)r->rsi);
            else if (r->rdi == 3) r->rax = (uint64_t)syscfg_set_lang((int)r->rsi);
            else if (r->rdi == 4) r->rax = (uint64_t)syscfg_has((int)r->rsi);
            else if (r->rdi == 5) r->rax = (uint64_t)syscfg_agreed();
            else if (r->rdi == 6) { syscfg_agree(); r->rax = 0; }
            else if (r->rdi == 7) r->rax = (uint64_t)syscfg_set_password((const char*)r->rsi);
            else if (r->rdi == 8) r->rax = (uint64_t)syscfg_has_password();
            else if (r->rdi == 9) r->rax = (uint64_t)syscfg_check_password((const char*)r->rsi);
            else if (r->rdi == 10) { syscfg_clear_password(); r->rax = 0; }
            else r->rax = -1;
            break;
        case SYS_INSTALL:
            if (r->rdi == 0) r->rax = (uint64_t)syscfg_installed();
            else if (r->rdi == 1) r->rax = (uint64_t)syscfg_install((int)r->rsi, (int)r->rdx);
            else r->rax = -1;
            break;
        case SYS_ISINSTALL:
#ifdef BERRY_INSTALLER
            r->rax = 1;   /* ISO build: auto-open the graphical installer */
#else
            r->rax = 0;
#endif
            break;
        case SYS_DEVLIST:
            r->rax = (uint64_t)dev_list((char*)r->rdi, r->rsi);
            break;
        case SYS_POWER:
            if (r->rdi == 0){
                /* ACPI soft off via PM1a control (QEMU/VirtualBox/VMware). */
                __asm__ volatile ("outw %%ax, %%dx" : : "a"((unsigned int)0x2000),
                                                        "d"((unsigned int)0x604));
                for (;;) __asm__ volatile ("hlt");
            } else if (r->rdi == 1){
                /* Reset via keyboard controller. */
                __asm__ volatile ("outb %%al, %%dx" : : "a"((unsigned int)0xFE),
                                                        "d"((unsigned int)0x64));
                for (;;) __asm__ volatile ("hlt");
            } else {
                /* Suspend: ask the desktop to blank the screen; any input wakes. */
                char v[8] = "5";
                desktop_ctl(DESK_CTL_SS, v, 1);
                r->rax = 0;
            }
            break;
        case SYS_VIEW:
            { struct png_image img;
              long slot = (long)r->rdi;
              if (slot < 0 || slot >= 4) r->rax = -1;
              else if (png_load_disk_slot(&img, (int)slot) != 0) r->rax = -1;
              else {
                  desktop_canvas_blit(img.pixels, img.w, img.h,
                                      0, 0, desktop_canvas_w(), desktop_canvas_h());
                  kfree(img.pixels);
                  r->rax = 0;
              }
            }
            break;
        default:
            r->rax = ~0ULL;   /* -1: unknown syscall */
            break;
    }
    if (traced) trace_put(no, a, b, c, r->rax);
}
