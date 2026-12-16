/* SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * Copyright (C) mrc-sk and imjumping
 *
 * This program is free software: you can redistribute it and/or modify it under
 * the terms of the GNU Affero General Public License as published by the Free
 * Software Foundation, version 3 of the License, or (at your option) any later
 * version. See the LICENSE file for the full license text and the additional
 * non-commercial restriction terms that apply to this software.
 */
#include "berryos.h"
#include "fb.h"
#include "bui.h"
#include "cjkfont.h"          /* #31: CJK glyphs in the Canvas text path */
#include "bui/bzt.h"          /* #1.0: UI translation from BZT language pack */
#include "bppg.h"
#include "tcon.h"
#include "png.h"
#include "bde.h"
#include "desktop.h"
#include "ime.h"              /* #32: pinyin candidate strip */

/* The wallpaper now lives on the DISK (LBA 16384, BWPX header), not in a
 * 4096-byte BerryFS file and not embedded in the kernel.  See png_load_disk(). */

/* =====================================================================
 * BerryOS desktop (M5): a full-screen window manager drawn with Bui.
 *
 * Replaces the old split-screen demo (framebuffer console on top, a single
 * "Click +1" button below).  The screen now belongs entirely to the desktop:
 *
 *   wallpaper + icon grid     built-in apps, plus every *.bppg on BerryFS
 *   taskbar (bottom)          one button per open window + uptime
 *   windows                   title bar (drag / close) + client area
 *
 * Two ideas carry the design:
 *
 *  1. All painting goes through the Bui primitives, which are clipped.  That
 *     single detail is what makes PARTIAL redraw possible: moving the pointer
 *     repaints a 16x16 square, new shell output repaints one window's client
 *     area, dragging repaints the union of the window's old and new rects --
 *     never the whole framebuffer.  Every draw call early-outs on the clip
 *     rect, so the redraw functions can be written as "paint everything" and
 *     still cost nothing outside the dirty region.
 *
 *  2. The shell is just another window.  sys_write() feeds the terminal
 *     surface (tcon.h) and this file paints it; the keyboard keeps feeding the
 *     interactive shell in user space (user/init.c), unchanged.  Nothing had
 *     to be re-plumbed for the shell to become movable and closable.
 *
 * No floating point anywhere: the framebuffer must stay 100% integer.
 * =================================================================== */

#define TASKBAR_H   34
#define TITLE_H     26
#define FRAME       6
#define WIN_MAX     6
#define WS_MAX      3                  /* virtual desktops (Ctrl+1/2/3) */
#define APP_MAX     12
#define BPPG_MAX    5
#define ICON_BOX    64
/* #36: UI scale.  Auto-selected from framebuffer width at boot (2 for
 * 1280x800, 3 for 1920+), overridable at runtime via DESK_CTL_SCALE. */
static int TEXT_SCALE = 2;             /* labels, buttons, captions */
static int CELL_SCALE = 2;             /* terminal cells: 18x18 px */

/* Window manipulation: a 16px grab corner at the bottom-right, and floors so
 * a resize can never collapse a window into an unpaintable sliver. */
#define RESIZE_HANDLE 16
#define WIN_MIN_W    260
#define WIN_MIN_H    180

/* The Canvas window: a real offscreen surface for user-space drawing.
 * Sized so the client area is exactly CANVAS_W x CANVAS_H, which keeps the
 * canvas coordinate system identical to what SYS_GFX_* callers assume. */
#define CANVAS_W 760
#define CANVAS_H 480
#define CANVAS_WIN_W (CANVAS_W + 2 * FRAME)
#define CANVAS_WIN_H (CANVAS_H + TITLE_H + FRAME)

/* Default terminal window.  Its client area decides the terminal grid, so the
 * shell's screen size is a desktop decision, made once at start-up.  It sits
 * to the right of the icon column, which stays clickable. */
#define TERM_X 180
#define TERM_Y 60
#define TERM_W 1080
#define TERM_H 720

enum { AK_TERM = 1, AK_FILES, AK_BUI, AK_ABOUT, AK_BPPG, AK_CANVAS, AK_SETUP };

/* graphical installer layout */
#define SU_W 760
#define SU_H 560
#define SU_CARD_X 24
#define SU_CARD_W 712
#define SU_CARD_H 96
#define SU_CARD_Y 150
#define SU_CARD_GAP 8
#define SU_LANG_Y 104
#define SU_AGREE_Y 458
#define SU_BTN_Y  500

/* ISO installer build flag (sys/installer.c): 1 = pure full-screen setup. */
extern int g_installer_build;
/* #12: lock screen hooks (sys/lock.c). */
extern int  lock_is_active(void);
extern void lock_engage(void);
extern void lock_draw(void);
extern int  lock_consume_dirty(void);

/* #1.0 complete: graphical installer state.  Selections are local until the
 * user presses Install, which commits through syscfg_install(). */
static int g_su_edition = 3;      /* 1=S 2=Home 3=Pro */
static int g_su_lang    = 1;      /* 1=zh 0=en */
static int g_su_agree   = 0;
static int g_su_phase   = 0;      /* 0 = choose, 1 = installing/done */
static int g_su_progress = 0;     /* 0..5 installation steps */
static int g_su_ok = 0;           /* 1 once syscfg_install() succeeded */
static unsigned long g_su_start_tick = 0;
static char g_su_status[64] = "选择版本后点击开始安装";

/* Cold reset through the keyboard controller (0xFE -> port 0x64).  Same path
 * as SYS_POWER(1); inlined here so the installer needs no user-space ELF. */
static void setup_reboot_now(void){
    serial_puts("[SETUP] Reboot clicked\r\n");
    __asm__ volatile ("outb %%al, %%dx" : : "a"((unsigned int)0xFE),
                                            "d"((unsigned int)0x64));
    for (;;) __asm__ volatile ("hlt");
}

struct app {
    int         kind;
    const char* name;
    char        glyph;
    uint32_t    tint;
    int         bppgi;     /* AK_BPPG: index into g_bppg */
    int         gx, gy;    /* #05: custom grid cell, -1 = auto arrange */
};

struct win {
    int                   used;
    int                   kind;
    int                   x, y, w, h;
    int                   ws;        /* workspace index [0, WS_MAX) */
    int                   fullscreen;/* #10: F11 fullscreen; geometry saved below */
    int                   fx, fy, fw, fh;
    int                   minimized; /* 1 = on the taskbar only, not painted */
    const char*           title;
    struct bui_doc*       doc;      /* AK_BUI / AK_ABOUT / AK_BPPG */
    int                   bppgi;
    char                  list[768]; /* AK_FILES: BerryFS listing snapshot */
    int                   hot;       /* widget node under the pointer */
    int                   alpha;     /* #11: 0..255 window opacity (255=solid) */
    int                   anim;      /* #08: 0..100 open animation progress */
};

/* ---- built-in interfaces, in Bui -------------------------------- */
static const char BUI_ABOUT[] =
"window \"About BerryOS\" 300 170 700 470\n"
"label 28 26 \"BerryOS 0.0.1\" #6CA8FF\n"
"label 28 62 \"hybrid x86_64 kernel, self-written bootloader\" #E6E6E6\n"
"rect 28 96 644 2 #3A4A6E\n"
"label 28 120 \"M1  boot mm paging sched\" #9BD770\n"
"label 28 152 \"M2  multiprocess    M3  keyboard + shell\" #9BD770\n"
"label 28 184 \"M4  device framework + BerryFS\" #9BD770\n"
"label 28 216 \"M5  desktop: Bui renderer + .bppg programs\" #9BD770\n"
"rect 28 254 644 2 #3A4A6E\n"
"label 28 278 \"double-click an icon to open it\" #C8D8C0\n"
"label 28 310 \"drag a title bar to move a window\" #C8D8C0\n"
"label 28 342 \"the command line lives in the Terminal window\" #C8D8C0\n"
"button 456 386 216 44 \"close\" #4A2530 :close\n";

static const char BUI_DEMO[] =
"window \"Bui Playground\" 240 150 780 500\n"
"rect 24 24 340 130 #1E2A3A\n"
"label 44 46 \"this window is just Bui text\" #9BD770\n"
"label 44 78 \"no C code knows about these widgets\" #6CA8FF\n"
"label 44 110 \"parsed, then painted through bui_*\" #C8D8C0\n"
"button 24 190 224 46 \"recolour the rect\" #27324A :fill #E05C7A\n"
"button 268 190 224 46 \"say hello\" #27324A :say hello from a Bui button\n"
"button 512 190 224 46 \"close\" #4A2530 :close\n"
"term 24 264 736 210\n";

/* ---- state ------------------------------------------------------ */
static int  g_active;                  /* desktop owns the screen */
static struct bui_doc g_desk;          /* desktop.bui: theme + icon grid */
static struct bui_doc g_about;         /* parsed built-ins */
static struct bui_doc g_demo;
static struct bppg   g_bppg[BPPG_MAX];
static int           g_nbppg;
static struct app    g_app[APP_MAX];
static int           g_napp;
/* Names decoded from desk.bde live here so struct app.name (a const char*)
 * stays valid after the on-disk blob buffer is gone. */
static char          g_bde_names[BDE_MAX_ICON][BDE_NAME_SZ];
static struct bde_info g_bde;      /* parsed desktop definition */
static int           g_bde_ok;
static struct win    g_win[WIN_MAX];   /* index order == z order (last on top) */
static int           g_ws;             /* currently visible workspace [0, WS_MAX) */

static int  g_full_dirty = 1;          /* structural change: repaint all */
static int  g_term_dirty;              /* shell output arrived */
static int  g_canvas_dirty;            /* a SYS_GFX_* drew into a window */
static int  g_bar_dirty;               /* the clock or window list changed */
static int  g_drag_rx, g_drag_ry, g_drag_rw, g_drag_rh;  /* rect to repaint */

static int  g_drag = -1;               /* window index being dragged */
static int  g_drag_dx, g_drag_dy;
static int  g_drag_moved;              /* #03: did this drag actually move? */
static int  g_resize = -1;             /* window index being resized */
static int  g_resize_dx, g_resize_dy;  /* grab offset inside the corner */
static int  g_term_cols, g_term_rows;  /* grid last applied to tcon */
static int  g_mx = -1, g_my = -1;      /* last pointer position we saw */
static int  g_down_prev;
static int  g_sel_icon = -1;
static int  g_last_icon = -1;
static uint64_t g_last_click;
/* #05: icon drag state.  A press on an icon starts a possible drag; crossing
 * an 8px threshold commits to moving it, otherwise it stays a click. */
static int       g_icon_drag = -1, g_icon_dsx, g_icon_dsy;
static int       g_icon_drag_active;
static uint64_t g_last_sec;
static unsigned long g_tcon_seen;
/* #12: screensaver.  g_ss_secs==0 disables it; any mouse/keyboard activity
 * pushes g_ss_idle to now.  Set via DESK_CTL_SS ("2" = two seconds). */
static int       g_ss_secs;
static uint64_t  g_ss_idle;
static int       g_ss_on;

/* Called by the lock module after a correct password: drop the saver state
 * and force a full repaint back into the desktop. */
void desktop_wake_lock(void){
    g_ss_on = 0;
    g_ss_idle = timer_ticks();
    g_full_dirty = 1;
}

/* #34: wallpaper slideshow.  0=off; otherwise seconds per slot. */
static int       g_slide_secs, g_slide_idx;
static uint64_t  g_slide_next;
/* #06: right-click context menu. */
static int       g_menu_on, g_menu_x, g_menu_y;
static uint64_t  g_menu_toggle_tick;   /* #1.0: debounce right-click in VMware */

/* #1.0 BUPZ: update-complete overlay.  The shell writes reboot.pending after
 * a successful BUPZ install; the desktop polls it and shows a 2.5D dialog
 * with the update notes and a reboot countdown. */
#define UPD_COUNTDOWN 1500u          /* ticks (100 Hz) -> 15 s; change here */
#define UPD_W 720
#define UPD_H 400
static int       g_upd_active;
static char      g_upd_text[320];
static uint64_t  g_upd_deadline;
static uint64_t  g_upd_check_tick;
static int       g_upd_last_secs;

/* Offscreen canvas for user-space drawing (the Canvas application).
 *
 * From kmalloc, NOT a static array, and that is not a style choice: pmm.c
 * reserves everything below 0x200000 because the early kernel stack lives at
 * 0x200000, so the kernel image (its .bss included) must end before that line.
 * A 1.4 MB static canvas pushes __kernel_end past it, the PMM then hands out
 * pages that are still part of the kernel, a task stack lands inside this very
 * array, and the first frame written into the canvas destroys the stack --
 * which shows up as a page fault in completely unrelated code. */
static uint32_t* g_canvas;

/* Wallpaper: decoded once from disk, then bilinearly pre-scaled to the exact
 * framebuffer size INTO g_wall_scaled.  draw_wall() just blits that cache, so
 * high quality costs nothing per frame.  NULL -> flat-colour fallback. */
static struct png_image g_wall;          /* decoded source (freed after scaling) */
static uint32_t* g_wall_scaled;          /* screen-sized, ready to blit */
static int g_wall_sw, g_wall_sh;

/* Cursor backing store, kept as 0x00RRGGBB through fb_get/put_pixel so it is
 * lossless at every pixel depth the VBE can hand us. */
#define CURSOR_SZ 16
static uint32_t g_cback[CURSOR_SZ * CURSOR_SZ];
static int g_cur_x = -1, g_cur_y = -1, g_cur_valid;

/* ---- tiny helpers ------------------------------------------------ */
static int slen(const char* s){
    int n = 0;
    while (s && s[n]) n++;
    return n;
}

static int ieq(const char* a, const char* b){
    while (*a && *b){
        char ca = *a, cb = *b;
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb - 'A' + 'a');
        if (ca != cb) return 0;
        a++; b++;
    }
    return (*a == 0 && *b == 0);
}

static void copy_n(char* dst, const char* src, int cap){
    int i = 0;
    while (src && src[i] && i < cap - 1){ dst[i] = src[i]; i++; }
    dst[i] = 0;
}

static void u64_str(char* buf, int cap, uint64_t v){
    char tmp[24];
    int i = 23, len = 0;
    tmp[i--] = 0;
    if (v == 0) tmp[i--] = '0';
    while (v){ tmp[i--] = (char)('0' + (v % 10)); v /= 10; }
    while (tmp[++i] && len < cap - 1) buf[len++] = tmp[i];
    buf[len] = 0;
}

static int hexval(char c){
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* ---- geometry ---------------------------------------------------- */
static int scr_w(void){ return (int)g_fb.width; }
static int scr_h(void){ return (int)g_fb.height; }

static void client_of(const struct win* w, int* cx, int* cy, int* cw, int* ch){
    *cx = w->x + FRAME;
    *cy = w->y + TITLE_H;
    *cw = w->w - 2 * FRAME;
    *ch = w->h - TITLE_H - FRAME;
}

/* Grow a pending repaint rectangle to include (x,y,w,h). */
static void dirty_rect(int x, int y, int w, int h){
    int x1, y1;
    if (w <= 0 || h <= 0) return;
    if (!g_drag_rw){ g_drag_rx = x; g_drag_ry = y; g_drag_rw = w; g_drag_rh = h; return; }
    x1 = g_drag_rx + g_drag_rw;
    y1 = g_drag_ry + g_drag_rh;
    if (x < g_drag_rx) g_drag_rx = x;
    if (y < g_drag_ry) g_drag_ry = y;
    if (x + w > x1) x1 = x + w;
    if (y + h > y1) y1 = y + h;
    g_drag_rw = x1 - g_drag_rx;
    g_drag_rh = y1 - g_drag_ry;
}

/* ---- windows ----------------------------------------------------- */
static void win_close(int i){
    if (i < 0 || i >= WIN_MAX) return;
    g_win[i].used = 0;
    g_win[i].doc = 0;
    g_full_dirty = 1;
}

static void win_raise(int i){
    struct win tmp;
    int k;
    if (i < 0 || i >= WIN_MAX || i == WIN_MAX - 1) return;
    tmp = g_win[i];
    for (k = i; k + 1 < WIN_MAX; k++) g_win[k] = g_win[k + 1];
    g_win[WIN_MAX - 1] = tmp;
}

/* A window on another workspace is invisible to hit-testing, focus and paint.
 * Minimized windows are likewise not focusable (they live on the taskbar). */
#define WIN_VISIBLE(w) ((w)->used && (w)->ws == g_ws)
#define WIN_FOCUSABLE(w) (WIN_VISIBLE(w) && !(w)->minimized)

static int win_focused(void){
    int i;
    for (i = WIN_MAX - 1; i >= 0; i--)
        if (WIN_FOCUSABLE(&g_win[i])) return i;
    return -1;
}

/* #04: taskbar grouping.  Windows of the same kind and .bppg program share
 * one button.  Return the group key, -1 when the window is not eligible. */
static int taskbar_key(const struct win* w){
    if (!WIN_VISIBLE(w)) return -1;
    return w->kind * 100 + (w->bppgi & 0x7F);
}
/* How many visible windows share this key, and the first one. */
static int group_count(int key){
    int i, n = 0;
    for (i = 0; i < WIN_MAX; i++) if (taskbar_key(&g_win[i]) == key) n++;
    return n;
}
static int group_member(int key, int nth){
    int i, n = 0;
    for (i = 0; i < WIN_MAX; i++){
        if (taskbar_key(&g_win[i]) == key){
            if (n == nth) return i;
            n++;
        }
    }
    return -1;
}
/* The member after `cur` in this group, wrapping around. */
static int group_next(int key, int cur){
    int i, first = -1, next = -1;
    for (i = 0; i < WIN_MAX; i++){
        if (taskbar_key(&g_win[i]) != key) continue;
        if (first < 0) first = i;
        if (next < 0 && i > cur) next = i;
    }
    return next >= 0 ? next : first;
}

static int win_slot(void){
    /* Prefer a free slot; the 6 slots are shared across workspaces, so when
     * full we recycle the LOWEST window of the CURRENT workspace. */
    int i, lowest = -1;
    for (i = 0; i < WIN_MAX; i++) if (!g_win[i].used) return i;
    for (i = 0; i < WIN_MAX; i++)
        if (WIN_VISIBLE(&g_win[i]) && (lowest < 0 || i < lowest)) lowest = i;
    if (lowest >= 0){ win_close(lowest); return lowest; }
    return -1;
}

/* Tile all windows on the current workspace into equal columns, filling the
 * area above the taskbar.  Minimized windows are skipped. */
/* #02: layout modes.  'c' = equal columns (default), 'v' = one vertical
 * stack, 'g' = grid (sqrt), 'm' = master on the left 2/3 + stack on right. */
static void win_tile(int layout){
    int n = 0, i, c = 0, x, y, cw, ch;
    int aw = scr_w(), ah = scr_h() - TASKBAR_H;
    int cols, rows;
    for (i = 0; i < WIN_MAX; i++) if (WIN_FOCUSABLE(&g_win[i])) n++;
    if (!n) return;
    if (layout == 'v'){ cols = 1; rows = n; }
    else if (layout == 'g'){
        cols = 1;
        while (cols * cols < n) cols++;
        rows = (n + cols - 1) / cols;
    } else { cols = n; rows = 1; }         /* 'c' default */
    cw = aw / cols; ch = ah / rows;
    for (i = 0; i < WIN_MAX; i++){
        struct win* w;
        if (!WIN_FOCUSABLE(&g_win[i])) continue;
        w = &g_win[i];
        if (layout == 'm' && n > 1 && c == 0){
            w->x = 6; w->y = 6;
            w->w = (aw * 2) / 3 - 12; w->h = ah - 12;
        } else {
            int idx = (layout == 'm' && n > 1) ? c - 1 : c;
            int stack_n = (layout == 'm' && n > 1) ? n - 1 : n;
            if (layout == 'm' && n > 1){
                x = (aw * 2) / 3; y = idx * (ah / stack_n);
                w->x = x + 6; w->y = y + 6;
                w->w = aw / 3 - 12; w->h = ah / stack_n - 12;
            } else {
                x = (c % cols) * cw; y = (c / cols) * ch;
                w->x = x + 6; w->y = y + 6;
                w->w = cw - 12; w->h = ch - 12;
            }
        }
        if (w->w < WIN_MIN_W) w->w = WIN_MIN_W;
        if (w->h < WIN_MIN_H) w->h = WIN_MIN_H;
        c++;
    }
    g_full_dirty = 1;
}

static void files_snapshot(struct win* w){
    static char buf[768];
    long n = bfs_ls(buf, sizeof(buf) - 1);
    if (n < 0){
        copy_n(w->list,
               "BerryFS is not readable\r\n"
               "(no disk attached - booted from the ISO?)", sizeof(w->list));
        return;
    }
    if (n == 0){ copy_n(w->list, "(the basket is empty)", sizeof(w->list)); return; }
    buf[n] = 0;
    copy_n(w->list, buf, sizeof(w->list));
}

/* File manager: clicking a row in the Basket window opens that file with the
 * shell's `taste` command.  This reuses the .bppg run-script channel (keys
 * injected into the real shell), so the file manager has no private ABI and
 * the file's content lands in the Terminal exactly as if the user typed it.
 * Rows are 22 px tall starting at client (14, 12) -- keep in sync with the
 * AK_FILES painter in draw_window(). */
static void files_open_row(struct win* w, int my){
    int cx, cy, cw, ch, row, p = 0, target;
    char cmd[64], name[32];
    client_of(w, &cx, &cy, &cw, &ch);
    if (my < cy + 12) return;
    row = (my - (cy + 12)) / 22;
    if (row < 0 || row >= ch / 22) return;

    /* Walk to the requested line in the snapshot (lines end in CR or LF). */
    for (; p < (int)sizeof(w->list) && w->list[p] && row > 0; p++){
        if (w->list[p] == '\n' || w->list[p] == '\r'){
            while (p + 1 < (int)sizeof(w->list) &&
                   (w->list[p + 1] == '\n' || w->list[p + 1] == '\r')) p++;
            row--;
        }
    }
    if (row > 0) return;                       /* past the last row */

    /* Copy just the filename (up to the size/space column). */
    target = 0;
    while (p < (int)sizeof(w->list) && w->list[p] &&
           w->list[p] != ' ' && w->list[p] != '\n' && w->list[p] != '\r' &&
           target < (int)sizeof(name) - 1)
        name[target++] = w->list[p++];
    name[target] = 0;
    /* Ignore the two placeholder lines (empty basket / no disk), which are
     * sentences with spaces rather than real one-word filenames. */
    if (!target || name[0] == '(' ||
        ieq(name, "BerryFS") || ieq(name, "(no")) return;

    copy_n(cmd, "taste ", sizeof(cmd));
    {
        int l = slen(cmd), k;
        for (k = 0; k < target && l + k + 2 < (int)sizeof(cmd); k++) cmd[l + k] = name[k];
        cmd[l + target] = 0;
    }
    tcon_puts("+ "); tcon_puts(cmd); tcon_putc('\n');
    keyboard_inject(cmd);
    keyboard_inject("\n");
    dirty_rect(w->x, w->y, w->w + 6, w->h + 6);
}

static void run_program(const char* script){
    /* A program's `run` script is executed by the real shell: the lines are
     * pushed into the keyboard queue, so a .bppg has exactly the vocabulary of
     * someone typing at the prompt.  Echo them first, so the window shows what
     * the program asked for. */
    if (!script || !*script) return;
    tcon_puts("+ ");
    tcon_write(script, (unsigned long)slen(script));
    keyboard_inject(script);
}

static int win_open_app_ex(int appi, int force_new){
    struct app* ap;
    struct win* w;
    int i;

    if (appi < 0 || appi >= g_napp) return -1;
    ap = &g_app[appi];

    /* Already open?  Restore + focus it instead of stacking a second copy.
     * Re-opening a minimized icon must bring the window back, not silently do
     * nothing because the slot is still occupied.  #04: `pane newterm`
     * bypasses this so several Terminals can be grouped on the taskbar. */
    if (!force_new) for (i = 0; i < WIN_MAX; i++){
        if (WIN_VISIBLE(&g_win[i]) && g_win[i].kind == ap->kind &&
            (ap->kind != AK_BPPG || g_win[i].bppgi == ap->bppgi)){
            g_win[i].minimized = 0;
            win_raise(i);
            g_full_dirty = 1;
            return 0;
        }
    }

    i = win_slot();                       /* recycles this workspace's bottom window if full */
    if (i < 0) return -1;

    w = &g_win[i];
    w->used = 1;
    w->ws = g_ws;
    w->minimized = 0;
    w->kind = ap->kind;
    w->title = ap->name;
    w->doc = 0;
    w->bppgi = ap->bppgi;
    w->hot = -1;
    w->alpha = 255;                   /* #11: fully opaque by default */
    w->anim = 100;                    /* #08: set 0 via DESK_CTL_ANIM to replay */
    w->list[0] = 0;

    if (ap->kind == AK_TERM){
        w->x = TERM_X; w->y = TERM_Y; w->w = TERM_W; w->h = TERM_H;
    } else if (ap->kind == AK_SETUP){
        w->x = (scr_w() - SU_W) / 2;
        w->y = (scr_h() - TASKBAR_H - SU_H) / 2;
        if (w->x < 0) w->x = 0;
        if (w->y < 0) w->y = 0;
        w->w = SU_W; w->h = SU_H;
    } else if (ap->kind == AK_FILES){
        /* Geometry comes from desk.bde's file-manager record. */
        if (g_bde_ok && g_bde.fm_w > 0 && g_bde.fm_h > 0){
            w->x = g_bde.fm_x; w->y = g_bde.fm_y;
            w->w = g_bde.fm_w; w->h = g_bde.fm_h;
        } else {
            w->x = 300; w->y = 170; w->w = 640; w->h = 480;
        }
        files_snapshot(w);
    } else if (ap->kind == AK_ABOUT){
        w->doc = &g_about;
        w->x = g_about.win_x; w->y = g_about.win_y;
        w->w = g_about.win_w; w->h = g_about.win_h;
    } else if (ap->kind == AK_CANVAS){
        w->x = 240; w->y = 140;
        w->w = CANVAS_WIN_W; w->h = CANVAS_WIN_H;
    } else if (ap->kind == AK_BUI){
        w->doc = &g_demo;
        w->x = g_demo.win_x; w->y = g_demo.win_y;
        w->w = g_demo.win_w; w->h = g_demo.win_h;
    } else {                             /* AK_BPPG */
        struct bppg* p = &g_bppg[ap->bppgi];
        if (p->has_ui && p->ui.has_window){
            w->doc = &p->ui;
            w->x = p->ui.win_x; w->y = p->ui.win_y;
            w->w = p->ui.win_w; w->h = p->ui.win_h;
        } else {
            w->x = 260; w->y = 160; w->w = 620; w->h = 420;
        }
    }

    /* A window declared in Bui names itself: the `window "..."` line is the
     * caption, not whatever the launcher happened to call the application.
     * The buffer lives in the doc, which outlives the window. */
    if (w->doc && w->doc->title[0]) w->title = w->doc->title;

    /* Cascade a window that would land exactly on another one. */
    {
        int clash = 1, guard = 0;
        while (clash && guard++ < 8){
            int j;
            clash = 0;
            for (j = 0; j < WIN_MAX; j++){
                if (j == i || !WIN_VISIBLE(&g_win[j])) continue;
                if (g_win[j].x == w->x && g_win[j].y == w->y){ clash = 1; break; }
            }
            if (clash){ w->x += 28; w->y += 26; }
        }
    }

    /* Keep it on screen and clear of the taskbar. */
    if (w->w > scr_w()) w->w = scr_w();
    if (w->h > scr_h() - TASKBAR_H) w->h = scr_h() - TASKBAR_H;
    if (w->x + w->w > scr_w()) w->x = scr_w() - w->w;
    if (w->y + w->h > scr_h() - TASKBAR_H) w->y = scr_h() - TASKBAR_H - w->h;
    if (w->x < 0) w->x = 0;
    if (w->y < 0) w->y = 0;

    win_raise(i);
    g_full_dirty = 1;

    if (ap->kind == AK_BPPG) run_program(g_bppg[ap->bppgi].run);
    return 0;
}

static int win_open_app(int appi){ return win_open_app_ex(appi, 0); }

static int win_open_name(const char* name){
    int i;
    for (i = 0; i < g_napp; i++)
        if (ieq(g_app[i].name, name)) return win_open_app(i);
    return -1;
}

/* ---- the terminal surface painter -------------------------------- */
/* #35: terminal background opacity (255=solid, lower=see the wallpaper). */
static int g_term_alpha = 255;

static void paint_term(int x, int y, int w, int h){
    int cell = bui_cell_w(CELL_SCALE);
    int cols, rows, r, c, maxr, crow, ccol;

    if (!bui_hit(x, y, w, h)) return;
    /* The window body already painted g_desk.th.panel here; blending the
     * terminal tint over it lets the wallpaper show through when lowered. */
    if (g_term_alpha >= 255) bui_fill(x, y, w, h, g_desk.th.term_bg);
    else {
        bui_fill_alpha(x, y, w, h, g_desk.th.panel, g_term_alpha);
        bui_fill_alpha(x, y, w, h, g_desk.th.term_bg, (g_term_alpha * 3) / 4);
    }
    cols = w / cell;
    rows = h / cell;
    maxr = tcon_rows();
    if (rows > maxr) rows = maxr;

    for (r = 0; r < rows; r++){
        const char* s = tcon_row(r);
        int len = tcon_row_len(r);
        int yy = y + r * cell;
        int over = (len > cols);
        if (over) len = cols;
        /* Blank cells need no work at all: the client was just filled with
         * the background, and most rows of a shell session are empty.  This
         * turns the common case from ~2200 cell fills into a few hundred. */
        for (c = 0; c < len; c++){
            char ch = s[c];
            if (ch <= ' ') continue;
            bui_cell(x + c * cell, yy, ch, g_desk.th.term_fg, g_desk.th.term_bg, CELL_SCALE);
        }
        /* A line the window is too narrow for is truncated, not wrapped -- so
         * mark it, instead of silently losing half a command's output. */
        if (over && cols > 0)
            bui_cell(x + (cols - 1) * cell, yy, '>', 0xE0C068, g_desk.th.term_bg, CELL_SCALE);
    }
    tcon_cursor(&crow, &ccol);
    if (crow < rows && ccol < cols)
        bui_fill(x + ccol * cell, y + crow * cell + cell - 3, cell - 1, 3,
                 g_desk.th.term_fg);
}

/* ---- desktop chrome ---------------------------------------------- */
/* Bilinear prescale the decoded PNG to the exact framebuffer size.  Uses 16.16
 * fixed point, integer only (kernel is -mno-sse).  Done ONCE at startup into
 * g_wall_scaled, so draw_wall() is a pure blit -- high quality at zero per-
 * frame cost. */
static void wallpaper_prescale(void){
    int w = scr_w(), h = scr_h();
    int sw = g_wall.w, sh = g_wall.h;
    int x, y;
    if (!g_wall.pixels || sw <= 0 || sh <= 0 || w <= 0 || h <= 0) return;

    g_wall_scaled = (uint32_t*)kmalloc((unsigned long)w * (unsigned long)h * 4u);
    if (!g_wall_scaled){ serial_puts("[M5] wallpaper prescale: out of memory\r\n"); return; }
    g_wall_sw = w; g_wall_sh = h;

    for (y = 0; y < h; y++){
        uint32_t fy = (uint32_t)(((uint64_t)y * (uint64_t)sh * 65536u) / (uint64_t)h);
        int y0 = (int)(fy >> 16), y1 = y0 + 1;
        int wy = (int)((fy >> 8) & 0xFF);
        const uint32_t* r0; const uint32_t* r1;
        if (y0 >= sh) y0 = sh - 1;
        if (y1 >= sh) y1 = sh - 1;
        r0 = g_wall.pixels + (unsigned long)y0 * (unsigned long)sw;
        r1 = g_wall.pixels + (unsigned long)y1 * (unsigned long)sw;
        for (x = 0; x < w; x++){
            uint32_t fx = (uint32_t)(((uint64_t)x * (uint64_t)sw * 65536u) / (uint64_t)w);
            int x0 = (int)(fx >> 16), x1 = x0 + 1;
            int wx = (int)((fx >> 8) & 0xFF);
            uint32_t c00, c10, c01, c11;
            uint32_t out = 0;
            int ch;
            if (x0 >= sw) x0 = sw - 1;
            if (x1 >= sw) x1 = sw - 1;
            c00 = r0[x0]; c10 = r0[x1]; c01 = r1[x0]; c11 = r1[x1];
            for (ch = 0; ch < 3; ch++){
                int shift = (ch == 0) ? 16 : (ch == 1 ? 8 : 0);
                int a = (int)((c00 >> shift) & 0xFF), b = (int)((c10 >> shift) & 0xFF);
                int c = (int)((c01 >> shift) & 0xFF), d = (int)((c11 >> shift) & 0xFF);
                int t0 = a + (((b - a) * wx) >> 8);
                int t1 = c + (((d - c) * wx) >> 8);
                int v  = t0 + (((t1 - t0) * wy) >> 8);
                out |= (uint32_t)(v & 0xFF) << shift;
            }
            g_wall_scaled[(unsigned long)y * (unsigned long)w + (unsigned long)x] = out;
        }
    }
    kfree(g_wall.pixels);
    g_wall.pixels = 0;                       /* source no longer needed */

    /* Round up: g_wall.pixels held sw*sh*4 but the kmalloc slab may be larger;
     * kfree handles that, so nothing leaks. */
    serial_puts("[M5] wallpaper prescaled to ");
    serial_hex((uint64_t)w); serial_puts("x"); serial_hex((uint64_t)h); serial_puts("\r\n");
}

/* Blit the pre-scaled wallpaper straight to the framebuffer, bypassing Bui.
 * Only the current clip rectangle is touched, so cursor moves and window
 * drags cost only the visible pixels. */
static void draw_wall(void){
    int w = scr_w(), h = scr_h();
    int st[4], vx0, vy0, vx1, vy1, x, y;

    if (g_wall_scaled && g_wall_sw == w && g_wall_sh == h){
        bui_clip_save(st);
        vx0 = st[0]; vy0 = st[1];
        vx1 = st[0] + st[2]; vy1 = st[1] + st[3];
        if (vx0 < 0) vx0 = 0;
        if (vy0 < 0) vy0 = 0;
        if (vx1 > w)  vx1 = w;
        if (vy1 > h)  vy1 = h;
        for (y = vy0; y < vy1; y++){
            const uint32_t* row = g_wall_scaled + (unsigned long)y * (unsigned long)w;
            for (x = vx0; x < vx1; x++) fb_put_pixel(x, y, row[x]);
        }
    } else {
        bui_fill(0, 0, w, h, g_desk.th.wall);       /* flat-colour fallback */
    }
    bui_fill(0, 0, w, 2, 0x1A2A3A);
    bui_text(w - bui_text_w("BerryOS", 4) - 44, h - TASKBAR_H - 110, 0x1C2636, "BerryOS", 4);
    bui_text(w - bui_text_w("Bui desktop", 1) - 46, h - TASKBAR_H - 66, 0x27313F, "Bui desktop", 1);
}

/* Load the high-resolution wallpaper from the disk.  No BerryFS fallback:
 * the wallpaper is a disk asset written by mkimage.py, and the disk is what
 * the desktop needs anyway.  A fresh image without the region falls back to
 * the flat theme colour (logged). */
static void wallpaper_load_slot(int slot){
    if (png_load_disk_slot(&g_wall, slot) == 0 && g_wall.pixels){
        wallpaper_prescale();
    } else {
        serial_puts("[M5] wallpaper slot not found on disk, using flat colour\r\n");
    }
}
static void wallpaper_load(void){ wallpaper_load_slot(0); }

/* Icons fill a column first, then move right -- the familiar desktop
 * "auto arrange": a column of icons hugs the left edge instead of a single
 * row along the top, which also keeps them clear of the default window. */
static void icon_box(int i, int* ix, int* iy){
    int gx = g_desk.grid_x, gy = g_desk.grid_y;
    int dx = g_desk.grid_dx, dy = g_desk.grid_dy;
    int percol;
    if (dx < ICON_BOX + 8)  dx = ICON_BOX + 8;
    if (dy < ICON_BOX + 34) dy = ICON_BOX + 34;
    /* #05: a dragged icon keeps its chosen cell. */
    if (g_app[i].gx >= 0 && g_app[i].gy >= 0){
        *ix = g_desk.grid_x + g_app[i].gx * dx;
        *iy = g_desk.grid_y + g_app[i].gy * dy;
        return;
    }
    percol = (scr_h() - TASKBAR_H - gy) / dy;
    if (percol < 1) percol = 1;
    *ix = gx + (i / percol) * dx;
    *iy = gy + (i % percol) * dy;
}

static void draw_icons(void){
    int i;
    for (i = 0; i < g_napp; i++){
        int ix, iy, tx, ty;
        char cap[32];

        icon_box(i, &ix, &iy);
        if (iy + ICON_BOX + 24 > scr_h() - TASKBAR_H) break;   /* ran off the desk */
        if (!bui_hit(ix - 6, iy - 6, ICON_BOX + 12, ICON_BOX + 34)) continue;

        if (i == g_sel_icon){
            bui_fill(ix - 6, iy - 6, ICON_BOX + 12, ICON_BOX + 30, 0x1B2C44);
            bui_frame(ix - 6, iy - 6, ICON_BOX + 12, ICON_BOX + 30, g_desk.th.accent);
        }
        bui_fill(ix, iy, ICON_BOX, ICON_BOX, g_app[i].tint);
        bui_frame(ix, iy, ICON_BOX, ICON_BOX, 0x0A0F16);
        {
            char g[2];
            g[0] = g_app[i].glyph;
            g[1] = 0;
            bui_text_c(ix + ICON_BOX / 2, iy + (ICON_BOX - 24) / 2, 0x0A0F16, g, 3);
        }
        { const char* tr = bzt_tr(g_app[i].name);
          copy_n(cap, tr, (int)sizeof(cap)); }
        tx = ix + ICON_BOX / 2 - bui_text_w(cap, 1) / 2;
        ty = iy + ICON_BOX + 8;
        bui_text(tx - 1, ty - 1, 0x080C12, cap, 1);          /* cheap shadow */
        bui_text(tx, ty, g_desk.th.ink, cap, 1);
    }
}

static void draw_taskbar(void){
    int w = scr_w(), h = scr_h();
    int y = h - TASKBAR_H;
    int bx, i;
    char up[32];

    bui_fill(0, y, w, TASKBAR_H, g_desk.th.panel);
    bui_fill(0, y, w, 1, 0x2C3A4E);
    bui_text(14, y + 9, g_desk.th.accent, bzt_tr("berry"), TEXT_SCALE);

    /* Workspace indicator: "1 2 3" with the current one highlighted. */
    for (i = 0; i < WS_MAX; i++){
        char d[2] = {(char)('1' + i), 0};
        bui_text(96 + i * 18, y + 9,
                 i == g_ws ? g_desk.th.accent : 0x4A5668, d, 1);
    }
    bx = 152;
    {
        int seen[WIN_MAX];
        int nseen = 0, g;
        for (i = 0; i < WIN_MAX; i++){
            int key = taskbar_key(&g_win[i]);
            int k, dup = 0;
            struct win* win;
            char cap[17];
            int count, any_focus, all_mini;
            if (key < 0) continue;
            for (k = 0; k < nseen; k++) if (seen[k] == key){ dup = 1; break; }
            if (dup) continue;
            seen[nseen++] = key;
            win = &g_win[i];
            count = group_count(key);
            /* A group is focused when any member is, minimized only when
             * every member is. */
            any_focus = 0; all_mini = 1;
            for (g = 0; g < count; g++){
                int m = group_member(key, g);
                if (m < 0) continue;
                if (m == win_focused()) any_focus = 1;
                if (!g_win[m].minimized) all_mini = 0;
            }
            if (bui_hit(bx, y + 5, 156, TASKBAR_H - 10)){
                bui_fill(bx, y + 5, 156, TASKBAR_H - 10,
                         any_focus ? 0x33456B : (all_mini ? 0x161E2A : 0x222C3C));
                bui_frame(bx, y + 5, 156, TASKBAR_H - 10,
                          any_focus ? g_desk.th.accent : 0x2C3A4E);
                copy_n(cap, win->title ? win->title : "window", 12);
                { int l = slen(cap);
                  if (count > 1){ cap[l++] = ' '; cap[l++] = '(';
                                  cap[l++] = (char)('0' + (count > 9 ? 9 : count));
                                  cap[l++] = ')'; }
                  if (all_mini){ cap[l++] = ' '; cap[l++] = '_'; }
                  cap[l] = 0; }
                bui_text(bx + 8, y + 10,
                         any_focus ? g_desk.th.ink : (all_mini ? 0x6E7A8C : 0xA8B2C0),
                         cap, 1);
            }
            bx += 166;
        }
    }

    /* uptime, right aligned */
    {
        char num[24];
        uint64_t t = timer_ticks();
        int l = 0;
        up[0] = 'u'; up[1] = 'p'; up[2] = ' ';
        u64_str(num, sizeof(num), t / 100);
        copy_n(up + 3, num, 16);
        l = slen(up);
        up[l++] = '.'; up[l++] = (char)('0' + (int)((t % 100) / 10));
        up[l++] = (char)('0' + (int)(t % 10)); up[l] = 0;
    }
    bui_text(w - bui_text_w(up, TEXT_SCALE) - 16, y + 9, g_desk.th.ink, up, TEXT_SCALE);
}

/* #06: context menu.  Three entries: Open (focus/restore a window), Close
 * (topmost), and Properties (serial log).  Drawn last so it sits on top. */
#define CM_W 168
#define CM_H 90
static void ctx_menu_draw(void){
    static const char* items[3] = {"Open", "Close", "Properties"};
    int i, x = g_menu_x, y = g_menu_y;
    /* BZT: translate on every draw so a language pack swap is instant. */
    const char* t0 = bzt_tr(items[0]);
    const char* t1 = bzt_tr(items[1]);
    const char* t2 = bzt_tr(items[2]);
    items[0] = t0; items[1] = t1; items[2] = t2;
    if (x + CM_W > scr_w()) x = scr_w() - CM_W;
    if (y + CM_H > scr_h() - TASKBAR_H) y = scr_h() - TASKBAR_H - CM_H;
    g_menu_x = x; g_menu_y = y;
    bui_fill(x + 3, y + 3, CM_W, CM_H, 0x000000);
    bui_fill(x, y, CM_W, CM_H, g_desk.th.panel);
    bui_frame(x, y, CM_W, CM_H, g_desk.th.accent);
    for (i = 0; i < 3; i++)
        bui_text(x + 12, y + 9 + i * 27, g_desk.th.ink, items[i], 2);
}

/* Return the clicked item index (0..2) or -1. */
static int ctx_menu_hit(int mx, int my){
    if (!g_menu_on) return -1;
    if (mx < g_menu_x || mx >= g_menu_x + CM_W) return -1;
    if (my < g_menu_y || my >= g_menu_y + CM_H) return -1;
    return (my - g_menu_y) / 27;
}

/* ---------- #1.0 BUPZ update-complete 2.5D overlay ------------------ */
/* Called each frame: notice reboot.pending, load its notes, run countdown. */
static void update_overlay_poll(void){
    uint64_t now = timer_ticks();
    if (!g_upd_active){
        if (now - g_upd_check_tick < 10) return;       /* throttle ~10 Hz */
        g_upd_check_tick = now;
        {
            long fd = bfs_open("reboot.pending", BFS_O_RD);
            if (fd >= 0){
                char raw[400];
                long n = bfs_read(fd, raw, sizeof(raw) - 1);
                bfs_close(fd);
                if (n > 0){
                    char* p = raw;
                    int k = 0;
                    raw[n] = 0;
                    if (n >= 9 && raw[0]=='P' && raw[1]=='E' && raw[2]=='N') p = raw + 9;
                    while (*p && k < (int)sizeof(g_upd_text)-1){
                        if (*p=='\r' || *p=='\n'){ p++; continue; }
                        g_upd_text[k++] = *p++;
                    }
                    g_upd_text[k] = 0;
                    if (!g_upd_text[0]) copy_n(g_upd_text, "系统更新已完成", sizeof(g_upd_text));
                }
                g_upd_active = 1;
                g_ss_on = 0;                       /* wake saver for the dialog */
                g_upd_deadline = now + UPD_COUNTDOWN;
                serial_puts("[UPDATE] pending detected, countdown ");
                serial_hex((uint64_t)(UPD_COUNTDOWN/100)); serial_puts("s\r\n");
                g_full_dirty = 1;
            }
        }
        return;
    }
    /* Active: countdown expiry triggers the same KBC reset as the installer. */
    if (now >= g_upd_deadline){
        serial_puts("[UPDATE] countdown expired, rebooting\r\n");
        bfs_unlink("reboot.pending");
        setup_reboot_now();                            /* never returns */
    }
    { int s = (int)((g_upd_deadline - now) / 100);
      if (s != g_upd_last_secs){ g_upd_last_secs = s; g_full_dirty = 1; } }
}

/* Button rectangles inside the centred card, in screen coordinates. */
static void upd_card_rect(int* x, int* y){
    *x = (scr_w() - UPD_W) / 2;
    *y = (scr_h() - TASKBAR_H - UPD_H) / 2;
    if (*x < 0) *x = 0;
    if (*y < 0) *y = 0;
}
static int upd_hit(int mx, int my){
    int x, y;
    upd_card_rect(&x, &y);
    if (mx < x || mx > x + UPD_W || my < y || my > y + UPD_H) return 0;
    /* two buttons along the bottom */
    if (my >= y + 340 && my < y + 384){
        if (mx >= x + 380 && mx < x + 560) return 1;   /* reboot now */
        if (mx >= x + 570 && mx < x + 700) return 2;   /* later */
    }
    return 0;
}
/* Called on left-button DOWN; returns 1 if it consumed the click. */
static int update_overlay_click(int mx, int my){
    if (!g_upd_active) return 0;
    {
        int b = upd_hit(mx, my);
        if (b == 1){
            serial_puts("[UPDATE] reboot now\r\n");
            bfs_unlink("reboot.pending");
            setup_reboot_now();
        } else if (b == 2){
            serial_puts("[UPDATE] later\r\n");
            bfs_unlink("reboot.pending");
            g_upd_active = 0;
            g_full_dirty = 1;
        }
    }
    return 1;   /* modal: swallow every click while visible */
}

/* Draw the modal 2.5D dialog on top of everything (like ctx_menu_draw). */
static void update_overlay_draw(void){
    int x, y, secs;
    uint64_t now = timer_ticks();
    upd_card_rect(&x, &y);
    /* dim the rest of the screen: opaque vertical gradient by scanline (fast,
     * pure CPU) instead of a per-pixel alpha blend over the whole framebuffer */
    bui_gradient_v(0, 0, scr_w(), scr_h(), 0x08111E, 0x0A1526);
    /* 2.5D card: shadow + gradient body + top highlight + inner edges */
    bui_card(x, y, UPD_W, UPD_H, 12, 0x1E324F, 0x101A2A);
    /* heading */
    bui_text(x + 28, y + 24, 0xFFFFFF, "系统更新完成", 2);
    bui_fill(x + 28, y + 58, UPD_W - 56, 1, 0x2F6E5A);
    /* update notes (word-wrapped by the text helper's own width) */
    bui_text(x + 28, y + 76, 0xC8D6E8, "本次更新内容", 1);
    bui_text(x + 28, y + 98, 0x9FB0C4, g_upd_text, 1);
    /* countdown */
    secs = (int)((g_upd_deadline > now) ? (g_upd_deadline - now) / 100 : 0);
    { char b[48]; int k = 0; const char* s = "系统将自动重启: ";
      char num[12]; int nn = 0;
      while (*s) b[k++]=*s++;
      if (secs == 0) num[nn++]='0';
      while (secs > 0){ num[nn++] = (char)('0' + secs % 10); secs /= 10; }
      while (nn > 0) b[k++] = num[--nn];
      b[k++]='s'; b[k]=0;
      bui_text(x + 28, y + 200, 0x9BD770, b, 1);
      /* countdown progress bar */
      bui_fill(x + 28, y + 224, UPD_W - 56, 8, 0x24303F);
      bui_fill(x + 28, y + 224,
               (int)(((UPD_W - 56) * (UPD_COUNTDOWN - (uint64_t)secs*100)) / UPD_COUNTDOWN),
               8, 0x2F9E6A);
    }
    /* buttons: 2.5D rounded, top highlight from bui_card-like layering */
    bui_card(x + 380, y + 340, 180, 44, 8, 0x2F8E6A, 0x226B50);
    bui_text_c(x + 470, y + 352, 0xFFFFFF, "立即重启", 2);
    bui_card(x + 570, y + 340, 130, 44, 8, 0x3A4A62, 0x28364A);
    bui_text_c(x + 635, y + 352, 0xD0DAE8, "稍后重启", 2);
}

/* #32: pinyin candidate strip at the bottom of the screen (above the taskbar).
 * Drawn from the desktop main loop, never from the keyboard ISR.  The strip is
 * fully repainted each frame while the IME has a partial pinyin, so no stale
 * glyphs accumulate.  Digits 1..9 select, Space commits, Esc cancels. */
static void ime_overlay_draw(void){
    int w = scr_w(), bar_y = scr_h() - TASKBAR_H;
    int n, i, sel, x, cw;
    const char* py;
    char label[8];
    if (!ime_active() || ime_len() <= 0) return;
    n = ime_cand_count();
    sel = ime_selected();
    py = ime_pinyin();
    if (n <= 0) n = 1;
    if (sel >= n) sel = n - 1;
    if (n > 9) n = 9;
    /* card width scales with candidate count, capped to the screen */
    cw = 40 + n * 36;
    if (cw > w - 40) cw = w - 40;
    if (cw < 240) cw = 240;
    x = (w - cw) / 2;
    bui_card(x, bar_y - 66, cw, 58, 8, 0x1C2C44, 0x0E1726);
    bui_fill(x + 8, bar_y - 12, cw - 16, 2, 0x2F6E5A);
    /* line 1: the pinyin being typed */
    bui_text(x + 14, bar_y - 60, 0x9BD770, py, 1);
    /* line 2: number + glyph, selected highlighted */
    {
        int cx = x + 14;
        for (i = 0; i < n; i++){
            char g[4];
            uint32_t col = (i == sel) ? 0xFFE08A : 0xC8D6E8;
            if (i == sel) bui_fill(cx - 2, bar_y - 38, 32, 18, 0x2F4A6E);
            label[0] = (char)('1' + i); label[1] = 0;
            bui_text(cx, bar_y - 36, 0x7FA8D8, label, 1);
            if (ime_cand_glyph(py, i, g)) bui_text(cx + 11, bar_y - 36, col, g, 1);
            cx += 36;
        }
    }
}

/* #1.0: vertical gradient background for the pure installer screen. */
static void draw_installer_bg(int x, int y, int w, int h){
    int row;
    for (row = 0; row < h; row++){
        int t = (row * 100) / (h ? h : 1);              /* 0..100 */
        uint32_t top = 0x0B1220, bot = 0x1A2C4A;
        int r = (int)((top >> 16 & 0xFF) + (((bot >> 16 & 0xFF) - (top >> 16 & 0xFF)) * t) / 100);
        int g = (int)((top >> 8 & 0xFF) + (((bot >> 8 & 0xFF) - (top >> 8 & 0xFF)) * t) / 100);
        int b = (int)((top & 0xFF) + (((bot & 0xFF) - (top & 0xFF)) * t) / 100);
        bui_fill(x, y + row, w, 1, (uint32_t)((r << 16) | (g << 8) | b));
    }
    /* subtle accent rule near the top */
    bui_fill(x, y + h / 5, w, 2, 0x2F6E5A);
}

/* #1.0 complete: graphical installation wizard ------------------------ */
/* Client-area layout (relative to cx,cy) for a 760x560 setup window:
 *   title, language row, three edition cards, EULA checkbox, Install button.
 * All coordinates are defined once here and reused by the hit-test so the
 * painted boxes and the clickable boxes can never drift apart. */

static void su_card_rect(int i, int* x, int* y, int* w, int* h){
    *x = SU_CARD_X; *y = SU_CARD_Y + i * (SU_CARD_H + SU_CARD_GAP);
    *w = SU_CARD_W; *h = SU_CARD_H;
}
static void draw_setup_install(int cx, int cy);   /* phase 2 */

static void draw_setup(int cx, int cy){
    static int logged = 0;
    int i, x, y, w, h;
    if (!logged){
        logged = 1;
        serial_puts("[SETUP] client at ");
        serial_hex((uint64_t)cx); serial_puts(",");
        serial_hex((uint64_t)cy); serial_puts("\r\n");
    }
    const char* names[3] = {"S 轻量版", "正常版", "专业版"};
    const char* desc[3]  = {
        "纯英文 | 仅任务管理器 | 无更新/软件安装",
        "日常功能 | 无更新/软件安装/办公套件",
        "全部功能 | 办公/软件/更新/系统文件编辑"
    };
    bui_fill(cx, cy, SU_W, SU_H, 0x111A26);

    if (g_su_phase == 1){ draw_setup_install(cx, cy); return; }

    bui_text(cx + 24, cy + 18, g_desk.th.accent, "BerryOS 1.0 安装向导", 2);
    bui_text(cx + 24, cy + 56, g_desk.th.ink, "选择语言与版本，然后开始安装。", 1);
    bui_fill(cx + 24, cy + 88, SU_CARD_W, 2, 0x33425A);

    /* language row */
    bui_text(cx + 24, cy + SU_LANG_Y, g_desk.th.ink, "语言", 1);
    { int lx = 84, yy = SU_LANG_Y - 3;
      bui_fill(cx + lx, cy + yy, 72, 24, g_su_lang ? 0x2F6E5A : 0x24303F);
      bui_text_c(cx + lx + 36, cy + yy + 5, 0xFFFFFF, "中文", 1);
      bui_fill(cx + lx + 80, cy + yy, 92, 24, !g_su_lang ? 0x2F6E5A : 0x24303F);
      bui_text_c(cx + lx + 126, cy + yy + 5, 0xFFFFFF, "English", 1); }

    /* edition cards */
    for (i = 0; i < 3; i++){
        su_card_rect(i, &x, &y, &w, &h);
        bui_fill(cx + x, cy + y, w, h, (g_su_edition == i + 1) ? 0x1E3A4E : 0x161E2A);
        bui_frame(cx + x, cy + y, w, h,
                  (g_su_edition == i + 1) ? g_desk.th.accent : 0x33425A);
        if (g_su_edition == i + 1)
            bui_fill(cx + x, cy + y, 5, h, g_desk.th.accent);
        bui_text(cx + x + 16, cy + y + 12,
                 (g_su_edition == i + 1) ? 0x9BD770 : g_desk.th.ink, names[i], 2);
        bui_text(cx + x + 16, cy + y + 52, 0x9FB0C4, desc[i], 1);
    }

    /* EULA checkbox */
    {
        int yy = SU_AGREE_Y;
        bui_fill(cx + 24, cy + yy, 22, 22, g_su_agree ? 0x2F6E5A : 0x24303F);
        bui_frame(cx + 24, cy + yy, 22, 22, g_desk.th.accent);
        if (g_su_agree) bui_text_c(cx + 35, cy + yy + 3, 0xFFFFFF, "x", 2);
        bui_text(cx + 56, cy + yy + 3, g_desk.th.ink,
                 "我已阅读并同意许可协议(专业版必须)", 1);
    }

    /* Install button */
    {
        bui_fill(cx + 24, cy + SU_BTN_Y, 180, 44, 0x2F6E5A);
        bui_frame(cx + 24, cy + SU_BTN_Y, 180, 44, 0x9BD770);
        bui_text_c(cx + 114, cy + SU_BTN_Y + 12, 0xFFFFFF, "开始安装", 2);
        bui_text(cx + 224, cy + SU_BTN_Y + 12, g_desk.th.ink, g_su_status, 1);
    }
}

/* Installation page: real on-disk layout + five visible progress steps. */
static void draw_setup_install(int cx, int cy){
    int i;
    const char* parts[6] = {
        "LBA 0        MBR 引导记录",
        "LBA 1-2      stage2 引导器",
        "LBA 3-4095   kernel 内核映像",
        "LBA 4096     BerryFS 文件系统",
        "LBA 16384    壁纸 PNGX",
        "LBA 16640    桌面定义 BDE"
    };
    const char* steps[5] = {
        "检测目标磁盘", "读取分区表", "写入系统映像", "配置版本与语言", "安装完成"
    };
    bui_text(cx + 24, cy + 18, g_desk.th.accent, "正在安装 BerryOS 1.0", 2);
    bui_fill(cx + 24, cy + 54, SU_CARD_W, 2, 0x33425A);

    /* disk / partition view */
    bui_text(cx + 24, cy + 66, g_desk.th.ink, "磁盘分区表 (IDE 主盘 / 16 MiB)", 1);
    for (i = 0; i < 6; i++){
        int yy = cy + 92 + i * 24;
        uint32_t col = (i == 3) ? 0x9BD770 : 0x9FB0C4;
        if (i == 3 && g_su_progress >= 3) col = 0x2F9E6A;
        bui_fill(cx + 24, yy, SU_CARD_W, 21, (i % 2) ? 0x161E2A : 0x1A2432);
        bui_fill(cx + 24, yy, 4, 21, col);
        bui_text(cx + 36, yy + 3, col, parts[i], 1);
    }

    /* progress steps */
    bui_text(cx + 24, cy + 252, g_desk.th.ink, "安装进度", 1);
    for (i = 0; i < 5; i++){
        int yy = cy + 278 + i * 30;
        int done = (i < g_su_progress);
        bui_fill(cx + 24, yy, 20, 20, done ? 0x2F6E5A : 0x24303F);
        bui_frame(cx + 24, yy, 20, 20, done ? 0x9BD770 : 0x33425A);
        if (done) bui_text_c(cx + 34, yy + 2, 0xFFFFFF, "x", 2);
        else if (i == g_su_progress) bui_text_c(cx + 34, yy + 2, 0xFFFFFF, ">", 2);
        bui_text(cx + 54, yy + 2, done ? 0x9BD770 : g_desk.th.ink, steps[i], 1);
    }

    /* overall bar */
    {
        int filled = (g_su_progress * SU_CARD_W) / 5;
        bui_fill(cx + 24, cy + 438, SU_CARD_W, 14, 0x24303F);
        bui_fill(cx + 24, cy + 438, filled, 14, 0x2F6E5A);
        bui_text(cx + 24, cy + 458, g_desk.th.ink, g_su_status, 1);
    }

    /* Completion exit: a real clickable reboot button.  Inactive until all
     * five steps are done AND syscfg_install() reported success. */
    {
        int active = (g_su_progress >= 5 && g_su_ok);
        bui_fill(cx + 24, cy + 492, 180, 44, active ? 0x2F6E5A : 0x24303F);
        bui_frame(cx + 24, cy + 492, 180, 44, active ? 0x9BD770 : 0x33425A);
        bui_text_c(cx + 114, cy + 504, active ? 0xFFFFFF : 0x7C8A9C, "重启系统", 2);
        if (active)
            bui_text(cx + 224, cy + 504, g_desk.th.accent,
                     "安装完成，点击重启进入 BerryOS", 1);
    }
}

static int setup_click(struct win* w, int mx, int my){
    int cx, cy, cw, ch, i, x, y, ww, hh;
    (void)ch;
    client_of(w, &cx, &cy, &cw, &ch);
    mx -= cx; my -= cy;
    if (mx < 0 || my < 0 || mx > SU_W || my > SU_H) return 0;

    /* Installation/progress page: the only live control is the reboot button
     * once installation has completed.  Swallow every other click so the
     * selection-page controls underneath cannot re-trigger the install. */
    if (g_su_phase == 1){
        if (g_su_progress >= 5 && g_su_ok &&
            my >= 492 && my < 536 && mx >= 24 && mx < 204)
            setup_reboot_now();       /* never returns */
        return 0;
    }

    /* language */
    if (my >= SU_LANG_Y - 3 && my < SU_LANG_Y + 21){
        if (mx >= 84 && mx < 156){ g_su_lang = 1; g_full_dirty = 1; return 1; }
        if (mx >= 164 && mx < 256){ g_su_lang = 0; g_full_dirty = 1; return 1; }
    }
    /* edition cards */
    for (i = 0; i < 3; i++){
        su_card_rect(i, &x, &y, &ww, &hh);
        if (mx >= x && mx < x + ww && my >= y && my < y + hh){
            g_su_edition = i + 1; g_full_dirty = 1; return 1;
        }
    }
    /* EULA checkbox */
    if (my >= SU_AGREE_Y && my < SU_AGREE_Y + 22 && mx >= 24 && mx < 400){
        g_su_agree = !g_su_agree; g_full_dirty = 1; return 1;
    }
    /* Install */
    if (my >= SU_BTN_Y && my < SU_BTN_Y + 44 && mx >= 24 && mx < 204){
        serial_puts("[SETUP] Install clicked: edition ");
        serial_hex((uint64_t)g_su_edition);
        serial_puts(" lang "); serial_hex((uint64_t)g_su_lang);
        serial_puts(" agree "); serial_hex((uint64_t)g_su_agree);
        serial_puts("\r\n");
        if (g_su_edition == 3 && !g_su_agree){
            copy_n(g_su_status, "请先勾选同意许可协议", sizeof(g_su_status));
        } else {
            int l = g_su_edition == 1 ? 0 : g_su_lang;
            int rc;
            if (g_su_agree) syscfg_agree();
            rc = syscfg_install(g_su_edition, l);
            serial_puts("[SETUP] syscfg_install rc=");
            serial_hex((uint64_t)(long)rc); serial_puts("\r\n");
            g_su_phase = 1;              /* switch to the progress page */
            g_su_progress = 0;
            g_su_ok = (rc == 0);
            g_su_start_tick = timer_ticks();
            if (rc == 0)
                copy_n(g_su_status, "正在写入目标磁盘...", sizeof(g_su_status));
            else
                copy_n(g_su_status, "安装失败，请检查磁盘", sizeof(g_su_status));
        }
        g_full_dirty = 1; return 1;
    }
    return 0;
}

/* #12: draw the idle screen: black field with a centred BerryOS wordmark. */
static void screen_saver_draw(void){
    static const char mark[] = "BerryOS";
    int w = bui_text_w(mark, 4);
    bui_fill(0, 0, scr_w(), scr_h(), 0x000000);
    bui_text((scr_w() - w) / 2, scr_h() / 2 - 8, 0x3A6A9E, mark, 4);
}

static void draw_window(int i){
    struct win* w = &g_win[i];
    int focus = (i == win_focused());
    int cx, cy, cw, ch;
    int alpha;                          /* #08 fade-in x #11 opacity */

    if (!WIN_FOCUSABLE(w)) return;
    if (!bui_hit(w->x, w->y, w->w + 6, w->h + 6)) return;

    /* #08: fade in over ~200 ms.  #11 multiplies the user opacity. */
    alpha = (w->alpha * (20 + w->anim)) / 120;
    if (w->kind == AK_TERM && g_term_alpha < alpha) alpha = g_term_alpha;
    if (alpha > 255) alpha = 255;

    /* #07: shadow + title bar.  When fully opaque these use the original
     * solid primitives, so the default look is unchanged; alpha blending is
     * only paid for when a window is actually made translucent. */
    if (alpha >= 255){
        bui_fill(w->x + 5, w->y + 5, w->w, w->h, 0x0A0E14);
        bui_fill(w->x, w->y, w->w, w->h, g_desk.th.panel);
    } else {
        bui_fill_alpha(w->x + 4, w->y + 5, w->w, w->h, 0x05080C, 110);
        bui_fill_alpha(w->x, w->y, w->w, w->h, g_desk.th.panel, alpha);
    }
    bui_frame(w->x, w->y, w->w, w->h, focus ? g_desk.th.accent : 0x2C3A4E);
    if (alpha >= 255)
        bui_fill(w->x + 1, w->y + 1, w->w - 2, TITLE_H - 2, focus ? 0x28354F : 0x1E2734);
    else
        bui_fill_alpha(w->x + 1, w->y + 1, w->w - 2, TITLE_H - 2,
                       focus ? 0x28354F : 0x1E2734, alpha);

    {
        char cap[40];
        int maxc, l;
        copy_n(cap, w->title ? w->title : "window", (int)sizeof(cap));
        maxc = (w->w - 76) / bui_cell_w(TEXT_SCALE);
        l = slen(cap);
        if (maxc >= 2 && l > maxc){ cap[maxc - 1] = '>'; cap[maxc] = 0; }
        if (maxc >= 2)
            bui_text(w->x + 12, w->y + (TITLE_H - 16) / 2,
                     focus ? g_desk.th.ink : 0x99A4B4, cap, TEXT_SCALE);
    }
    bui_fill(w->x + w->w - 50, w->y + 5, 20, 16, 0x35506E);      /* minimize box */
    bui_text_c(w->x + w->w - 40, w->y + 8, 0xFFFFFF, "_", 1);
    bui_fill(w->x + w->w - 26, w->y + 5, 20, 16, 0x8E3B5C);      /* close box */
    bui_text_c(w->x + w->w - 16, w->y + 7, 0xFFFFFF, "x", 1);

    /* Resize grip: three diagonal strokes in the bottom-right corner. */
    {
        int gx = w->x + w->w - 12, gy = w->y + w->h - 12, k;
        for (k = 0; k < 3; k++)
            bui_fill(gx + k * 3, gy + k * 3, 2, 2, focus ? g_desk.th.accent : 0x6E7A8C);
    }

    client_of(w, &cx, &cy, &cw, &ch);

    /* A window's content never paints outside its client area.  The clip is
     * narrowed for the content and restored afterwards, so a widget that is
     * bigger than the window (or positioned to overhang its edge) is cut off
     * at the frame instead of drawing over the neighbouring window. */
    {
        int st[4];
        bui_clip_save(st);
        if (bui_clip_narrow(cx, cy, cw, ch)) switch (w->kind){
        case AK_SETUP:
            draw_setup(cx, cy);
            break;
        case AK_TERM:
            bui_frame(cx - 1, cy - 1, cw + 2, ch + 2, 0x101820);
            paint_term(cx, cy, cw, ch);
            break;
        case AK_FILES: {
            char line[40];
            int n = 0, p = 0;
            bui_fill(cx, cy, cw, ch, g_desk.th.term_bg);
            while (w->list[p] && n < ch / 22){
                int l = 0;
                while (w->list[p] && w->list[p] != '\n' && w->list[p] != '\r' && l < 24)
                    line[l++] = w->list[p++];
                line[l] = 0;
                while (w->list[p] == '\n' || w->list[p] == '\r') p++;
                if (l) bui_text(cx + 14, cy + 12 + n * 22, g_desk.th.term_fg, line, TEXT_SCALE);
                n++;
            }
            break;
        }
        case AK_CANVAS: {
            /* Blit the offscreen surface.  Every pixel goes through
             * fb_put_pixel, so this is correct at 15/16/24/32bpp without a
             * single memcpy. */
            int j, i, cols = cw < CANVAS_W ? cw : CANVAS_W;
            int rows = ch < CANVAS_H ? ch : CANVAS_H;
            bui_frame(cx - 1, cy - 1, cw + 2, ch + 2, 0x101820);
            if (!g_canvas){
                bui_text(cx + 16, cy + 16, 0xE05C7A, "no canvas memory", TEXT_SCALE);
                break;
            }
            for (j = 0; j < rows; j++){
                if (!bui_hit(cx, cy + j, cols, 1)) continue;
                for (i = 0; i < cols; i++)
                    fb_put_pixel(cx + i, cy + j, g_canvas[j * CANVAS_W + i]);
            }
            break;
        }
        default: {
            const struct bui_node* tn;
            bui_fill(cx, cy, cw, ch, 0x161E2A);
            if (w->doc){
                bui_draw(w->doc, cx, cy, w->hot);
                tn = bui_first(w->doc, BUI_TERM);
                if (tn) paint_term(cx + tn->x, cy + tn->y, tn->w, tn->h);
            }
            break;
        }
        }
        bui_clip_restore(st);
    }
}

static void redraw(int x, int y, int w, int h){
    int i;
    if (w <= 0 || h <= 0) return;
    bui_clip(x, y, w, h);
    if (lock_is_active()){
        lock_draw();
        bui_clip_reset();
        return;
    }
    if (g_installer_build){
        /* Pure installer: no icons, no taskbar, no terminal. */
        draw_installer_bg(0, 0, scr_w(), scr_h());
        for (i = 0; i < WIN_MAX; i++)
            if (g_win[i].used && g_win[i].kind == AK_SETUP) draw_window(i);
    } else {
        draw_wall();
        draw_icons();
        for (i = 0; i < WIN_MAX; i++) draw_window(i);
        draw_taskbar();
    }
    bui_clip_reset();
}

/* ---- cursor ------------------------------------------------------ */
static void cursor_erase(void){
    int j, i;
    if (!g_cur_valid) return;
    for (j = 0; j < CURSOR_SZ; j++)
        for (i = 0; i < CURSOR_SZ; i++)
            fb_put_pixel(g_cur_x + i, g_cur_y + j, g_cback[j * CURSOR_SZ + i]);
    g_cur_valid = 0;
}

static void cursor_paint(int x, int y){
    int j, i;
    for (j = 0; j < CURSOR_SZ; j++)
        for (i = 0; i < CURSOR_SZ; i++)
            g_cback[j * CURSOR_SZ + i] = fb_get_pixel(x + i, y + j);
    g_cur_valid = 1;
    g_cur_x = x;
    g_cur_y = y;
    for (i = 0; i < 12; i++){
        fb_put_pixel(x + i, y, 0x000000);
        fb_put_pixel(x, y + i, 0x000000);
    }
    for (i = 0; i < 11; i++){
        fb_put_pixel(x + 1 + i, y + i, 0xFFFFFF);
        fb_put_pixel(x, y + i, 0xFFFFFF);
    }
}

/* ---- widget actions ---------------------------------------------- */
static void act_fill(struct win* w, const char* a){
    uint32_t v = 0;
    int k, i;
    if (!w->doc || *a != '#') return;
    for (k = 1; k <= 6; k++){
        int h = hexval(a[k]);
        if (h < 0) return;
        v = (v << 4) | (uint32_t)h;
    }
    /* Recolour the first rect of this interface.  Mutable nodes are what make
     * a Bui window interactive at all -- there is no widget object anywhere. */
    for (i = 0; i < w->doc->n; i++){
        if (w->doc->node[i].kind == BUI_RECT){
            w->doc->node[i].color = v & 0x00FFFFFF;
            break;
        }
    }
    g_full_dirty = 1;
}

/* Defined near desktop_ctl; needed here for the settings-panel actions. */
static int theme_set_line(const char* line);
static int wallpaper_reload(void);

static void act_run(struct win* w, const char* action){
    const char* a;
    if (!action || action[0] != ':') return;
    a = action + 1;
    while (*a && *a != ' ') a++;
    while (*a == ' ') a++;

    if (ieq(action, ":close") || action[1] == 'c' || action[1] == 'C'){
        int i;
        for (i = 0; i < WIN_MAX; i++) if (&g_win[i] == w){ win_close(i); return; }
        return;
    }
    if (ieq(action, ":fill") || action[1] == 'f' || action[1] == 'F'){ act_fill(w, a); return; }
    if (ieq(action, ":say") || action[1] == 's' || action[1] == 'S'){
        tcon_puts(a);
        tcon_putc('\n');
        return;
    }
    if (ieq(action, ":open") || action[1] == 'o' || action[1] == 'O'){ win_open_name(a); return; }
    /* :run <shell line> hands a command to the real shell via the same
     * keyboard-injection channel a .bppg `run` script uses.  This is what
     * lets a Bui button (e.g. a file-manager entry) run `taste <file>`: no
     * private ABI, the button gets exactly the prompt's vocabulary. */
    if (ieq(action, ":run") || action[1] == 'r' || action[1] == 'R'){
        if (*a){
            tcon_puts("+ "); tcon_puts(a); tcon_putc('\n');
            keyboard_inject(a);
            if (a[slen(a) - 1] != '\n') keyboard_inject("\n");
        }
        return;
    }
    /* Settings-panel actions: live theme change and wallpaper reload. */
    if (ieq(action, ":theme") || action[1] == 't' || action[1] == 'T'){
        char line[64];
        copy_n(line, "theme ", sizeof(line));
        {
            int l = slen(line), k;
            for (k = 0; a[k] && l + k + 2 < (int)sizeof(line); k++) line[l + k] = a[k];
            line[l + slen(a)] = 0;
        }
        if (theme_set_line(line) == 0){
            tcon_puts("theme: "); tcon_puts(a); tcon_putc('\n');
        } else { tcon_puts("theme: bad key/color\r\n"); }
        return;
    }
    if (ieq(action, ":wall") || action[1] == 'w' || action[1] == 'W'){
        wallpaper_reload();
        tcon_puts("wallpaper reloaded from disk\r\n");
        return;
    }
}

/* ---- input ------------------------------------------------------- */
static void icons_save(void);        /* #05: forward decl (used on drop) */
/* Repaint just one icon's cell.  Selecting an icon used to force a full
 * screen repaint, which on a 1280x1024 framebuffer is ~1.3 M pixel writes --
 * long enough to swallow a 100 ms click, and this is a UI where clicks
 * matter. */
static void icon_repaint(int i){
    int ix, iy;
    if (i < 0 || i >= g_napp) return;
    icon_box(i, &ix, &iy);
    dirty_rect(ix - 8, iy - 8, ICON_BOX + 16, ICON_BOX + 40);
}

/* #05: press only records a candidate.  The click/double-click/drag decision
 * happens on button-up in press_desktop_end(), so dragging an icon never
 * opens the application by accident. */
static void press_desktop(int mx, int my){
    int i;
    g_icon_drag = -1;
    g_icon_drag_active = 0;
    for (i = 0; i < g_napp; i++){
        int ix, iy;
        icon_box(i, &ix, &iy);
        if (my >= iy - 6 && my < iy + ICON_BOX + 28 &&
            mx >= ix - 6 && mx < ix + ICON_BOX + 6){
            g_icon_drag = i;
            g_icon_dsx = mx; g_icon_dsy = my;
            /* Select immediately for responsiveness; open waits for release. */
            if (g_sel_icon != i){ icon_repaint(g_sel_icon); g_sel_icon = i; icon_repaint(i); }
            return;
        }
    }
    if (g_sel_icon >= 0){ icon_repaint(g_sel_icon); g_sel_icon = -1; }
}

static void press_desktop_end(int mx, int my){
    int i = g_icon_drag;
    g_icon_drag = -1;
    if (i < 0) return;
    if (g_icon_drag_active){
        /* Drop onto the nearest grid cell. */
        int dx = g_desk.grid_dx, dy = g_desk.grid_dy;
        int gx, gy;
        if (dx < ICON_BOX + 8) dx = ICON_BOX + 8;
        if (dy < ICON_BOX + 34) dy = ICON_BOX + 34;
        gx = (mx - g_desk.grid_x + dx / 2) / dx;
        gy = (my - g_desk.grid_y + dy / 2) / dy;
        if (gx < 0) gx = 0; if (gx > 20) gx = 20;
        if (gy < 0) gy = 0; if (gy > 20) gy = 20;
        icon_repaint(i);
        g_app[i].gx = gx; g_app[i].gy = gy;
        icon_repaint(i);
        icons_save();
        g_full_dirty = 1;
        g_last_icon = -1;
        serial_puts("[ICON] moved ");
        serial_puts(g_app[i].name);
        serial_puts("\r\n");
        g_icon_drag_active = 0;
        return;
    }
    {
        uint64_t t = timer_ticks();
        if (g_last_icon == i && (t - g_last_click) < 60){
            g_last_icon = -1;
            win_open_app(i);
        } else {
            g_last_icon = i;
            g_last_click = t;
        }
    }
}

static void press_taskbar(int mx){
    int bx = 152, i;
    /* Clicking the "1 2 3" indicator switches workspace. */
    if (mx >= 96 && mx < 96 + WS_MAX * 18){
        int ws = (mx - 96) / 18;
        if (ws >= 0 && ws < WS_MAX && ws != g_ws){
            g_ws = ws; g_full_dirty = 1;
            serial_puts("[WM] workspace "); serial_hex((uint64_t)(ws + 1)); serial_puts("\r\n");
        }
        return;
    }
    {
        int seen[WIN_MAX];
        int nseen = 0;
        for (i = 0; i < WIN_MAX; i++){
            int key = taskbar_key(&g_win[i]), k, dup = 0, count;
            if (key < 0) continue;
            for (k = 0; k < nseen; k++) if (seen[k] == key){ dup = 1; break; }
            if (dup) continue;
            seen[nseen++] = key;
            if (mx < bx || mx >= bx + 156){ bx += 166; continue; }
            count = group_count(key);
            if (count > 1){
                /* Group click cycles to the next member, like Windows. */
                int focus = win_focused();
                int cur = -1, next;
                if (focus >= 0 && taskbar_key(&g_win[focus]) == key) cur = focus;
                next = group_next(key, cur);
                if (next >= 0){
                    g_win[next].minimized = 0;
                    win_raise(next);
                    serial_puts("[WM] group cycle ");
                    serial_puts(g_win[next].title ? g_win[next].title : "window");
                    serial_puts("\r\n");
                }
            } else {
                int m = group_member(key, 0);
                if (m >= 0){
                    if (m == win_focused()){
                        g_win[m].minimized = 1;
                        serial_puts("[WM] minimize ");
                        serial_puts(g_win[m].title ? g_win[m].title : "window");
                        serial_puts("\r\n");
                    } else {
                        g_win[m].minimized = 0;
                        win_raise(m);
                        serial_puts("[WM] restore ");
                        serial_puts(g_win[m].title ? g_win[m].title : "window");
                        serial_puts("\r\n");
                    }
                }
            }
            g_full_dirty = 1;
            return;
        }
    }
}

static void press_window(int mx, int my){
    int i, top = -1;
    for (i = WIN_MAX - 1; i >= 0; i--){
        struct win* w = &g_win[i];
        if (!WIN_FOCUSABLE(w)) continue;
        if (mx >= w->x && mx < w->x + w->w && my >= w->y && my < w->y + w->h){
            top = i;
            break;
        }
    }
    if (top < 0){ press_desktop(mx, my); return; }

    if (top != win_focused()){ win_raise(top); g_full_dirty = 1; top = win_focused(); }
    {
        struct win* w = &g_win[top];
        int cx, cy, cw, ch;

        if (mx >= w->x + w->w - 28 && mx < w->x + w->w - 4 &&
            my >= w->y + 3 && my < w->y + TITLE_H - 2){
            win_close(top);
            return;
        }
        if (mx >= w->x + w->w - 52 && mx < w->x + w->w - 30 &&
            my >= w->y + 3 && my < w->y + TITLE_H - 2){
            g_win[top].minimized = 1;
            serial_puts("[WM] minimize ");
            serial_puts(g_win[top].title ? g_win[top].title : "window");
            serial_puts("\r\n");
            g_full_dirty = 1;
            return;
        }
        /* Resize corner: must be tested before the title-bar branch because
         * the corner is in the client region, and before the widget picker so
         * a grip drag does not also press a button under the pointer. */
        if (mx >= w->x + w->w - RESIZE_HANDLE && mx < w->x + w->w &&
            my >= w->y + w->h - RESIZE_HANDLE && my < w->y + w->h){
            g_resize = top;
            g_resize_dx = mx - (w->x + w->w);
            g_resize_dy = my - (w->y + w->h);
            return;
        }
        if (my < w->y + TITLE_H){                 /* title bar: start a drag */
            g_drag = top;
            g_drag_moved = 0;
            g_drag_dx = mx - w->x;
            g_drag_dy = my - w->y;
            return;
        }
        client_of(w, &cx, &cy, &cw, &ch);
        if (mx < cx || mx >= cx + cw || my < cy || my >= cy + ch) return;

        if (w->kind == AK_SETUP){
            setup_click(w, mx, my);
        } else if (w->doc){
            int hit = bui_pick(w->doc, cx, cy, mx, my);
            if (hit >= 0 && w->doc->node[hit].kind == BUI_BUTTON)
                act_run(w, w->doc->node[hit].action);
        } else if (w->kind == AK_FILES){
            files_open_row(w, my);                /* click a row -> taste <file> */
        }
    }
}

static void do_drag(int mx, int my){
    struct win* w;
    int ox, oy;
    if (g_drag < 0) return;
    if (g_drag >= WIN_MAX || !g_win[g_drag].used){ g_drag = -1; return; }
    w = &g_win[g_drag];
    ox = w->x; oy = w->y;
    w->x = mx - g_drag_dx;
    w->y = my - g_drag_dy;
    if (w->x < 0) w->x = 0;
    if (w->y < 0) w->y = 0;
    if (w->x > scr_w() - 60) w->x = scr_w() - 60;
    if (w->y > scr_h() - TASKBAR_H - TITLE_H) w->y = scr_h() - TASKBAR_H - TITLE_H;
    if (w->x == ox && w->y == oy) return;
    g_drag_moved = 1;                      /* #03: only snap after a real move */
    /* Repaint only what the move touched: the union of the old and new
     * rectangles.  A full repaint here would drop the drag to a crawl. */
    dirty_rect(ox - 1, oy - 1, w->w + 8, w->h + 8);
    dirty_rect(w->x - 1, w->y - 1, w->w + 8, w->h + 8);
}

/* #03: snap a just-dragged window to a half of the screen when its title bar
 * was released against the left/right edge.  Mirrors Windows Snap. */
static void win_snap(void){
    struct win* w;
    int half;
    if (g_drag < 0 || g_drag >= WIN_MAX || !g_drag_moved) return;
    w = &g_win[g_drag];
    if (!w->used) return;
    half = scr_w() / 2;
    if (w->x <= 8){
        w->x = 0; w->w = half - 4;
        serial_puts("[WM] snap left\r\n");
    } else if (w->x + w->w >= scr_w() - 8){
        w->x = half + 4; w->w = scr_w() - half - 4;
        serial_puts("[WM] snap right\r\n");
    } else return;
    w->y = 0;
    w->h = scr_h() - TASKBAR_H;
    g_full_dirty = 1;
}

/* Resize a window by its bottom-right grip.  Like do_drag(), only the union of
 * the old and new rectangles is repainted.  The terminal window's grid is
 * re-derived from the new client area so the shell's screen follows the
 * window -- the same "the desktop decides the screen size" rule as at boot. */
static void do_resize(int mx, int my){
    struct win* w;
    int ow, oh;
    if (g_resize < 0) return;
    if (g_resize >= WIN_MAX || !g_win[g_resize].used || g_win[g_resize].minimized){
        g_resize = -1; return;
    }
    w = &g_win[g_resize];
    ow = w->w; oh = w->h;
    w->w = mx - g_resize_dx - w->x;
    w->h = my - g_resize_dy - w->y;
    if (w->w < WIN_MIN_W) w->w = WIN_MIN_W;
    if (w->h < WIN_MIN_H) w->h = WIN_MIN_H;
    if (w->x + w->w > scr_w()) w->w = scr_w() - w->x;
    if (w->y + w->h > scr_h() - TASKBAR_H) w->h = scr_h() - TASKBAR_H - w->y;
    if (w->w == ow && w->h == oh) return;

    if (w->kind == AK_TERM){
        int cx, cy, cw, ch, cell, cols, rows;
        client_of(w, &cx, &cy, &cw, &ch);
        cell = bui_cell_w(CELL_SCALE);
        cols = cw / cell; rows = ch / cell;
        /* tcon_resize() clears the transcript, so only apply it when the grid
         * actually changed -- not on every mouse-move step of a drag. */
        if (cols >= 8 && rows >= 2 && (cols != g_term_cols || rows != g_term_rows)){
            tcon_resize(cols, rows);
            g_term_cols = cols; g_term_rows = rows;
        }
    }
    dirty_rect(w->x - 1, w->y - 1, ow + 8, oh + 8);
    dirty_rect(w->x - 1, w->y - 1, w->w + 8, w->h + 8);
}

/* ---- public entry points ---------------------------------------- */
int desktop_active(void){ return g_active; }

static void load_desktop_file(void){
    static char f[4096];
    long fd, n;
    bui_doc_init(&g_desk);
    if (!bfs_mounted()) return;
    fd = bfs_open("desktop.bui", BFS_O_RD);
    if (fd < 0) return;
    n = bfs_read(fd, f, sizeof(f) - 1);
    bfs_close(fd);
    if (n <= 0) return;
    f[n] = 0;
    if (bui_parse(&g_desk, f) != 0)
        serial_puts("[M5] desktop.bui: bad line (the rest was applied)\r\n");
    else
        serial_puts("[M5] desktop.bui applied\r\n");
}

static void icons_load(void);        /* #05: restore positions after apps */
static void apps_build(void){
    static char ls[2048];
    long n, i2 = 0;

    g_napp = 0;
    g_nbppg = 0;
    { int z; for (z = 0; z < APP_MAX; z++) g_app[z].gx = g_app[z].gy = -1; }

    if (g_bde_ok){
        /* Icons come from the packed binary desk.bde on disk.  Names are
         * copied into static storage so g_app.name stays valid. */
        int k;
        for (k = 0; k < g_bde.nicon && g_napp < APP_MAX; k++){
            struct bde_app* src = &g_bde.icon[k];
            copy_n(g_bde_names[k], src->name, BDE_NAME_SZ);
            g_app[g_napp].kind  = src->kind;
            g_app[g_napp].name  = g_bde_names[k];
            g_app[g_napp].glyph = src->glyph;
            g_app[g_napp].tint  = src->tint;
            g_app[g_napp].bppgi = src->bppgi;
            g_napp++;
        }
    } else {
        /* No disk / corrupt BDE: the old built-in icon set, so a bare ISO
         * still has a usable desktop. */
        g_app[g_napp].kind = AK_TERM;  g_app[g_napp].name = "Terminal";
        g_app[g_napp].glyph = '>';     g_app[g_napp].tint = 0x2F4A6E; g_app[g_napp].bppgi = 0; g_napp++;
        g_app[g_napp].kind = AK_FILES; g_app[g_napp].name = "Basket";
        g_app[g_napp].glyph = '=';     g_app[g_napp].tint = 0x6E5A2F; g_app[g_napp].bppgi = 0; g_napp++;
        g_app[g_napp].kind = AK_BUI;   g_app[g_napp].name = "Bui Demo";
        g_app[g_napp].glyph = 'B';     g_app[g_napp].tint = 0x2F6E5A; g_app[g_napp].bppgi = 0; g_napp++;
        g_app[g_napp].kind = AK_ABOUT; g_app[g_napp].name = "About";
        g_app[g_napp].glyph = 'i';     g_app[g_napp].tint = 0x6E2F4A; g_app[g_napp].bppgi = 0; g_napp++;
        g_app[g_napp].kind = AK_CANVAS; g_app[g_napp].name = "Canvas";
        g_app[g_napp].glyph = '#';      g_app[g_napp].tint = 0x3E3E70; g_app[g_napp].bppgi = 0; g_napp++;
    }

    /* #1.0: the graphical installer is also available as a desktop app. */
    if (g_napp < APP_MAX){
        g_app[g_napp].kind = AK_SETUP; g_app[g_napp].name = "安装器";
        g_app[g_napp].glyph = 'I'; g_app[g_napp].tint = 0x2F6E5A;
        g_app[g_napp].bppgi = 0; g_app[g_napp].gx = -1; g_app[g_napp].gy = -1;
        g_napp++;
    }

    /* Every *.bppg on BerryFS becomes an application.  The file is parsed once
     * here, so opening an icon never touches the disk. */
    n = bfs_ls(ls, sizeof(ls) - 1);
    if (n <= 0) return;
    ls[n] = 0;
    while (i2 < n && g_nbppg < BPPG_MAX && g_napp < APP_MAX){
        char name[32];
        int d = 0;
        while (i2 < n && ls[i2] != ' ' && ls[i2] != '\n' && ls[i2] != '\r' && d < 31)
            name[d++] = ls[i2++];
        name[d] = 0;
        while (i2 < n && ls[i2] != '\n' && ls[i2] != '\r') i2++;
        while (i2 < n && (ls[i2] == '\n' || ls[i2] == '\r')) i2++;

        if (d > 5 &&
            name[d - 5] == '.' &&
            (name[d - 4] == 'b' || name[d - 4] == 'B') &&
            (name[d - 3] == 'p' || name[d - 3] == 'P') &&
            (name[d - 2] == 'p' || name[d - 2] == 'P') &&
            (name[d - 1] == 'g' || name[d - 1] == 'G')){
            if (bppg_load(name, &g_bppg[g_nbppg]) >= 0){
                g_app[g_napp].kind  = AK_BPPG;
                g_app[g_napp].name  = g_bppg[g_nbppg].name[0] ? g_bppg[g_nbppg].name : name;
                g_app[g_napp].glyph = g_bppg[g_nbppg].icon;
                g_app[g_napp].tint  = g_bppg[g_nbppg].color;
                g_app[g_napp].bppgi = g_nbppg;
                g_nbppg++;
                g_napp++;
                serial_puts("[M5] app loaded: ");
                serial_puts(name);
                serial_puts("\r\n");
            } else {
                serial_puts("[M5] app REJECTED (not a valid bppg): ");
                serial_puts(name);
                serial_puts("\r\n");
            }
        }
    }
    icons_load();                     /* #05: restore dragged icon positions */
}

/* Small write helpers for icons.pos (avoid sprintf / libc). */
static int ce_str(char* dst, const char* src, int cap){
    int i = 0;
    for (; src[i] && i < cap - 1; i++) dst[i] = src[i];
    dst[i] = 0;
    return i;
}
static int ce_int(char* dst, char sep, int v){
    char tmp[16];
    int n = 0, i;
    if (sep) dst[n++] = sep;
    { int len = 0, neg = v < 0;
      unsigned int a = neg ? (unsigned int)(-v) : (unsigned int)v;
      if (a == 0) tmp[len++] = '0';
      while (a){ tmp[len++] = (char)('0' + a % 10); a /= 10; }
      if (neg) tmp[len++] = '-';
      for (i = 0; i < len; i++) dst[n++] = tmp[len - 1 - i];
    }
    return n;
}

/* #05: persist dragged icon positions in BerryFS.  One line per app:
 * "Name gx gy".  Unknown names are ignored so adding/removing apps is safe. */
static void icons_load(void){
    static char buf[1024];
    long fd, n;
    int p = 0;
    fd = bfs_open("icons.pos", BFS_O_RD);
    if (fd < 0) return;
    n = bfs_read(fd, buf, sizeof(buf) - 1);
    bfs_close(fd);
    if (n <= 0) return;
    buf[n] = 0;
    while (p < n){
        int s = p, e, name_end, gx = 0, gy = 0, i, k;
        char name[32];
        while (p < n && buf[p] != '\n' && buf[p] != '\r') p++;
        e = p;
        while (p < n && (buf[p] == '\n' || buf[p] == '\r')) p++;
        name_end = s;
        while (name_end < e && buf[name_end] != ' ' && buf[name_end] != '\t') name_end++;
        k = name_end - s;
        if (k <= 0 || k >= (int)sizeof(name)) continue;
        copy_n(name, buf + s, k); name[k] = 0;
        while (name_end < e && (buf[name_end] == ' ' || buf[name_end] == '\t')) name_end++;
        { int neg = 0;
          if (name_end < e && buf[name_end] == '-'){ neg = 1; name_end++; }
          while (name_end < e && buf[name_end] >= '0' && buf[name_end] <= '9')
              gx = gx * 10 + (buf[name_end++] - '0');
          if (neg) gx = -gx;
          while (name_end < e && (buf[name_end] == ' ' || buf[name_end] == '\t')) name_end++;
          neg = 0;
          if (name_end < e && buf[name_end] == '-'){ neg = 1; name_end++; }
          while (name_end < e && buf[name_end] >= '0' && buf[name_end] <= '9')
              gy = gy * 10 + (buf[name_end++] - '0');
          if (neg) gy = -gy;
        }
        if (gx < 0 || gy < 0 || gx > 20 || gy > 20) continue;
        for (i = 0; i < g_napp; i++)
            if (ieq(g_app[i].name, name)){ g_app[i].gx = gx; g_app[i].gy = gy; break; }
    }
    serial_puts("[M5] icon positions loaded\r\n");
}

static void icons_save(void){
    static char buf[1024];
    long fd;
    int p = 0, i;
    for (i = 0; i < g_napp; i++){
        if (g_app[i].gx < 0 || g_app[i].gy < 0) continue;
        p += ce_str(&buf[p], g_app[i].name, 24);
        p += ce_int(&buf[p], ' ', g_app[i].gx);
        p += ce_int(&buf[p], ' ', g_app[i].gy);
        buf[p++] = '\n';
        if (p > (int)sizeof(buf) - 64) break;
    }
    fd = bfs_open("icons.pos", BFS_O_WR | BFS_O_CREAT | BFS_O_TRUNC);
    if (fd < 0){ serial_puts("[M5] icons.pos: save failed\r\n"); return; }
    bfs_write(fd, buf, p);
    bfs_close(fd);
    serial_puts("[M5] icon positions saved\r\n");
}

static void desktop_banner(void){
    tcon_puts("BerryOS 1.0 - Bui desktop\r\n");
    tcon_puts("the shell runs in this window; '?' lists the commands\r\n");
    tcon_puts("double-click a desktop icon to open an application\r\n");
    tcon_puts("\r\n");
}

/* Ctrl+1/2/3 from the keyboard driver switches the visible workspace. */
static void desktop_hotkey(int n){
    int k, ws;
    if (n == 0){                              /* F11: toggle focused window */
        k = win_focused();
        if (k < 0) return;
        if (!g_win[k].fullscreen){
            g_win[k].fx = g_win[k].x; g_win[k].fy = g_win[k].y;
            g_win[k].fw = g_win[k].w; g_win[k].fh = g_win[k].h;
            g_win[k].x = 0; g_win[k].y = 0;
            g_win[k].w = scr_w(); g_win[k].h = scr_h() - TASKBAR_H;
            g_win[k].fullscreen = 1;
        } else {
            g_win[k].x = g_win[k].fx; g_win[k].y = g_win[k].fy;
            g_win[k].w = g_win[k].fw; g_win[k].h = g_win[k].fh;
            g_win[k].fullscreen = 0;
        }
        g_full_dirty = 1;
        serial_puts("[WM] fullscreen toggle\r\n");
        return;
    }
    ws = n - 1;
    if (ws < 0 || ws >= WS_MAX || ws == g_ws) return;
    g_ws = ws;
    g_full_dirty = 1;
    serial_puts("[WM] workspace ");
    serial_hex((uint64_t)(ws + 1));
    serial_puts("\r\n");
}

void desktop_bind(void){
    int cell;
    if (!g_fb.vbase) return;
    g_active = 1;
    /* #36: pick a UI scale from the framebuffer width. */
    TEXT_SCALE = CELL_SCALE = (g_fb.width >= 1600) ? 3 : 2;
    keyboard_set_hotkey(desktop_hotkey);
    bui_clip_reset();
    tcon_reset();
    /* The terminal grid follows the terminal window, so the shell's screen
     * size is decided here instead of being hardcoded in the console driver. */
    cell = bui_cell_w(CELL_SCALE);
    g_term_cols = (TERM_W - 2 * FRAME) / cell;
    g_term_rows = (TERM_H - TITLE_H - FRAME) / cell;
    tcon_resize(g_term_cols, g_term_rows);
    /* The user-space drawing surface.  Heap, not .bss -- see the comment on
     * g_canvas for why that is not negotiable. */
    g_canvas = (uint32_t*)kmalloc((size_t)CANVAS_W * CANVAS_H * sizeof(uint32_t));
    if (g_canvas){
        int i;
        for (i = 0; i < CANVAS_W * CANVAS_H; i++) g_canvas[i] = 0x0C1218;
    }
    desktop_banner();
    wallpaper_load();
    serial_puts("[M5] desktop bound, terminal grid ");
    serial_hex((uint64_t)tcon_cols());
    serial_puts("x");
    serial_hex((uint64_t)((TERM_H - TITLE_H - FRAME) / cell));
    serial_puts(", canvas ");
    serial_puts(g_canvas ? "ok\r\n" : "UNAVAILABLE (out of memory)\r\n");
}

void desktop_seed(void){
    static const char DESK_BUI[] =
"# BerryOS desktop - edit this file on BerryFS and reboot to change the look.\n"
"# Language: see bui.h (theme keys, icon grid, windows and widgets).\n"
"bui 1\n"
"theme wall #101820\n"
"theme panel #1B2430\n"
"theme ink #E6E6E6\n"
"theme accent #6CA8FF\n"
"theme termfg #C8D8C0\n"
"theme termbg #06090C\n"
"theme face #27324A\n"
"theme facehi #3A4A6E\n"
"grid 40 60 132 128\n";

    static const char HELLO_BPPG[] =
"bppg 1\n"
"name Hello\n"
"icon H\n"
"color #9BD770\n"
"ui\n"
"window \"Hello - a .bppg program\" 220 140 720 470\n"
"label 26 24 \"this window came from hello.bppg\" #9BD770\n"
"label 26 56 \"buttons are Bui, the run script is shell\" #6CA8FF\n"
"rect 26 90 668 2 #3A4A6E\n"
"button 26 116 200 46 \"say hi\" #27324A :say hi from hello.bppg\n"
"button 244 116 200 46 \"recolour\" #27324A :fill #3A6E5A\n"
"button 462 116 232 46 \"close\" #4A2530 :close\n"
"term 26 184 668 250\n"
"run\n"
"say hello.bppg ran its own run script\n"
"season\n";

    static const char SYSINFO_BPPG[] =
"bppg 1\n"
"name Sysinfo\n"
"icon S\n"
"color #6CA8FF\n"
"ui\n"
"window \"Sysinfo\" 260 170 760 560\n"
"label 26 24 \"kernel introspection, straight from syscalls\" #6CA8FF\n"
"rect 26 58 708 2 #3A4A6E\n"
"term 26 76 708 400\n"
"button 26 492 220 46 \"re-run\" #27324A :say (use the Terminal window)\n"
"button 512 492 222 46 \"close\" #4A2530 :close\n"
"run\n"
"roots\n"
"sap\n"
"grove\n"
"season\n";

    /* A file manager as a .bppg: its buttons run real shell commands via the
     * :run action, so listing/creating/deleting files needs no new syscall. */
    static const char FILES_BPPG[] =
"bppg 1\n"
"name Files\n"
"icon F\n"
"color #E0B050\n"
"ui\n"
"window \"Files - BerryFS manager\" 240 150 760 560\n"
"label 26 24 \"BerryFS file manager - commands run in the shell\" #E0B050\n"
"rect 26 58 708 2 #3A4A6E\n"
"button 26 78 164 44 \"list\" #27324A :run bas\n"
"button 198 78 164 44 \"disk info\" #27324A :run sap\n"
"button 370 78 164 44 \"new file\" #27324A :run plant notes.txt hello\n"
"button 542 78 192 44 \"close\" #4A2530 :close\n"
"label 26 138 \"click a row in the Basket window to taste a file\" #6CA8FF\n"
"term 26 166 708 350\n"
"run\n"
"bas\n";

    /* Settings panel: live theme + wallpaper reload, and a `def` block that
     * registers a new shell command at load time (see bppg.c). */
    static const char CONTROL_BPPG[] =
"bppg 1\n"
"name Control\n"
"icon C\n"
"color #B078D0\n"
"ui\n"
"window \"Control - system settings\" 260 160 720 560\n"
"label 26 24 \"BerryOS settings - changes apply immediately\" #B078D0\n"
"rect 26 58 668 2 #3A4A6E\n"
"label 26 76 \"accent colour\" #C8D8C0\n"
"button 26 100 150 40 \"blue\" #27324A :theme accent #6CA8FF\n"
"button 184 100 150 40 \"green\" #27324A :theme accent #6CC08A\n"
"button 342 100 150 40 \"amber\" #27324A :theme accent #E0B050\n"
"button 500 100 194 40 \"purple\" #27324A :theme accent #B078D0\n"
"label 26 160 \"wallpaper\" #C8D8C0\n"
"button 26 184 200 44 \"reload from disk\" #27324A :wall\n"
"button 234 184 200 44 \"close\" #4A2530 :close\n"
"label 26 246 \"custom commands (def/end)\" #C8D8C0\n"
"label 26 272 \"type /sysinfo2 at the prompt\" #6CA8FF\n"
"term 26 304 668 210\n"
"run\n"
"say Control loaded - try /sysinfo2\n"
"def sysinfo2\n"
"say --- system info via a .bppg command ---\r\n"
"sap\n"
"season\n"
"end\n";

    /* #48: wall clock.  Every button re-runs `date` in the shell; the .bppg
     * terminal area shows the result because it shares the shell's output. */
    static const char CLOCK_BPPG[] =
"bppg 1\n"
"name Clock\n"
"icon T\n"
"color #6CA8FF\n"
"ui\n"
"window \"Clock - BerryOS time\" 300 190 620 400\n"
"label 26 24 \"wall clock from the CMOS real-time clock\" #6CA8FF\n"
"rect 26 58 568 2 #3A4A6E\n"
"term 26 76 568 220\n"
"button 26 310 180 46 \"refresh\" #27324A :run date\n"
"button 214 310 180 46 \"uptime\" #27324A :run season\n"
"button 402 310 166 46 \"close\" #4A2530 :close\n"
"run\n"
"date\n";

    /* #49: calculator.  Buttons inject calc commands; results appear in the
     * shared terminal area. */
    static const char CALC_BPPG[] =
"bppg 1\n"
"name Calc\n"
"icon +\n"
"color #6CC08A\n"
"ui\n"
"window \"Calc - integer arithmetic\" 320 200 620 420\n"
"label 26 24 \"calc <a> <op> <b> - integer math\" #6CC08A\n"
"rect 26 58 568 2 #3A4A6E\n"
"term 26 76 568 230\n"
"button 26 320 130 44 \"7 + 5\" #27324A :run calc 7 + 5\n"
"button 164 320 130 44 \"20 - 8\" #27324A :run calc 20 - 8\n"
"button 302 320 130 44 \"6 * 7\" #27324A :run calc 6 * 7\n"
"button 440 320 154 44 \"99 / 4\" #27324A :run calc 99 / 4\n"
"run\n"
"say Calculator ready - or type: calc 12 + 30\n";

    static const struct { const char* name; const char* body; unsigned long len; } seed[] = {
        { "desktop.bui",   DESK_BUI,     sizeof(DESK_BUI) - 1    },
        { "hello.bppg",    HELLO_BPPG,   sizeof(HELLO_BPPG) - 1  },
        { "sysinfo.bppg",  SYSINFO_BPPG, sizeof(SYSINFO_BPPG) - 1},
        { "files.bppg",    FILES_BPPG,   sizeof(FILES_BPPG) - 1  },
        { "control.bppg",  CONTROL_BPPG, sizeof(CONTROL_BPPG) - 1},
        { "clock.bppg",    CLOCK_BPPG,   sizeof(CLOCK_BPPG) - 1   },
        { "calc.bppg",     CALC_BPPG,    sizeof(CALC_BPPG) - 1    },
    };
    unsigned long i;

    if (!bfs_mounted()) return;
    for (i = 0; i < sizeof(seed) / sizeof(seed[0]); i++){
        long fd;
        if (bfs_open(seed[i].name, BFS_O_RD) >= 0) continue;   /* already there */
        fd = bfs_open(seed[i].name, BFS_O_WR | BFS_O_CREAT | BFS_O_TRUNC);
        if (fd < 0) continue;
        bfs_write(fd, seed[i].body, seed[i].len);
        bfs_close(fd);
        serial_puts("[M5] planted ");
        serial_puts(seed[i].name);
        serial_puts("\r\n");
    }
    /* Wallpaper is no longer a BerryFS file -- it is a disk asset at
     * WALL_LBA written by mkimage.py (see png_load_disk). */
}

/* Repaint every place the terminal surface is visible: the Terminal window
 * itself, and the term widget of any Bui interface that declares one.  Those
 * are the only regions a line of shell output can change. */
static void redraw_term_areas(void){
    int i;
    for (i = 0; i < WIN_MAX; i++){
        const struct bui_node* tn;
        int cx, cy, cw, ch;
        if (!WIN_VISIBLE(&g_win[i])) continue;
        client_of(&g_win[i], &cx, &cy, &cw, &ch);
        if (g_win[i].kind == AK_TERM){
            redraw(cx - 2, cy - 2, cw + 4, ch + 4);
            continue;
        }
        if (!g_win[i].doc) continue;
        tn = bui_first(g_win[i].doc, BUI_TERM);
        if (!tn) continue;
        redraw(cx + tn->x - 2, cy + tn->y - 2, tn->w + 4, tn->h + 4);
    }
}

int desktop_canvas_w(void){ return CANVAS_W; }
int desktop_canvas_h(void){ return CANVAS_H; }

/* Return the canvas window's client rect, but only when the focused window
 * actually IS the canvas.  Any other window has no canvas at all, and
 * SYS_GFX_* must stay silent rather than paint over the desktop. */
int desktop_canvas(int* x, int* y, int* w, int* h){
    int i;
    if (!g_active || !g_canvas) return 0;
    i = win_focused();
    if (i < 0 || g_win[i].kind != AK_CANVAS) return 0;
    client_of(&g_win[i], x, y, w, h);
    if (*w <= 0 || *h <= 0) return 0;
    return 1;
}

/* Clip a canvas-local rectangle and paint it into the offscreen surface.
 * Nothing is drawn on screen here: the desktop blits the surface, which is
 * what lets the drawing survive a repaint (otherwise the very next frame --
 * a drag, or one line of shell output -- would wipe it). */
void desktop_canvas_fill(int x, int y, int w, int h, uint32_t color){
    int x0 = x, y0 = y, x1 = x + w, y1 = y + h, i, j;
    if (!g_canvas) return;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > CANVAS_W) x1 = CANVAS_W;
    if (y1 > CANVAS_H) y1 = CANVAS_H;
    if (x1 <= x0 || y1 <= y0) return;
    for (j = y0; j < y1; j++)
        for (i = x0; i < x1; i++)
            g_canvas[j * CANVAS_W + i] = color & 0x00FFFFFF;
    g_canvas_dirty = 1;
}

/* #33: nearest-neighbour scaled blit into the Canvas surface. */
void desktop_canvas_blit(const uint32_t* px, int pw, int ph,
                         int dx, int dy, int dw, int dh){
    int i, j;
    if (!g_canvas || !px || pw <= 0 || ph <= 0 || dw <= 0 || dh <= 0) return;
    for (j = 0; j < dh; j++){
        int sy = (j * ph) / dh;
        int y = dy + j;
        if (y < 0 || y >= CANVAS_H) continue;
        for (i = 0; i < dw; i++){
            int sx = (i * pw) / dw;
            int x = dx + i;
            if (x < 0 || x >= CANVAS_W) continue;
            g_canvas[y * CANVAS_W + x] = px[sy * pw + sx] & 0x00FFFFFF;
        }
    }
    g_canvas_dirty = 1;
}

/* #31: UTF-8 decode (mirrors bui.c; kept local because the canvas is an
 * offscreen buffer and cannot use bui's framebuffer clip). */
static unsigned int canvas_utf8(const char** sp){
    const unsigned char* p = (const unsigned char*)*sp;
    unsigned int cp; int n, i;
    if (*p < 0x80){ *sp = (const char*)(p + 1); return *p; }
    if ((*p & 0xE0) == 0xC0){ n = 1; cp = *p & 0x1F; }
    else if ((*p & 0xF0) == 0xE0){ n = 2; cp = *p & 0x0F; }
    else { *sp = (const char*)(p + 1); return 0xFFFD; }
    for (i = 1; i <= n; i++)
        if ((p[i] & 0xC0) != 0x80){ *sp = (const char*)(p + 1); return 0xFFFD; }
    for (i = 1; i <= n; i++) cp = (cp << 6) | (p[i] & 0x3F);
    *sp = (const char*)(p + n + 1);
    return cp;
}
void desktop_canvas_text(int x, int y, uint32_t fg, uint32_t bg, const char* s){
    extern const uint8_t font8x8[95 * 8];
    int scale = 2, cx = x;
    if (!g_canvas) return;
    while (s && *s){
        const char* p = s;
        unsigned int cp = canvas_utf8(&p);
        int gi, ry, rx;
        const unsigned char* cjk = 0;
        uint8_t rowbits;
        if (cp >= 0x80 && cjk_glyph(cp, &cjk)){
            for (ry = 0; ry < 12; ry++){
                unsigned int bits = ((unsigned int)cjk[ry * 2] << 8) | cjk[ry * 2 + 1];
                for (rx = 0; rx < 12; rx++){
                    if (!(bits & (1u << (11 - rx)))) continue;
                    { int px = cx + rx * scale, py = y + ry * scale, sx, sy;
                      if (px < 0 || py < 0 || px + scale > CANVAS_W || py + scale > CANVAS_H) continue;
                      for (sy = 0; sy < scale; sy++)
                          for (sx = 0; sx < scale; sx++)
                              g_canvas[(py + sy) * CANVAS_W + (px + sx)] = fg & 0x00FFFFFF;
                    }
                }
            }
            cx += 13 * scale; s = p; continue;
        }
        { char c = (cp >= 0x80) ? '?' : (char)cp;
          if (c < 32 || c > 126) c = '?';
          gi = c - 32;
          for (ry = 0; ry < 8; ry++){
              rowbits = font8x8[gi * 8 + ry];
              for (rx = 0; rx < 8; rx++){
                  int on = (rowbits & (0x80 >> rx)) != 0;
                  int px = cx + rx * scale, py = y + ry * scale;
                  int sx, sy;
                  if (px < 0 || py < 0 || px + scale > CANVAS_W || py + scale > CANVAS_H)
                      continue;
                  for (sy = 0; sy < scale; sy++)
                      for (sx = 0; sx < scale; sx++)
                          g_canvas[(py + sy) * CANVAS_W + (px + sx)] = on ? fg : bg;
              }
          }
          cx += 9 * scale;
        }
        s = p;
    }
    g_canvas_dirty = 1;
}

void desktop_canvas_clear(uint32_t color){
    int i;
    if (!g_canvas) return;
    for (i = 0; i < CANVAS_W * CANVAS_H; i++) g_canvas[i] = color & 0x00FFFFFF;
    g_canvas_dirty = 1;
}

/* Runtime theme change from the settings panel: buf is a full Bui theme line
 * like "theme accent #6CA8FF".  Reusing bui_parse_line() means every theme key
 * desktop.bui supports is also settable live. */
static int theme_set_line(const char* line){
    if (!line || line[0] != 't') return -1;
    if (bui_parse_line(&g_desk, line) != 0) return -1;
    serial_puts("[SET] "); serial_puts(line); serial_puts("\r\n");
    g_full_dirty = 1;
    return 0;
}

/* #38: serialize the live theme into 8 Bui lines for `theme save`. */
static int theme_get_text(char* buf, unsigned long n){
    static const char* keys[8] = {
        "wall", "panel", "ink", "accent",
        "termfg", "termbg", "face", "facehi"
    };
    uint32_t vals[8];
    unsigned long p = 0;
    int i, k;
    vals[0] = g_desk.th.wall;  vals[1] = g_desk.th.panel;
    vals[2] = g_desk.th.ink;   vals[3] = g_desk.th.accent;
    vals[4] = g_desk.th.term_fg; vals[5] = g_desk.th.term_bg;
    vals[6] = g_desk.th.face;  vals[7] = g_desk.th.face_hi;
    for (i = 0; i < 8; i++){
        const char* s = "theme ";
        while (*s && p + 1 < n) buf[p++] = *s++;
        s = keys[i];
        while (*s && p + 1 < n) buf[p++] = *s++;
        if (p + 1 < n) buf[p++] = ' ';
        if (p + 1 < n) buf[p++] = '#';
        for (k = 20; k >= 0; k -= 4){     /* 24-bit colour -> 6 hex digits */
            if (p + 1 < n)
                buf[p++] = "0123456789ABCDEF"[(vals[i] >> k) & 0xF];
        }
        if (p + 2 < n){ buf[p++] = '\r'; buf[p++] = '\n'; }
    }
    if (p < n) buf[p] = 0;
    return (int)p;
}

/* Reload the on-disk wallpaper and re-prescale it (settings: "refresh"). */
static int wallpaper_reload(void){
    if (g_wall_scaled){ kfree(g_wall_scaled); g_wall_scaled = 0; }
    g_wall_sw = g_wall_sh = 0;
    wallpaper_load();                 /* logs + prescales on success */
    g_full_dirty = 1;
    return 0;
}

long desktop_ctl(int op, char* buf, unsigned long n){
    long r = -1;
    int i, k, open = 0;
    unsigned long p = 0;

    if (!g_active) return -1;
    /* Only OPEN needs the caller's buffer; CLOSE and LIST have their own. */
    if (op == DESK_CTL_OPEN && !buf) return -1;
    if (op == DESK_CTL_NEWWIN && !buf) return -1;
    if (op == DESK_CTL_LIST && (!buf || n < 16)) return -1;
    if (op == DESK_CTL_THEME && !buf) return -1;
    if (op == DESK_CTL_THEME_GET && (!buf || n < 16)) return -1;

    cli();                     /* stop the desktop task from seeing half a change */
    if (op == DESK_CTL_SETUP){
        r = (long)win_open_name("安装器");
    } else if (op == DESK_CTL_OPEN){
        r = (long)win_open_name(buf);
    } else if (op == DESK_CTL_NEWWIN){
        for (i = 0; i < g_napp; i++)
            if (ieq(g_app[i].name, buf)){ r = win_open_app_ex(i, 1); break; }
    } else if (op == DESK_CTL_CLOSE){
        k = win_focused();
        if (k >= 0){ win_close(k); r = 0; }
    } else if (op == DESK_CTL_SLIDE && buf){
        { int v = 0, j;
          for (j = 0; buf[j] >= '0' && buf[j] <= '9'; j++) v = v * 10 + (buf[j] - '0');
          if (v > 3600) v = 3600;
          g_slide_secs = v; g_slide_idx = 0;
          g_slide_next = timer_ticks() + (uint64_t)v * 100;
          if (v > 0) wallpaper_load_slot(0);
          r = 0;
          serial_puts("[SLIDE] interval "); serial_hex((uint64_t)v); serial_puts("s\r\n"); }
    } else if (op == DESK_CTL_SS && buf){
        { int v = 0, i;
          for (i = 0; buf[i] >= '0' && buf[i] <= '9'; i++) v = v * 10 + (buf[i] - '0');
          if (v > 3600) v = 3600;
          g_ss_secs = v; g_ss_idle = timer_ticks(); g_ss_on = 0; r = 0;
          serial_puts("[SS] set "); serial_hex((uint64_t)v); serial_puts("s\r\n"); }
    } else if (op == DESK_CTL_ALPHA && buf){
        { int v = 0, j;
          for (j = 0; buf[j] >= '0' && buf[j] <= '9'; j++) v = v * 10 + (buf[j] - '0');
          if (v < 20) v = 20; if (v > 255) v = 255;
          k = win_focused();
          if (k >= 0){ g_win[k].alpha = v; g_full_dirty = 1; r = 0; } }
    } else if (op == DESK_CTL_TALPHA && buf){
        { int v = 0, j;
          for (j = 0; buf[j] >= '0' && buf[j] <= '9'; j++) v = v * 10 + (buf[j] - '0');
          if (v < 20) v = 20; if (v > 255) v = 255;
          g_term_alpha = v; g_full_dirty = 1; r = 0; }
    } else if (op == DESK_CTL_ANIM){
        k = win_focused();
        if (k >= 0){ g_win[k].anim = 0; g_full_dirty = 1; r = 0; }
    } else if (op == DESK_CTL_SCALE && buf){
        { int v = 0, j;
          for (j = 0; buf[j] >= '0' && buf[j] <= '9'; j++) v = v * 10 + (buf[j] - '0');
          if (v < 1) v = 1; if (v > 4) v = 4;
          TEXT_SCALE = CELL_SCALE = v; g_full_dirty = 1; r = 0; }
    } else if (op == DESK_CTL_TILE){
        { int lay = (buf && buf[0]) ? buf[0] : 'c';
          if (lay != 'c' && lay != 'v' && lay != 'g' && lay != 'm') lay = 'c';
          win_tile(lay); r = 0; }
    } else if (op == DESK_CTL_WS && buf){
        k = (int)(buf[0] - '1');                /* "1".."3" */
        if (k >= 0 && k < WS_MAX){
            if (k != g_ws){ g_ws = k; g_full_dirty = 1; }
            r = 0;
        }
    } else if (op == DESK_CTL_THEME){
        r = theme_set_line(buf);
    } else if (op == DESK_CTL_THEME_GET){
        r = theme_get_text(buf, n);
    } else if (op == DESK_CTL_WALL){
        r = wallpaper_reload();
    } else if (op == DESK_CTL_LIST){
        #define PUT(s) do { const char* _s = (s); while (*_s && p < n - 1) buf[p++] = *_s++; } while (0)
        #define PUTN(v) do { char _nb[16]; u64_str(_nb, sizeof(_nb), (uint64_t)(v)); PUT(_nb); } while (0)
        for (k = 0; k < WIN_MAX; k++) if (WIN_VISIBLE(&g_win[k])) open++;
        PUT("workspace "); PUTN(g_ws + 1); PUT("/"); PUTN(WS_MAX); PUT("\r\n");
        if (!open) PUT("no windows open\r\n");
        else {
            PUT("windows (");
            PUTN(open);
            PUT(" open, topmost first):\r\n");
            for (k = WIN_MAX - 1; k >= 0; k--){
                if (!WIN_VISIBLE(&g_win[k])) continue;
                PUT("  ");
                PUT(k == win_focused() ? "* " : "  ");
                PUT(g_win[k].title ? g_win[k].title : "window");
                PUT("  ");
                PUTN(g_win[k].x); PUT(",");
                PUTN(g_win[k].y); PUT("  ");
                PUTN(g_win[k].w); PUT("x");
                PUTN(g_win[k].h); PUT("\r\n");
            }
        }
        PUT("applications (pane open <name>):\r\n  ");
        for (k = 0; k < g_napp; k++){
            PUT(g_app[k].name);
            if (k + 1 < g_napp) PUT(", ");
        }
        PUT("\r\n");
        buf[p] = 0;
        r = (long)p;
        #undef PUT
        #undef PUTN
    }
    /* A listing changes nothing on screen; window/workspace changes repaint. */
    if (op == DESK_CTL_OPEN || op == DESK_CTL_CLOSE ||
        op == DESK_CTL_NEWWIN ||
        op == DESK_CTL_TILE || op == DESK_CTL_WS) g_full_dirty = 1;
    sti();
    return r;
}

void desktop_task(void* arg){
    int mx, my, but, down;
    (void)arg;
    if (!g_fb.vbase) return;

    load_desktop_file();
    bui_doc_init(&g_about);
    if (bui_parse(&g_about, BUI_ABOUT) != 0) serial_puts("[M5] builtin About: bad line\r\n");
    bui_doc_init(&g_demo);
    if (bui_parse(&g_demo, BUI_DEMO) != 0) serial_puts("[M5] builtin Bui demo: bad line\r\n");
    g_bde_ok = (bde_load(&g_bde) == 0);   /* packed binary desktop definition */
    apps_build();

    /* Installer build opens straight into the setup wizard; a normal boot
     * opens the Terminal. */
    if (g_installer_build){
        win_open_name("安装器");
        serial_puts("[SETUP] pure installer screen\r\n");
    } else {
        win_open_app(0);
    }

    mx = scr_w() / 2;
    my = scr_h() / 2;
    mouse_set_xy(mx, my);
    g_mx = mx; g_my = my;
    g_last_sec = timer_ticks() / 100;
    g_tcon_seen = tcon_seq();

    g_full_dirty = 1;
    redraw(0, 0, scr_w(), scr_h());
    cursor_paint(mx, my);
    g_full_dirty = 0;

    for (;;){
        int moved = 0;
        int full, term, bar, canvas, drw, drx = 0, dry = 0, drh = 0;

        /* #1.0 BUPZ: poll for a pending update and run its reboot countdown. */
        update_overlay_poll();

        /* Advance the visible installation steps. */
        if (g_su_phase == 1 && g_su_progress < 5){
            int step = (int)((timer_ticks() - g_su_start_tick) / 40);
            if (step > 5) step = 5;
            if (step != g_su_progress){
                g_su_progress = step;
                if (step == 5){
                    copy_n(g_su_status, g_su_ok ? "安装完成。请点击下方重启系统。"
                                               : "安装失败，请检查目标磁盘。",
                           sizeof(g_su_status));
                    serial_puts("[SETUP] progress complete, reboot ready=");
                    serial_hex((uint64_t)g_su_ok); serial_puts("\r\n");
                }
                g_full_dirty = 1;
            }
        }

        mouse_get_xy(&mx, &my);
        but = mouse_get_buttons();
        down = but & 1;

        if (mx < 0) mx = 0;
        if (my < 0) my = 0;
        if (mx > scr_w() - CURSOR_SZ) mx = scr_w() - CURSOR_SZ;
        if (my > scr_h() - CURSOR_SZ) my = scr_h() - CURSOR_SZ;
        if (mx != g_mx || my != g_my){ g_mx = mx; g_my = my; moved = 1; }

        /* #05: icon drag threshold.  Only armed after a press on an icon. */
        if (g_icon_drag >= 0 && down){
            int ddx = mx - g_icon_dsx, ddy = my - g_icon_dsy;
            if (ddx < 0) ddx = -ddx;
            if (ddy < 0) ddy = -ddy;
            if (ddx > 8 || ddy > 8) g_icon_drag_active = 1;
        }

        if ((but & 2) && !(g_down_prev & 2)){     /* #06: right button down */
            /* VMware can report several right-button down edges in a row;
             * without a debounce the menu is drawn at every cursor position
             * and its old copies accumulate all over the desktop. */
            uint64_t now = timer_ticks();
            if (now - g_menu_toggle_tick >= 20){
                g_menu_toggle_tick = now;
                g_menu_on = !g_menu_on;
                if (g_menu_on){ g_menu_x = mx; g_menu_y = my; }
                g_full_dirty = 1;          /* erase the old menu on the next frame */
                serial_puts(g_menu_on ? "[MENU] open\r\n" : "[MENU] close\r\n");
            }
        } else if (down && !(g_down_prev & 1)){
            if (g_upd_active){                 /* modal update dialog owns clicks */
                update_overlay_click(mx, my);
            } else if (g_menu_on){
                int it = ctx_menu_hit(mx, my);
                g_menu_on = 0;
                if (it == 0){                   /* Open: restore/focus top or app */
                    int k = win_focused();
                    if (k >= 0 && g_win[k].minimized){ g_win[k].minimized = 0; }
                    else if (my < scr_h() - TASKBAR_H) press_window(mx, my);
                    serial_puts("[MENU] open\r\n");
                } else if (it == 1){            /* Close topmost */
                    int k = win_focused();
                    if (k >= 0) win_close(k);
                    serial_puts("[MENU] close\r\n");
                } else if (it == 2){            /* Properties */
                    serial_puts("[MENU] properties\r\n");
                }
            } else {
                if (my >= scr_h() - TASKBAR_H) press_taskbar(mx);
                else                           press_window(mx, my);
            }
        } else if (!down && (g_down_prev & 1)){
            if (g_icon_drag >= 0) press_desktop_end(mx, my);
            /* Button up.  A finished drag/resize needs no repaint of its own:
             * every step already repainted the union of the old and new
             * rectangles.  Repainting the whole screen here (as this used to)
             * costs ~40 ms per click and makes the desktop feel dead. */
            win_snap();                    /* #03: edge snap on drag release */
            g_drag = -1;
            if (g_resize >= 0 && g_resize < WIN_MAX && g_win[g_resize].used){
                char dim[40];
                serial_puts("[WM] resize ");
                serial_puts(g_win[g_resize].title ? g_win[g_resize].title : "window");
                serial_puts(" ");
                u64_str(dim, sizeof(dim), (uint64_t)g_win[g_resize].w);
                serial_puts(dim); serial_puts("x");
                u64_str(dim, sizeof(dim), (uint64_t)g_win[g_resize].h);
                serial_puts(dim); serial_puts("\r\n");
            }
            g_resize = -1;
        } else if (down && g_drag >= 0){
            do_drag(mx, my);
        } else if (down && g_resize >= 0){
            do_resize(mx, my);
        }
        g_down_prev = but;                  /* keep right/middle bit for #06 */

        /* Light up the button under the pointer. */
        {
            int f = win_focused();
            if (f >= 0 && g_win[f].doc){
                int cx, cy, cw, ch, hit;
                client_of(&g_win[f], &cx, &cy, &cw, &ch);
                hit = bui_pick(g_win[f].doc, cx, cy, mx, my);
                if (hit >= 0 && g_win[f].doc->node[hit].kind != BUI_BUTTON) hit = -1;
                if (hit != g_win[f].hot){ g_win[f].hot = hit; g_full_dirty = 1; }
            }
        }

        {
            uint64_t now = timer_ticks();
            if (tcon_seq() != g_tcon_seen){
                g_tcon_seen = tcon_seq(); g_term_dirty = 1;
                g_ss_idle = now;                       /* #12: keyboard activity */
            }
            if (now / 100 != g_last_sec){ g_last_sec = now / 100; g_bar_dirty = 1; }
            /* #08: advance open animations (5 steps per 100 ms -> 200 ms total). */
            { int a = 0, k;
              for (k = 0; k < WIN_MAX; k++)
                  if (g_win[k].used && g_win[k].anim < 100){
                      g_win[k].anim += 5; if (g_win[k].anim > 100) g_win[k].anim = 100;
                      a = 1;
                  }
              if (a) g_full_dirty = 1;
            }
            /* #34: advance the wallpaper slideshow. */
            if (g_slide_secs > 0 && !g_ss_on && now >= g_slide_next){
                g_slide_idx = (g_slide_idx + 1) % WALL_SLOTS;
                wallpaper_load_slot(g_slide_idx);
                g_slide_next = now + (uint64_t)g_slide_secs * 100;
                g_full_dirty = 1;
                serial_puts("[SLIDE] slot ");
                serial_hex((uint64_t)g_slide_idx); serial_puts("\r\n");
            }
            /* #12: repaint the lock UI when a key changed the PIN entry. */
            if (lock_is_active() && lock_consume_dirty()){
                lock_draw();
                g_full_dirty = 1;
            }
            /* #12: idle -> screensaver; any activity wakes it. */
            if (g_ss_secs > 0){
                if (moved || down) g_ss_idle = now;
                if (g_ss_on && !lock_is_active()){
                    if (now < g_ss_idle || now - g_ss_idle > (uint64_t)g_ss_secs * 100){
                        g_ss_on = 0; g_ss_idle = now; g_full_dirty = 1;
                        serial_puts("[SS] wake\r\n");
                    }
                } else if (!lock_is_active() && now - g_ss_idle > (uint64_t)g_ss_secs * 100){
                    g_ss_on = 1;
                    if (syscfg_has_password()){
                        lock_engage(); lock_draw();      /* #12: lock instead of plain saver */
                        serial_puts("[SS] locked\r\n");
                    } else {
                        screen_saver_draw();
                        serial_puts("[SS] idle\r\n");
                    }
                }
            }
        }

        /* Claim the pending work ATOMICALLY, before painting anything.
         *
         * Clearing the flags after the repaints instead (the obvious way)
         * silently loses updates: the shell can be scheduled in the middle of
         * a long repaint, open a window, raise the "full repaint" flag -- and
         * then the desktop finishes and clears it.  The new window then only
         * gets painted where some other repaint happened to overlap it, which
         * is exactly how a window ends up on screen with no taskbar button.
         * Claiming first means any change made while we paint sets the flag
         * again and is honoured on the next pass. */
        cli();
        full   = g_full_dirty;   g_full_dirty   = 0;
        term   = g_term_dirty;   g_term_dirty   = 0;
        bar    = g_bar_dirty;    g_bar_dirty    = 0;
        canvas = g_canvas_dirty; g_canvas_dirty = 0;
        drw    = g_drag_rw;      g_drag_rw      = 0;
        drx    = g_drag_rx;      dry            = g_drag_ry; drh = g_drag_rh;
        sti();

        if (g_ss_on){
            /* Saver owns the frame; ignore pending window repaints until wake. */
            continue;
        }
        if (full || term || bar || canvas || drw || moved){
            cursor_erase();

            if (full){
                redraw(0, 0, scr_w(), scr_h());
            } else {
                if (canvas){
                    int f = win_focused();
                    if (f >= 0){
                        int cx, cy, cw, ch;
                        client_of(&g_win[f], &cx, &cy, &cw, &ch);
                        redraw(cx, cy, cw, ch);
                    } else {
                        redraw(0, 0, scr_w(), scr_h());
                    }
                }
                if (bar)
                    redraw(0, scr_h() - TASKBAR_H, scr_w(), TASKBAR_H);
                if (term)
                    redraw_term_areas();
                if (drw)
                    redraw(drx, dry, drw, drh);
            }

            cursor_paint(mx, my);
        }
        if (g_menu_on && !g_ss_on) ctx_menu_draw();   /* #06: always on top */
        if (g_upd_active && !g_ss_on) update_overlay_draw();  /* #1.0 BUPZ: modal, topmost */
        if (!g_upd_active && !g_ss_on) ime_overlay_draw();   /* #32: pinyin candidates */

        hlt();
    }
}
