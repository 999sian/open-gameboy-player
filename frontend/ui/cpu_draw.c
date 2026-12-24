/*
 * libgcfrontend: rectangles, text and icons drawn by the CPU into a YCbCr
 * 4:2:2 framebuffer (see cpu_draw.h).
 *
 * Moved from ui_draw.c, which wrote one byte or one word at a time and
 * painted the menu panel twice. It draws the same words, whole cache lines
 * and whole pixel pairs at a time where it can (tests/cpu_draw_test.c).
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 SameBoy GC contributors.
 */

#include "cache_block.h"
#include "cpu_draw.h"

static void fill(uint32_t *p, int n, uint32_t c)
{
#ifdef CACHE_WORDS
	if (n >= CACHE_WORDS * 2) {
		block_t line;
		uint32_t *pair = (uint32_t *)&line;
		pair[0] = pair[1] = c;
		double d = line.d[0];
		for (; (uintptr_t)p % sizeof(block_t); n--)
			*p++ = c;
		for (; n >= CACHE_WORDS; n -= CACHE_WORDS, p += CACHE_WORDS) {
			block_t *b = (block_t *)p;
			new_block(b);
			b->d[0] = d;
			b->d[1] = d;
			b->d[2] = d;
			b->d[3] = d;
		}
	}
#endif
	for (; n > 0; n--)
		*p++ = c;
}

/* Each of the word's bytes on its own: the old value moved alpha / 255 of
 * the way to the colour's. */
static void blend(const cpu_canvas_t *v, int x0, int x1, int y, int h, uint32_t c, int alpha)
{
	static uint8_t mixed[3][256]; /* Y, Cb and Cr of the last colour used */
	static uint32_t mixed_c;
	static int mixed_alpha = -1;
	if (c != mixed_c || alpha != mixed_alpha) {
		static const uint8_t shift[3] = { 24, 16, 0 };
		for (int i = 0; i < 3; i++) {
			int to = c >> shift[i] & 0xFF;
			for (int o = 0; o < 256; o++)
				mixed[i][o] = o + (to - o) * alpha / 255;
		}
		mixed_c = c;
		mixed_alpha = alpha;
	}
	for (; h > 0; h--, y++) {
		uint32_t *line = v->words + y * v->pitch;
		for (int i = x0; i < x1; i++) {
			uint32_t o = line[i];
			if (o == c)
				continue; /* black bars under the menu shade */
			line[i] = (uint32_t)mixed[0][o >> 24] << 24 | (uint32_t)mixed[1][o >> 16 & 0xFF] << 16 |
				(uint32_t)mixed[0][o >> 8 & 0xFF] << 8 | mixed[2][o & 0xFF];
		}
	}
}

void CPUDrawRect(const cpu_canvas_t *v, int x, int y, int w, int h, uint32_t colour, unsigned alpha)
{
	if (!alpha || w <= 0)
		return;
	int x0 = x / 2, x1 = (x + w + 1) / 2;
	if (x0 < 0) x0 = 0;
	if (x1 > v->pitch) x1 = v->pitch;
	if (y < 0) { h += y; y = 0; }
	if (y + h > v->lines) h = v->lines - y;
	if (x0 >= x1)
		return;
	if (alpha < 255) {
		blend(v, x0, x1, y, h, colour, alpha);
		return;
	}
	for (; h > 0; h--, y++)
		fill(v->words + y * v->pitch + x0, x1 - x0, colour);
}

void CPUDrawPanel(const cpu_canvas_t *v, int x, int y, int w, int h, uint32_t fill, uint32_t edge)
{
	if (w <= 4 || h <= 4) {
		CPUDrawRect(v, x, y, w, h, edge, 255);
		return;
	}
	CPUDrawRect(v, x, y, w, 2, edge, 255);
	CPUDrawRect(v, x, y + 2, 2, h - 4, edge, 255);
	CPUDrawRect(v, x + w - 2, y + 2, 2, h - 4, edge, 255);
	CPUDrawRect(v, x, y + h - 2, w, 2, edge, 255);
	CPUDrawRect(v, x + 2, y + 2, w - 4, h - 4, fill, 255);
}

void CPUDrawEdges(int *edge, int n, int size)
{
	/* Pixel p is in column p * n / size, rounded down. */
	for (int i = 0; i <= n; i++)
		edge[i] = (i * size + n - 1) / n;
}

/* Pixels first to end (not included) of some lines. */
static void run(uint32_t *line, int pitch, int lines, int first, int end, uint32_t c)
{
	for (; lines > 0; lines--, line += pitch) {
		uint32_t *p = line + first / 2, *stop = line + end / 2;
		if (first & 1) {
			*p = (*p & 0xFF000000) | (c & 0x00FFFFFF);
			p++;
		}
		while (p < stop)
			*p++ = c;
		if (end & 1)
			*stop = (*stop & 0x0000FF00) | (c & 0xFFFF00FF);
	}
}

void CPUDrawMask(const cpu_canvas_t *v, int x, int y, const uint32_t *rows, int count,
                 const int *xe, const int *ye, uint32_t colour)
{
	for (int r = 0; r < count; r++) {
		uint32_t bits = rows[r];
		int top = y + ye[r], bottom = y + ye[r + 1];
		if (top < 0) top = 0;
		if (bottom > v->lines) bottom = v->lines;
		if (top >= bottom)
			continue;
		/* Neighbouring columns make one run. */
		for (int col = 0; bits; ) {
			int gap = __builtin_clz(bits);
			bits <<= gap;
			int len = __builtin_clz(~bits);
			bits <<= len;
			int first = x + xe[col + gap], end = x + xe[col + gap + len];
			col += gap + len;
			if (first < 0) first = 0;
			if (end > v->pitch * 2) end = v->pitch * 2;
			if (first < end)
				run(v->words + top * v->pitch, v->pitch, bottom - top, first, end, colour);
		}
	}
}
