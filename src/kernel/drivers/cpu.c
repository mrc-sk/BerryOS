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

/* =====================================================================
 * CPU identification driver.  Every x86-64 CPU supports CPUID; we read the
 * vendor string, family/model and a couple of feature flags and log them.
 * Registered in dev.c alongside fb/ata/keyboard/mouse -- part of "all
 * hardware drivers in one registry".  No side effects beyond the log.
 * =================================================================== */

struct cpuid_regs {
    uint32_t eax, ebx, ecx, edx;
};

static void cpuid(uint32_t leaf, struct cpuid_regs* r){
    uint32_t a, b, c, d;
    __asm__ volatile("cpuid"
                     : "=a"(a), "=b"(b), "=c"(c), "=d"(d)
                     : "a"(leaf), "c"(0));
    r->eax = a; r->ebx = b; r->ecx = c; r->edx = d;
}

void cpu_init(void){
    struct cpuid_regs r;
    char vendor[13];
    int family, model;

    cpuid(0, &r);
    /* Vendor is in EBX/EDX/ECX as 12 ASCII bytes, little-endian per register. */
    vendor[0]  = (char)(r.ebx       & 0xFF);
    vendor[1]  = (char)((r.ebx>>8)  & 0xFF);
    vendor[2]  = (char)((r.ebx>>16) & 0xFF);
    vendor[3]  = (char)((r.ebx>>24) & 0xFF);
    vendor[4]  = (char)(r.edx       & 0xFF);
    vendor[5]  = (char)((r.edx>>8)  & 0xFF);
    vendor[6]  = (char)((r.edx>>16) & 0xFF);
    vendor[7]  = (char)((r.edx>>24) & 0xFF);
    vendor[8]  = (char)(r.ecx       & 0xFF);
    vendor[9]  = (char)((r.ecx>>8)  & 0xFF);
    vendor[10] = (char)((r.ecx>>16) & 0xFF);
    vendor[11] = (char)((r.ecx>>24) & 0xFF);
    vendor[12] = 0;

    serial_puts("[CPU] vendor: ");
    serial_puts(vendor);
    serial_puts(" (max leaf ");
    serial_hex((uint64_t)r.eax);
    serial_puts(")\r\n");

    if (r.eax >= 1){
        cpuid(1, &r);
        family = (int)((r.eax >> 8) & 0xF);
        model  = (int)((r.eax >> 4) & 0xF);
        serial_puts("[CPU] family ");
        serial_hex((uint64_t)(unsigned)family);
        serial_puts(" model ");
        serial_hex((uint64_t)(unsigned)model);
        serial_puts(" | features:");
        if (r.edx & (1u << 15)) serial_puts(" cmov");
        if (r.edx & (1u << 23)) serial_puts(" mmx");
        if (r.edx & (1u << 25)) serial_puts(" sse");
        if (r.edx & (1u << 26)) serial_puts(" sse2");
        if (r.ecx & (1u << 28)) serial_puts(" avx");
        serial_puts("\r\n");
    }
}
