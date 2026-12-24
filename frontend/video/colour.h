/*
 * libgcfrontend: the output colour space, after GBI's High-Fidelity
 * Edition (gbi-notes/10 §4).
 *
 * The GX copy engine always encodes the EFB as BT.601 limited-range
 * YCbCr. Two spaces are made on that path: YCC601 as is, and YCC709 by
 * pre-compensating the picture in the preview pass (M601^-1 * M709 folded
 * into its colour matrix, 10 §8.3). That is right when the colour profile's
 * output gamma is 1.0 (sRGB, Gambatte, and Off, which ProfileSet then makes
 * as sRGB: the EFB holds encoded values), except for the strongest colours,
 * which don't fit in the EFB. With a gamma it is applied in linear light and
 * only close (preview_matrix.h). Greys are right either way.
 *
 * Everything else (limited-range RGB in the YCbCr slots, BT.2020, HLG, and
 * chroma siting) needs the CPU writer, as HF does it: a 32768-entry table
 * from each 15-bit pixel to its (Y, Cb, Y, Cr) word, built in float when
 * the setting changes (10 §4.1), and integer replication straight into the
 * XFB (10 §4.2: whole XFB pixel pairs per source pixel give exact 4:4:4
 * chroma, size2x makes more of them). No filters, interpolation or LCD
 * colour profile on that path.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#ifndef GCF_COLOUR_H
#define GCF_COLOUR_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Sets the colour space (tables.h CSPACE_*), the chroma siting
 * (CHROMA_*) and whether the CPU writer is wanted (cpu). r_high: the
 * source's 15-bit pixels have red in bits 10-14 (the Game Boy Player),
 * else in bits 0-4 (SameBoy's). Builds or frees the table (128 KiB). The
 * YCC709 compensation takes effect at the next ProfileCommit. Returns true
 * if that is needed.
 */
bool ColourSetup(int colourspace, int chroma, bool cpu, bool r_high);

/* True when pictures go through ColourWrite (cpu set and a table built). */
bool ColourCPU(void);

/* Between FrontendDrawStart and FrontendDrawEnd: writes a w x h picture
 * (bpp 2 or 4 bytes per pixel, the low 15 bits used; stride in pixels)
 * into this frame's XFB, at the largest whole number of lines per pixel
 * that fits (or state.scaled, if smaller), centred, the rest black. */
void ColourWrite(const void *pixels, unsigned bpp, unsigned w, unsigned h, unsigned stride);

/* The XFB word for an 8-bit sRGB colour in the current space (for menus
 * and the OSD drawn by the CPU). */
uint32_t ColourEncode(uint8_t r, uint8_t g, uint8_t b);

/* The 3x3 matrix the GX path applies after the profile's (NULL for none),
 * rows are output channels. */
const float (*ColourGXCompensation(void))[3];

#endif /* GCF_COLOUR_H */
