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
#ifndef BERRYOS_PNG_H
#define BERRYOS_PNG_H

#include "berryos.h"

/* Minimal, freestanding PNG decoder.  No zlib, no libc, no SSE -- the DEFLATE
 * inflate is implemented in png.c.  Supports the subset a wallpaper needs:
 *   - 8-bit depth, non-interlaced
 *   - colour type 2 (RGB) or 6 (RGBA); alpha is ignored (composited on black)
 * Output is a uint32_t RGBA-packed buffer in 0x00RRGGBB form, which is exactly
 * what fb_put_pixel()/fill_row() expect.  The buffer is kmalloc'd; free it with
 * kfree() when done. */
struct png_image {
    uint32_t* pixels;      /* kmalloc'd, w*h entries, 0x00RRGGBB */
    int       w, h;
};

/* Decode a PNG byte stream.  Returns 0 on success (out is filled), -1 on any
 * malformed/unsupported input.  Never touches the framebuffer. */
int png_decode(const uint8_t* data, unsigned long size, struct png_image* out);

/* Load <name> from BerryFS and decode it.  Returns 0 on success. */
int png_load(const char* name, struct png_image* out);

/* Load the high-resolution wallpaper from the DISK (not BerryFS, whose
 * 4096-byte file cap cannot hold a real 1024x640 PNG).  mkimage.py writes a
 * BWPX header (magic + png_len + src_w + src_h, all little-endian) followed by
 * the PNG bytes at WALL_LBA.  Returns 0 on success. */
#define WALL_LBA   16384
#define WALL_MAGIC 0x58505742u   /* "BWPX" read little-endian: B|W<<8|P<<16|X<<24 */
int png_load_disk(struct png_image* out);
/* #34: slideshow.  Each wallpaper lives in a 512-sector (256 KiB) slot
 * starting at WALL_LBA.  Slot 0 is the original single-wallpaper location. */
#define WALL_SLOT_SECTORS 512
#define WALL_SLOTS        4
int png_load_disk_slot(struct png_image* out, int slot);
/* #37: encode an RGB rectangle of the framebuffer as a PNG into `dst`.
 * Returns byte count, or negative on error (buffer too small). */
int png_snap_rect(uint8_t* dst, unsigned long cap,
                  int x, int y, int w, int h);
/* #37: encode and write the screenshot to a dedicated disk slot. */
#define SNAP_LBA WALL_LBA   /* overwrite slot 0; pane wall reloads it */
long png_snap_to_disk(int x, int y, int w, int h);

#endif /* BERRYOS_PNG_H */
