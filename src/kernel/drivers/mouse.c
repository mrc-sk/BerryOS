/* SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * PS/2 mouse driver (M4 GUI).  The mouse is the PS/2 "auxiliary" device on the
 * slave PIC (IRQ 12).  We enable it, turn on data reporting, and feed 3-byte
 * packets from the controller into a tiny state machine.  gui.c reads the
 * resulting pointer position / button state.
 *
 * Hardware robustness: every wait on port 0x64 is BOUNDED.  On a machine with
 * no PS/2 controller (USB-only laptop, some virtual firmware) that port reads
 * 0xFF -- 0xFF & 0x02 never clears -- so an unbounded loop here hangs the
 * whole boot before the disk driver, BerryFS or the desktop ever start.  We
 * detect the absent controller, time out cleanly, and let the kernel carry on
 * with a text/shell-only experience. */
#include "berryos.h"

static int     m_x = 0;        /* current pointer position */
static int     m_y = 0;
static int     m_buttons = 0;  /* bit0 L, bit1 R, bit2 M */
static int     m_phase = 0;    /* packet assembly phase (0,1,2) */
static uint8_t m_pkt[3];

#define PS2_SPIN 200000

/* Wait for the controller input buffer (status bit 1) to drain.  Used before
 * every command byte.  0 on timeout -- never spin forever. */
static int ps2_ready_write(void){
    int t;
    for (t = 0; t < PS2_SPIN; t++)
        if (!(inb(0x64) & 0x02)) return 1;
    return 0;
}

/* Wait for a response byte on the data port, with a bounded spin. */
static int ps2_read_byte(uint8_t* out){
    int t;
    for (t = 0; t < PS2_SPIN; t++){
        if (inb(0x64) & 0x01){ *out = inb(0x60); return 1; }
    }
    return 0;
}

/* Discard bytes the controller already produced (e.g. the ACK to 0xA8), so a
 * later read returns the byte we actually asked for rather than a stale ACK. */
static void ps2_drain(void){
    int t;
    for (t = 0; t < PS2_SPIN && (inb(0x64) & 0x01); t++)
        (void)inb(0x60);
}

static void put_hex2(uint8_t v){
    static const char hd[] = "0123456789abcdef";
    serial_putc(hd[(v >> 4) & 0x0F]);
    serial_putc(hd[v & 0x0F]);
}

void mouse_init(void){
    uint8_t st, cfg, ack;

    /* 0xFF = floating bus / no controller.  Bail out immediately: the old
     * unbounded loops turned this into an unrecoverable boot hang.
     * NO_PS2 is a test-only override so the no-controller path can be
     * exercised on QEMU (which normally always provides an i8042). */
#ifdef NO_PS2
    st = 0xFF;
#else
    st = inb(0x64);
#endif
    if (st == 0xFF){
        serial_puts("[M4] PS/2 controller absent (0x");
        put_hex2(st);
        serial_puts("); mouse disabled, boot continues\r\n");
        return;
    }

    /* Enable the auxiliary (mouse) device on the PS/2 controller. */
    if (!ps2_ready_write()) goto fail;
    outb(0x64, 0xA8);
    ps2_drain();                         /* some controllers ACK 0xA8 */

    /* Read the controller configuration byte (command 0x20). */
    if (!ps2_ready_write()) goto fail;
    outb(0x64, 0x20);
    if (!ps2_read_byte(&cfg)) goto fail;
    cfg |= 0x02;                         /* enable IRQ12 (mouse interrupts) */
    cfg &= ~0x20;                        /* do NOT disable the mouse clock */
    if (!ps2_ready_write()) goto fail;
    outb(0x64, 0x60);
    if (!ps2_ready_write()) goto fail;
    outb(0x60, cfg);

    /* Enable mouse data reporting (command 0xD4 -> 0xF4).  A real mouse
     * answers 0xFA, but some controllers omit the ACK while still forwarding
     * packets -- so a missing/wrong ACK is only a warning, never a reason to
     * disable a mouse that may well work.  A genuine no-mouse machine simply
     * never asserts IRQ12, and the desktop falls back to keyboard-only. */
    if (!ps2_ready_write()) goto fail;
    outb(0x64, 0xD4);
    if (!ps2_ready_write()) goto fail;
    outb(0x60, 0xF4);
    if (!ps2_read_byte(&ack) || ack != 0xFA)
        serial_puts("[M4] PS/2 mouse: no 0xFA ack (continuing anyway)\r\n");

    m_phase = 0;
    pic_unmask(12);
    serial_puts("[M4] PS/2 mouse ready (IRQ12)\r\n");
    return;

fail:
    serial_puts("[M4] PS/2 mouse init timed out; mouse disabled, boot continues\r\n");
}

/* Called from the IRQ12 ISR (isr.c).  The mouse asserts one IRQ per packet,
 * but we drain everything that is pending to be safe.  Bounded for the same
 * reason as init: a stray IRQ on a system with no controller must not wedge
 * the interrupt handler. */
void mouse_isr(void){
    int guard = 64;
    while ((inb(0x64) & 0x20) && guard-- > 0){
        uint8_t d = inb(0x60);
        if (m_phase == 0){
            if ((d & 0x08) == 0) continue;   /* not the start of a packet */
            m_pkt[0] = d; m_phase = 1;
        } else if (m_phase == 1){
            m_pkt[1] = d; m_phase = 2;
        } else {
            m_pkt[2] = d; m_phase = 0;
            { int nb = m_pkt[0] & 0x07;
              if (nb != m_buttons){
                  serial_puts("[MOUSE] buttons=");
                  serial_hex((uint64_t)nb); serial_puts("\r\n");
              }
              m_buttons = nb; }
            m_x += (int8_t)m_pkt[1];
            m_y -= (int8_t)m_pkt[2];   /* screen y grows downward */
        }
    }
}

void mouse_get_xy(int* x, int* y){ *x = m_x; *y = m_y; }
int  mouse_get_buttons(void){ return m_buttons; }
void mouse_set_xy(int x, int y){ m_x = x; m_y = y; }
