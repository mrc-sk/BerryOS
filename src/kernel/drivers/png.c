/* SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * Copyright (C) mrc-sk and imjumping
 *
 * This program is free software: you can redistribute it and/or modify it under
 * the terms of the GNU Affero General Public License as published by the Free
 * Software Foundation, either version 3 of the License, or (at your option)
 * any later version.  See LICENSE for the full license text and the additional
 * non-commercial restriction terms that apply to this software.
 *
 * A small freestanding PNG decoder for wallpaper bitmaps.  BerryFS caps a file
 * at 4096 bytes, so the image is a highly-compressible gradient; decoding it
 * still needs a real DEFLATE inflate, which lives here (no zlib in -nostdlib).
 * Everything is integer-only: the kernel is built -mno-sse.
 */
#include "png.h"
#include "fb.h"          /* #37: fb_get_pixel for screenshots */

/* ---- bounds ------------------------------------------------------- */
#define PNG_MAX_PIXELS 8000000u
#define PNG_MAX_BITS   15

/* ---- big-endian readers ------------------------------------------- */
static uint32_t be32(const uint8_t* p){
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8)  | (uint32_t)p[3];
}

/* ===================================================================
 * DEFLATE inflate
 * =================================================================== */
struct bits {
    const uint8_t* src;
    unsigned long  len;
    unsigned long  pos;    /* next byte */
    uint32_t       bitbuf;
    int            bitcnt;
};

static int getbit(struct bits* b){
    if (b->bitcnt == 0){
        if (b->pos >= b->len) return -1;
        b->bitbuf = b->src[b->pos++];
        b->bitcnt = 8;
    }
    int v = (int)(b->bitbuf & 1u);
    b->bitbuf >>= 1;
    b->bitcnt--;
    return v;
}

static int getbits(struct bits* b, int n){
    int v = 0, i;
    for (i = 0; i < n; i++){
        int bit = getbit(b);
        if (bit < 0) return -1;
        v |= bit << i;
    }
    return v;
}

/* A canonical Huffman code: sorted symbols by code length, with the first
 * code and count per length.  Decoding follows puff.c's incremental method. */
struct huff {
    uint16_t count[PNG_MAX_BITS + 1];
    uint16_t symbol[288];     /* sorted by (length, symbol) */
};

static void huff_build(struct huff* h, const uint8_t* lengths, int n){
    int i, len, sum = 0;
    uint16_t offs[PNG_MAX_BITS + 1];
    for (len = 0; len <= PNG_MAX_BITS; len++) h->count[len] = 0;
    for (i = 0; i < n; i++) if (lengths[i]) h->count[lengths[i]]++;
    h->count[0] = 0;
    for (len = 1; len <= PNG_MAX_BITS; len++){
        offs[len] = (uint16_t)sum;
        sum += h->count[len];
    }
    for (i = 0; i < n; i++){
        int l = lengths[i];
        if (l) h->symbol[offs[l]++] = (uint16_t)i;
    }
}

static int huff_decode(struct bits* b, const struct huff* h){
    int code = 0, first = 0, index = 0, len;
    for (len = 1; len <= PNG_MAX_BITS; len++){
        int bit = getbit(b);
        if (bit < 0) return -1;
        code |= bit;
        {
            int count = h->count[len];
            if (code - first < count) return h->symbol[index + (code - first)];
            index += count;
            first = (first + count) << 1;
        }
        code <<= 1;
    }
    return -1;
}

static const uint16_t LBASE[29] = {
    3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,
    67,83,99,115,131,163,195,227,258
};
static const uint8_t LEXT[29] = {
    0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0
};
static const uint16_t DBASE[30] = {
    1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,
    1025,1537,2049,3073,4097,6145,8193,12289,16385,24577
};
static const uint8_t DEXT[30] = {
    0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13
};

/* Output sink: decompressed bytes go here. */
struct outbuf {
    uint8_t* p;
    unsigned long cap;
    unsigned long len;
};

static int emit(struct outbuf* o, uint8_t c){
    if (o->len >= o->cap) return -1;
    o->p[o->len++] = c;
    return 0;
}

/* Decode one block.  lh/dh are the literal/length and distance Huffman tables. */
static int inflate_block(struct bits* b, struct outbuf* o,
                         const struct huff* lh, const struct huff* dh){
    for (;;){
        int s = huff_decode(b, lh);
        if (s < 0) return -1;
        if (s < 256){
            if (emit(o, (uint8_t)s)) return -1;
        } else if (s == 256){
            return 0;                       /* end of block */
        } else {
            int li = s - 257;
            int di, length, dist, x, k;
            if (li >= 29) return -1;
            length = LBASE[li];
            x = getbits(b, LEXT[li]); if (x < 0) return -1;
            length += x;
            di = huff_decode(b, dh);
            if (di < 0 || di >= 30) return -1;
            dist = DBASE[di];
            x = getbits(b, DEXT[di]); if (x < 0) return -1;
            dist += x;
            if ((unsigned long)dist > o->len) return -1;
            for (k = 0; k < length; k++){
                uint8_t c = o->p[o->len - (unsigned long)dist];
                if (emit(o, c)) return -1;
            }
        }
    }
}

/* Fixed and dynamic Huffman block dispatch. */
static int inflate_codes(struct bits* b, struct outbuf* o, int type){
    struct huff lh, dh;
    if (type == 1){
        uint8_t ll[288], dl[30];
        int i;
        for (i = 0;   i < 144; i++) ll[i] = 8;
        for (i = 144; i < 256; i++) ll[i] = 9;
        for (i = 256; i < 280; i++) ll[i] = 7;
        for (i = 280; i < 288; i++) ll[i] = 8;
        for (i = 0; i < 30; i++) dl[i] = 5;
        huff_build(&lh, ll, 288);
        huff_build(&dh, dl, 30);
        return inflate_block(b, o, &lh, &dh);
    } else if (type == 2){
        static const uint8_t order[19] = {
            16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15
        };
        /* zlib permits hlit+hdist up to 286+32=318 even though the meaningful
         * ranges are 257-286 / 1-32.  Size for the worst case: a 288-entry
         * array used to overflow here and corrupt dl[], breaking decoding. */
        uint8_t cl[19] = {0}, ll[320], dl[32];
        struct huff clh;
        int hlit, hdist, hclen, i, total;
        hlit  = getbits(b, 5); if (hlit  < 0) return -1; hlit  += 257;
        hdist = getbits(b, 5); if (hdist < 0) return -1; hdist += 1;
        hclen = getbits(b, 4); if (hclen < 0) return -1; hclen += 4;
        for (i = 0; i < hclen; i++){
            int v = getbits(b, 3);
            if (v < 0) return -1;
            cl[order[i]] = (uint8_t)v;
        }
        huff_build(&clh, cl, 19);
        total = hlit + hdist;
        for (i = 0; i < total; ){
            int sym = huff_decode(b, &clh);
            if (sym < 0) return -1;
            if (sym < 16){ ll[i++] = (uint8_t)sym; }
            else if (sym == 16){
                int rep, v;
                if (i == 0) return -1;
                rep = getbits(b, 2); if (rep < 0) return -1; rep += 3;
                v = ll[i - 1];
                while (rep-- > 0){ if (i >= total) return -1; ll[i++] = (uint8_t)v; }
            } else if (sym == 17){
                int rep = getbits(b, 3); if (rep < 0) return -1; rep += 3;
                while (rep-- > 0){ if (i >= total) return -1; ll[i++] = 0; }
            } else {                          /* sym == 18 */
                int rep = getbits(b, 7); if (rep < 0) return -1; rep += 11;
                while (rep-- > 0){ if (i >= total) return -1; ll[i++] = 0; }
            }
        }
        for (i = 0; i < hdist; i++) dl[i] = ll[hlit + i];  /* split the two alphabets */
        huff_build(&lh, ll, hlit);
        huff_build(&dh, dl, hdist);
        return inflate_block(b, o, &lh, &dh);
    }
    return -1;
}

/* Inflate a zlib stream (2-byte header + deflate + 4-byte adler). */
static int zinflate(const uint8_t* src, unsigned long len, struct outbuf* o){
    struct bits b;
    int final;
    if (len < 6) return -1;
    b.src = src + 2;                        /* skip CMF/FLG */
    b.len = len - 2;
    b.pos = 0; b.bitbuf = 0; b.bitcnt = 0;
    do {
        int type;
        final = getbit(&b); if (final < 0) return -1;
        type  = getbits(&b, 2); if (type < 0) return -1;
        if (type == 0){
            /* Stored block: byte-align, then LEN / NLEN (little-endian) and
             * LEN literal bytes straight from the stream. */
            int l, nl, j;
            b.bitbuf = 0; b.bitcnt = 0;
            if (b.pos + 4 > b.len) return -1;
            l  = b.src[b.pos] | (b.src[b.pos + 1] << 8);
            nl = b.src[b.pos + 2] | (b.src[b.pos + 3] << 8);
            b.pos += 4;
            if (((l ^ 0xFFFF) & 0xFFFF) != (nl & 0xFFFF)) return -1;
            for (j = 0; j < l; j++){
                if (b.pos >= b.len) return -1;
                if (emit(o, b.src[b.pos++])) return -1;
            }
        } else if (type == 1 || type == 2){
            if (inflate_codes(&b, o, type)) return -1;
        } else {
            return -1;
        }
    } while (!final);
    return 0;
}

/* ---- PNG row filters ---------------------------------------------- */
static int paeth(int a, int b, int c){
    int p = a + b - c;
    int pa = p > a ? p - a : a - p;
    int pb = p > b ? p - b : b - p;
    int pc = p > c ? p - c : c - p;
    if (pa <= pb && pa <= pc) return a;
    if (pb <= pc) return b;
    return c;
}

int png_decode(const uint8_t* data, unsigned long size, struct png_image* out){
    static const uint8_t sig[8] = {137,80,78,71,13,10,26,10};
    static uint8_t plte[256 * 3];
    unsigned long p = 8;
    int w = 0, h = 0, depth = 0, ctype = 0, interlace = 0, bpp = 0;
    uint8_t* idat = 0;
    unsigned long idat_n = 0, idat_cap = 0;
    uint8_t* raw = 0;
    unsigned long raw_cap;
    struct outbuf ob;
    int ok = -1, y;

    if (!data || !out) return -1;
    out->pixels = 0; out->w = out->h = 0;
    if (size < 8) return -1;
    for (p = 0; p < 8; p++) if (data[p] != sig[p]) return -1;
    p = 8;

    /* ---- chunks ---- */
    while (p + 8 <= size){
        uint32_t clen = be32(data + p);
        const uint8_t* type = data + p + 4;
        const uint8_t* body = data + p + 8;
        if ((unsigned long)clen > size - p - 8) goto done;
        if (type[0]=='I' && type[1]=='H' && type[2]=='D' && type[3]=='R'){
            if (clen < 13) goto done;
            w = (int)be32(body); h = (int)be32(body + 4);
            depth = body[8]; ctype = body[9]; interlace = body[12];
        } else if (type[0]=='P' && type[1]=='L' && type[2]=='T' && type[3]=='E'){
            if (clen > 0 && clen <= 768) memcpy(plte, body, clen);
        } else if (type[0]=='I' && type[1]=='D' && type[2]=='A' && type[3]=='T'){
            if (idat_n + clen > idat_cap){
                unsigned long want = idat_n + clen + 64;
                uint8_t* nb = (uint8_t*)kmalloc(want);
                if (!nb) goto done;
                if (idat){ memcpy(nb, idat, idat_n); kfree(idat); }
                idat = nb; idat_cap = want;
            }
            memcpy(idat + idat_n, body, clen);
            idat_n += clen;
        } else if (type[0]=='I' && type[1]=='E' && type[2]=='N' && type[3]=='D'){
            break;
        }
        p += 12u + clen;
    }

    if (w <= 0 || h <= 0 || (uint32_t)w * (uint32_t)h > PNG_MAX_PIXELS) goto done;
    if (depth != 8 || interlace != 0) goto done;
    if (ctype == 2) bpp = 3;                 /* RGB */
    else if (ctype == 6) bpp = 4;            /* RGBA */
    else if (ctype == 3) bpp = 1;            /* indexed palette (PLTE) */
    else goto done;
    if (!idat || !idat_n) goto done;

    /* Inflate into raw scanlines (filter byte + stride per row). */
    raw_cap = (unsigned long)h * (1u + (unsigned long)w * (unsigned long)bpp);
    raw = (uint8_t*)kmalloc(raw_cap);
    if (!raw) goto done;
    ob.p = raw; ob.cap = raw_cap; ob.len = 0;
    if (zinflate(idat, idat_n, &ob)) goto done;
    if (ob.len < raw_cap) goto done;          /* incomplete image */

    out->pixels = (uint32_t*)kmalloc((unsigned long)w * (unsigned long)h * 4u);
    if (!out->pixels) goto done;

    /* Unfilter + pack to 0x00RRGGBB. */
    {
        unsigned long stride = (unsigned long)w * (unsigned long)bpp;
        unsigned long rp = 0;
        uint8_t* prev = (uint8_t*)kmalloc(stride);
        if (!prev){ kfree(out->pixels); out->pixels = 0; goto done; }
        for (y = 0; y < h; y++){
            int f = raw[rp++];
            unsigned long i;
            uint8_t* cur = raw + rp;
            for (i = 0; i < stride; i++){
                int a = (i >= (unsigned long)bpp) ? cur[i - bpp] : 0;
                int b = prev[i];
                int c = (i >= (unsigned long)bpp) ? prev[i - bpp] : 0;
                int v = cur[i];
                if (f == 1) v += a;
                else if (f == 2) v += b;
                else if (f == 3) v += (a + b) >> 1;
                else if (f == 4) v += paeth(a, b, c);
                else if (f != 0){ kfree(prev); goto badrow; }
                cur[i] = (uint8_t)(v & 0xFF);
            }
            for (i = 0; i < (unsigned long)w; i++){
                uint8_t r, g, bl;
                if (ctype == 3){
                    uint8_t idx = cur[i];
                    r = plte[(unsigned long)idx * 3];
                    g = plte[(unsigned long)idx * 3 + 1];
                    bl= plte[(unsigned long)idx * 3 + 2];
                } else {
                    r = cur[i * (unsigned long)bpp];
                    g = cur[i * (unsigned long)bpp + 1];
                    bl= cur[i * (unsigned long)bpp + 2];
                }
                out->pixels[(unsigned long)y * (unsigned long)w + i] =
                    ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)bl;
            }
            memcpy(prev, cur, stride);
            rp += stride;
        }
        kfree(prev);
    }
    out->w = w; out->h = h;
    ok = 0;
    goto done;

badrow:
    kfree(out->pixels);
    out->pixels = 0;
done:
    if (idat) kfree(idat);
    if (raw)  kfree(raw);
    return ok;
}

int png_load(const char* name, struct png_image* out){
    static uint8_t buf[4096];
    long fd, n;
    out->pixels = 0; out->w = out->h = 0;
    fd = bfs_open(name, BFS_O_RD);
    if (fd < 0) return -1;
    n = bfs_read(fd, buf, sizeof(buf));
    bfs_close(fd);
    if (n <= 0) return -1;
    return png_decode(buf, (unsigned long)n, out);
}

/* ---- disk-backed wallpaper ---------------------------------------- */
static uint32_t le32(const uint8_t* p){
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

int png_load_disk_slot(struct png_image* out, int slot){
    uint8_t head[512];
    uint32_t magic, png_len;
    unsigned long total, sectors, blob_len;
    uint32_t base;
    uint8_t* blob;
    int rc = -1;

    out->pixels = 0; out->w = out->h = 0;
    if (!ata_present()) return -1;
    if (slot < 0 || slot >= WALL_SLOTS) return -1;
    base = WALL_LBA + (uint32_t)slot * WALL_SLOT_SECTORS;

    /* First sector holds the 16-byte BWPX header. */
    if (ata_read_sectors(base, 1, head) != 1) return -1;
    magic = le32(head);
    if (magic != WALL_MAGIC) return -1;
    png_len = le32(head + 4);
    if (png_len < 8 || png_len > 4u * 1024u * 1024u) return -1;
    blob_len = 16ul + (unsigned long)png_len;
    sectors  = (blob_len + 511ul) / 512ul;
    if (sectors > WALL_SLOT_SECTORS) return -1;

    /* Read the whole region in one go: header (16) + PNG, rounded to sectors.
     * The PNG bytes begin at blob+16, not at a sector boundary. */
    blob = (uint8_t*)kmalloc(sectors * 512ul);
    if (!blob) return -1;
    total = 0;
    while (total < sectors){
        uint32_t chunk = (uint32_t)((sectors - total) > 128 ? 128 : (sectors - total));
        if (ata_read_sectors(base + (uint32_t)total, chunk,
                             blob + total * 512ul) != (int)chunk)
            goto done;
        total += chunk;
    }
    if (le32(blob) != WALL_MAGIC || le32(blob + 4) != png_len) goto done;
    rc = png_decode(blob + 16, png_len, out);
    serial_puts("[M5] wallpaper slot ");
    serial_hex((uint64_t)slot);
    serial_puts(": ");
    serial_hex((uint64_t)png_len);
    serial_puts(" bytes, ");
    serial_hex((uint64_t)out->w); serial_puts("x"); serial_hex((uint64_t)out->h);
    serial_puts("\r\n");
done:
    kfree(blob);
    return rc;
}

int png_load_disk(struct png_image* out){ return png_load_disk_slot(out, 0); }

/* ---- #37: minimal PNG writer (stored DEFLATE, no compression) -------- */
static uint32_t snap_crc(const uint8_t* p, unsigned long n){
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
static void put_be32(uint8_t* p, uint32_t v){
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);  p[3] = (uint8_t)v;
}
/* Append one PNG chunk: length + type + data + CRC. */
static int put_chunk(uint8_t* d, int p, unsigned long cap,
                     const char* type, const uint8_t* data, uint32_t len){
    uint32_t crc;
    if ((unsigned long)(p + 12) + len > cap) return -1;
    put_be32(d + p, len); p += 4;
    d[p++] = (uint8_t)type[0]; d[p++] = (uint8_t)type[1];
    d[p++] = (uint8_t)type[2]; d[p++] = (uint8_t)type[3];
    { uint32_t i; for (i = 0; i < len; i++) d[p + i] = data[i]; }
    p += (int)len;
    crc = snap_crc(d + p - (int)len - 4, len + 4);
    put_be32(d + p, crc); p += 4;
    return p;
}

int png_snap_rect(uint8_t* dst, unsigned long cap, int x, int y, int w, int h){
    static const uint8_t sig[8] = {137,80,78,71,13,10,26,10};
    static const uint8_t ihdr_tmpl[13] = {0,0,1,0, 0,0,1,0, 8,2,0,0,0};
    uint8_t ihdr[13];
    unsigned long raw_len, nblocks, zlen;
    uint8_t *raw = 0, *z = 0;
    int p = 0, i, j, zp = 0;
    uint32_t a = 1, b = 0;

    if (!dst || w <= 0 || h <= 0 || w > 4096 || h > 4096) return -1;
    raw_len = ((unsigned long)w * 3ul + 1ul) * (unsigned long)h;
    nblocks = (raw_len + 65534ul) / 65535ul;
    zlen = 2ul + nblocks * 5ul + raw_len + 4ul;
    /* sig + IHDR(25) + IDAT(12+zlen) + IEND(12) */
    if (cap < 8ul + 25ul + 12ul + zlen + 12ul) return -1;

    raw = (uint8_t*)kmalloc(raw_len);
    z = (uint8_t*)kmalloc(zlen);
    if (!raw || !z) goto done;

    /* Build raw scanlines: filter byte 0 + RGB triplets. */
    {
        unsigned long rp = 0;
        for (j = 0; j < h; j++){
            raw[rp++] = 0;
            for (i = 0; i < w; i++){
                uint32_t c = fb_get_pixel(x + i, y + j);
                raw[rp++] = (uint8_t)(c >> 16);
                raw[rp++] = (uint8_t)(c >> 8);
                raw[rp++] = (uint8_t)c;
            }
        }
    }

    /* zlib stream: 0x78 0x01 header, stored-deflate blocks, adler32. */
    z[zp++] = 0x78; z[zp++] = 0x01;
    {
        unsigned long left = raw_len, off = 0;
        while (left){
            uint32_t n = (left > 65535ul) ? 65535u : (uint32_t)left;
            uint16_t inv = (uint16_t)~n;
            z[zp++] = (left == n) ? 1 : 0;      /* BFINAL */
            z[zp++] = (uint8_t)(n & 0xFF);
            z[zp++] = (uint8_t)((n >> 8) & 0xFF);
            z[zp++] = (uint8_t)(inv & 0xFF);
            z[zp++] = (uint8_t)((inv >> 8) & 0xFF);
            for (i = 0; i < (int)n; i++) z[zp++] = raw[off++];
            left -= n;
        }
    }
    for (j = 0; j < (int)raw_len; j++){
        a = (a + raw[j]) % 65521u;
        b = (b + a) % 65521u;
    }
    put_be32(z + zp, (b << 16) | a); zp += 4;

    /* Assemble the PNG into dst. */
    for (i = 0; i < 8; i++) dst[p++] = sig[i];
    for (i = 0; i < 13; i++) ihdr[i] = ihdr_tmpl[i];
    put_be32(ihdr, (uint32_t)w);
    put_be32(ihdr + 4, (uint32_t)h);
    p = put_chunk(dst, p, cap, "IHDR", ihdr, 13);
    if (p < 0) goto done;
    p = put_chunk(dst, p, cap, "IDAT", z, (uint32_t)zp);
    if (p < 0) goto done;
    p = put_chunk(dst, p, cap, "IEND", (const uint8_t*)"", 0);
    if (p < 0) goto done;

done:
    if (raw) kfree(raw);
    if (z) kfree(z);
    return p > 0 ? p : -1;
}

/* #37: encode into kernel memory and write the PNG to a raw disk slot.
 * BerryFS files are capped at 8 direct blocks (4 KiB), too small for an
 * uncompressed screenshot, so the snapshot lives beside the wallpaper slots. */
long png_snap_to_disk(int x, int y, int w, int h){
    unsigned long cap = 16ul + 8ul + 25ul + 12ul +
                        ((unsigned long)w * 3ul + 1ul) * (unsigned long)h + 64ul;
    uint8_t* buf;
    int n, sectors, wrote = 0, s;
    if (w <= 0 || h <= 0 || w > 640 || h > 480) return -1;
    buf = (uint8_t*)kmalloc(cap);
    if (!buf) return -1;
    /* png_load_disk_slot() expects a 16-byte BWPX header before the PNG. */
    n = png_snap_rect(buf + 16, cap - 16, x, y, w, h);
    if (n <= 0){ kfree(buf); return -1; }
    buf[0] = (uint8_t)WALL_MAGIC; buf[1] = (uint8_t)(WALL_MAGIC >> 8);
    buf[2] = (uint8_t)(WALL_MAGIC >> 16); buf[3] = (uint8_t)(WALL_MAGIC >> 24);
    buf[4] = (uint8_t)n; buf[5] = (uint8_t)(n >> 8);
    buf[6] = (uint8_t)(n >> 16); buf[7] = (uint8_t)(n >> 24);
    buf[8] = (uint8_t)w; buf[9] = (uint8_t)(w >> 8);
    buf[10] = (uint8_t)h; buf[11] = (uint8_t)(h >> 8);
    buf[12] = buf[13] = buf[14] = buf[15] = 0;
    n += 16;
    sectors = (n + 511) / 512;
    for (s = 0; s < sectors; s += 128){
        int chunk = (sectors - s) > 128 ? 128 : (sectors - s);
        if (ata_write_sectors(SNAP_LBA + s, (uint32_t)chunk, buf + s * 512) != chunk)
            break;
        wrote += chunk;
    }
    kfree(buf);
    return wrote == sectors ? n : -1;
}
