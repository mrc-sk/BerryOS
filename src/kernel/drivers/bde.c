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
#include "bde.h"

/* =====================================================================
 * desk.bde loader.  The file is a packed binary system file written to disk
 * by mkimage.py (see bde.h for the exact layout).  We read it with ATA,
 * verify magic/version/CRC32, then copy the icon table and file-manager
 * geometry into static storage.  No text parsing, no .bppg/.bui involved.
 * =================================================================== */

static uint32_t le32(const uint8_t* p){
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* CRC-32/ISO-HDLC, table-free (a few hundred bytes of work at boot). */
static uint32_t bde_crc32(const uint8_t* p, unsigned long n){
    uint32_t crc = 0xFFFFFFFFu;
    unsigned long i;
    int k;
    for (i = 0; i < n; i++){
        crc ^= p[i];
        for (k = 0; k < 8; k++)
            crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)-(int32_t)(crc & 1u));
    }
    return ~crc;
}

int bde_load(struct bde_info* out){
    static uint8_t buf[BDE_MAX_BLOB];
    uint32_t magic, version, nicon, pool_off, pool_len, stored_crc, calc_crc;
    unsigned long need, sectors, got;
    int i;

    out->nicon = 0;
    out->fm_x = out->fm_y = 0;
    out->fm_w = out->fm_h = 0;
    if (!ata_present()) return -1;

    /* Read the 40-byte header first (one sector). */
    if (ata_read_sectors(BDE_LBA, 1, buf) != 1) return -1;
    if (le32(buf) != BDE_MAGIC){ serial_puts("[BDE] bad magic\r\n"); return -1; }
    version  = le32(buf + 4);
    nicon    = le32(buf + 8);
    pool_off = le32(buf + 12);
    pool_len = le32(buf + 16);
    if (version != BDE_VERSION || nicon == 0 || nicon > BDE_MAX_ICON) return -1;

    need = (unsigned long)pool_off + (unsigned long)pool_len;
    if (need > BDE_MAX_BLOB) return -1;
    sectors = (need + 511ul) / 512ul;
    got = 0;
    while (got < sectors){
        uint32_t chunk = (uint32_t)((sectors - got) > 128 ? 128 : (sectors - got));
        if (ata_read_sectors(BDE_LBA + (uint32_t)got, chunk,
                             buf + got * 512ul) != (int)chunk)
            return -1;
        got += chunk;
    }

    /* CRC over the whole blob with the stored crc (field #10, offset 36)
     * treated as zero.  Copy the blob's crc out, zero it in our buffer. */
    stored_crc = le32(buf + 36);
    buf[36] = buf[37] = buf[38] = buf[39] = 0;
    calc_crc = bde_crc32(buf, need);
    /* No need to restore the crc: the buffer is scratch and bde_load() is
     * called once at boot. */
    if (calc_crc != stored_crc){
        serial_puts("[BDE] CRC mismatch\r\n");
        return -1;
    }

    out->fm_x = (int)le32(buf + 20);
    out->fm_y = (int)le32(buf + 24);
    out->fm_w = (int)le32(buf + 28);
    out->fm_h = (int)le32(buf + 32);

    for (i = 0; i < (int)nicon; i++){
        const uint8_t* rec = buf + BDE_HDR_SIZE + (unsigned long)i * BDE_ICON_SIZE;
        uint32_t kind = le32(rec);
        uint32_t noff = le32(rec + 12);
        uint32_t nlen = le32(rec + 16);
        struct bde_app* a = &out->icon[i];
        unsigned long k;
        a->kind = (int)kind;
        a->glyph = (char)le32(rec + 4);
        a->tint = le32(rec + 8);
        a->bppgi = (int)le32(rec + 20);
        if (nlen >= BDE_NAME_SZ) nlen = BDE_NAME_SZ - 1;
        for (k = 0; k < nlen; k++){
            unsigned long src = (unsigned long)pool_off + (unsigned long)noff + k;
            a->name[k] = (src < need) ? (char)buf[src] : 0;
        }
        a->name[nlen] = 0;
    }
    out->nicon = (int)nicon;

    serial_puts("[BDE] desk.bde loaded: ");
    serial_hex((uint64_t)nicon);
    serial_puts(" icons, crc ok\r\n");
    return 0;
}
