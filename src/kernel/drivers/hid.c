/* #45/#46/#47: HID report parsing + gesture detection, no hardware needed. */
#include "hid.h"
#include "berryos.h"          /* serial_puts / serial_hex */

static struct hid_state g_hid;
static int g_last_dist, g_last_cy, g_have_touch;

int hid_parse_keyboard(const unsigned char* b, int n, struct hid_kbd* out){
    int i;
    if (!b || n < 8 || !out) return -1;
    out->modifier = b[0];
    for (i = 0; i < 6; i++) out->key[i] = b[2 + i];
    return 0;
}
int hid_parse_mouse(const unsigned char* b, int n, struct hid_mouse* out){
    if (!b || n < 4 || !out) return -1;
    out->buttons = b[0];
    out->dx = (signed char)b[1];
    out->dy = (signed char)b[2];
    out->wheel = (signed char)b[3];
    return 0;
}
/* Touchpad report: [contacts, x1lo,x1hi,y1lo,y1hi, x2lo,x2hi,y2lo,y2hi].
 * 12-bit coordinates.  Two contacts are compared with the previous report to
 * classify a two-finger scroll (centre moves) or pinch zoom (distance moves). */
int hid_parse_touchpad(const unsigned char* b, int n, struct hid_touch* out){
    int x1, y1, x2, y2, dist, cy, dx, dy;
    if (!b || n < 9 || !out) return -1;
    out->contacts = b[0] ? 2 : 1;
    x1 = b[1] | ((b[2] & 0x0F) << 8);
    y1 = b[3] | ((b[4] & 0x0F) << 8);
    x2 = b[5] | ((b[6] & 0x0F) << 8);
    y2 = b[7] | ((b[8] & 0x0F) << 8);
    out->x1 = x1; out->y1 = y1; out->x2 = x2; out->y2 = y2;
    out->gesture = 0;
    if (out->contacts == 2){
        dx = x2 - x1; dy = y2 - y1;
        dist = dx * dx + dy * dy;        /* squared distance avoids sqrt */
        cy = (y1 + y2) / 2;
        if (g_have_touch){
            int dd = dist - g_last_dist, dc = cy - g_last_cy;
            if (dd > 4000 || dd < -4000) out->gesture |= HID_GEST_ZOOM;
            if (dc > 30 || dc < -30) out->gesture |= HID_GEST_SCROLL;
        }
        g_last_dist = dist; g_last_cy = cy; g_have_touch = 1;
    } else g_have_touch = 0;
    return 0;
}
/* Gamepad: [lx,ly,rx,ry,btn_lo,btn_hi,hat,reserved]; axes are signed -128..127. */
int hid_parse_gamepad(const unsigned char* b, int n, struct hid_pad* out){
    if (!b || n < 7 || !out) return -1;
    out->lx = (signed char)b[0]; out->ly = (signed char)b[1];
    out->rx = (signed char)b[2]; out->ry = (signed char)b[3];
    out->buttons = (unsigned int)b[4] | ((unsigned int)b[5] << 8);
    out->hat = b[6] & 0x0F;
    return 0;
}
void hid_state_get(struct hid_state* out){
    if (out) *out = g_hid;
}
int hid_inject(int kind, const unsigned char* b, int n){
    if (kind == 0) return hid_parse_keyboard(b, n, &g_hid.kbd);
    if (kind == 1) return hid_parse_mouse(b, n, &g_hid.mouse);
    if (kind == 2) return hid_parse_touchpad(b, n, &g_hid.touch);
    if (kind == 3) return hid_parse_gamepad(b, n, &g_hid.pad);
    return -1;
}

/* #45/#46/#47: run all four parsers over synthetic reports and print what
 * they decoded.  This is the smoke hook -- no USB controller is required. */
void hid_selftest(void){
    static const unsigned char kb[] = {0x05,0,0x04,0x1F,0,0,0,0};   /* Ctrl+A */
    static const unsigned char mo[] = {0x01,0xF6,0x0A,0x02};        /* L, -10,+10, wheel 2 */
    static const unsigned char t1[] = {2,0x40,0x01,0x80,0x02,0x80,0x02,0x80,0x02};
    static const unsigned char t2[] = {2,0x40,0x01,0x80,0x02,0xE0,0x03,0x80,0x02}; /* spread */
    static const unsigned char pa[] = {0x80,0x00,0x7F,0x00,0x01,0x00,0x08,0};
    struct hid_kbd k; struct hid_mouse m; struct hid_touch t; struct hid_pad p;
    serial_puts("[HID] keyboard ");
    if (hid_parse_keyboard(kb, sizeof(kb), &k) == 0){
        serial_hex(k.modifier); serial_puts(":"); serial_hex(k.key[0]);
    }
    serial_puts("\r\n[HID] mouse ");
    if (hid_parse_mouse(mo, sizeof(mo), &m) == 0){
        serial_hex(m.buttons); serial_puts(":"); serial_hex((unsigned int)m.dx);
        serial_puts(":"); serial_hex((unsigned int)m.dy);
        serial_puts(":"); serial_hex((unsigned int)m.wheel);
    }
    serial_puts("\r\n[HID] touchpad ");
    hid_parse_touchpad(t1, sizeof(t1), &t);
    hid_parse_touchpad(t2, sizeof(t2), &t);
    serial_hex((unsigned int)t.gesture);
    serial_puts("\r\n[HID] gamepad ");
    if (hid_parse_gamepad(pa, sizeof(pa), &p) == 0){
        serial_hex((unsigned int)(p.lx + 128)); serial_puts(":");
        serial_hex(p.buttons); serial_puts(":"); serial_hex((unsigned int)p.hat);
    }
    serial_puts("\r\n");
}
