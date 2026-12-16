/* #45/#46/#47: device-independent HID report parsers.  A real xHCI driver
 * feeds byte streams in here; until then user-space tests can inject reports
 * through SYS_HID so the parsing and gesture logic is verifiable in QEMU. */
#ifndef HID_H
#define HID_H
struct hid_kbd { unsigned int modifier; unsigned char key[6]; };
struct hid_mouse { unsigned int buttons; int dx, dy, wheel; };
struct hid_touch { unsigned int contacts; int x1, y1, x2, y2; int gesture; };
struct hid_pad { int lx, ly, rx, ry; unsigned int buttons; int hat; };

/* gesture bits */
#define HID_GEST_SCROLL 1
#define HID_GEST_ZOOM   2

int hid_parse_keyboard(const unsigned char* b, int n, struct hid_kbd* out);
int hid_parse_mouse(const unsigned char* b, int n, struct hid_mouse* out);
int hid_parse_touchpad(const unsigned char* b, int n, struct hid_touch* out);
int hid_parse_gamepad(const unsigned char* b, int n, struct hid_pad* out);

/* Latest parsed state, exposed to user space via SYS_HID. */
struct hid_state {
    struct hid_kbd    kbd;
    struct hid_mouse  mouse;
    struct hid_touch  touch;
    struct hid_pad    pad;
};
void hid_state_get(struct hid_state* out);
int  hid_inject(int kind, const unsigned char* b, int n); /* kind 0..3 */
void hid_selftest(void);
#endif
