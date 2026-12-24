/*
 * libgcfrontend: rectangles, text and icons drawn by the CPU into a YCbCr
 * 4:2:2 framebuffer, for menus over a picture the CPU wrote (colour.h).
 * Colours are framebuffer words (Y Cb Y Cr, two pixels).
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 SameBoy GC contributors.
 */

#ifndef GCF_CPU_DRAW_H
#define GCF_CPU_DRAW_H

#include <stdint.h>

typedef struct {
	uint32_t *words;  /* cached memory */
	int pitch, lines; /* words in a line; lines */
} cpu_canvas_t;

/* Every pixel pair the rectangle touches. alpha: 0 to 255. */
void CPUDrawRect(const cpu_canvas_t *v, int x, int y, int w, int h, uint32_t colour, unsigned alpha);
/* A filled rectangle with a 2-pixel border. */
void CPUDrawPanel(const cpu_canvas_t *v, int x, int y, int w, int h, uint32_t fill, uint32_t edge);

/* Where each of n columns or rows starts, stretched to size pixels, and
 * where the last one ends: n + 1 values. */
void CPUDrawEdges(int *edge, int n, int size);
/* A one-bit shape of up to 31 columns, the leftmost in bit 31 of each row.
 * xe and ye are the edges of its columns and rows. */
void CPUDrawMask(const cpu_canvas_t *v, int x, int y, const uint32_t *rows, int count,
                 const int *xe, const int *ye, uint32_t colour);

#endif /* GCF_CPU_DRAW_H */
