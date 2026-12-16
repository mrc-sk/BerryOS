/* #12: lock screen.  Intercepts raw scan codes while locked so the typed PIN
 * never reaches the shell's input ring (no plaintext on screen / in logs).
 * The password itself is stored only as an FNV-1a hash by syscfg.c. */
#include "berryos.h"
#include "fb.h"
#include "bui.h"

static int  g_locked = 0;
static char g_pw[16];
static int  g_pwlen = 0;
static int  g_fail  = 0;                 /* last attempt failed */
static int  g_dirty = 0;                 /* redraw requested (consumed by desktop) */
static uint64_t g_lock_tick;

/* The desktop main loop repaints when input changed the lock UI.  Painting a
 * full-screen gradient inside the keyboard ISR would be far too slow. */
int lock_consume_dirty(void){ int d = g_dirty; g_dirty = 0; return d; }

/* scan-code set 1 -> digit, for top row and keypad. */
static char pin_char(uint8_t sc){
    if (sc >= 0x02 && sc <= 0x0A) return (char)('1' + (sc - 0x02)); /* 1..9 */
    if (sc == 0x0B) return '0';
    if (sc >= 0x52 && sc <= 0x5A) return (char)('0' + (sc - 0x52)); /* numpad */
    return 0;
}

int  lock_is_active(void){ return g_locked; }
void lock_cancel(void){ g_locked = 0; g_pwlen = 0; g_fail = 0; }

void lock_engage(void){
    if (g_locked) return;                    /* already locked: never reset PIN */
    if (!syscfg_has_password()) return;
    g_locked = 1; g_pwlen = 0; g_fail = 0; g_dirty = 1;
    g_lock_tick = timer_ticks();
    serial_puts("[LOCK] engaged\r\n");
}

/* Full-screen lock painting.  Uses the same Bui primitives as the desktop. */
void lock_draw(void){
    int w = (int)g_fb.width, h = (int)g_fb.height, row, cx, i;
    if (!w || !h) return;
    /* vertical gradient */
    for (row = 0; row < h; row++){
        int t = (row * 100) / h;
        int r = 0x0A + ((0x1E - 0x0A) * t) / 100;
        int g = 0x12 + ((0x32 - 0x12) * t) / 100;
        int b = 0x22 + ((0x55 - 0x22) * t) / 100;
        bui_fill(0, row, w, 1, (uint32_t)((r << 16) | (g << 8) | b));
    }
    bui_fill(0, h / 3, w, 2, 0x2F6E5A);
    bui_text_c(w / 2, h / 3 - 46, 0x6CA8FF, "BerryOS 1.0", 3);
    bui_text_c(w / 2, h / 3 + 18, 0xE6E6E6, "系统已锁定", 2);
    bui_text_c(w / 2, h / 3 + 62, 0x9FB0C4, "输入密码后按回车解锁", 1);

    /* password dots */
    cx = w / 2 - (g_pwlen * 20) / 2;
    for (i = 0; i < g_pwlen; i++)
        bui_fill(cx + i * 20, h / 3 + 100, 12, 12, 0x9BD770);

    if (g_fail)
        bui_text_c(w / 2, h / 3 + 140, 0xE05C7A, "密码错误，请重试", 1);

    /* elapsed seconds (small) */
    {
        unsigned long sec = (timer_ticks() - g_lock_tick) / 100;
        char buf[16]; int n = 0, v = (int)sec, tmp[8], t = 0;
        if (v){ while (v){ tmp[t++] = (char)('0' + v % 10); v /= 10; } }
        else tmp[t++] = '0';
        buf[n++] = '0' + 0; /* leading '0' minute */
        buf[n++] = ':';
        while (t > 0) buf[n++] = tmp[--t];
        buf[n] = 0;
        bui_text_c(w / 2, h - 50, 0x6E7A8C, buf, 1);
    }
}

/* Return 1 when the scan code was consumed by the lock screen. */
int lock_key_filter(uint8_t sc){
    if (!g_locked) return 0;
    /* break codes: ignore except shift tracking is irrelevant here */
    if (sc & 0x80) return 1;
    if (sc == 0x1C){                          /* Enter: verify */
        if (syscfg_check_password(g_pw)){
            lock_cancel();
            serial_puts("[LOCK] unlocked\r\n");
            extern void desktop_wake_lock(void);
            desktop_wake_lock();
        } else {
            g_pwlen = 0; g_fail = 1;
            serial_puts("[LOCK] bad password\r\n");
        }
        return 1;
    }
    if (sc == 0x0E){                          /* Backspace */
        if (g_pwlen > 0) g_pwlen--;
        g_fail = 0; g_dirty = 1;
        return 1;
    }
    if (sc == 0x01){                          /* Esc: clear entry */
        g_pwlen = 0; g_fail = 0; g_dirty = 1; return 1;
    }
    { char c = pin_char(sc);
      if (c && g_pwlen < 15){ g_pw[g_pwlen++] = c; g_fail = 0; g_dirty = 1; } }
    return 1;                                 /* consume every key while locked */
}
