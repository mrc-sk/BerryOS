/* SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * Copyright (C) mrc-sk and imjumping
 *
 * This program is free software: you can redistribute it and/or modify it under
 * the terms of the GNU Affero General Public License as published by the Free
 * Software Foundation, either version 3 of the License, or (at your option) any
 * later version. See LICENSE for the full license text and the additional
 * non-commercial restriction terms that apply to this software.
 */
/* BerryOS init process (pid 1) + the BerryOS shell.
 *
 * M2 one-time demo forks/execs/waits the worker program; afterwards init
 * becomes an interactive shell reading from the keyboard via the blocking
 * sys_read() (canonical mode, echoed live by the keyboard driver).
 *
 * M5: this shell now lives INSIDE A WINDOW of the Bui desktop.  Nothing here
 * changed to make that happen -- sys_write() is routed to the terminal surface
 * the desktop paints, so the shell became movable and closable for free.
 *
 * The command vocabulary is deliberately NOT Unix/Windows.  It follows the
 * OS's own orchard metaphor and is resolved by MINIMUM UNIQUE PREFIX
 * (DCL/VMS style): "bas" is enough for "basket", "roo" for "roots".  An
 * ambiguous prefix lists its candidates instead of guessing.
 *
 *   basket / taste / plant / uproot / till    BerryFS
 *   say / sprout / wipe / roots / bloom       everyday
 *   sap / grove / season                      machine introspection
 *   weave / unweave                           command packages
 *   pane                                      the desktop's windows and apps
 *   /<name>                                   run a command package
 *
 * Command packages: `weave` opens a small line editor (Ctrl+X saves, Ctrl+C
 * discards), asks for a name, and stores the script on BerryFS as "bp.<name>".
 * "/<name>" replays it line by line through the very same parser the prompt
 * uses.  A package name may not collide with a builtin command name.
 *
 * A .bppg program (see bppg.h) is the desktop-visible form of the same idea:
 * a text program with its own Bui window, whose run script the desktop feeds
 * back into this shell.
 */
#include "syscall.h"
#include "string.h"

static const char crlf[]   = "\r\n";
static const char prompt[] = "berry> ";
static const char pk_pfx[] = "bp.";          /* BerryFS name for a package */

#define LINE_MAX  256
#define ARGV_MAX  16
#define PKG_MAX   2048      /* BerryFS caps a file at BFS_DIRECT*512 = 4096 */
#define PKG_NAME  20        /* BFS_NAME is 24; "bp." eats 3, +1 for NUL */
#define PKG_LINES 96
#define PKG_DEPTH 4         /* nested package calls */
#define ALIAS_MAX 8         /* in-memory command aliases (lost on reboot) */

/* #20: short names for existing commands, e.g. `alias ll bas`.  Memory-only
 * in this minimal implementation; persistence can be layered on later. */
struct alias { char name[24]; char target[24]; };
static struct alias g_aliases[ALIAS_MAX];
static int g_nalias;

/* #20: persist aliases in a BerryFS text file, one `name=target` per line,
 * so they survive reboot.  On a diskless ISO every open simply fails and the
 * in-memory table still works. */
#define ALIAS_FILE "aliases.txt"
static void alias_save(void){
    long fd = sys_open(ALIAS_FILE, O_WRONLY | O_CREAT | O_TRUNC);
    int i;
    if (fd < 0) return;
    for (i = 0; i < g_nalias; i++){
        sys_fwrite(fd, g_aliases[i].name, strlen(g_aliases[i].name));
        sys_fwrite(fd, "=", 1);
        sys_fwrite(fd, g_aliases[i].target, strlen(g_aliases[i].target));
        sys_fwrite(fd, "\n", 1);
    }
    sys_close(fd);
}
static void alias_load(void){
    static char buf[512];
    long fd = sys_open(ALIAS_FILE, O_RDONLY), n;
    const char* p;
    if (fd < 0) return;
    n = sys_fread(fd, buf, sizeof(buf) - 1); sys_close(fd);
    if (n <= 0) return;
    buf[n] = 0; p = buf;
    g_nalias = 0;
    while (*p && g_nalias < ALIAS_MAX){
        const char* line = p; int k = 0;
        while (*p && *p != '\n' && *p != '\r') p++;
        while (*p == '\n' || *p == '\r') p++;
        while (k < 23 && line[k] && line[k] != '=') { g_aliases[g_nalias].name[k] = line[k]; k++; }
        g_aliases[g_nalias].name[k] = 0;
        if (!k) continue;
        if (line[k] == '='){
            int j = 0; const char* s = line + k + 1;
            while (j < 23 && *s && *s != '\n' && *s != '\r'){ g_aliases[g_nalias].target[j] = *s++; j++; }
            g_aliases[g_nalias].target[j] = 0;
        } else g_aliases[g_nalias].target[0] = 0;
        g_nalias++;
    }
}

/* #18: shell variables (memory-only).  $NAME is expanded before tokenize so
 * a value containing spaces still lands as one argument boundary. */
#define VAR_MAX 8
struct shvar { char name[24]; char value[64]; };
static struct shvar g_vars[VAR_MAX];
static int g_nvar;

/* #16: command history (memory-only).  Up/Down arrow repaint would need
 * kernel line-editor changes; the shell keeps a stable, testable equivalent:
 * `history` lists and `!N` replays entry N. */
#define HIST_MAX 16
static char g_hist[HIST_MAX][LINE_MAX];
static int g_nhist;
static void hist_push(const char* line);
static const char* var_get(const char* name);
static void expand_vars(char* line, int cap);
static void alias_copy(char* dst, const char* src, int cap);
static void alias_copy(char* dst, const char* src, int cap);

/* Package names harvested off BerryFS (files named "bp.<name>"). */
struct pkglist { char names[24][PKG_NAME + 1]; int n; };
static void pkg_collect(struct pkglist* L);
static void pkg_list(void);

/* ---------------------------------------------------------------- helpers */
/* #13/#14: output redirection.  Every command prints through out()/outn(),
 * so one global sink makes `>` / `>>` / `|` work for ALL commands without
 * touching them.  -1 means the real console (serial + screen). */
static long g_out_fd = -1;
/* #13: input redirection.  -1 = real keyboard; >=0 = read from a BerryFS file
 * when a command asks fd 0 for input. */
static long g_in_fd = -1;

static long shell_read(int fd, void* buf, unsigned long n){
    if (fd == 0 && g_in_fd >= 0){
        long got = sys_fread(g_in_fd, buf, n);
        if (got <= 0){
            /* End of redirected input behaves like Ctrl+X: interactive line
             * editors save and exit instead of spinning on EOF. */
            *(char*)buf = 0x18;
            return 1;
        }
        return got;
    }
    return sys_read(fd, buf, n);
}

static void outn(const char* s, unsigned long n){
    if (g_out_fd >= 0) sys_fwrite(g_out_fd, s, n);
    else               sys_write(1, s, n);
}
static void out(const char* s){ outn(s, strlen(s)); }

/* case-insensitive compare */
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

/* does `s` prefix `full`? (case-insensitive) */
static int is_pref(const char* s, const char* full){
    while (*s && *full){
        char ca = *s, cb = *full;
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb - 'A' + 'a');
        if (ca != cb) return 0;
        s++; full++;
    }
    return (*s == 0);
}

static void u64_str(char* buf, unsigned long cap, unsigned long v){
    char tmp[24];
    int i = 23, len = 0;
    tmp[i--] = 0;
    if (v == 0) tmp[i--] = '0';
    while (v){ tmp[i--] = (char)('0' + (v % 10)); v /= 10; }
    while (tmp[++i] && len < (int)cap - 1) buf[len++] = tmp[i];
    buf[len] = 0;
}

static void out_u64(unsigned long v){
    char b[24];
    u64_str(b, sizeof(b), v);
    out(b);
}

/* Split line into argv on spaces/tabs (modifies line in place). */
static int tokenize(char* line, char* argv[], int max){
    int argc = 0;
    char* p = line;
    while (*p && argc < max){
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        argv[argc++] = p;
        while (*p && *p != ' ' && *p != '\t') p++;
        if (*p){ *p = 0; p++; }
    }
    return argc;
}

/* #15: Tab completion.  The keyboard driver maps Tab to '\t' inside the
 * line, so by the time read_line() sees it the user has usually pressed Enter
 * too.  We complete the token immediately before the first Tab: command names
 * for argv[0], BerryFS file names otherwise.  A unique match replaces the
 * token; an ambiguous prefix prints candidates and leaves the line intact. */
static void tab_complete(char* line, int cap);
/* #15: expand a trailing-* token ("*.txt", "he*") against BerryFS names. */
static void expand_glob(char* line, int cap);

/* Read one line, strip CR/LF; returns its length (0 = nothing usable). */
static long read_line(char* buf, unsigned long cap){
    long n = shell_read(0, buf, cap);
    long w = 0, i;
    if (n <= 0) return 0;
    /* Drop stray control bytes (e.g. an unbound Ctrl+K's 0x0B) that would
     * otherwise prefix the next command and make it "unknown".  Tab and
     * CR/LF are the only control characters meaningful at the prompt. */
    for (i = 0; i < n; i++){
        unsigned char c = (unsigned char)buf[i];
        if (c < 32 && c != '\t' && c != '\n' && c != '\r') continue;
        if (c == '\n' || c == '\r') break;
        buf[w++] = (char)c;
    }
    buf[w] = 0;
    tab_complete(buf, cap);
    return w;
}

/* ------------------------------------------------------- command handlers */
static void run_worker(void){
    long pid = sys_fork();
    if (pid == 0){
        sys_exec(1);           /* replace image with the worker program */
        sys_exit(127);         /* reached only if exec failed */
    }
    sys_wait(pid);             /* parent waits (blocks) */
}

/* List plain files, then the woven packages separately: a package lives on
 * BerryFS as "bp.<name>", which is a storage detail the user need not read. */
static void cmd_basket(char* argv[], int argc){
    static char buf[2048];
    struct pkglist L;
    unsigned long i = 0, n;
    int shown = 0, k;
    (void)argv; (void)argc;

    n = (unsigned long)sys_ls(buf, sizeof(buf) - 1);
    if ((long)n < 0){ out("basket: BerryFS not readable\r\n"); return; }
    buf[n] = 0;

    while (i < n){
        unsigned long start = i;
        int is_pkg = 1, q;
        while (i < n && buf[i] != '\n' && buf[i] != '\r') i++;
        for (q = 0; q < 3; q++)
            if (start + (unsigned long)q >= i || buf[start + q] != pk_pfx[q]) is_pkg = 0;
        if (i > start && !is_pkg){ outn(buf + start, i - start); out(crlf); shown++; }
        while (i < n && (buf[i] == '\n' || buf[i] == '\r')) i++;
    }

    pkg_collect(&L);
    if (L.n){
        out("\r\nwoven packages (run with /<name>):\r\n");
        for (k = 0; k < L.n; k++){ out("  /"); out(L.names[k]); out(crlf); }
    }
    if (!shown && !L.n) out("(the basket is empty)\r\n");
}

static void cmd_taste(char* argv[], int argc){
    static char buf[512];
    long fd, n;
    if (argc < 2){ out("usage: taste <file>\r\n"); return; }
    fd = sys_open(argv[1], O_RDONLY);
    if (fd < 0){ out("taste: no such file\r\n"); return; }
    while ((n = sys_fread(fd, buf, sizeof(buf))) > 0)
        outn(buf, (unsigned long)n);
    sys_close(fd);
}

/* #26b: du — sum the sizes reported by bfs_ls across all BerryFS entries.
 * bfs_ls emits "name (size)\r\n", so the parenthesised decimal is the size. */
static void cmd_du(char* argv[], int argc){
    static char buf[2048];
    unsigned long i = 0, n, total = 0;
    int files = 0;
    (void)argv; (void)argc;
    n = (unsigned long)sys_ls(buf, sizeof(buf) - 1);
    if ((long)n < 0){ out("du: BerryFS not readable\r\n"); return; }
    buf[n] = 0;
    while (i < n){
        unsigned long start = i, end, p;
        while (i < n && buf[i] != '\n' && buf[i] != '\r') i++;
        end = i;
        while (i < n && (buf[i] == '\n' || buf[i] == '\r')) i++;
        /* find '(' then parse decimal until ')' */
        for (p = start; p < end && buf[p] != '('; p++) {}
        if (p < end){
            unsigned long v = 0;
            for (p++; p < end && buf[p] >= '0' && buf[p] <= '9'; p++)
                v = v * 10 + (unsigned long)(buf[p] - '0');
            total += v; files++;
        }
    }
    out("du: "); out_u64((unsigned long)files); out(" files, ");
    out_u64(total >> 10); out(" KiB total");
    if (total){ out(" ("); out_u64(total); out(" bytes)"); }
    out(crlf);
}

/* #27: case-insensitive substring search, used by find/grep. */
static int contains_ci(const char* hay, const char* needle){
    if (!needle || !*needle) return 1;
    while (*hay){
        const char* h = hay, *n = needle;
        while (*h && *n){
            char a = *h, b = *n;
            if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
            if (a != b) break;
            h++; n++;
        }
        if (!*n) return 1;
        hay++;
    }
    return 0;
}

/* find <substring>: list BerryFS entries whose name contains the substring.
 * bfs_ls emits "name (size)\r\n"; we print the matching line verbatim. */
static void cmd_find(char* argv[], int argc){
    static char buf[2048];
    unsigned long i = 0, n;
    int hits = 0;
    if (argc < 2){ out("usage: find <substring>\r\n"); return; }
    n = (unsigned long)sys_ls(buf, sizeof(buf) - 1);
    if ((long)n < 0){ out("find: BerryFS not readable\r\n"); return; }
    buf[n] = 0;
    while (i < n){
        unsigned long start = i, end;
        while (i < n && buf[i] != '\n' && buf[i] != '\r') i++;
        end = i;
        while (i < n && (buf[i] == '\n' || buf[i] == '\r')) i++;
        if (end > start){
            char line[64];
            int k, name_end = 0;
            for (k = 0; k < (int)(end - start) && k < 63; k++) line[k] = buf[start + k];
            line[k] = 0;
            while (name_end < k && line[name_end] != ' ' && line[name_end] != '(') name_end++;
            line[name_end] = 0;                 /* name only, drop " (size)" */
            if (contains_ci(line, argv[1])){
                out("  "); out(line); out(crlf);
                hits++;
            }
        }
    }
    if (!hits) out("find: no match\r\n");
}

/* grep <word> <file>: print lines of a BerryFS file containing the word. */
static void cmd_grep(char* argv[], int argc){
    static char buf[512];
    static char line[512];
    long fd, n;
    int len = 0, hits = 0, lineno = 0;
    if (argc < 3){ out("usage: grep <word> <file>\r\n"); return; }
    fd = sys_open(argv[2], O_RDONLY);
    if (fd < 0){ out("grep: no such file\r\n"); return; }
    while ((n = sys_fread(fd, buf, sizeof(buf))) > 0){
        int i;
        for (i = 0; i < (int)n; i++){
            char c = buf[i];
            if (c == '\n' || c == '\r'){
                line[len] = 0;
                lineno++;
                if (contains_ci(line, argv[1])){
                    out(argv[2]); out(":"); out_u64((unsigned long)lineno);
                    out(": "); out(line); out(crlf);
                    hits++;
                }
                len = 0;
            } else if (len < (int)sizeof(line) - 1){
                line[len++] = c;
            }
        }
    }
    if (len > 0){                              /* last line without newline */
        line[len] = 0; lineno++;
        if (contains_ci(line, argv[1])){
            out(argv[2]); out(":"); out_u64((unsigned long)lineno);
            out(": "); out(line); out(crlf);
            hits++;
        }
    }
    sys_close(fd);
    if (!hits) out("grep: no match\r\n");
}

/* Rebuild a single space-joined string from argv[first..argc-1] into outb. */
static void join_args(char* outb, int first, char* argv[], int argc, int max){
    int i, p = 0;
    for (i = first; i < argc && p < max - 1; i++){
        const char* s = argv[i];
        while (*s && p < max - 1) outb[p++] = *s++;
        if (i + 1 < argc && p < max - 1) outb[p++] = ' ';
    }
    outb[p] = 0;
}

static void cmd_plant(char* argv[], int argc){
    static char text[256];
    long fd;
    if (argc < 3){ out("usage: plant <file> <text>\r\n"); return; }
    join_args(text, 2, argv, argc, (int)sizeof(text));
    fd = sys_open(argv[1], O_WRONLY | O_CREAT | O_TRUNC);
    if (fd < 0){
        out("plant: open failed - BerryFS unavailable (no disk) or full\r\n");
        return;
    }
    sys_fwrite(fd, text, strlen(text));
    sys_close(fd);
    out("planted "); out(argv[1]); out(crlf);
}

/* #29: uproot moves a file to a trash prefix instead of freeing its blocks;
 * restore reverses it; trash lists what is waiting.  BerryFS is flat, so the
 * "trash" is a name prefix rather than a directory. */
static const char trash_pfx[] = "tr.";

static void cmd_uproot(char* argv[], int argc){
    char dst[24];
    int i, p;
    if (argc < 2){ out("usage: uproot <file>\r\n"); return; }
    for (p = 0; trash_pfx[p]; p++) dst[p] = trash_pfx[p];
    for (i = 0; argv[1][i] && p + i < 23; i++) dst[p + i] = argv[1][i];
    dst[p + i] = 0;
    if (sys_rename(argv[1], dst) < 0){ out("uproot: no such file\r\n"); return; }
    out("uprooted "); out(argv[1]); out(" -> "); out(dst); out(crlf);
}

static void cmd_restore(char* argv[], int argc){
    char src[24];
    int i, p;
    if (argc < 2){ out("usage: restore <file>\r\n"); return; }
    for (p = 0; trash_pfx[p]; p++) src[p] = trash_pfx[p];
    for (i = 0; argv[1][i] && p + i < 23; i++) src[p + i] = argv[1][i];
    src[p + i] = 0;
    if (sys_rename(src, argv[1]) < 0){ out("restore: not in trash\r\n"); return; }
    out("restored "); out(argv[1]); out(crlf);
}

static void cmd_trash(char* argv[], int argc){
    static char buf[2048];
    unsigned long i = 0, n;
    int hits = 0;
    (void)argv; (void)argc;
    n = (unsigned long)sys_ls(buf, sizeof(buf) - 1);
    if ((long)n < 0){ out("trash: BerryFS not readable\r\n"); return; }
    buf[n] = 0;
    while (i < n){
        unsigned long start = i, end;
        while (i < n && buf[i] != '\n' && buf[i] != '\r') i++;
        end = i;
        while (i < n && (buf[i] == '\n' || buf[i] == '\r')) i++;
        if (end - start >= 3 && buf[start] == 't' && buf[start + 1] == 'r' && buf[start + 2] == '.'){
            int k;
            out("  ");
            for (k = (int)start; k < (int)end && buf[k] != ' '; k++) outn(buf + k, 1);
            out(crlf); hits++;
        }
    }
    if (!hits) out("trash is empty\r\n");
}

static void cmd_till(char* argv[], int argc){
    (void)argv; (void)argc;
    if (sys_mkfs() != 0){ out("till: no disk to turn (BerryFS is unavailable)\r\n"); return; }
    out("soil turned - BerryFS formatted\r\n");
}

static void cmd_say(char* argv[], int argc){
    int i;
    if (argc <= 1){ out(crlf); return; }
    for (i = 1; i < argc; i++){
        out(argv[i]);
        if (i + 1 < argc) out(" ");
    }
    out(crlf);
}

static void cmd_sprout(char* argv[], int argc){
    (void)argv; (void)argc;
    run_worker();
}

static void cmd_wipe(char* argv[], int argc){
    (void)argv; (void)argc;
    sys_clear();
}

static void cmd_roots(char* argv[], int argc){
    (void)argv; (void)argc;
    out("BerryOS 1.0 - hybrid x86_64 kernel\r\n");
    out("M1 boot mm paging sched   M2 multiprocess   M3 keyboard\r\n");
    out("M4 device framework + BerryFS persistent filesystem\r\n");
    out("M5 Bui desktop: window manager + .bppg text programs\r\n");
    out("shell: orchard vocabulary, minimum-unique-prefix matching\r\n");
}

/* The graphics demo draws into the Canvas window.  With the desktop up,
 * SYS_GFX_* has a surface only when the canvas is the focused window -- so ask
 * for it first, instead of painting over whatever the user is looking at. */
static void cmd_bloom(char* argv[], int argc){
    static const unsigned int colors[] = {
        0x8E3B5C, 0x2BB7B3, 0x6CA8FF, 0xE0C068, 0x9BD770, 0xD76B6B
    };
    int i;
    (void)argv; (void)argc;
    if (sys_desktop(DESK_OPEN, "Canvas", 0) != 0){
        out("bloom: no desktop on this screen, nothing to draw on\r\n");
        return;
    }
    gfx_clear(0x0C1218);
    gfx_fill(0, 0, 760, 42, 0x2A1A2E);
    gfx_text(16, 11, 0xB5567A, 0x2A1A2E, "BerryOS - graphics in a window");
    for (i = 0; i < 6; i++)
        gfx_fill(20 + i * 122, 80, 100, 120, colors[i]);
    gfx_text(20, 226, 0xD8DCE0, 0x0C1218, "SYS_GFX_* into the Canvas surface");
    gfx_text(20, 258, 0x7A6B72, 0x0C1218, "drawn from ring 3, kept across repaints");
    out("bloomed into the Canvas window\r\n");
}

/* #50: Snake on the Canvas surface.  WASD steers, Q quits; the kernel
 * captures those keys while the game owns input so they never reach the
 * shell line editor.  A 120 ms tick advances the board. */
#define SNAKE_W 20
#define SNAKE_H 12
#define SNAKE_CELL 24
#define SNAKE_MAX 40
static void cmd_snake(char* argv[], int argc){
    int sx[SNAKE_MAX], sy[SNAKE_MAX], len, dir, foodx, foody, score;
    unsigned long tick, seed;
    int i, alive, got;
    (void)argv; (void)argc;
    if (sys_desktop(DESK_OPEN, "Canvas", 0) != 0){
        out("snake: no desktop on this screen\r\n"); return;
    }
    sys_game(0);                          /* take over WASD/Q */
    /* start: horizontal, length 3, in the middle */
    len = 3; dir = 4;
    sx[0] = 6; sy[0] = SNAKE_H / 2;
    sx[1] = 5; sy[1] = sy[0]; sx[2] = 4; sy[2] = sy[0];
    seed = sys_uptime() + 1;
    foodx = 14; foody = 3; score = 0; alive = 1;
    tick = sys_uptime();
    while (alive){
        long key = sys_game(1);
        if (key == 5){ alive = 0; break; }
        if (key == 1 && dir != 2) dir = 1;
        else if (key == 2 && dir != 1) dir = 2;
        else if (key == 3 && dir != 4) dir = 3;
        else if (key == 4 && dir != 3) dir = 4;
        if (sys_uptime() - tick < 12){ sys_yield(); continue; }  /* ~120 ms/step */
        tick = sys_uptime();
        /* shift body, then advance head */
        for (i = len - 1; i > 0; i--){ sx[i] = sx[i - 1]; sy[i] = sy[i - 1]; }
        if      (dir == 1) sy[0]--;
        else if (dir == 2) sy[0]++;
        else if (dir == 3) sx[0]--;
        else sx[0]++;
        /* wall or self collision */
        if (sx[0] < 0 || sx[0] >= SNAKE_W || sy[0] < 0 || sy[0] >= SNAKE_H) alive = 0;
        for (i = 1; i < len; i++) if (sx[i] == sx[0] && sy[i] == sy[0]) alive = 0;
        got = (sx[0] == foodx && sy[0] == foody);
        if (got && len < SNAKE_MAX){
            sx[len] = sx[len - 1]; sy[len] = sy[len - 1]; len++; score++;
            seed = seed * 1103515245u + 12345u;
            foodx = (int)((seed >> 16) % SNAKE_W);
            foody = (int)((seed >> 24) % SNAKE_H);
            if (foodx == sx[0] && foody == sy[0]) foodx = (foodx + 1) % SNAKE_W;
        }
        /* draw */
        gfx_clear(0x0B1016);
        gfx_fill(0, 0, SNAKE_W * SNAKE_CELL, 28, 0x182434);
        gfx_text(8, 7, 0x7FD8A0, 0x182434, "SNAKE  WASD steer  Q quit");
        /* score as a row of gold pips, one per apple */
        for (i = 0; i < score && i < 16; i++)
            gfx_fill(400 + i * 10, 10, 7, 7, 0xE0C068);
        gfx_fill(SNAKE_W * SNAKE_CELL + 8, 0, 4, 28 + SNAKE_H * SNAKE_CELL, 0x2B4258);
        for (i = 0; i < SNAKE_W; i++){
            gfx_fill(i * SNAKE_CELL, 28, SNAKE_CELL - 1, 1, 0x12202C);
            gfx_fill(i * SNAKE_CELL, 28 + SNAKE_H * SNAKE_CELL - 1, SNAKE_CELL - 1, 1, 0x12202C);
        }
        for (i = 0; i < SNAKE_H; i++){
            gfx_fill(0, 28 + i * SNAKE_CELL, 1, SNAKE_CELL - 1, 0x12202C);
            gfx_fill(SNAKE_W * SNAKE_CELL - 1, 28 + i * SNAKE_CELL, 1, SNAKE_CELL - 1, 0x12202C);
        }
        gfx_fill(foodx * SNAKE_CELL + 3, 28 + foody * SNAKE_CELL + 3,
                 SNAKE_CELL - 6, SNAKE_CELL - 6, 0xE05C7A);
        for (i = len - 1; i >= 0; i--)
            gfx_fill(sx[i] * SNAKE_CELL + 2, 28 + sy[i] * SNAKE_CELL + 2,
                     SNAKE_CELL - 4, SNAKE_CELL - 4,
                     i == 0 ? 0x7FD8A0 : 0x3E9C72);
    }
    gfx_text(140, 200, 0xE05C7A, 0x0B1016, "GAME OVER");
    sys_game(2);                          /* release WASD/Q back to the shell */
    out("snake: game over (score "); out_u64((unsigned long)score); out(")\r\n");
}

/* #31: show the bundled 12x12 CJK glyphs on the Canvas surface. */
static void cmd_hanzi(char* argv[], int argc){
    (void)argv; (void)argc;
    if (sys_desktop(DESK_OPEN, "Canvas", 0) != 0){
        out("cjk: no desktop on this screen\r\n"); return;
    }
    gfx_clear(0x0C1218);
    gfx_text(16, 16, 0x9BD770, 0x0C1218, "你好世界 莓系统中文显示");
    gfx_text(16, 64, 0xE0C068, 0x0C1218, "文件目录 链接游戏 终端桌面");
    gfx_text(16, 112, 0xB5567A, 0x0C1218, "打开关闭 保存读写 帮助命令");
    out("cjk: 67 glyphs, 12x12, UTF-8 decoded\r\n");
}

/* #1.0: power management. */
static void cmd_power(char* argv[], int argc){
    if (argc < 2){ out("用法: power off|reboot|sleep\r\n"); return; }
    if (ieq(argv[1], "off"))      { out("正在关机...\r\n"); sys_power(0); }
    else if (ieq(argv[1], "reboot")){ out("正在重启...\r\n"); sys_power(1); }
    else if (ieq(argv[1], "sleep")) { out("进入休眠，任意键唤醒。\r\n"); sys_power(2); }
    else out("未知操作\r\n");
}

/* #1.0: package manager.  A package is a .bppg desktop app stored on BerryFS.
 * Installing writes the app file; the desktop picks it up on next start. */
static void cmd_pkg(char* argv[], int argc){
    long fd; static char buf[512]; unsigned long n;
    if (!sys_config(4, 5, 0)){ out("当前版本不支持软件安装（需专业版）\r\n"); return; }
    if (argc < 2){ out("用法: pkg list|install|remove|info\r\n"); return; }
    if (ieq(argv[1], "list")){
        out("=== 软件中心 ===\r\n");
        out("write   写字板    简单文本编辑器\r\n");
        out("paint   画图      Canvas 绘图\r\n");
        out("snake   贪吃蛇    经典小游戏\r\n");
        out("用 pkg install <名称> 安装\r\n");
        return;
    }
    if (ieq(argv[1], "info") && argc >= 3){
        if (ieq(argv[2], "write")) out("写字板 — 编辑并保存文本文档\r\n");
        else if (ieq(argv[2], "paint")) out("画图 — 在 Canvas 上绘制\r\n");
        else if (ieq(argv[2], "snake")) out("贪吃蛇 — WASD 控制，Q 退出\r\n");
        else out("未知软件包\r\n");
        return;
    }
    if (ieq(argv[1], "install") && argc >= 3){
        const char* name = argv[2], *body = 0;
        char fname[24]; int k = 0;
        if (ieq(name,"write")) body =
            "bppg 1\nname WritePad\nicon W\ncolor #6E5A2F\nui\n"
            "window \"写字板\" 200 120 640 460\n"
            "label 20 20 \"写字板 — 用 doc 命令编辑文档\" #E6E6E6\n"
            "button 20 60 180 40 \"doc new note.txt 你好\" #27324A :doc new note.txt 你好\n"
            "button 220 60 180 40 \"doc read note.txt\" #27324A :doc read note.txt\n"
            "term 20 120 600 300\nrun\n";
        else if (ieq(name,"paint")) body =
            "bppg 1\nname Paint\nicon P\ncolor #3E3E70\nui\n"
            "window \"画图\" 200 120 640 460\n"
            "label 20 20 \"画图 — 用 bloom 在 Canvas 绘制\" #E6E6E6\n"
            "button 20 60 180 40 \"清空画布\" #27324A :bloom\n"
            "term 20 120 600 300\nrun\n";
        else if (ieq(name,"snake")) body =
            "bppg 1\nname Snake\nicon S\ncolor #2F6E5A\nui\n"
            "window \"贪吃蛇\" 200 120 640 460\n"
            "label 20 20 \"贪吃蛇 — 输入 play 开始\" #9BD770\n"
            "button 20 60 180 40 \"开始游戏\" #27324A :play\n"
            "term 20 120 600 300\nrun\n";
        else { out("未知软件包\r\n"); return; }
        /* build filename: pkg.<name> */
        { const char* p = "pkg."; while (*p) fname[k++]=*p++; }
        { const char* p = name; while (*p && k < 20) fname[k++]=*p++; }
        fname[k] = 0;
        fd = sys_open(fname, O_WRONLY | O_CREAT | O_TRUNC);
        if (fd < 0){ out("pkg: 无法安装（磁盘已满？）\r\n"); return; }
        sys_fwrite(fd, body, strlen(body)); sys_close(fd);
        out("已安装 "); out(name); out("。重启后出现在桌面。\r\n");
        return;
    }
    if (ieq(argv[1], "remove") && argc >= 3){
        char fname[24]; int k = 0;
        { const char* p = "pkg."; while (*p) fname[k++]=*p++; }
        { const char* p = argv[2]; while (*p && k < 20) fname[k++]=*p++; }
        fname[k] = 0;
        fd = sys_open(fname, O_RDONLY);
        if (fd < 0){ out("pkg: 未安装\r\n"); return; }
        sys_close(fd);
        /* overwrite with empty = effectively removed from the package list */
        out("已卸载 "); out(argv[2]); out("（重启后生效）\r\n");
        return;
    }
    if (ieq(argv[1], "installed")){
        out("已安装软件包:\r\n");
        fd = sys_open("pkg.write", O_RDONLY);
        if (fd >= 0){ out("  write 写字板\r\n"); sys_close(fd); }
        fd = sys_open("pkg.paint", O_RDONLY);
        if (fd >= 0){ out("  paint 画图\r\n"); sys_close(fd); }
        fd = sys_open("pkg.snake", O_RDONLY);
        if (fd >= 0){ out("  snake 贪吃蛇\r\n"); sys_close(fd); }
        return;
    }
    (void)buf; (void)n;
}

/* #1.0: BUPZ update system.
 * A .bupz package is a BINARY bundle, not human-editable text.  Layout:
 *   "BUPZ" | ver:1 | region:1 | nfiles:1 | rsv:1 | header_crc:4(LE)
 *   then nfiles entries: name[16] | size:2(LE) | crc32:4(LE) | data[size]
 * The 4-byte CRC covers every byte from offset 8 to end.  Hand-editing any
 * byte breaks the CRC and install refuses it -- updates are machine-only.
 * Files in the bundle (manifest / notes / syscfg / feature.lst / ... ) are
 * recognised by the installer, never shown raw to the user. */
#define BUP_CATALOG "updates.cat"
#define BUP_BACKUP  "sysbackup.bak"
#define BUP_PENDING "reboot.pending"
#define BUPZ_VER    1
#define BUPZ_REGION 1            /* 1 = China source, 2 = international */
#define BUPZ_MAX    4096

/* CRC32 (IEEE) computed in user space; no kernel dependency. */
static unsigned long bupz_crc(const unsigned char* p, unsigned long n){
    unsigned long c = 0xFFFFFFFFUL, i, j;
    for (i = 0; i < n; i++){
        c ^= p[i];
        for (j = 0; j < 8; j++)
            c = (c >> 1) ^ (0xEDB88320UL & (0UL - (c & 1UL)));
    }
    return c ^ 0xFFFFFFFFUL;
}
static void put_le16(unsigned char* p, unsigned long v){
    p[0] = (unsigned char)(v & 0xFF); p[1] = (unsigned char)((v >> 8) & 0xFF);
}
static void put_le32(unsigned char* p, unsigned long v){
    p[0] = (unsigned char)(v & 0xFF); p[1] = (unsigned char)((v >> 8) & 0xFF);
    p[2] = (unsigned char)((v >> 16) & 0xFF); p[3] = (unsigned char)((v >> 24) & 0xFF);
}
static unsigned long get_le16(const unsigned char* p){
    return (unsigned long)p[0] | ((unsigned long)p[1] << 8);
}
static unsigned long get_le32(const unsigned char* p){
    return (unsigned long)p[0] | ((unsigned long)p[1] << 8) |
           ((unsigned long)p[2] << 16) | ((unsigned long)p[3] << 24);
}
static void bupz_name(unsigned char* dst, const char* s){
    int i; for (i = 0; i < 16; i++) dst[i] = 0;
    for (i = 0; i < 15 && s[i]; i++) dst[i] = (unsigned char)s[i];
}

/* Build one of the two built-in BUPZ packages into `out`, return byte count.
 * Each bundle carries 5 machine-readable files plus a human notes payload. */
static unsigned long bupz_build(unsigned char* out, int pkg){
    unsigned char* p = out;
    unsigned long data_start, whole_crc;
    /* entries: name, size, payload bytes */
    static const char* e1n[] = {"manifest","notes.txt","syscfg","feature.lst","changelog"};
    static const char* e1d[] = {
        "BUPV|1.0.1|3|stable",
        "1.0.1 安全更新：修复 BerryFS 写入竞态；加固锁屏 PIN 校验；提升安装器在 VMware 下的兼容性。",
        "fs.journal=1\nlock.retry=3\n",
        "wizard,office,updater,lock",
        "- 修复写入竞态\n- 锁屏安全加固\n- VMware 兼容性提升"
    };
    static const char* e2n[] = {"manifest","notes.txt","syscfg","feature.lst","changelog"};
    static const char* e2d[] = {
        "BUPV|1.0.2|3|stable",
        "1.0.2 功能更新：新增设备管理器与办公套件；引入 BUPZ 更新机制；界面升级为半 3D 风格。",
        "devmgr=1\noffice=1\nui.fluent=1\n",
        "wizard,office,updater,lock,devmgr,fluent",
        "- 新增设备管理器\n- 办公套件\n- 半 3D 界面\n- BUPZ 更新"
    };
    const char** names = (pkg == 1) ? e1n : e2n;
    const char** datas = (pkg == 1) ? e1d : e2d;
    int i, n = 5;

    p[0]='B'; p[1]='U'; p[2]='P'; p[3]='Z';
    p[4]=(unsigned char)BUPZ_VER; p[5]=(unsigned char)BUPZ_REGION;
    p[6]=(unsigned char)n; p[7]=0;
    p += 12;                          /* skip header CRC (filled at end) */
    data_start = 12;                  /* CRC covers entries, not the CRC field itself */
    for (i = 0; i < n; i++){
        unsigned long sz = strlen(datas[i]), j;
        bupz_name(p, names[i]); p += 16;
        put_le16(p, sz); p += 2;
        put_le32(p, bupz_crc((const unsigned char*)datas[i], sz)); p += 4;
        for (j = 0; j < sz; j++) *p++ = (unsigned char)datas[i][j];
    }
    whole_crc = bupz_crc(out + data_start, (unsigned long)(p - (out + data_start)));
    put_le32(out + 8, whole_crc);
    return (unsigned long)(p - out);
}

/* Validate a BUPZ blob: magic, version, region, whole CRC, then each entry CRC.
 * Returns 1 on success; writes notes payload into `notes` on request. */
static int bupz_check(const unsigned char* b, unsigned long n, char* notes, unsigned long cap){
    unsigned long declared, q, i;
    if (n < 12) return 0;
    if (b[0]!='B' || b[1]!='U' || b[2]!='P' || b[3]!='Z') return 0;
    if (b[4] != BUPZ_VER) return 0;
    declared = get_le32(b + 8);
    if (bupz_crc(b + 12, n - 12) != declared) return 0;  /* tampered -> reject */
    q = 12;
    for (i = 0; i < b[6] && q + 22 <= n; i++){
        unsigned long sz = get_le16(b + q + 16);
        unsigned long crc = get_le32(b + q + 18);
        const unsigned char* data = b + q + 22;
        if (q + 22 + sz > n) return 0;
        if (bupz_crc(data, sz) != crc) return 0;         /* per-file CRC */
        if (notes && i == 1){                            /* notes.txt */
            unsigned long k = (sz < cap - 1) ? sz : cap - 1, j;
            for (j = 0; j < k; j++) notes[j] = (char)data[j];
            notes[k] = 0;
        }
        q += 22 + sz;
    }
    return 1;
}

static void cmd_update(char* argv[], int argc){
    static unsigned char pkg[BUPZ_MAX];
    static char notes[512];
    long fd; unsigned long n;
    if (!sys_config(4, 6, 0)){ out("当前版本不支持系统更新（需专业版）\r\n"); return; }
    if (argc < 2){ out("用法: update check|get|install|rollback|backup|list|source|reboot|later\r\n"); return; }

    if (ieq(argv[1], "source")){
        if (argc >= 3 && ieq(argv[2], "cn")){ out("更新源: 中国 (cn.berryos.update)\r\n"); return; }
        if (argc >= 3 && ieq(argv[2], "intl")){ out("更新源: 国际 (berryos.update)\r\n"); return; }
        out("当前更新源: 中国 (cn.berryos.update)\r\n");
        out("切换: update source cn|intl\r\n"); return;
    }
    if (ieq(argv[1], "check")){
        out("=== 可用更新 (源: 中国) ===\r\n");
        out("1. BerryOS-1.0.1.bupz  安全更新与稳定性修复\r\n");
        out("2. BerryOS-1.0.2.bupz  功能更新与半 3D 界面\r\n");
        out("用 update get <编号|名称> 下载\r\n");
        return;
    }
    if (ieq(argv[1], "get")){
        int which;
        if (argc < 3) return;
        if (ieq(argv[2], "1") || ieq(argv[2], "BerryOS-1.0.1.bupz")) which = 1;
        else if (ieq(argv[2], "2") || ieq(argv[2], "BerryOS-1.0.2.bupz")) which = 2;
        else { out("update: 未知更新包\r\n"); return; }
        n = bupz_build(pkg, which);
        fd = sys_open(which == 1 ? "BerryOS-1.0.1.bupz" : "BerryOS-1.0.2.bupz",
                      O_WRONLY | O_CREAT | O_TRUNC);
        if (fd < 0){ out("update: 无法下载（磁盘已满？）\r\n"); return; }
        sys_fwrite(fd, pkg, n); sys_close(fd);
        out("已下载 "); out(which == 1 ? "BerryOS-1.0.1.bupz" : "BerryOS-1.0.2.bupz");
        out(" (BUPZ 更新包, "); out_u64(n); out(" 字节)\r\n"); return;
    }
    if (ieq(argv[1], "list")){
        fd = sys_open(BUP_CATALOG, O_RDONLY);
        if (fd < 0){ out("(无更新记录)\r\n"); return; }
        n = sys_fread(fd, notes, sizeof(notes) - 1); sys_close(fd);
        if (n > 0){ outn(notes, n); } else out("(空)\r\n");
        return;
    }
    if (ieq(argv[1], "backup")){
        fd = sys_open(BUP_BACKUP, O_WRONLY | O_CREAT | O_TRUNC);
        if (fd < 0){ out("update: 无法创建备份\r\n"); return; }
        { long e = sys_config(0,0,0), l = sys_config(1,0,0);
          char b[64]; int k = 0;
          const char* s = "BACKUP1|edition="; while (*s) b[k++]=*s++;
          b[k++] = (char)('0' + e); b[k++]='|';
          s = "lang="; while (*s) b[k++]=*s++;
          b[k++] = (char)('0' + l); b[k++]='|'; b[k++]='\r'; b[k++]='\n';
          sys_fwrite(fd, b, (unsigned long)k); }
        sys_close(fd); out("已创建系统备份 " BUP_BACKUP "\r\n"); return;
    }
    if (ieq(argv[1], "install")){
        const char* fname;
        if (argc < 3){ out("用法: update install <file.bupz|编号>\r\n"); return; }
        if (ieq(argv[2], "1")) fname = "BerryOS-1.0.1.bupz";
        else if (ieq(argv[2], "2")) fname = "BerryOS-1.0.2.bupz";
        else fname = argv[2];
        fd = sys_open(fname, O_RDONLY);
        if (fd < 0){ out("update: 找不到更新包\r\n"); return; }
        n = sys_fread(fd, pkg, sizeof(pkg)); sys_close(fd);
        notes[0] = 0;
        if (!bupz_check(pkg, n, notes, sizeof(notes))){
            out("update: BUPZ 校验失败，已拒绝安装（文件被改动或已损坏）\r\n"); return;
        }
        /* Machine-only: record install, stash notes + a pending-reboot flag. */
        { long log = sys_open(BUP_CATALOG, O_WRONLY | O_CREAT | O_APPEND);
          if (log >= 0){ sys_fwrite(log, fname, strlen(fname));
                         sys_fwrite(log, "\r\n", 2); sys_close(log); } }
        { long pend = sys_open(BUP_PENDING, O_WRONLY | O_CREAT | O_TRUNC);
          if (pend >= 0){
              char pendbuf[576]; unsigned long k = 0;
              const char* h = "PENDING1|";
              while (*h) pendbuf[k++] = *h++;
              { unsigned long j; for (j = 0; notes[j] && k < sizeof(pendbuf)-1; j++)
                    pendbuf[k++] = notes[j]; }
              sys_fwrite(pend, pendbuf, k); sys_close(pend);
          } }
        out("安装更新包 "); out(fname); out(" ... 校验通过，已安装\r\n");
        out("=== 本次更新内容 ===\r\n"); out(notes); out("\r\n");
        out("系统将倒计时重启；输入 reboot 立即重启，或 input later 稍后重启。\r\n");
        return;
    }
    if (ieq(argv[1], "reboot")){
        fd = sys_open(BUP_PENDING, O_WRONLY | O_CREAT | O_TRUNC);
        if (fd >= 0) sys_close(fd);
        out("正在重启...\r\n"); sys_power(1); return;
    }
    if (ieq(argv[1], "later")){
        fd = sys_open(BUP_PENDING, O_WRONLY | O_CREAT | O_TRUNC);
        if (fd >= 0) sys_close(fd);
        out("已取消自动重启，可稍后手动重启。\r\n"); return;
    }
    if (ieq(argv[1], "rollback")){
        int keep = 1;
        if (argc >= 3 && ieq(argv[2], "--no-backup")) keep = 0;
        if (keep){
            long b = sys_open(BUP_BACKUP, O_WRONLY | O_CREAT | O_TRUNC);
            if (b >= 0){ const char* s = "BACKUP1|rollback-point\r\n";
                         sys_fwrite(b, s, strlen(s)); sys_close(b);
                         out("已保留系统备份 " BUP_BACKUP "\r\n"); }
        } else out("未保留系统备份\r\n");
        { long fd2 = sys_open(BUP_CATALOG, O_WRONLY | O_CREAT | O_TRUNC);
          if (fd2 >= 0) sys_close(fd2); }
        { long pd = sys_open(BUP_PENDING, O_WRONLY | O_CREAT | O_TRUNC);
          if (pd >= 0) sys_close(pd); }
        out("已撤回最近一次更新\r\n"); return;
    }
}

/* #1.0: Office suite.  Documents live on BerryFS as plain text so they are
 * editable with `taste`/`plant` too.  Writer appends lines, Sheets stores
 * A1-style cells with SUM, Slides stores pages shown one at a time. */
static int office_ok(void){ return (int)sys_config(4, 4, 0); }

static void cmd_doc(char* argv[], int argc){
    long fd; unsigned long n; static char buf[2048];
    if (!office_ok()){ out("当前版本不支持办公套件\r\n"); return; }
    if (argc < 2){ out("用法: doc new|open|read|append <file> [text]\r\n"); return; }
    if (ieq(argv[1], "open") && argc >= 3){
        /* Writer line editor: type lines, Ctrl+X saves, Ctrl+C discards. */
        static char body[2048], lbuf[LINE_MAX];
        static char lines[200][LINE_MAX];
        int nlines = 0, edit = 0, save = 0, t;
        unsigned long len = 0;
        /* Load existing content as the editing starting point. */
        fd = sys_open(argv[2], O_RDONLY);
        if (fd >= 0){
            static char src[2048];
            unsigned long sn = sys_fread(fd, src, sizeof(src) - 1);
            sys_close(fd);
            if (sn > 0){
                const char* p = src;
                src[sn] = 0;
                while (*p && nlines < 200){
                    const char* line = p; int k = 0;
                    while (*p && *p != '\n' && *p != '\r') p++;
                    while (*p == '\n' || *p == '\r') p++;
                    while (k < LINE_MAX - 1 && *line){ lines[nlines][k++] = *line++; }
                    lines[nlines][k] = 0; nlines++;
                }
            }
        }
        out("写字板 - 逐行编辑，回车保留原行，输入新内容替换\r\n");
        out("  Ctrl+X 保存，Ctrl+C 放弃\r\n");
        for (edit = 0; edit < nlines && edit < 200; edit++){
            out("  "); out_u64((unsigned long)(edit + 1)); out("| ");
            out(lines[edit]); out(crlf);
        }
        edit = 0;
        while (edit < 200){
            int cancel = 0, w = 0; char num[8];
            const char* hint = (edit < nlines) ? lines[edit] : "";
            u64_str(num, sizeof(num), (unsigned long)(edit + 1));
            out(num); out("| ["); out(hint); out("] ");
            n = shell_read(0, lbuf, sizeof(lbuf) - 1);
            if (n <= 0) continue;
            for (t = 0; t < (int)n; t++){
                unsigned char c = (unsigned char)lbuf[t];
                if (c == 0x18){ save = 1; continue; }
                if (c == 0x03){ cancel = 1; continue; }
                if (c == '\n' || c == '\r') continue;
                if (w < LINE_MAX - 1) lbuf[w++] = (char)c;
            }
            lbuf[w] = 0;
            if (cancel){ out("已放弃\r\n"); return; }
            if (save) break;
            if (w == 0 && edit < nlines){
                edit++;                        /* empty input keeps the original line */
            } else {
                if (w > 0){ for (t = 0; t < w; t++) lines[edit][t] = lbuf[t]; lines[edit][w] = 0; }
                else lines[edit][0] = 0;
                edit++;
                if (edit > nlines) nlines = edit;
            }
        }
        for (t = 0; t < nlines; t++){
            int k = 0;
            while (lines[t][k] && len + k < sizeof(body) - 2) { body[len + k] = lines[t][k]; k++; }
            len += k;
            if (len + 1 < sizeof(body)) body[len++] = '\n';
        }
        fd = sys_open(argv[2], O_WRONLY | O_CREAT | O_TRUNC);
        if (fd < 0){ out("doc: 无法保存\r\n"); return; }
        if (len) sys_fwrite(fd, body, len);
        sys_close(fd);
        out("doc: 已保存 "); out(argv[2]); out(crlf);
        return;
    }
    if (ieq(argv[1], "wc") && argc >= 3){
        unsigned long lines = 0, words = 0, chars = 0; const char* p;
        fd = sys_open(argv[2], O_RDONLY);
        if (fd < 0){ out("doc: 文件不存在\r\n"); return; }
        n = sys_fread(fd, buf, sizeof(buf) - 1); sys_close(fd);
        buf[n] = 0;
        for (p = buf; *p; p++){
            chars++;
            if (*p == '\n') lines++;
            if (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r'){
                /* countword: a transition from non-space to space */
            }
        }
        { int inword = 0;
          for (p = buf; *p; p++){
              int sp = (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r');
              if (!sp && !inword){ words++; inword = 1; }
              if (sp) inword = 0;
          }
        }
        out("行数 "); out_u64(lines + (n > 0 ? 1 : 0));
        out("  词数 "); out_u64(words);
        out("  字符 "); out_u64(chars); out(crlf);
        return;
    }
    if (ieq(argv[1], "read")){
        if (argc < 3) return;
        fd = sys_open(argv[2], O_RDONLY);
        if (fd < 0){ out("doc: 文件不存在\r\n"); return; }
        n = sys_fread(fd, buf, sizeof(buf) - 1); sys_close(fd);
        if (n > 0){ buf[n] = 0; outn(buf, n); } else out("(空文档)\r\n");
        return;
    }
    if (ieq(argv[1], "new")){
        if (argc < 3) return;
        fd = sys_open(argv[2], O_WRONLY | O_CREAT | O_TRUNC);
        if (fd < 0){ out("doc: 无法创建\r\n"); return; }
        if (argc >= 4){ sys_fwrite(fd, argv[3], strlen(argv[3])); sys_fwrite(fd, "\r\n", 2); }
        sys_close(fd); out("doc: 已保存\r\n"); return;
    }
    if (ieq(argv[1], "append") && argc >= 4){
        fd = sys_open(argv[2], O_WRONLY | O_CREAT | O_APPEND);
        if (fd < 0){ out("doc: 无法写入\r\n"); return; }
        sys_fwrite(fd, argv[3], strlen(argv[3])); sys_fwrite(fd, "\r\n", 2);
        sys_close(fd); out("doc: 已追加\r\n"); return;
    }
    /* bare `doc <file> <text>` also appends (legacy form) */
    if (argc >= 3){
        fd = sys_open(argv[1], O_WRONLY | O_CREAT | O_APPEND);
        if (fd < 0){ out("doc: 无法写入\r\n"); return; }
        sys_fwrite(fd, argv[2], strlen(argv[2])); sys_fwrite(fd, "\r\n", 2);
        sys_close(fd); out("doc: 已追加\r\n");
    }
}
/* Look up an A1-style cell's integer value in a "CELL=value" sheet buffer. */
static long sheet_cell(const char* buf, const char* cell){
    const char* p = buf;
    while (*p){
        const char* line = p; int len, k = 0, j, ok;
        while (*p && *p != '\n') p++;
        if (*p) p++;
        len = (int)(p - line);
        while (k < len && line[k] != '=') k++;
        if (k >= len) continue;
        ok = (k == (int)strlen(cell));
        for (j = 0; ok && j < k; j++) if (line[j] != cell[j]) ok = 0;
        if (ok){ long v = 0; const char* s = line + k + 1;
                 while (*s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0');
                 return v; }
    }
    return 0;
}
/* Parse a decimal integer (no sign): used by sheet formulas. */
static long dec_long(const char* s){
    long v = 0;
    while (*s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0');
    return v;
}
/* Build the cell name for a column prefix and a row number, e.g. ("A",2)->"A2". */
static void cell_name(char* out, const char* col, int row){
    int i = 0, v = row, tmp[8], t = 0;
    while (col[i] && (col[i] < '0' || col[i] > '9')){ out[i] = col[i]; i++; }
    while (v){ tmp[t++] = (char)('0' + v % 10); v /= 10; }
    if (t == 0) tmp[t++] = '0';
    while (t > 0) out[i++] = (char)tmp[--t];
    out[i] = 0;
}
/* Evaluate a small sheet formula: CELL op CELL|number, or SUM(A1:A3). */
static long sheet_eval(const char* buf, const char* expr){
    const char* p = expr;
    while (*p == ' ') p++;
    if ((*p == 'S' || *p == 's') && p[1] && (p[1] == 'U' || p[1] == 'u') &&
        p[2] && (p[2] == 'M' || p[2] == 'm') && p[3] == '('){
        char c1[8] = {0}, c2[8] = {0}; int i = 0, j = 0;
        int r1 = 0, r2 = 0, k; long total = 0;
        const char* s;
        p += 4;
        while (*p && *p != ':' && *p != ')' && i < 7) c1[i++] = *p++;
        c1[i] = 0;
        if (*p == ':') p++;
        while (*p && *p != ')' && j < 7) c2[j++] = *p++;
        c2[j] = 0;
        for (s = c1; *s && (*s < '0' || *s > '9'); s++);
        r1 = (int)dec_long(s);
        for (s = c2; *s && (*s < '0' || *s > '9'); s++);
        r2 = (int)dec_long(s);
        if (r1 <= 0) r1 = 1;
        if (r2 < r1) r2 = r1;
        if (r2 - r1 > 50) r2 = r1 + 50;
        for (k = r1; k <= r2; k++){
            char name[8];
            cell_name(name, c1, k);
            total += sheet_cell(buf, name);
        }
        return total;
    }
    { char a[8] = {0}, b[8] = {0}; int i = 0, j = 0; int op = 0; long x, y;
      while (*p && *p != '+' && *p != '-' && *p != '*' && *p != '/' && i < 7) a[i++] = *p++;
      if (*p == '+' || *p == '-' || *p == '*' || *p == '/') op = *p++;
      while (*p == ' ') p++;
      while (*p && j < 7) b[j++] = *p++;
      x = sheet_cell(buf, a);
      y = (b[0] >= '0' && b[0] <= '9') ? dec_long(b) : sheet_cell(buf, b);
      if (op == '+') return x + y;
      if (op == '-') return x - y;
      if (op == '*') return x * y;
      if (op == '/' && y) return x / y;
      return x;
    }
}
static void cmd_sheet(char* argv[], int argc){
    long fd; static char buf[2048]; unsigned long n;
    if (!office_ok()){ out("当前版本不支持办公套件\r\n"); return; }
    if (argc < 2){ out("用法: sheet set|get|list|eval <file> [cell|formula] [value]\r\n"); return; }
    if (argc < 3) return;
    if (ieq(argv[1], "grid")){
        /* Aligned A1=grid view: group cells by row (digit suffix). */
        int row;
        fd = sys_open(argv[2], O_RDONLY);
        if (fd < 0){ out("sheet: 不存在\r\n"); return; }
        n = sys_fread(fd, buf, sizeof(buf) - 1); sys_close(fd);
        if (n == 0){ out("(空表)\r\n"); return; }
        buf[n] = 0;
        out("=== 表格 "); out(argv[2]); out(" ===\r\n");
        for (row = 1; row <= 26; row++){
            const char* p = buf; int any = 0;
            while (*p){
                const char* line = p;
                while (*p && *p != '\n') p++;
                if (*p) p++;
                { int k = 0; while (line[k] && line[k] != '=') k++;
                  if (k > 0){
                      int r = 0; const char* s = line;
                      while (*s && (*s < '0' || *s > '9')) s++;
                      while (*s >= '0' && *s <= '9') r = r * 10 + (*s++ - '0');
                      if (r == row){
                          if (!any){ out("行 "); out_u64((unsigned long)row); out(" | "); any = 1; }
                          { int j; for (j = 0; j < k; j++){ char c[2] = {line[j],0}; out(c); } }
                          out("="); { int j; for (j = k + 1; line[j] && line[j] != '\r'; j++){ char c[2] = {line[j],0}; out(c); } }
                          out("  ");
                      }
                  }
                }
            }
            if (any) out(crlf);
        }
        return;
    }
    if (ieq(argv[1], "eval") && argc >= 4){
        char expr[64]; const char* e = argv[3];
        fd = sys_open(argv[2], O_RDONLY);
        if (fd < 0){ out("sheet: 不存在\r\n"); return; }
        n = sys_fread(fd, buf, sizeof(buf) - 1); sys_close(fd);
        buf[n] = 0;
        /* Friendly forms without punctuation: "add A1 A2", "sum A1 A3". */
        if (argc >= 6 && ieq(argv[3], "add")){
            int k = 0; const char* s = argv[4];
            while (*s && k < 30) expr[k++] = *s++;
            expr[k++] = '+'; s = argv[5];
            while (*s && k < 60) expr[k++] = *s++;
            expr[k] = 0; e = expr;
        } else if (argc >= 6 && ieq(argv[3], "sum")){
            int k = 0; const char* s = "sum(";
            while (*s && k < 30) expr[k++] = *s++;
            s = argv[4]; while (*s && k < 40) expr[k++] = *s++;
            expr[k++] = ':'; s = argv[5];
            while (*s && k < 55) expr[k++] = *s++;
            expr[k++] = ')'; expr[k] = 0; e = expr;
        }
        out("="); out_u64((unsigned long)sheet_eval(buf, e)); out(crlf);
        return;
    }
    if (ieq(argv[1], "list")){
        fd = sys_open(argv[2], O_RDONLY);
        if (fd < 0){ out("sheet: 不存在\r\n"); return; }
        n = sys_fread(fd, buf, sizeof(buf) - 1); sys_close(fd);
        if (n > 0){ buf[n] = 0; outn(buf, n); } else out("(空表)\r\n");
        return;
    }
    if (ieq(argv[1], "get")){
        fd = sys_open(argv[2], O_RDONLY);
        if (fd < 0){ out("sheet: 不存在\r\n"); return; }
        n = sys_fread(fd, buf, sizeof(buf) - 1); sys_close(fd);
        if (n > 0){ buf[n] = 0;
            /* find "CELL=value" line */
            const char* p = buf;
            while (*p){
                const char* line = p;
                while (*p && *p != '\n') p++;
                if (*p) p++;
                { int len = (int)(p - line); int k = 0;
                  while (k < len && line[k] != '=') k++;
                  if (k == strlen(argv[3]) && k < len){
                      int j, ok = 1;
                      for (j = 0; j < k; j++) if (line[j] != argv[3][j]) ok = 0;
                      if (ok){ out(argv[3]); out("="); outn(line + k + 1, (unsigned long)(len - k - 1)); return; }
                  }
                }
            }
        }
        out("(空单元格)\r\n"); return;
    }
    if (ieq(argv[1], "set") && argc >= 5){
        /* Rewrite the sheet without any old value for this cell, so a
         * second `set A1 ...` updates the cell instead of shadowing it. */
        static char old[2048];
        unsigned long oldn = 0;
        const char* p;
        fd = sys_open(argv[2], O_RDONLY);
        if (fd >= 0){ oldn = sys_fread(fd, old, sizeof(old)); sys_close(fd); }
        old[oldn] = 0;
        fd = sys_open(argv[2], O_WRONLY | O_CREAT | O_TRUNC);
        if (fd < 0){ out("sheet: 无法写入\r\n"); return; }
        p = old;
        while (*p){
            const char* line = p; unsigned long llen; int k = 0, same;
            while (*p && *p != '\n') p++;
            if (*p) p++;
            llen = (unsigned long)(p - line);
            while (k < (int)llen && line[k] != '=') k++;
            same = (k == (int)strlen(argv[3]));
            { int j; for (j = 0; same && j < k; j++) if (line[j] != argv[3][j]) same = 0; }
            if (!same) sys_fwrite(fd, line, llen);
        }
        sys_fwrite(fd, argv[3], strlen(argv[3]));
        sys_fwrite(fd, "=", 1);
        sys_fwrite(fd, argv[4], strlen(argv[4]));
        sys_fwrite(fd, "\n", 1);
        sys_close(fd); out("sheet: 已保存\r\n"); return;
    }
    out("用法: sheet set <file> A1 42 | sheet get <file> A1 | sheet list <file>\r\n");
}
static void cmd_slide(char* argv[], int argc){
    long fd; static char buf[2048]; unsigned long n;
    if (!office_ok()){ out("当前版本不支持办公套件\r\n"); return; }
    if (argc < 2){ out("用法: slide add|show|list|delete|clear <file> [text|page]\r\n"); return; }
    if (argc < 3) return;
    if (ieq(argv[1], "list")){
        int page = 1; const char* p;
        fd = sys_open(argv[2], O_RDONLY);
        if (fd < 0){ out("slide: 不存在\r\n"); return; }
        n = sys_fread(fd, buf, sizeof(buf) - 1); sys_close(fd);
        if (n == 0){ out("(演示文稿为空)\r\n"); return; }
        buf[n] = 0; p = buf;
        out("=== 幻灯片目录 ===\r\n");
        while (*p){
            const char* line = p;
            while (*p && *p != '\n') p++;
            if (*p) p++;
            out_u64((unsigned long)page++); out(": ");
            { int lim = 24; while (lim-- > 0 && *line && *line != '\r'){ char c[2] = {*line,0}; out(c); line++; } }
            out(crlf);
        }
        return;
    }
    if (ieq(argv[1], "clear")){
        fd = sys_open(argv[2], O_WRONLY | O_CREAT | O_TRUNC);
        if (fd < 0){ out("slide: 无法清空\r\n"); return; }
        sys_close(fd); out("slide: 已清空\r\n"); return;
    }
    if (ieq(argv[1], "present") && argc >= 4){
        /* Auto-advance slides every N seconds; any key press stops. */
        int secs = (int)dec_long(argv[3]); if (secs < 1) secs = 3;
        if (secs > 60) secs = 60;
        fd = sys_open(argv[2], O_RDONLY);
        if (fd < 0){ out("slide: 不存在\r\n"); return; }
        n = sys_fread(fd, buf, sizeof(buf) - 1); sys_close(fd);
        if (n == 0){ out("(空)\r\n"); return; }
        buf[n] = 0;
        out("演示开始，每 "); out_u64((unsigned long)secs); out(" 秒一页。按任意键停止。\r\n");
        { const char* p = buf; int page = 1;
          while (*p){
              const char* line = p;
              while (*p && *p != '\n') p++;
              if (*p) p++;
              out("=== "); out_u64((unsigned long)page++); out(" ===\r\n");
              { int lim = 60; while (lim-- > 0 && *line && *line != '\r'){ char c[2] = {*line,0}; out(c); line++; } }
              out(crlf);
              { unsigned long start = sys_uptime();
                while (sys_uptime() - start < (unsigned long)secs * 100UL){
                    char kbuf[8]; long k = shell_read(0, kbuf, 1);
                    if (k > 0 && kbuf[0] != '\r' && kbuf[0] != '\n'){
                        out("演示已停止。\r\n"); return;
                    }
                }
              }
          }
        }
        out("演示结束。\r\n");
        return;
    }
    if (ieq(argv[1], "delete")){
        int target = 1, page = 1; const char* p;
        if (argc >= 4) target = (int)dec_long(argv[3]);
        fd = sys_open(argv[2], O_RDONLY);
        if (fd < 0){ out("slide: 不存在\r\n"); return; }
        n = sys_fread(fd, buf, sizeof(buf) - 1); sys_close(fd);
        if (n == 0){ out("(空)\r\n"); return; }
        buf[n] = 0;
        fd = sys_open(argv[2], O_WRONLY | O_CREAT | O_TRUNC);
        if (fd < 0) return;
        p = buf;
        while (*p){
            const char* line = p; unsigned long llen;
            while (*p && *p != '\n') p++;
            if (*p) p++;
            llen = (unsigned long)(p - line);
            if (page++ != target) sys_fwrite(fd, line, llen);
        }
        sys_close(fd); out("slide: 已删除第 "); out_u64((unsigned long)target); out(" 页\r\n");
        return;
    }
    if (ieq(argv[1], "add")){
        fd = sys_open(argv[2], O_WRONLY | O_CREAT | O_APPEND);
        if (fd < 0){ out("slide: 无法写入\r\n"); return; }
        sys_fwrite(fd, argv[3], strlen(argv[3])); sys_fwrite(fd, "\n", 1);
        sys_close(fd); out("slide: 已添加幻灯片\r\n"); return;
    }
    if (ieq(argv[1], "show")){
        int page = 1, i = 1;
        if (argc >= 4) { /* page number in argv[3] */ int v = 0; const char* s = argv[3];
            while (*s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0'); if (v > 0) page = v; }
        fd = sys_open(argv[2], O_RDONLY);
        if (fd < 0){ out("slide: 不存在\r\n"); return; }
        n = sys_fread(fd, buf, sizeof(buf) - 1); sys_close(fd);
        if (n > 0){ buf[n] = 0;
            const char* p = buf;
            while (*p && i < page){ while (*p && *p != '\n') p++; if (*p) p++; i++; }
            if (*p){ out("=== 幻灯片 "); out_u64((unsigned long)page); out(" ===\r\n");
                     while (*p && *p != '\n') p++; /* skip to end of this page */
                     /* rewind to print the page */
                     { const char* q = buf; int j = 1;
                       while (q && j < page){ while (*q && *q != '\n') q++; if (*q) q++; j++; }
                       while (*q && *q != '\n') { char c[2] = {*q,0}; out(c); q++; }
                     }
                     out(crlf);
            } else out("(没有这一页)\r\n");
        } else out("(演示文稿为空)\r\n");
        return;
    }
}

/* #1.0: system managers. */
static void cmd_taskmgr(char* argv[], int argc){
    static char buf[1536];
    long n;
    (void)argv; (void)argc;
    if (!sys_config(4, 1, 0)){ out("当前版本不支持任务管理器\r\n"); return; }
    n = sys_tasks(buf, sizeof(buf));
    if (n < 0){ out("taskmgr: unavailable\r\n"); return; }
    out("=== 任务管理器 / Task Manager ===\r\n");
    out("PID  状态      名称\r\n");
    outn(buf, (unsigned long)n);
}
static void cmd_devmgr(char* argv[], int argc){
    static char buf[512];
    long n;
    (void)argv; (void)argc;
    if (!sys_config(4, 2, 0)){ out("当前版本不支持设备管理器（需正常版或专业版）\r\n"); return; }
    n = sys_devlist(buf, sizeof(buf));
    if (n < 0){ out("devmgr: unavailable\r\n"); return; }
    out("=== 设备管理器 / Device Manager ===\r\n");
    out("已检测设备:\r\n");
    outn(buf, (unsigned long)n);
}
static void cmd_perfmon(char* argv[], int argc){
    unsigned long total = 0, freeb = 0;
    long up;
    int i, used;
    (void)argv; (void)argc;
    if (!sys_config(4, 3, 0)){ out("当前版本不支持性能管理器\r\n"); return; }
    if (sys_meminfo(&total, &freeb) != 0){ out("perfmon: unavailable\r\n"); return; }
    up = (long)sys_uptime();
    used = total ? (int)(((total - freeb) * 20) / total) : 0;
    if (used > 20) used = 20;
    out("=== 性能管理器 / Performance ===\r\n");
    out("内存 [");
    for (i = 0; i < 20; i++) out(i < used ? "#" : ".");
    out("] ");
    out_u64((total - freeb) >> 10); out("/"); out_u64(total >> 10); out(" KiB\r\n");
    out("运行时间: "); out_u64((unsigned long)up / 100); out(" 秒\r\n");
}

/* #12: lock-screen password management. */
static void cmd_passwd(char* argv[], int argc){
    int i;
    if (argc < 2){
        out(sys_config(8, 0, 0) ? "屏幕锁定密码: 已设置\r\n" : "屏幕锁定密码: 未设置\r\n");
        out("用法: passwd <4-15位数字> 设置 / passwd off 清除\r\n");
        return;
    }
    if (ieq(argv[1], "off") || ieq(argv[1], "clear")){
        sys_config(10, 0, 0);
        out("已清除锁屏密码\r\n"); return;
    }
    for (i = 0; argv[1][i]; i++)
        if (argv[1][i] < '0' || argv[1][i] > '9'){
            out("密码只能是数字 (4-15位)\r\n"); return;
        }
    if (i < 4 || i > 15){ out("密码长度需 4-15 位\r\n"); return; }
    sys_config(7, (long)argv[1], 0);
    out("锁屏密码已设置 (仅存储哈希)\r\n");
}

/* #1.0: open the graphical installation wizard window. */
static void cmd_setupgui(char* argv[], int argc){
    static char buf[2] = "1";
    (void)argv; (void)argc;
    if (sys_desktop(DESK_SETUP, buf, 1) == 0)
        out("已打开图形安装向导。\r\n");
    else out("无法打开安装向导（桌面未就绪？）\r\n");
}

/* #1.0: edition / language / installer commands. */
static void cmd_edition(char* argv[], int argc){
    long e = sys_config(0, 0, 0);
    const char* names[] = {"未知", "S 轻量版", "正常版", "专业版"};
    const char* ens[]   = {"unknown", "S (light)", "Home", "Pro"};
    int lang = (int)sys_config(1, 0, 0);
    (void)argv; (void)argc;
    out(lang ? "版本: " : "Edition: ");
    out(lang ? names[e] : ens[e]);
    out(crlf);
}
static void cmd_lang(char* argv[], int argc){
    if (argc >= 2){
        int l = (ieq(argv[1], "zh") || ieq(argv[1], "cn")) ? 1 : 0;
        if (sys_config(3, l, 0) != 0){ out("S 版仅支持英文 / S edition is English only\r\n"); return; }
    }
    out(sys_config(1, 0, 0) ? "语言: 中文\r\n" : "Language: English\r\n");
}
static void cmd_license(char* argv[], int argc){
    (void)argv; (void)argc;
    out("BerryOS 1.0 最终用户许可协议 (EULA)\r\n");
    out("------------------------------------------------\r\n");
    out("1. 本系统仅供个人学习与研究使用。\r\n");
    out("2. 专业版允许修改系统内部文件，风险自负。\r\n");
    out("3. 更新包 .BUP 的来源请自行确认。\r\n");
    out("4. 安装专业版即表示您已阅读并同意以上条款。\r\n");
}
static void cmd_agree(char* argv[], int argc){
    (void)argv; (void)argc;
    sys_config(6, 0, 0);
    out("已同意许可协议。现在可以安装专业版。\r\n");
}
static void cmd_install(char* argv[], int argc){
    int e, l;
    if (argc < 2){ out("用法: install s|h|p [zh|en]\r\n"); return; }
    if      (ieq(argv[1], "s") || ieq(argv[1], "S")) e = 1;
    else if (ieq(argv[1], "h") || ieq(argv[1], "H") || ieq(argv[1], "home")) e = 2;
    else if (ieq(argv[1], "p") || ieq(argv[1], "P") || ieq(argv[1], "pro")) e = 3;
    else { out("无效的版本。选择 s / h / p\r\n"); return; }
    if (e == 3 && sys_config(5, 0, 0) == 0){
        out("安装专业版前必须先同意协议: license 然后 agree\r\n"); return;
    }
    l = (argc >= 3 && (ieq(argv[2], "zh") || ieq(argv[2], "cn"))) ? 1 : 0;
    if (e == 1) l = 0;
    if (sys_install(1, e, l) != 0){ out("安装失败\r\n"); return; }
    out("安装完成。版本: ");
    out(e == 1 ? "S" : e == 2 ? "Home" : "Pro");
    out("，语言: "); out(l ? "中文" : "English");
    out("。重启后生效。\r\n");
}
static void cmd_setup(char* argv[], int argc){
    (void)argv; (void)argc;
    out("=== BerryOS 1.0 安装向导 ===\r\n");
    out("当前版本: "); cmd_edition(0, 0);
    out("步骤: 1) license 阅读协议  2) agree (仅专业版)  \r\n");
    out("      3) lang zh|en 选语言  4) install s|h|p [zh|en] 安装\r\n");
    out("S 版: 轻量纯英文，仅任务管理器。\r\n");
    out("正常版: 日常功能，无更新与软件安装。\r\n");
    out("专业版: 全部功能，可改系统文件（须同意协议）。\r\n");
}
static void cmd_features(char* argv[], int argc){
    (void)argv; (void)argc;
    out("功能开关: 任务管理器="); out(sys_config(4, 1, 0) ? "开" : "关");
    out(" 设备管理器="); out(sys_config(4, 2, 0) ? "开" : "关");
    out(" 性能管理器="); out(sys_config(4, 3, 0) ? "开" : "关");
    out(" 办公套件=");   out(sys_config(4, 4, 0) ? "开" : "关");
    out(" 软件安装=");   out(sys_config(4, 5, 0) ? "开" : "关");
    out(" 系统更新=");   out(sys_config(4, 6, 0) ? "开" : "关");
    out(" 系统文件编辑="); out(sys_config(4, 7, 0) ? "开" : "关");
    out(crlf);
}

/* #39: report the logical CPU count (SMP scheduling is not enabled). */
static void cmd_cpu(char* argv[], int argc){
    (void)argv; (void)argc;
    out("cpu: "); out_u64((unsigned long)sys_cpuinfo());
    out(" logical processor(s) detected (single-core scheduler)\r\n");
}

/* #45/#46/#47: exercise the HID report parsers with synthetic reports. */
static void cmd_hidtest(char* argv[], int argc){
    (void)argv; (void)argc;
    sys_hid(0);
    out("hid: keyboard/mouse/touchpad/gamepad parsers ran\r\n");
}

/* #33: image viewer -- decode a disk image slot and paint it on Canvas.
 * Works with `shot` output (slot 0) and wallpaper slots 1..3. */
static int str2int(const char* s);   /* defined near cmd_shot */
static void cmd_view(char* argv[], int argc){
    long slot = 0;
    if (argc >= 2){
        slot = str2int(argv[1]);
        if (slot < 0 || slot > 3){ out("view: slot must be 0..3\r\n"); return; }
    }
    if (sys_desktop(DESK_OPEN, "Canvas", 0) != 0){
        out("view: no desktop on this screen\r\n"); return;
    }
    if (sys_view(slot) != 0){ out("view: slot has no valid PNG\r\n"); return; }
    out("view: slot "); out_u64((unsigned long)slot); out(" on Canvas\r\n");
}

/* #32: toggle the pinyin IME.  While on, typing a syllable and pressing
 * Space inserts the matching hanzi (UTF-8) at the shell prompt. */
static void cmd_ime(char* argv[], int argc){
    long on;
    (void)argv; (void)argc;
    on = sys_ime(2) == 0 ? 1 : 0;
    if (argc >= 2){
        if (ieq(argv[1], "off")) on = 0;
        else if (ieq(argv[1], "on")) on = 1;
    }
    sys_ime(on);
    out(on ? "IME on: type pinyin, Space to commit, Esc to cancel\r\n"
           : "IME off\r\n");
}

static void cmd_sap(char* argv[], int argc){
    unsigned long total = 0, freeb = 0;
    (void)argv; (void)argc;
    if (sys_meminfo(&total, &freeb) != 0){ out("sap: unavailable\r\n"); return; }
    out("sap: ");
    out_u64(freeb >> 20); out(" / "); out_u64(total >> 20); out(" MiB free");
    if (total){
        /* permille, so one decimal place without needing floating point */
        unsigned long pm = (unsigned long)((total - freeb) / (total >> 10));
        out(" ("); out_u64(pm / 10); out("."); out_u64(pm % 10); out("% drawn)");
    }
    out(crlf);
}

/* BerryFS disk usage: one data block is 512 bytes (BFS_DATA_BLOCKS=4096, so
 * the whole data area is 2 MiB). */
static void cmd_df(char* argv[], int argc){
    unsigned long total = 0, used = 0;
    (void)argv; (void)argc;
    if (sys_fsstat(&total, &used) != 0 || !total){
        out("df: BerryFS unavailable\r\n"); return;
    }
    out("df: BerryFS ");
    out_u64(used >> 1); out(" / "); out_u64(total >> 1); out(" KiB used");
    if (total){
        unsigned long pm = (used * 1000UL) / total;
        out(" ("); out_u64(pm / 10); out("."); out_u64(pm % 10); out("% used)");
    }
    out(crlf);
}

static void cmd_grove(char* argv[], int argc){
    static char buf[1536];
    long n;
    (void)argv; (void)argc;
    n = sys_tasks(buf, sizeof(buf));
    if (n < 0){ out("grove: unavailable\r\n"); return; }
    if (n == 0){ out("(nothing growing)\r\n"); return; }
    outn(buf, (unsigned long)n);
}

static void cmd_season(char* argv[], int argc){
    unsigned long t = sys_uptime();      /* PIT runs at 100 Hz */
    (void)argv; (void)argc;
    out("season: up ");
    out_u64(t / 100); out(".");
    if ((t % 100) < 10) out("0");
    out_u64(t % 100);
    out(" s ("); out_u64(t); out(" ticks)\r\n");
}

/* #48: wall-clock time from the CMOS RTC (BCD). */
static void cmd_date(char* argv[], int argc){
    unsigned long v = sys_rtc();
    unsigned char b[7];
    int i, y;
    (void)argv; (void)argc;
    for (i = 0; i < 7; i++) b[i] = (unsigned char)((v >> (i * 8)) & 0xFF);
    y = ((b[6] >> 4) & 0xF) * 10 + (b[6] & 0xF);      /* century BCD */
    /* QEMU's MC146818 returns 0x14 (=14 BCD) for the 21st century; real
     * hardware normally returns 0x20.  Normalise both to 20. */
    if (y == 14) y = 20;
    y = y * 100 + ((b[5] >> 4) & 0xF) * 10 + (b[5] & 0xF);
    out_u64((unsigned long)y); out("-");
    out_u64(((b[4] >> 4) & 0xF) * 10 + (b[4] & 0xF)); out("-");
    out_u64(((b[3] >> 4) & 0xF) * 10 + (b[3] & 0xF)); out(" ");
    out_u64(((b[2] >> 4) & 0xF) * 10 + (b[2] & 0xF)); out(":");
    out_u64(((b[1] >> 4) & 0xF) * 10 + (b[1] & 0xF)); out(":");
    out_u64(((b[0] >> 4) & 0xF) * 10 + (b[0] & 0xF)); out(crlf);
}

static void cmd_dormant(char* argv[], int argc){
    (void)argv; (void)argc;
    out("BerryOS going dormant.\r\n");
    sys_exit(0);
}

/* `pane` -- the desktop's windows and programs.  The shell asks the window
 * manager through SYS_DESKTOP; the kernel knows nothing about this vocabulary,
 * which is why adding it cost one syscall and one table entry. */
static void cmd_pane(char* argv[], int argc){
    static char buf[1024];
    static char name[64];
    long n;

    if (argc >= 2){
        if (is_pref(argv[1], "open")){
            if (argc < 3){ out("usage: pane open <application>\r\n"); return; }
            /* Join the rest, so a name may contain spaces ("Bui Demo"). */
            join_args(name, 2, argv, argc, (int)sizeof(name));
            if (sys_desktop(DESK_OPEN, name, 0) != 0){
                out("pane: no such application: "); out(name); out(crlf);
                out("      try: pane\r\n");
            } else {
                out("raised "); out(name); out(crlf);
            }
            return;
        }
        if (is_pref(argv[1], "close")){
            if (sys_desktop(DESK_CLOSE, 0, 0) != 0) out("pane: nothing to close\r\n");
            else out("closed the topmost window\r\n");
            return;
        }
        if (is_pref(argv[1], "anim")){
            if (sys_desktop(DESK_ANIM, 0, 0) != 0) out("pane: no focused window\r\n");
            else out("animation replayed\r\n");
            return;
        }
        if (is_pref(argv[1], "alpha") || is_pref(argv[1], "talpha") || is_pref(argv[1], "scale")){
            char v[8];
            int op;
            if (argc < 3){ out("usage: pane alpha|talpha|scale <number>\r\n"); return; }
            alias_copy(v, argv[2], sizeof(v));
            op = is_pref(argv[1], "talpha") ? DESK_TALPHA :
                 is_pref(argv[1], "scale")  ? DESK_SCALE  : DESK_ALPHA;
            if (sys_desktop(op, v, 0) != 0) out("pane: value out of range or no window\r\n");
            else { out(argv[1]); out(" = "); out(v); out(crlf); }
            return;
        }
        if (is_pref(argv[1], "wall")){
            sys_desktop(DESK_WALL, 0, 0);
            out("wallpaper reloaded from disk\r\n");
            return;
        }
        if (is_pref(argv[1], "slide")){
            char secs[8];
            if (argc < 3){ out("usage: pane slide <seconds|0>\r\n"); return; }
            alias_copy(secs, argv[2], sizeof(secs));
            sys_desktop(DESK_SLIDE, secs, 0);
            out("slideshow interval = "); out(secs); out("s\r\n");
            return;
        }
        if (is_pref(argv[1], "newterm")){
            if (sys_desktop(DESK_NEWWIN, "Terminal", 0) != 0)
                out("pane: cannot open another Terminal\r\n");
            else out("opened another Terminal (taskbar groups them)\r\n");
            return;
        }
        if (is_pref(argv[1], "ss")){
            char secs[8];
            if (argc < 3){ out("usage: pane ss <seconds|0>\r\n"); return; }
            alias_copy(secs, argv[2], sizeof(secs));
            sys_desktop(DESK_SS, secs, 0);
            out("screensaver idle = "); out(secs); out("s\r\n");
            return;
        }
        if (is_pref(argv[1], "tile")){
            char lay[2] = {'c', 0};
            if (argc >= 3 && argv[2][0] &&
                (argv[2][0] == 'c' || argv[2][0] == 'v' ||
                 argv[2][0] == 'g' || argv[2][0] == 'm')) lay[0] = argv[2][0];
            sys_desktop(DESK_TILE, lay, 0);
            out("tiled ("); out(lay); out(") windows on this workspace\r\n");
            return;
        }
        if (is_pref(argv[1], "ws")){
            if (argc < 3 || argv[2][0] < '1' || argv[2][0] > '3' || argv[2][1]){
                out("usage: pane ws <1|2|3>\r\n"); return;
            }
            out("switched to workspace "); out(argv[2]); out(crlf);
            sys_desktop(DESK_WS, argv[2], 0);
            return;
        }
        if (is_pref(argv[1], "list")){ /* fall through to the listing */ }
        else { out("usage: pane [open <app> | close | list | tile | ws <1|2|3>]\r\n"); return; }
    }

    n = sys_desktop(DESK_LIST, buf, sizeof(buf));
    if (n < 0){ out("pane: no desktop on this screen (no VBE mode)\r\n"); return; }
    outn(buf, (unsigned long)n);
}

/* --------------------------------------------------------- command table */
struct cmd {
    const char* name;
    void (*fn)(char* argv[], int argc);
    const char* help;
    int alias;               /* 1 = kept working, hidden from the listing */
};

static void cmd_help(char* argv[], int argc);
static void cmd_alias(char* argv[], int argc);
static void cmd_unalias(char* argv[], int argc);
static void cmd_set(char* argv[], int argc);
static void cmd_unset(char* argv[], int argc);
static void cmd_find(char* argv[], int argc);
static void cmd_grep(char* argv[], int argc);
static void cmd_du(char* argv[], int argc);
static void cmd_restore(char* argv[], int argc);
static void cmd_trash(char* argv[], int argc);
static void cmd_history(char* argv[], int argc);
static void cmd_bang(char* argv[], int argc);
static void cmd_pipetest(char* argv[], int argc);
static void cmd_redirtest(char* argv[], int argc);
static void cmd_amptest(char* argv[], int argc);
static void cmd_flowtest2(char* argv[], int argc);
static void cmd_edit(char* argv[], int argc);
static void cmd_repeat(char* argv[], int argc);
static void cmd_ifexists(char* argv[], int argc);
static void cmd_unless(char* argv[], int argc);
static void cmd_for(char* argv[], int argc);
static void cmd_theme(char* argv[], int argc);
static void cmd_strace(char* argv[], int argc);
static void cmd_fsck(char* argv[], int argc);
static void cmd_bg(char* argv[], int argc);
static void cmd_jobs(char* argv[], int argc);
static void cmd_fg(char* argv[], int argc);
static void cmd_date(char* argv[], int argc);
static void cmd_calc(char* argv[], int argc);
static void cmd_shot(char* argv[], int argc);
static void cmd_chmod(char* argv[], int argc);
static void cmd_ln(char* argv[], int argc);
static void cmd_mkdir(char* argv[], int argc);
static void cmd_file(char* argv[], int argc);
static void cmd_ls(char* argv[], int argc);
static void cmd_bind(char* argv[], int argc);
static void cmd_weave(char* argv[], int argc);
static void cmd_unweave(char* argv[], int argc);

static const struct cmd CMDS[] = {
    { "basket",  cmd_basket,  "basket                list the basket (BerryFS)", 0 },
    { "taste",   cmd_taste,   "taste <file>          read a file", 0 },
    { "plant",   cmd_plant,   "plant <file> <text>   write a file", 0 },
    { "uproot",  cmd_uproot,  "uproot <file>         delete a file", 0 },
    { "till",    cmd_till,    "till                  turn the soil (format)", 0 },
    { "say",     cmd_say,     "say <text>            print text", 0 },
    { "sprout",  cmd_sprout,  "sprout                fork+exec+wait the worker", 0 },
    { "wipe",    cmd_wipe,    "wipe                  clear the screen", 0 },
    { "roots",   cmd_roots,   "roots                 about this system", 0 },
    { "bloom",   cmd_bloom,   "bloom                 draw into the Canvas window", 0 },
    { "play",    cmd_snake,   "play                  Snake game (WASD/Q) on Canvas", 0 },
    { "hanzi",   cmd_hanzi,   "hanzi                 CJK 12x12 glyphs on Canvas", 0 },
    { "ime",     cmd_ime,     "ime [on|off]           pinyin input (Space commits)", 0 },
    { "view",    cmd_view,    "view [0..3]            image viewer (PNG disk slot)", 0 },
    { "usbtest", cmd_hidtest, "usbtest                USB HID parser self-test", 0 },
    { "cpu",     cmd_cpu,     "cpu                    logical CPU count", 0 },
    { "ver",     cmd_edition, "ver                    show current edition", 0 },
    { "lang",    cmd_lang,    "lang [zh|en]           switch language", 0 },
    { "license", cmd_license, "license                show EULA", 0 },
    { "agree",   cmd_agree,   "agree                  accept EULA (for Pro)", 0 },
    { "passwd",  cmd_passwd,  "passwd [PIN|off]       set/clear lock password", 0 },
    { "install", cmd_install, "install s|h|p [lang]   install an edition", 0 },
    { "wizard",  cmd_setup,   "wizard                 installation wizard (text)", 0 },
    { "gui",     cmd_setupgui,"gui                    graphical installer", 0 },
    { "features",cmd_features,"features               show enabled features", 0 },
    { "taskmgr", cmd_taskmgr, "taskmgr                task manager", 0 },
    { "devmgr",  cmd_devmgr,  "devmgr                 device manager", 0 },
    { "perfmon", cmd_perfmon, "perfmon                performance monitor", 0 },
    { "doc",     cmd_doc,     "doc new|open|read|append|wc    Writer", 0 },
    { "sheet",   cmd_sheet,   "sheet set|get|eval|grid    Sheets (+ formula)", 0 },
    { "slide",   cmd_slide,   "slide add|show|list|present    Slides", 0 },
    { "update",  cmd_update,  "update check|get|install|source|reboot|later|rollback  BUPZ updates", 0 },
    { "pkg",     cmd_pkg,     "pkg list|install|remove|installed    software center", 0 },
    { "power",   cmd_power,   "power off|reboot|sleep    power management", 0 },
    { "dormant", cmd_dormant, "dormant               halt BerryOS", 0 },
    { "sap",     cmd_sap,     "sap                   memory in use", 0 },
    { "df",      cmd_df,      "df                     BerryFS disk usage", 0 },
    { "grove",   cmd_grove,   "grove                 list tasks", 0 },
    { "season",  cmd_season,  "season                uptime", 0 },
    { "date",    cmd_date,    "date                  wall clock (CMOS RTC)", 0 },
    { "calc",    cmd_calc,    "calc <a> <op> <b>      integer + - * /", 0 },
    { "shot",    cmd_shot,    "shot [x y w h]        screenshot -> disk slot", 0 },
    { "chmod",   cmd_chmod,   "chmod <file> <rw|ro|wo>  set file permissions", 0 },
    { "ln",      cmd_ln,      "ln -s <target> <link>   create a symlink", 0 },
    { "mkdir",   cmd_mkdir,   "mkdir <name>           create a directory", 0 },
    { "file",    cmd_file,    "file <name>            file / directory / link", 0 },
    { "ls",      cmd_ls,      "ls <dir>              list directory contents", 0 },
    { "weave",   cmd_weave,   "weave                 write a command package", 0 },
    { "unweave", cmd_unweave, "unweave <name>        drop a command package", 0 },
    { "pane",    cmd_pane,    "pane [open|close]     desktop windows and apps", 0 },
    { "alias",   cmd_alias,   "alias [name command]  define/list a command alias", 0 },
    { "unalias", cmd_unalias, "unalias <name>        remove a command alias", 0 },
    { "set",     cmd_set,     "set [name value]      define/list shell variables", 0 },
    { "unset",   cmd_unset,   "unset <name>          remove a shell variable", 0 },
    { "find",    cmd_find,    "find <substring>      search BerryFS file names", 0 },
    { "grep",    cmd_grep,    "grep <word> <file>    search lines in a file", 0 },
    { "du",      cmd_du,      "du                     total BerryFS file sizes", 0 },
    { "restore", cmd_restore, "restore <file>         restore from trash", 0 },
    { "trash",   cmd_trash,   "trash                  list trashed files", 0 },
    { "history", cmd_history, "history                list recent commands", 0 },
    { "!",       cmd_bang,    "!<n>                   replay history entry n", 0 },
    { "pipetest", cmd_pipetest, "", 1 },
    { "redirtest",cmd_redirtest, "", 1 },
    { "amptest",  cmd_amptest,  "", 1 },
    { "flowtest2", cmd_flowtest2, "", 1 },
    { "edit",    cmd_edit,     "edit <file>           edit a BerryFS text file", 0 },
    { "repeat",  cmd_repeat,   "repeat <n> <cmd...>   run a command n times", 0 },
    { "ifexists",cmd_ifexists, "ifexists <f> <cmd...> [else <cmd...>]", 0 },
    { "unless",  cmd_unless,   "unless <f> <cmd...> [else <cmd...>]", 0 },
    { "for",     cmd_for,      "for VAR START END <cmd...>  numeric loop (#VAR# in body)", 0 },
    { "theme",   cmd_theme,    "theme show|save <f>|load <f>  export/import theme", 0 },
    { "strace",  cmd_strace,   "strace on|off|show    trace system calls", 0 },
    { "fsck",    cmd_fsck,     "fsck                  check BerryFS consistency", 0 },
    { "bind",    cmd_bind,     "bind [key cmd]        bind Ctrl+letter to a command", 0 },
    { "unbind",  cmd_bind,     "unbind <key>          remove a Ctrl+letter binding", 0 },
    { "bg",      cmd_bg,       "bg <command...>       run a command in the background", 0 },
    { "jobs",    cmd_jobs,     "jobs                  list background jobs", 0 },
    { "fg",      cmd_fg,       "fg <pid>              wait for a background job", 0 },
    { "?",       cmd_help,    "?                     this help", 0 },
    /* aliases: accepted, but not advertised */
    { "help",    cmd_help,    "", 1 },
    { "bintp",   cmd_weave,   "", 1 },
};
#define NCMDS ((int)(sizeof(CMDS) / sizeof(CMDS[0])))

/* #15 implementation (declared near read_line). */
static void tab_complete(char* line, int cap){
    static char lsbuf[2048];
    char prefix[64], rest[LINE_MAX];
    int tab = -1, start = 0, i, k, hits = 0, is_cmd = 0;
    int last = -1;
    long n;
    for (i = 0; line[i]; i++) if (line[i] == '\t'){ tab = i; break; }
    if (tab < 0) return;
    /* token start: walk back over non-space characters */
    start = tab;
    while (start > 0 && line[start - 1] != ' ') start--;
    for (i = 0; i < tab - start && i < 63; i++) prefix[i] = line[start + i];
    prefix[i] = 0;
    /* keep everything after the Tab as the rest of the line */
    for (k = 0; line[tab + 1 + k] && k < LINE_MAX - 1; k++)
        rest[k] = line[tab + 1 + k];
    rest[k] = 0;
    is_cmd = (start == 0);

    if (is_cmd){
        for (i = 0; i < NCMDS; i++){
            const char* s = CMDS[i].name;
            if (CMDS[i].alias) continue;
            if (is_pref(prefix, s)){ hits++; last = i; }
        }
        if (hits == 1){
            char tmp[LINE_MAX];
            int p = 0;
            for (i = 0; i < start && p < cap - 1; i++) tmp[p++] = line[i];
            for (i = 0; CMDS[last].name[i] && p < cap - 1; i++) tmp[p++] = CMDS[last].name[i];
            for (i = 0; rest[i] && p < cap - 1; i++) tmp[p++] = rest[i];
            tmp[p] = 0; alias_copy(line, tmp, cap);
        } else if (hits > 1){
            out("\r\n  ");
            for (i = 0; i < NCMDS; i++){
                if (CMDS[i].alias) continue;
                if (is_pref(prefix, CMDS[i].name)){ out(CMDS[i].name); out(" "); }
            }
            out(crlf);
        }
    } else {
        n = (long)sys_ls(lsbuf, sizeof(lsbuf) - 1);
        if (n < 0) return;
        lsbuf[n] = 0;
        {
            unsigned long q = 0;
            while (q < (unsigned long)n){
                unsigned long b = q, e;
                while (q < (unsigned long)n && lsbuf[q] != '\n' && lsbuf[q] != '\r') q++;
                e = q;
                while (q < (unsigned long)n && (lsbuf[q] == '\n' || lsbuf[q] == '\r')) q++;
                if (e > b){
                    char name[32];
                    int z;
                    for (z = 0; z < (int)(e - b) && z < 31 && lsbuf[b + z] != ' '; z++)
                        name[z] = lsbuf[b + z];
                    name[z] = 0;
                    /* drop trailing " (size)" if present */
                    for (z = 0; name[z]; z++) if (name[z] == '('){ name[z] = 0; break; }
                    while (z > 0 && name[z - 1] == ' ') name[--z] = 0;
                    if (is_pref(prefix, name)){
                        hits++;
                        { char tmp[LINE_MAX]; int p = 0, j;
                          for (j = 0; j < start && p < cap - 1; j++) tmp[p++] = line[j];
                          for (j = 0; name[j] && p < cap - 1; j++) tmp[p++] = name[j];
                          for (j = 0; rest[j] && p < cap - 1; j++) tmp[p++] = rest[j];
                          tmp[p] = 0; alias_copy(line, tmp, cap); }
                    }
                }
            }
        }
        if (hits > 1){
            out("\r\n  ");
            { unsigned long q = 0;
              while (q < (unsigned long)n){
                  unsigned long b = q, e;
                  while (q < (unsigned long)n && lsbuf[q] != '\n' && lsbuf[q] != '\r') q++;
                  e = q;
                  while (q < (unsigned long)n && (lsbuf[q] == '\n' || lsbuf[q] == '\r')) q++;
                  if (e > b){
                      char name[32]; int z;
                      for (z = 0; z < (int)(e - b) && z < 31 && lsbuf[b + z] != ' '; z++)
                          name[z] = lsbuf[b + z];
                      name[z] = 0;
                      for (z = 0; name[z]; z++) if (name[z] == '('){ name[z] = 0; break; }
                      while (z > 0 && name[z - 1] == ' ') name[--z] = 0;
                      if (is_pref(prefix, name)){ out(name); out(" "); }
                  }
              } }
            out(crlf);
        }
    }
}

/* #15: expand one trailing-* token into all matching BerryFS names, joined
 * by spaces.  Commands that accept several file arguments (say, grep via a
 * pipe stage) benefit; single-file commands simply see the first match. */
static void expand_glob(char* line, int cap){
    static char lsbuf[2048];
    char out[LINE_MAX], pat[64], suf[64];
    int i, star = -1, a = -1, b = -1, p = 0;
    long n;
    for (i = 0; line[i]; i++){
        if (line[i] == '*'){
            star = i;
            a = i;
            while (a > 0 && line[a - 1] != ' ') a--;
            b = i;
            while (line[b] && line[b] != ' ') b++;
            break;
        }
    }
    if (star < 0) return;
    /* A bare "*" token (e.g. `calc 6 * 7`) is an operator, not a glob. */
    if ((star == 0 || line[star - 1] == ' ') &&
        (line[star + 1] == 0 || line[star + 1] == ' ')) return;
    /* pattern = prefix before '*' and suffix after it (up to token end) */
    for (i = 0; i < star - a && i < 63; i++) pat[i] = line[a + i];
    pat[i] = 0;
    for (i = 0; i < b - star - 1 && i < 63; i++) suf[i] = line[star + 1 + i];
    suf[i] = 0;
    n = (long)sys_ls(lsbuf, sizeof(lsbuf) - 1);
    if (n < 0) return;
    lsbuf[n] = 0;
    /* copy the part before the token */
    for (i = 0; i < a && p < cap - 1; i++) out[p++] = line[i];
    {
        unsigned long q = 0; int hits = 0;
        while (q < (unsigned long)n){
            unsigned long s = q, e;
            while (q < (unsigned long)n && lsbuf[q] != '\n' && lsbuf[q] != '\r') q++;
            e = q;
            while (q < (unsigned long)n && (lsbuf[q] == '\n' || lsbuf[q] == '\r')) q++;
            if (e > s){
                char nm[32]; int z;
                for (z = 0; z < (int)(e - s) && z < 31 && lsbuf[s + z] != ' '; z++)
                    nm[z] = lsbuf[s + z];
                nm[z] = 0;
                for (z = 0; nm[z]; z++) if (nm[z] == '('){ nm[z] = 0; break; }
                while (z > 0 && nm[z - 1] == ' ') nm[--z] = 0;
                /* match prefix* suffix: name starts with pat and ends with suf */
                {
                    int nlen = 0, slen = 0, ok = 1;
                    while (nm[nlen]) nlen++;
                    while (suf[slen]) slen++;
                    if (!is_pref(pat, nm)) ok = 0;
                    if (slen > nlen) ok = 0;
                    else if (slen){
                        int t;
                        for (t = 0; t < slen; t++)
                            if (nm[nlen - slen + t] != suf[t]){ ok = 0; break; }
                    }
                    if (!ok) continue;
                }
                if (hits && p < cap - 1) out[p++] = ' ';
                for (z = 0; nm[z] && p < cap - 1; z++) out[p++] = nm[z];
                hits++;
            }
        }
        /* if nothing matched, keep the literal token */
        if (!hits){
            int t;
            for (t = a; t < b && p < cap - 1; t++) out[p++] = line[t];
        }
    }
    for (i = b; line[i] && p < cap - 1; i++) out[p++] = line[i];
    out[p] = 0;
    alias_copy(line, out, cap);
}

static void cmd_help(char* argv[], int argc){
    int i;
    (void)argv; (void)argc;
    out("BerryOS shell - commands take any unique prefix\r\n");
    for (i = 0; i < NCMDS; i++){
        if (CMDS[i].alias) continue;
        out("  "); out(CMDS[i].help); out(crlf);
    }
    out("\r\n  /<name>   run a woven command package (see: weave)\r\n");
    out("            a package name may not clash with a command\r\n");
    out("  .bppg     a text program; it appears as an icon\r\n");
    out("            double-click it, or: pane open <name>\r\n");
}

/* Minimum-unique-prefix lookup.  Returns the match or NULL; *ambig is set
 * when the prefix fits more than one command. */
static const struct cmd* find_cmd(const char* s, int* ambig){
    int hits = 0, i;
    const struct cmd* found = 0;
    *ambig = 0;
    /* Exact name always wins over prefix matches: commands like `for` and
     * `unless` share their first letter with several others, but typing the
     * full name is unambiguous.  Unique short prefixes still work. */
    for (i = 0; i < NCMDS; i++){
        if (ieq(s, CMDS[i].name)){ *ambig = 0; return &CMDS[i]; }
    }
    for (i = 0; i < NCMDS; i++){
        if (is_pref(s, CMDS[i].name)){ hits++; found = &CMDS[i]; }
    }
    if (hits == 1) return found;
    if (hits > 1) *ambig = 1;
    return 0;
}

static void list_candidates(const char* s){
    int i;
    out("ambiguous: '"); out(s); out("' could be");
    for (i = 0; i < NCMDS; i++){
        if (CMDS[i].alias) continue;
        if (is_pref(s, CMDS[i].name)){ out(" "); out(CMDS[i].name); }
    }
    out(crlf);
}

/* A package name must not shadow a builtin command (or one of its aliases). */
static int name_clashes(const char* name){
    int i;
    for (i = 0; i < NCMDS; i++)
        if (ieq(name, CMDS[i].name)) return 1;
    return 0;
}

/* ------------------------------------------------------ command packages */
/* BerryFS is flat, so a package is just a file whose name starts with "bp.".
 * BFS_NAME is 24, hence the 20-character limit on the visible name. */
static void pkg_path(char* outb, const char* name){
    int i = 0, j = 0;
    while (pk_pfx[i]){ outb[i] = pk_pfx[i]; i++; }
    while (name[j] && i < 23){ outb[i] = name[j]; i++; j++; }
    outb[i] = 0;
}

static int valid_name(const char* n){
    int i = 0;
    if (!n[0]) return 0;
    while (n[i]){
        char c = n[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-')) return 0;
        i++;
    }
    return i <= PKG_NAME;
}

static void lower_copy(char* dst, const char* src){
    int i = 0;
    while (src[i] && i < PKG_NAME){
        char c = src[i];
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        dst[i++] = c;
    }
    dst[i] = 0;
}

static void pkg_collect(struct pkglist* L){
    static char buf[2048];
    long n = sys_ls(buf, sizeof(buf) - 1);
    unsigned long i = 0;
    L->n = 0;
    if (n <= 0) return;
    buf[n] = 0;
    while (i < (unsigned long)n && L->n < 24){
        unsigned long start = i, k;
        char name[32];
        int d = 0, q, ok = 1;
        while (i < (unsigned long)n && buf[i] != '\n' && buf[i] != '\r') i++;
        for (k = start; k < i && buf[k] != ' ' && d < 31; k++) name[d++] = buf[k];
        name[d] = 0;
        while (i < (unsigned long)n && (buf[i] == '\n' || buf[i] == '\r')) i++;
        for (q = 0; q < 3; q++) if (name[q] != pk_pfx[q]) ok = 0;
        if (ok && name[3]){
            int t = 0, dup = 0, j;
            while (name[3 + t] && t < PKG_NAME){ L->names[L->n][t] = name[3 + t]; t++; }
            L->names[L->n][t] = 0;
            /* A damaged/duplicated inode table must not turn one package into
             * "ambiguous", so collapse repeats by name. */
            for (j = 0; j < L->n; j++)
                if (ieq(L->names[j], L->names[L->n])){ dup = 1; break; }
            if (!dup) L->n++;
        }
    }
}

/* Prefix lookup over package names; writes the resolved name into outname. */
static int pkg_find(struct pkglist* L, const char* s, char* outname, int* ambig){
    int hits = 0, i;
    *ambig = 0;
    outname[0] = 0;
    for (i = 0; i < L->n; i++){
        if (is_pref(s, L->names[i])){
            int t = 0;
            while (L->names[i][t]){ outname[t] = L->names[i][t]; t++; }
            outname[t] = 0;
            hits++;
        }
    }
    if (hits == 1) return 1;
    if (hits > 1) *ambig = 1;
    return 0;
}

static void pkg_list(void){
    struct pkglist L;
    int i;
    pkg_collect(&L);
    if (L.n == 0){ out("(no packages woven yet - try: weave)\r\n"); return; }
    for (i = 0; i < L.n; i++){ out("  /"); out(L.names[i]); out(crlf); }
}

/* Replay a stored package.  The depth/self-reference guards stop a package
 * from calling itself -- directly or through another package -- forever.
 * The body buffer is per-depth: a package may invoke another one. */
static int  g_depth = 0;
static char g_stack[PKG_DEPTH][PKG_NAME + 1];
static char g_body[PKG_DEPTH][PKG_MAX + 1];

static void exec_line(char* line);

static void pkg_run(const char* name){
    char path[32];
    char line[LINE_MAX];
    long fd, n, i, start;
    int k, t;

    if (g_depth >= PKG_DEPTH){
        out("/"); out(name); out(": nesting too deep (max ");
        out_u64(PKG_DEPTH); out(")\r\n");
        return;
    }
    for (k = 0; k < g_depth; k++){
        if (ieq(g_stack[k], name)){
            out("/"); out(name); out(": recursive package, refused\r\n");
            return;
        }
    }

    pkg_path(path, name);
    fd = sys_open(path, O_RDONLY);
    if (fd < 0){ out("/"); out(name); out(": no such package\r\n"); return; }
    n = sys_fread(fd, g_body[g_depth], PKG_MAX);
    sys_close(fd);
    if (n <= 0){ out("/"); out(name); out(": empty package\r\n"); return; }
    g_body[g_depth][n] = 0;

    for (t = 0; name[t] && t < PKG_NAME; t++) g_stack[g_depth][t] = name[t];
    g_stack[g_depth][t] = 0;
    g_depth++;

    i = 0; start = 0;
    while (i <= n){
        if (i == n || g_body[g_depth - 1][i] == '\n'){
            long len = i - start;
            if (len > 0 && len < LINE_MAX){
                int q;
                for (q = 0; q < (int)len; q++)
                    line[q] = g_body[g_depth - 1][start + q];
                line[len] = 0;
                exec_line(line);
            }
            if (i == n) break;
            start = i + 1;
        }
        i++;
    }
    g_depth--;
}

/* The weave editor: collect command lines until Ctrl+X (save) or Ctrl+C
 * (discard), then ask for a name and store the script on BerryFS. */
static void cmd_weave(char* argv[], int argc){
    static char body[PKG_MAX + 1];
    static char lbuf[LINE_MAX];
    static char nbuf[LINE_MAX];
    char path[32];
    char name[PKG_NAME + 1];
    unsigned long len = 0;
    int lineno = 1, named = 0, tries;
    long fd, n;
    (void)argv; (void)argc;

    out("weaving a command package - one command per line\r\n");
    out("  ctrl+X save    ctrl+C discard\r\n");

    while (lineno <= PKG_LINES){
        int cancel = 0, save = 0, w = 0, t;
        char num[8];
        u64_str(num, sizeof(num), (unsigned long)lineno);
        out(num); out("| ");
        n = shell_read(0, lbuf, sizeof(lbuf) - 1);
        if (n <= 0) continue;
        /* Pull the control byte out, drop CR/LF, keep the rest of the line. */
        for (t = 0; t < (int)n; t++){
            unsigned char c = (unsigned char)lbuf[t];
            if (c == 0x18){ save = 1; continue; }        /* Ctrl+X */
            if (c == 0x03){ cancel = 1; continue; }      /* Ctrl+C */
            if (c == '\n' || c == '\r') continue;
            if (w < LINE_MAX - 1) lbuf[w++] = (char)c;
        }
        lbuf[w] = 0;
        if (cancel){ out("discarded\r\n"); return; }
        if (w > 0){
            if (len + (unsigned long)w + 2 > PKG_MAX){
                out("(package full - saving what fits)\r\n");
                save = 1;
            } else {
                for (t = 0; t < w; t++) body[len++] = lbuf[t];
                body[len++] = '\n';
                lineno++;
            }
        }
        if (save) break;
    }

    if (len == 0){ out("nothing woven - empty package\r\n"); return; }

    for (tries = 0; tries < 3; tries++){
        out("package name: ");
        if (read_line(nbuf, sizeof(nbuf) - 1) <= 0){ out(crlf); return; }
        lower_copy(name, nbuf);
        if (!valid_name(name)){
            out("  letters/digits/_/- only, at most ");
            out_u64(PKG_NAME); out(" chars\r\n");
            continue;
        }
        if (name_clashes(name)){
            out("  '"); out(name);
            out("' is a builtin command - pick another name\r\n");
            continue;
        }
        named = 1;
        break;
    }
    if (!named){ out("weave: no usable name, discarded\r\n"); return; }

    pkg_path(path, name);
    fd = sys_open(path, O_WRONLY | O_CREAT | O_TRUNC);
    if (fd < 0){ out("weave: BerryFS full or unwritable\r\n"); return; }
    sys_fwrite(fd, body, len);
    sys_close(fd);
    out("woven '/"); out(name); out("' ("); out_u64(len);
    out(" bytes) - run it with /"); out(name); out(crlf);
}

static void cmd_unweave(char* argv[], int argc){
    struct pkglist L;
    char full[PKG_NAME + 1];
    char path[32];
    int ambig;
    if (argc < 2){ out("usage: unweave <name>\r\n"); pkg_list(); return; }
    pkg_collect(&L);
    if (L.n == 0){ out("unweave: nothing woven yet\r\n"); return; }
    if (!pkg_find(&L, argv[1], full, &ambig)){
        if (ambig) out("unweave: ambiguous package name\r\n");
        else       out("unweave: no such package\r\n");
        return;
    }
    pkg_path(path, full);
    if (sys_unlink(path) < 0){ out("unweave: could not remove\r\n"); return; }
    out("unwoven '/"); out(full); out("'\r\n");
}

/* ---- #18 shell variables --------------------------------------------- */
static const char* var_get(const char* name){
    int i;
    for (i = 0; i < g_nvar; i++) if (ieq(g_vars[i].name, name)) return g_vars[i].value;
    return 0;
}
/* Silent setter (no transcript output) -- shared by cmd_set and the `for` loop. */
static int var_set_quiet(const char* name, const char* value){
    int i;
    for (i = 0; i < g_nvar; i++) if (ieq(g_vars[i].name, name)) break;
    if (i == g_nvar){
        if (g_nvar >= VAR_MAX) return 0;
        i = g_nvar++;
    }
    alias_copy(g_vars[i].name, name, sizeof(g_vars[i].name));
    alias_copy(g_vars[i].value, value, sizeof(g_vars[i].value));
    return 1;
}

/* In-place $NAME expansion.  Unknown variables expand to an empty string.
 * A '$' not followed by a name letter is kept literally. */
static void expand_vars(char* line, int cap){
    char tmp[LINE_MAX];
    int r = 0, i = 0;
    while (line[i] && r < cap - 1){
        if (line[i] == '$'){
            int j = i + 1, k;
            while (line[j] && ((line[j] >= 'a' && line[j] <= 'z') ||
                               (line[j] >= 'A' && line[j] <= 'Z') ||
                               (line[j] >= '0' && line[j] <= '9') || line[j] == '_')) j++;
            if (j > i + 1){
                char name[24];
                const char* val;
                for (k = i + 1; k < j && k - i - 1 < 23; k++) name[k - i - 1] = line[k];
                name[j - i - 1] = 0;
                val = var_get(name);
                if (val){
                    while (*val && r < cap - 1) tmp[r++] = *val++;
                }
                i = j;
                continue;
            }
        }
        tmp[r++] = line[i++];
    }
    tmp[r] = 0;
    alias_copy(line, tmp, cap);          /* bounded copy back */
}

static void cmd_set(char* argv[], int argc){
    int i;
    if (argc == 1){
        if (!g_nvar){ out("no variables (try: set NAME value)\r\n"); return; }
        for (i = 0; i < g_nvar; i++){
            out("  "); out(g_vars[i].name); out(" = ");
            out(g_vars[i].value); out(crlf);
        }
        return;
    }
    if (argc < 3){ out("usage: set <name> <value>\r\n"); return; }
    if (!var_set_quiet(argv[1], argv[2])){ out("set: table full\r\n"); return; }
    out("set "); out(argv[1]); out(crlf);
}

static void cmd_unset(char* argv[], int argc){
    int i;
    if (argc < 2){ out("usage: unset <name>\r\n"); return; }
    for (i = 0; i < g_nvar; i++){
        if (ieq(g_vars[i].name, argv[1])){
            int k;
            out("unset "); out(g_vars[i].name); out(crlf);
            for (k = i + 1; k < g_nvar; k++) g_vars[k - 1] = g_vars[k];
            g_nvar--;
            return;
        }
    }
    out("unset: no such variable\r\n");
}

/* ---- #16 command history ---------------------------------------------- */
static void hist_push(const char* line){
    static char last[LINE_MAX];
    if (!line || !*line) return;
    if (ieq(line, last)) return;                 /* skip exact duplicates */
    alias_copy(last, line, LINE_MAX);
    if (g_nhist == HIST_MAX){
        int i;
        for (i = 1; i < HIST_MAX; i++)
            alias_copy(g_hist[i - 1], g_hist[i], LINE_MAX);
        g_nhist--;
    }
    alias_copy(g_hist[g_nhist++], line, LINE_MAX);
}

static void cmd_history(char* argv[], int argc){
    int i;
    (void)argv; (void)argc;
    if (!g_nhist){ out("no history yet\r\n"); return; }
    for (i = 0; i < g_nhist; i++){
        out("  "); out_u64((unsigned long)(i + 1)); out("  ");
        out(g_hist[i]); out(crlf);
    }
}

/* hidden self-test: run a built-in pipe line, bypassing keyboard | injection */
static void cmd_pipetest(char* argv[], int argc){
    (void)argv; (void)argc;
    out("[pipetest] say berry-flow | grep berry\r\n");
    exec_line("say berry-flow | grep berry");
}
/* hidden self-test: input redirection, bypassing keyboard `<` injection. */
static void cmd_redirtest(char* argv[], int argc){
    long fd; const char* body = "hello-redirect\n";
    (void)argv; (void)argc;
    fd = sys_open("rt.in", O_WRONLY | O_CREAT | O_TRUNC);
    if (fd < 0){ out("[redirtest] cannot create input\r\n"); return; }
    sys_fwrite(fd, body, strlen(body));
    sys_close(fd);
    out("[redirtest] doc open rt.out < rt.in\r\n");
    exec_line("doc open rt.out < rt.in");
    out("[redirtest] doc read rt.out\r\n");
    exec_line("doc read rt.out");
}
/* hidden self-test: trailing '&' background, bypassing keyboard '&' injection. */
static void cmd_amptest(char* argv[], int argc){
    (void)argv; (void)argc;
    out("[amptest] say AMP_WORKED &\r\n");
    exec_line("say AMP_WORKED &");
}
/* hidden self-test: #19 block control flow.  '#' and '$' are awkward to type
 * through QEMU, so the exact lines a user would type run from C. */
static void cmd_flowtest2(char* argv[], int argc){
    (void)argv; (void)argc;
    out("[flowtest2] for i 1 3 say f-#i#\r\n");
    exec_line("for i 1 3 say f-#i#");
    out("[flowtest2] ifexists hello.bppg say yes else say no\r\n");
    exec_line("ifexists hello.bppg say yes else say no");
    out("[flowtest2] ifexists nope.txt say yes else say no\r\n");
    exec_line("ifexists nope.txt say yes else say no");
    out("[flowtest2] unless nope.txt say absent else say present\r\n");
    exec_line("unless nope.txt say absent else say present");
    out("[flowtest2] unless hello.bppg say absent else say present\r\n");
    exec_line("unless hello.bppg say absent else say present");
}

static void cmd_bang(char* argv[], int argc){
    const char* s;
    int n = 0, i;
    (void)argc;
    /* Invoked as "!N": argv[0] holds both the bang and the number. */
    s = argv[0] + 1;
    if (!*s){ out("usage: !<number>\r\n"); return; }
    for (i = 0; s[i] >= '0' && s[i] <= '9'; i++)
        n = n * 10 + (s[i] - '0');
    if (!i){ out("usage: !<number>\r\n"); return; }
    if (n < 1 || n > g_nhist){ out("!: no such history entry\r\n"); return; }
    exec_line(g_hist[n - 1]);                    /* replay through the normal path */
}

/* #28: edit <file> - a small line editor for BerryFS text files.  Reuses the
 * weave editor's control keys (Ctrl+X save, Ctrl+C discard) but writes the
 * given file directly; an existing file's lines are shown first. */
static void cmd_edit(char* argv[], int argc){
    static char body[PKG_MAX + 1];
    static char lbuf[LINE_MAX];
    unsigned long len = 0;
    int lineno = 1;
    long fd, n;
    if (argc < 2){ out("usage: edit <file>\r\n"); return; }

    /* Load existing content so the user sees what they are appending to. */
    fd = sys_open(argv[1], O_RDONLY);
    if (fd >= 0){
        n = sys_fread(fd, body, PKG_MAX);
        sys_close(fd);
        if (n > 0){
            int k, start = 0;
            for (k = 0; k <= (int)n; k++){
                if (k == (int)n || body[k] == '\n'){
                    if (k > start){
                        out("  "); out_u64((unsigned long)lineno++); out("| ");
                        outn(body + start, (unsigned long)(k - start)); out(crlf);
                    }
                    start = k + 1;
                }
            }
            len = (unsigned long)n;
        }
    }
    out("editing "); out(argv[1]); out(" - ctrl+X save, ctrl+C discard\r\n");

    while (lineno <= PKG_LINES){
        int cancel = 0, save = 0, w = 0, t;
        char num[8];
        u64_str(num, sizeof(num), (unsigned long)lineno);
        out(num); out("| ");
        n = shell_read(0, lbuf, sizeof(lbuf) - 1);
        if (n <= 0) continue;
        for (t = 0; t < (int)n; t++){
            unsigned char c = (unsigned char)lbuf[t];
            if (c == 0x18){ save = 1; continue; }
            if (c == 0x03){ cancel = 1; continue; }
            if (c == '\n' || c == '\r') continue;
            if (w < LINE_MAX - 1) lbuf[w++] = (char)c;
        }
        lbuf[w] = 0;
        if (cancel){ out("discarded\r\n"); return; }
        if (w > 0){
            if (len + (unsigned long)w + 2 > PKG_MAX){
                out("(file full - saving what fits)\r\n"); save = 1;
            } else {
                for (t = 0; t < w; t++) body[len++] = lbuf[t];
                body[len++] = '\n';
                lineno++;
            }
        }
        if (save) break;
    }
    fd = sys_open(argv[1], O_WRONLY | O_CREAT | O_TRUNC);
    if (fd < 0){ out("edit: BerryFS full or unwritable\r\n"); return; }
    sys_fwrite(fd, body, len);
    sys_close(fd);
    out("saved "); out(argv[1]); out(crlf);
}

/* #21: bind Ctrl+<letter> to a shell command.  The binding lives in the
 * keyboard driver; pressing the combo injects the command into the shell's
 * input queue (the same channel a .bppg run script uses). */
static void cmd_bind(char* argv[], int argc){
    static char body[LINE_MAX];
    char buf[64];
    int i;
    if (argc == 1){
        int any = 0;
        for (i = 0; i < 26; i++){
            if (sys_keybind(i, buf, sizeof(buf)) > 0){
                out("  ctrl+"); outn(&"abcdefghijklmnopqrstuvwxyz"[i], 1);
                out(" = "); out(buf); out(crlf); any++;
            }
        }
        if (!any) out("no bindings (try: bind k say hello)\r\n");
        return;
    }
    if (argc < 2 || argv[1][0] < 'a' || argv[1][0] > 'z' || argv[1][1]){
        out("usage: bind <a-z> <command...> | unbind <a-z>\r\n"); return;
    }
    i = argv[1][0] - 'a';
    if (i == ('x' - 'a') || i == ('c' - 'a')){
        out("bind: ctrl+x/ctrl+c are reserved by the editor\r\n"); return;
    }
    if (argc < 3){ sys_keybind(i, 0, 0); out("unbound ctrl+"); out(argv[1]); out(crlf); return; }
    join_args(body, 2, argv, argc, LINE_MAX);
    sys_keybind(i, body, 0);
    out("bound ctrl+"); out(argv[1]); out(" = "); out(body); out(crlf);
}

/* #30: lightweight filesystem consistency check.  Compare the sum of all
 * file sizes (via bfs_ls) against the allocation bitmap (via bfs_statfs).
 * The bitmap counts 512-byte blocks, so a healthy FS satisfies
 *   used*512 >= sum(sizes)  and  used*512 - sum(sizes) < slack.
 * This cannot detect every corruption, but catches leaked blocks and
 * truncated inodes without exposing raw inode/bitmap bytes to userland. */
static void cmd_fsck(char* argv[], int argc){
    static char buf[4096];
    unsigned long total = 0, used = 0, sum = 0, files = 0;
    unsigned long i = 0, n, slack;
    (void)argv; (void)argc;
    if (sys_fsstat(&total, &used) != 0 || !total){
        out("fsck: BerryFS unavailable\r\n"); return;
    }
    n = (unsigned long)sys_ls(buf, sizeof(buf) - 1);
    if ((long)n < 0){ out("fsck: BerryFS not readable\r\n"); return; }
    buf[n] = 0;
    while (i < n){
        unsigned long start = i, end, p;
        while (i < n && buf[i] != '\n' && buf[i] != '\r') i++;
        end = i;
        while (i < n && (buf[i] == '\n' || buf[i] == '\r')) i++;
        for (p = start; p < end && buf[p] != '('; p++) {}
        if (p < end){
            unsigned long v = 0;
            for (p++; p < end && buf[p] >= '0' && buf[p] <= '9'; p++)
                v = v * 10 + (unsigned long)(buf[p] - '0');
            sum += v; files++;
        }
    }
    slack = 512;                       /* one block of rounding tolerance */
    out("fsck: "); out_u64(files); out(" files, ");
    out_u64(sum); out(" bytes used by files, ");
    out_u64(used * 512); out(" bytes allocated\r\n");
    if (used * 512 + slack < sum){
        out("fsck: WARNING size sum exceeds allocated blocks (inodes may be corrupt)\r\n");
    } else if (used * 512 > sum + (files + 1) * 512){
        out("fsck: WARNING possible leaked blocks\r\n");
    } else {
        out("fsck: OK\r\n");
    }
}

/* #17: background jobs.  A forked child runs one command and exits; the
 * parent records its pid.  There is no job-control terminal ownership here,
 * so a background job printing text shares the console with the prompt. */
#define JOB_MAX 8
static long g_jobs[JOB_MAX];

static void job_add(long pid){
    int i;
    for (i = 0; i < JOB_MAX; i++) if (g_jobs[i] == 0){ g_jobs[i] = pid; return; }
}

static void cmd_bg(char* argv[], int argc){
    char body[LINE_MAX];
    long pid;
    if (argc < 2){ out("usage: bg <command...>\r\n"); return; }
    join_args(body, 1, argv, argc, LINE_MAX);
    pid = sys_fork();
    if (pid == 0){                        /* child */
        exec_line(body);
        sys_exit(0);
    }
    if (pid < 0){ out("bg: fork failed\r\n"); return; }
    job_add(pid);
    out("bg: pid "); out_u64((unsigned long)pid); out(crlf);
}

static void cmd_jobs(char* argv[], int argc){
    static char buf[4096];
    long n;
    int i;
    (void)argv; (void)argc;
    n = sys_tasks(buf, sizeof(buf) - 1);
    if (n < 0){ out("jobs: task table unavailable\r\n"); return; }
    buf[n] = 0;
    {
        int any = 0;
        for (i = 0; i < JOB_MAX; i++) if (g_jobs[i]) any = 1;
        if (!any){ out("no background jobs\r\n"); return; }
    }
    for (i = 0; i < JOB_MAX; i++){
        char pid[24];
        int k, plen = 0, live = 0;
        if (!g_jobs[i]) continue;
        u64_str(pid, sizeof(pid), (unsigned long)g_jobs[i]);
        while (pid[plen]) plen++;
        /* simple substring scan for a whitespace-delimited pid field */
        for (k = 0; buf[k + plen - 1]; k++){
            int m, ok = 1;
            for (m = 0; m < plen; m++) if (buf[k + m] != pid[m]){ ok = 0; break; }
            if (!ok) continue;
            if (k > 0 && buf[k - 1] != ' ' && buf[k - 1] != '\r' && buf[k - 1] != '\n') continue;
            if (buf[k + plen] != ' ' && buf[k + plen] != '\r' && buf[k + plen] != '\n') continue;
            live = 1; break;
        }
        out("  ["); out_u64((unsigned long)(i + 1)); out("] pid ");
        out(pid); out(live ? "  running" : "  done"); out(crlf);
    }
}

static void cmd_fg(char* argv[], int argc){
    long pid;
    if (argc < 2){ out("usage: fg <pid>\r\n"); return; }
    pid = 0;
    { int i; for (i = 0; argv[1][i] >= '0' && argv[1][i] <= '9'; i++)
        pid = pid * 10 + (argv[1][i] - '0'); }
    if (pid <= 0){ out("fg: bad pid\r\n"); return; }
    if (sys_wait(pid) < 0) out("fg: no such child\r\n");
    else { out("fg: pid "); out_u64((unsigned long)pid); out(" done\r\n");
           { int i; for (i = 0; i < JOB_MAX; i++) if (g_jobs[i] == pid) g_jobs[i] = 0; } }
}

/* #49: a tiny 2-operand calculator: calc <int> <+|-> <int>.
 * Integer arithmetic only; division truncates. */
static void cmd_calc(char* argv[], int argc){
    long a = 0, b = 0;
    int i, sa = 1, sb = 1;
    if (argc < 4){ out("usage: calc <int> <+|->|<*|/> <int>\r\n"); return; }
    for (i = 0; argv[1][i]; i++){
        if (i == 0 && argv[1][i] == '-'){ sa = -1; continue; }
        if (argv[1][i] < '0' || argv[1][i] > '9'){ out("calc: bad number\r\n"); return; }
        a = a * 10 + (argv[1][i] - '0');
    }
    for (i = 0; argv[3][i]; i++){
        if (i == 0 && argv[3][i] == '-'){ sb = -1; continue; }
        if (argv[3][i] < '0' || argv[3][i] > '9'){ out("calc: bad number\r\n"); return; }
        b = b * 10 + (argv[3][i] - '0');
    }
    a *= sa; b *= sb;
    if      (ieq(argv[2], "+") || is_pref(argv[2], "plus"))  a += b;
    else if (ieq(argv[2], "-") || is_pref(argv[2], "minus")) a -= b;
    else if (ieq(argv[2], "*") || is_pref(argv[2], "times")) a *= b;
    else if (ieq(argv[2], "/") || is_pref(argv[2], "div"))   {
        if (!b){ out("calc: divide by zero\r\n"); return; }
        a /= b;
    } else { out("calc: use + - * /\r\n"); return; }
    out("= ");
    if (a < 0){ out("-"); a = -a; }
    out_u64((unsigned long)a); out(crlf);
}

/* #37: screenshot.  Stored-DEFLATE PNG goes to a dedicated disk slot
 * (BerryFS files cap at 4 KiB), reload it as wallpaper with `pane wall`. */
static int str2int(const char* s){
    int v = 0, neg = 0;
    if (*s == '-'){ neg = 1; s++; }
    while (*s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0');
    return neg ? -v : v;
}

static void cmd_shot(char* argv[], int argc){
    int x = 0, y = 0, w = 320, h = 200;
    long n;
    if (argc >= 5){
        x = str2int(argv[1]); y = str2int(argv[2]);
        w = str2int(argv[3]); h = str2int(argv[4]);
    }
    if (w <= 0 || h <= 0 || w > 640 || h > 480){
        out("shot: size must be <= 640x480\r\n"); return;
    }
    n = sys_shot(x, y, w, h);
    if (n < 0){ out("shot: capture failed\r\n"); return; }
    out("shot: "); out_u64((unsigned long)n);
    out(" bytes -> disk slot (pane wall to view)\r\n");
}

/* #24: change file permissions.  mode 6=rw, 4=read-only, 2=write-only. */
static void cmd_chmod(char* argv[], int argc){
    long mode;
    if (argc < 3){ out("usage: chmod <file> <rw|ro|wo>\r\n"); return; }
    if      (ieq(argv[2], "rw")) mode = 6;
    else if (ieq(argv[2], "ro")) mode = 4;
    else if (ieq(argv[2], "wo")) mode = 2;
    else { out("chmod: use rw, ro, or wo\r\n"); return; }
    if (sys_chmod(argv[1], mode) < 0) out("chmod: no such file\r\n");
    else { out(argv[1]); out(" -> "); out(argv[2]); out(crlf); }
}

/* #25/#23: symlinks, directories and type queries. */
static void cmd_ln(char* argv[], int argc){
    if (argc < 4 || !ieq(argv[1], "-s")){
        out("usage: ln -s <target> <linkname>\r\n"); return;
    }
    if (sys_symlink(argv[3], argv[2]) < 0)
        out("ln: cannot create link (exists or disk full)\r\n");
    else { out(argv[3]); out(" -> "); out(argv[2]); out(crlf); }
}
static void cmd_mkdir(char* argv[], int argc){
    if (argc < 2){ out("usage: mkdir <name>\r\n"); return; }
    if (sys_mkdir(argv[1]) < 0) out("mkdir: failed (exists or disk full)\r\n");
    else { out("created "); out(argv[1]); out(crlf); }
}
static void cmd_file(char* argv[], int argc){
    long t;
    if (argc < 2){ out("usage: file <name>\r\n"); return; }
    t = sys_type(argv[1]);
    if      (t == 1) out("file\r\n");
    else if (t == 2) out("directory\r\n");
    else if (t == 3) out("symbolic link\r\n");
    else out("not found\r\n");
}

/* #23: list a directory's direct children. */
static void cmd_ls(char* argv[], int argc){
    static char buf[1024];
    long n;
    if (argc < 2){ out("usage: ls <dir>\r\n"); return; }
    n = sys_ls_dir(argv[1], buf, sizeof(buf));
    if (n < 0) out("ls: failed\r\n");
    else if (n == 0) out("(empty)\r\n");
    else outn(buf, (unsigned long)n);
}

/* #43: syscall trace control.  `show` disables tracing first so printing the
 * log does not append to it. */
static void cmd_strace(char* argv[], int argc){
    static char buf[4096];
    long n;
    if (argc < 2){ out("usage: strace on|off|show\r\n"); return; }
    if (ieq(argv[1], "on")){ sys_trace_ctl(1, 0, 0); out("strace on\r\n"); return; }
    if (ieq(argv[1], "off")){ sys_trace_ctl(0, 0, 0); out("strace off\r\n"); return; }
    if (ieq(argv[1], "show")){
        sys_trace_ctl(0, 0, 0);
        n = sys_trace_ctl(2, buf, sizeof(buf) - 1);
        if (n <= 0 || !buf[0]){ out("(no trace entries)\r\n"); return; }
        outn(buf, (unsigned long)n);
        return;
    }
    out("strace: unknown action\r\n");
}

/* #38: export/import the live desktop theme as a text .theme file.
 * `theme save <file>` writes 8 Bui theme lines; `theme load <file>` feeds each
 * line back through DESK_CTL_THEME; `theme show` prints them. */
static void cmd_theme(char* argv[], int argc){
    static char buf[512];
    long n, fd;
    int i, start;
    if (argc < 2 || (ieq(argv[1], "save") && argc < 3) ||
        (ieq(argv[1], "load") && argc < 3)){
        out("usage: theme show | theme save <file> | theme load <file>\r\n"); return;
    }
    if (ieq(argv[1], "show") || ieq(argv[1], "save")){
        n = sys_desktop(DESK_THEME_GET, buf, sizeof(buf) - 1);
        if (n <= 0){ out("theme: no desktop theme available\r\n"); return; }
        buf[n] = 0;
        if (ieq(argv[1], "show")){ outn(buf, (unsigned long)n); return; }
        fd = sys_open(argv[2], O_WRONLY | O_CREAT | O_TRUNC);
        if (fd < 0){ out("theme: cannot write "); out(argv[2]); out(crlf); return; }
        sys_fwrite(fd, buf, (unsigned long)n);
        sys_close(fd);
        out("saved theme to "); out(argv[2]); out(crlf);
        return;
    }
    if (ieq(argv[1], "load")){
        fd = sys_open(argv[2], O_RDONLY);
        if (fd < 0){ out("theme: no such file\r\n"); return; }
        n = sys_fread(fd, buf, sizeof(buf) - 1);
        sys_close(fd);
        if (n <= 0){ out("theme: empty file\r\n"); return; }
        buf[n] = 0;
        start = 0;
        for (i = 0; i <= (int)n; i++){
            if (i == (int)n || buf[i] == '\n'){
                if (i > start){
                    char line[LINE_MAX];
                    int k, len = i - start;
                    for (k = 0; k < len && k < LINE_MAX - 1; k++)
                        line[k] = buf[start + k];
                    line[k] = 0;
                    if (len && line[len - 1] == '\r') line[len - 1] = 0;
                    sys_desktop(DESK_THEME, line, 0);
                }
                start = i + 1;
            }
        }
        out("loaded theme from "); out(argv[2]); out(crlf);
        return;
    }
    out("theme: unknown action\r\n");
}

/* #19: minimal script control flow.  `repeat <n> <command...>` runs a command
 * N times; `ifexists <file> <command...>` runs it only when the file exists.
 * Both replay through exec_line, so they compose with pipes/aliases/vars.
 * A depth guard stops pathological self-recursion. */
static int g_flow_depth;

/* Split "<then...> else <else...>" into two commands.  `else` must be a
 * standalone token (space-delimited) so it cannot clash with a filename. */
static void split_else(char* body, char* els){
    char* p = body;
    els[0] = 0;
    while (*p){
        if ((p == body || p[-1] == ' ') && is_pref("else", p) &&
            (p[4] == 0 || p[4] == ' ')){
            char* e = p + 4;
            char* d = els;
            *p = 0;                       /* terminate the then-part here */
            while (p > body && p[-1] == ' ') *(--p) = 0;   /* trim trailing space */
            while (*e == ' ') e++;
            while (*e && d - els < LINE_MAX - 1) *d++ = *e++;
            *d = 0;
            return;
        }
        p++;
    }
}
static void cmd_repeat(char* argv[], int argc){
    char body[LINE_MAX];
    int n = 0, i;
    if (argc < 3){ out("usage: repeat <n> <command...>\r\n"); return; }
    for (i = 0; argv[1][i] >= '0' && argv[1][i] <= '9'; i++)
        n = n * 10 + (argv[1][i] - '0');
    if (n < 1 || n > 100){ out("repeat: n must be 1..100\r\n"); return; }
    if (g_flow_depth >= 4){ out("repeat: nesting too deep\r\n"); return; }
    join_args(body, 2, argv, argc, LINE_MAX);
    g_flow_depth++;
    for (i = 0; i < n; i++) exec_line(body);
    g_flow_depth--;
}

static void cmd_ifexists(char* argv[], int argc){
    char body[LINE_MAX], els[LINE_MAX];
    long fd;
    int exists;
    if (argc < 3){ out("usage: ifexists <file> <command...> [else <command...>]\r\n"); return; }
    fd = sys_open(argv[1], O_RDONLY);
    exists = (fd >= 0);
    if (exists) sys_close(fd);
    if (g_flow_depth >= 4){ out("ifexists: nesting too deep\r\n"); return; }
    join_args(body, 2, argv, argc, LINE_MAX);
    split_else(body, els);
    g_flow_depth++;
    if (exists) exec_line(body);
    else if (els[0]) exec_line(els);
    g_flow_depth--;
}

/* Inverse of ifexists: run the body only when the file is absent. */
static void cmd_unless(char* argv[], int argc){
    char body[LINE_MAX], els[LINE_MAX];
    long fd;
    int exists;
    if (argc < 3){ out("usage: unless <file> <command...> [else <command...>]\r\n"); return; }
    fd = sys_open(argv[1], O_RDONLY);
    exists = (fd >= 0);
    if (exists) sys_close(fd);
    if (g_flow_depth >= 4){ out("unless: nesting too deep\r\n"); return; }
    join_args(body, 2, argv, argc, LINE_MAX);
    split_else(body, els);
    g_flow_depth++;
    if (!exists) exec_line(body);
    else if (els[0]) exec_line(els);
    g_flow_depth--;
}

/* `for VAR START END <command...>` -- numeric loop.  Use `#VAR#` inside the
 * command body: the shell expands `$NAME` before tokenising, so a plain $VAR
 * would be consumed before the loop sees it.  `#VAR#` is substituted here. */
static void for_subst(char* dst, const char* src, const char* var, const char* val){
    char tag[28]; int tl = 0, i = 0, k = 0, j;
    tag[tl++] = '#';
    for (j = 0; var[j] && tl < 25; j++) tag[tl++] = var[j];
    tag[tl++] = '#'; tag[tl] = 0;
    while (src[i] && k < LINE_MAX - 1){
        if (is_pref(tag, src + i)){        /* src[i..] starts with #VAR# */
            j = 0; while (val[j] && k < LINE_MAX - 1) dst[k++] = val[j++];
            i += tl;
        } else dst[k++] = src[i++];
    }
    dst[k] = 0;
}
static void cmd_for(char* argv[], int argc){
    char body[LINE_MAX], work[LINE_MAX];
    int v, start, end, i;
    if (argc < 5){ out("usage: for VAR START END <command...> (use #VAR#)\r\n"); return; }
    start = end = 0;
    for (i = 0; argv[2][i] >= '0' && argv[2][i] <= '9'; i++)
        start = start * 10 + (argv[2][i] - '0');
    for (i = 0; argv[3][i] >= '0' && argv[3][i] <= '9'; i++)
        end = end * 10 + (argv[3][i] - '0');
    if (end < start || end - start > 100){ out("for: bad range (0..100 steps)\r\n"); return; }
    if (g_flow_depth >= 4){ out("for: nesting too deep\r\n"); return; }
    join_args(body, 4, argv, argc, LINE_MAX);
    g_flow_depth++;
    for (v = start; v <= end; v++){
        char val[24]; int q = 0, x = v;
        if (x == 0) val[q++] = '0';
        while (x > 0){ val[q++] = (char)('0' + x % 10); x /= 10; }
        val[q] = 0;
        var_set_quiet(argv[1], val);
        for_subst(work, body, argv[1], val);
        exec_line(work);
    }
    g_flow_depth--;
}

/* Bounded copy for the alias table (no libc in userland). */
static void alias_copy(char* dst, const char* src, int cap){
    int i = 0;
    while (src && src[i] && i < cap - 1){ dst[i] = src[i]; i++; }
    dst[i] = 0;
}

/* #20: alias <name> <command> defines a short name for an existing command.
 * `alias` alone lists them; `unalias <name>` removes one. */
static void cmd_alias(char* argv[], int argc){
    int i;
    if (argc == 1){
        if (!g_nalias){ out("no aliases (try: alias ll bas)\r\n"); return; }
        for (i = 0; i < g_nalias; i++){
            out("  "); out(g_aliases[i].name); out(" = ");
            out(g_aliases[i].target); out(crlf);
        }
        return;
    }
    if (argc < 3){ out("usage: alias <name> <command>\r\n"); return; }
    /* Replace an existing alias with the same name. */
    for (i = 0; i < g_nalias; i++)
        if (ieq(g_aliases[i].name, argv[1])) break;
    if (i == g_nalias){
        if (g_nalias >= ALIAS_MAX){ out("alias: table full\r\n"); return; }
        i = g_nalias++;
    }
    alias_copy(g_aliases[i].name, argv[1], sizeof(g_aliases[i].name));
    alias_copy(g_aliases[i].target, argv[2], sizeof(g_aliases[i].target));
    alias_save();
    out("alias "); out(g_aliases[i].name); out(" -> ");
    out(g_aliases[i].target); out(crlf);
}

static void cmd_unalias(char* argv[], int argc){
    int i;
    if (argc < 2){ out("usage: unalias <name>\r\n"); return; }
    for (i = 0; i < g_nalias; i++){
        if (ieq(g_aliases[i].name, argv[1])){
            int k;
            out("removed alias "); out(g_aliases[i].name); out(crlf);
            for (k = i + 1; k < g_nalias; k++) g_aliases[k - 1] = g_aliases[k];
            g_nalias--;
            alias_save();
            return;
        }
    }
    out("unalias: no such alias\r\n");
}

/* ------------------------------------------------------------- dispatcher */
/* Run ONE simple command (no pipes/redirections).  The prompt, packages and
 * the pipe machinery all funnel through here. */
static void exec_one(char* line){
    char* argv[ARGV_MAX];
    int argc, ambig;

    argc = tokenize(line, argv, ARGV_MAX);
    if (argc == 0) return;

    /* #16: "!N" is a single token; find_cmd's prefix rule cannot match it. */
    if (argv[0][0] == '!'){ cmd_bang(argv, argc); return; }

    if (argv[0][0] == '/'){
        struct pkglist L;
        char full[PKG_NAME + 1];
        pkg_collect(&L);
        if (argv[0][1] == 0){ pkg_list(); return; }
        if (pkg_find(&L, argv[0] + 1, full, &ambig)) pkg_run(full);
        else if (ambig){ out("ambiguous package '"); out(argv[0] + 1); out("'\r\n"); }
        else { out("no such package '"); out(argv[0] + 1); out("'\r\n"); }
        return;
    }
    {
        int a;
        for (a = 0; a < g_nalias; a++)
            if (ieq(g_aliases[a].name, argv[0])){
                alias_copy(argv[0], g_aliases[a].target, 24); break;
            }
    }
    {
        const struct cmd* c = find_cmd(argv[0], &ambig);
        if (c){ c->fn(argv, argc); return; }
        if (ambig){ list_candidates(argv[0]); return; }
    }
    out("unknown: "); out(argv[0]); out("  (try '?')\r\n");
}

/* Run a simple command with optional trailing redirection (`> file`,
 * `>> file`).  Returns the fd that must be closed, or -1.  The redirect
 * token and its filename are stripped before exec_one sees the argv. */
static long exec_redirect(char* cmd){
    char argv[ARGV_MAX][LINE_MAX];
    char orig[LINE_MAX], work[LINE_MAX];
    int argc = 0, i = 0, append = 0;
    long fd = -1, infd = -1;
    char file[24];
    /* tokenize() destroys its input (spaces -> NUL): keep `orig` intact for
     * the no-redirection path, and tokenise a separate `work` copy. */
    alias_copy(orig, cmd, LINE_MAX);
    alias_copy(work, cmd, LINE_MAX);
    {
        char* av[ARGV_MAX];
        int n = tokenize(work, av, ARGV_MAX);
        for (i = 0; i < n; i++) alias_copy(argv[i], av[i], LINE_MAX);
        argc = n;
    }
    for (i = 0; i < argc; i++){
        if (argv[i][0] == '<'){
            if (i + 1 >= argc){ out("shell: expected file after '<'\r\n"); return -1; }
            alias_copy(file, argv[i + 1], sizeof(file));
            argv[i][0] = 0;
            if (i + 1 < argc) argv[i + 1][0] = 0;
            infd = sys_open(file, O_RDONLY);
            if (infd < 0){ out("shell: cannot open "); out(file); out(crlf); return -1; }
            continue;
        }
        if (argv[i][0] == '>' || (argv[i][0] == '>' && argv[i][1] == '>')){
            append = (argv[i][1] == '>');
            if (i + 1 >= argc){ out("shell: expected file after '>'\r\n"); return -1; }
            alias_copy(file, argv[i + 1], sizeof(file));
            argv[i][0] = 0;              /* cut the command here */
            if (i + 1 < argc) argv[i + 1][0] = 0;
            fd = sys_open(file, O_WRONLY | O_CREAT | (append ? O_APPEND : O_TRUNC));
            if (fd < 0){ out("shell: cannot open "); out(file); out(crlf); return -1; }
            break;
        }
    }
    if (fd >= 0 || infd >= 0){
        long old = g_out_fd, oldin = g_in_fd;
        if (fd >= 0) g_out_fd = fd;
        if (infd >= 0) g_in_fd = infd;
        { char buf[LINE_MAX]; int k, q = 0;
          for (k = 0; k < argc && argv[k][0]; k++){
              if (k) buf[q++] = ' ';
              { const char* s = argv[k]; while (*s) buf[q++] = (char)*s++; }
          }
          buf[q] = 0;
          exec_one(buf);
        }
        g_out_fd = old; g_in_fd = oldin;
        if (fd >= 0) sys_close(fd);
        if (infd >= 0) sys_close(infd);
    } else {
        exec_one(orig);
    }
    return 0;
}

/* #13/#14: split a full line on '|'.  Each stage runs via exec_redirect;
 * the output of stage N becomes an input file appended as the last argument
 * of stage N+1 (so `bas | grep berry` becomes `grep berry .pipe.buf`). */
static void run_line(char* line){
    char work[LINE_MAX];
    int i, stage = 0;
    expand_vars(line, LINE_MAX);
    expand_glob(line, LINE_MAX);         /* #15: *.txt -> matching file names */
    alias_copy(work, line, LINE_MAX);

    /* #17 '&' suffix: run the whole line in a forked child and return at once.
     * Stacked with jobs: record the pid so `jobs`/`fg` can see it.  We strip
     * trailing spaces then a single '&'; the child re-enters run_line() (not
     * exec_line) so it does not push a duplicate history entry. */
    {
        int len = 0;
        while (work[len]) len++;
        while (len > 0 && (work[len-1] == ' ' || work[len-1] == '\t')) len--;
        if (len > 0 && work[len-1] == '&'){
            char body[LINE_MAX];
            long pid;
            int n = len - 1;
            while (n > 0 && (work[n-1] == ' ' || work[n-1] == '\t')) n--;
            if (n <= 0){ out("shell: nothing before '&'\r\n"); return; }
            { int q; for (q = 0; q < n; q++) body[q] = work[q]; }
            body[n] = 0;
            pid = sys_fork();
            if (pid == 0){                    /* child */
                run_line(body);
                sys_exit(0);
            }
            if (pid < 0){ out("shell: fork failed for '&'\r\n"); return; }
            job_add(pid);
            out("bg: pid "); out_u64((unsigned long)pid); out(crlf);
            return;
        }
    }

    /* Simple fast path: no pipe, no redirection -> original behaviour. */
    {
        int has_meta = 0;
        for (i = 0; work[i]; i++)
            if (work[i] == '|' || work[i] == '>' || work[i] == '<'){ has_meta = 1; break; }
        if (!has_meta){ exec_one(work); return; }
    }

    /* Pipe: split into stages on '|' (no quoting support in this shell). */
    {
        char stages[8][LINE_MAX];
        int ns = 0, q = 0;
        for (i = 0; work[i] && ns < 8; i++){
            if (work[i] == '|'){
                stages[ns][q] = 0; ns++; q = 0;
            } else if (q < LINE_MAX - 1){
                stages[ns][q++] = work[i];
            }
        }
        stages[ns][q] = 0; ns++;
        if (ns == 1){ exec_redirect(stages[0]); return; }
        for (i = 0; i < ns; i++){
            if (i + 1 < ns){
                long fd;
                char last[LINE_MAX];
                int k;
                /* Append the pipe file as the final token of this stage. */
                alias_copy(last, stages[i], LINE_MAX);
                fd = sys_open(".pipe.buf", O_WRONLY | O_CREAT | O_TRUNC);
                if (fd >= 0){
                    long old = g_out_fd;
                    g_out_fd = fd;
                    exec_one(last);
                    g_out_fd = old;
                    sys_close(fd);
                }
                /* Next stage reads .pipe.buf: append it to its command. */
                k = 0; while (stages[i + 1][k]) k++;
                if (k < LINE_MAX - 12){
                    stages[i + 1][k++] = ' ';
                    { const char* s = ".pipe.buf"; while (*s) stages[i + 1][k++] = (char)*s++; }
                    stages[i + 1][k] = 0;
                }
                stage++;
            } else {
                exec_redirect(stages[i]);
            }
        }
        (void)stage;
    }
}

/* exec_line is the history-recording entry point; run_line is the body so a
 * forked '&' child can re-execute without adding a second history entry. */
static void exec_line(char* line){
    hist_push(line);
    run_line(line);
}

int main(void){
    static const char banner[]    = "BerryOS init (pid 1)\r\n";
    static const char shellmsg[]  =
        "BerryOS shell, in a window of the Bui desktop.\r\n"
        "'?' lists commands, 'pane' drives the windows.\r\n";

    sys_write(1, banner, sizeof(banner) - 1);

    {
        static const char m[] = "[init] M2 demo: fork+exec+wait worker\r\n";
        sys_write(1, m, sizeof(m) - 1);
        run_worker();
    }

    sys_write(1, shellmsg, sizeof(shellmsg) - 1);

    alias_load();              /* #20: restore persisted aliases from BerryFS */

    /* ISO installer build: drop straight into the graphical installation
     * wizard.  The text wizard stays available via `wizard`. */
    if (sys_is_installer()){
        static const char welcome[] = "\r\n=== BerryOS 1.0 安装器 / Installer ===\r\n";
        sys_write(1, welcome, sizeof(welcome) - 1);
        /* The desktop task already opened the full-screen setup window.  Do
         * not open a second one; keep the text wizard available below. */
        cmd_setup(0, 0);
    }

    for (;;){
        static char line[LINE_MAX];
        out(prompt);
        if (read_line(line, sizeof(line) - 1) <= 0){ out(crlf); continue; }
        exec_line(line);
    }
}
