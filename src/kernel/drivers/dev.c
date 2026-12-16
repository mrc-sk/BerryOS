/* SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * Copyright (C) mrc-sk and imjumping
 *
 * This program is free software: you can redistribute it and/or modify it under
 * the terms of the GNU Affero General Public License as published by the Free
 * Software Foundation, either version 3 of the License, or (at your option)
 * any later version.  See LICENSE for the full license text and the additional
 * non-commercial restriction terms that apply to this software.
 */
#include "berryos.h"
#include "dev.h"
#include "ata.h"
#include "fb.h"

/* =====================================================================
 * Device/driver registry -- the single source of truth for hardware
 * bring-up.  Every hardware driver is registered here and drivers_init()
 * brings them all up in order; main.c makes ONE call, not a scattered
 * sequence of individual *_init() calls.
 *
 * CPU / disk / framebuffer / keyboard / mouse are all in this table.
 * Firmware-level setup (GDT/IDT/PIC/PIT) and the memory subsystem stay in
 * kmain: they must run before kmalloc exists and are not devices.
 *
 * Some entry points take arguments or need a companion step; thin void(void)
 * adapters below make them registry-compatible without changing the drivers.
 * =================================================================== */

/* keyboard_init() followed by the decode-path self-test, which must run
 * before any task exists so it cannot race the IRQ handler. */
static void keyboard_bringup(void){
    keyboard_init();
    keyboard_selftest();
}

/* Order matters: CPU identification first (pure), then input devices, then
 * the disk controller (which probes PCI/AHCI internally via ata_init), then
 * the framebuffer framework.  fb_bind()/splash stay in kmain: they depend on
 * the bootloader's VBE handover parameters, not on the device framework. */
static const struct driver g_drivers[] = {
    { "cpu",      cpu_init,         NULL },
    { "keyboard", keyboard_bringup, NULL },
    { "mouse",    mouse_init,       NULL },
    { "ata",      ata_init,         NULL },   /* internally probes PCI + AHCI */
    { "fb",       fb_init,          NULL },
};

void drivers_init(void){
    int i;
    int n = (int)(sizeof(g_drivers) / sizeof(g_drivers[0]));

    serial_puts("[M4] device framework init (");
    serial_hex((uint64_t)n);
    serial_puts(" drivers)\r\n");

    for (i = 0; i < n; i++){
        serial_puts("  init ");
        serial_puts(g_drivers[i].name);
        serial_puts(" ... ");
        if (g_drivers[i].init) g_drivers[i].init();
        serial_puts("ok\r\n");
    }
}

/* #1.0: device manager -- list registered hardware drivers. */
long dev_list(char* buf, unsigned long n){
    long out = 0;
    int i, count = (int)(sizeof(g_drivers)/sizeof(g_drivers[0]));
    if (!buf || n < 2) return -1;
    buf[0] = 0;
    for (i = 0; i < count; i++){
        const char* s = g_drivers[i].name;
        while (*s && out + 1 < (long)n) { buf[out++] = *s++; }
        if (out + 3 >= (long)n) break;
        buf[out++] = '\r'; buf[out++] = '\n'; buf[out] = 0;
    }
    return out;
}
