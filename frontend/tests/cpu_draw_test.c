/*
 * Copyright (c) 2026 Open GameBoy Player contributors.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

/* Host test: the CPU-drawn menu is word for word what v0.2.0 drew. The
 * functions named old_ are its code, one pixel at a time. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cpu_draw.h"

#define PITCH 360
#define LINES 486
#define GUARD 4096

/* Like a framebuffer, at the start of a cache line. */
static _Alignas(32) uint32_t old_buf[GUARD + PITCH * LINES + GUARD], new_buf[GUARD + PITCH * LINES + GUARD];
static uint32_t *const old_xfb = old_buf + GUARD;
static int cpu_words = PITCH, cpu_lines = LINES;

static void old_rect(int x, int y, int w, int h, uint32_t c, unsigned a)
{
	if (!a)
		return;
	int x0 = x / 2, x1 = (x + w + 1) / 2;
	if (x0 < 0) x0 = 0;
	if (x1 > cpu_words) x1 = cpu_words;
	if (y < 0) { h += y; y = 0; }
	if (y + h > cpu_lines) h = cpu_lines - y;
	for (int j = 0; j < h; j++) {
		uint32_t *line = old_xfb + (y + j) * cpu_words;
		if (a == 255) {
			for (int i = x0; i < x1; i++)
				line[i] = c;
			continue;
		}
		for (int i = x0; i < x1; i++) {
			uint32_t o = line[i], n = 0;
			if (o == c)
				continue;
			for (int sh = 0; sh < 32; sh += 8) {
				int ob = (o >> sh) & 0xFF, cb = (c >> sh) & 0xFF;
				n |= (uint32_t)(ob + (cb - ob) * (int)a / 255) << sh;
			}
			line[i] = n;
		}
	}
}

static void old_pixel(uint32_t *line, int px, uint32_t c)
{
	uint32_t keep = px & 1 ? 0xFF000000 : 0x0000FF00;
	line[px / 2] = (line[px / 2] & keep) | (c & ~keep);
}

static void old_shape(int x, int y, int w, int h, const uint32_t *rows, int cols, int count, uint32_t c)
{
	for (int py = 0; py < h; py++) {
		int ly = y + py;
		if (ly < 0 || ly >= cpu_lines)
			continue;
		uint32_t row = rows[py * count / h];
		for (int px = 0; px < w; px++)
			if (row << (px * cols / w) & 0x80000000 && x + px >= 0 && x + px < cpu_words * 2)
				old_pixel(old_xfb + ly * cpu_words, x + px, c);
	}
}

static void old_piece(int x, int y, int w, int h, uint32_t c)
{
	if (w > 0 && h > 0)
		old_rect(x, y, w, h, c, 255);
}

static void old_rounded(int x, int y, int w, int h, int r, int cw, uint32_t c)
{
	if (r * 2 > h) r = h / 2;
	int rx = r * cw / 16;
	if (rx * 2 > w) rx = w / 2;
	if (r <= 0 || rx <= 0) {
		old_piece(x, y, w, h, c);
		return;
	}
	old_rect(x, y, rx, r, c, 255);
	old_rect(x + w - rx, y, rx, r, c, 255);
	old_rect(x, y + h - r, rx, r, c, 255);
	old_rect(x + w - rx, y + h - r, rx, r, c, 255);
	old_piece(x + rx, y, w - 2 * rx, r, c);
	old_piece(x, y + r, w, h - 2 * r, c);
	old_piece(x + rx, y + h - r, w - 2 * rx, r, c);
}

static uint32_t rnd(void)
{
	static uint32_t s = 2463534242u;
	s ^= s << 13; s ^= s >> 17; s ^= s << 5;
	return s;
}
static int range(int lo, int hi) { return lo + (int)(rnd() % (unsigned)(hi - lo + 1)); }

/* A framebuffer word: both pixels as bright. */
static uint32_t colour(void)
{
	uint32_t c = rnd();
	return (c & 0xFFFF00FF) | (c >> 16 & 0xFF00);
}

int main(void)
{
	static const int cells[] = { 6, 8, 12, 16, 18, 24, 32 };
	const cpu_canvas_t v = { new_buf + GUARD, PITCH, LINES };

	/* A picture underneath, with runs of one colour as a game's has. */
	for (unsigned i = 0; i < sizeof old_buf / 4; i++)
		old_buf[i] = i % 5 ? old_buf[i ? i - 1 : 0] : rnd();
	memcpy(new_buf, old_buf, sizeof old_buf);

	for (int n = 0; n < 60000; n++) {
		/* Mostly on screen, now and then across an edge or outside. */
		int x = range(-40, PITCH * 2 + 20), y = range(-40, LINES + 20);
		int kind = range(0, 3), a = 0, b = 0, c = 0;
		uint32_t col = colour();
		if (kind == 0) {
			a = range(1, n % 50 ? 90 : 760);
			b = range(1, n % 50 ? 40 : 500);
			c = n % 3 ? 255 : range(0, 255);
			old_rect(x, y, a, b, col, c);
			CPUDrawRect(&v, x, y, a, b, col, c);
		} else if (kind == 1) {
			a = range(1, 200); b = range(1, 90); c = range(0, 20);
			uint32_t edge = colour();
			int cw = cells[range(0, 6)];
			old_rounded(x, y, a, b, c, cw, edge);
			old_rounded(x + 2, y + 2, a - 4, b - 4, c > 2 ? c - 2 : 0, cw, col);
			CPUDrawPanel(&v, x, y, a, b, col, edge);
		} else {
			uint32_t rows[16];
			int xe[17], ye[17], cols = kind == 2 ? 8 : 16;
			for (int i = 0; i < 16; i++)
				rows[i] = (rnd() & rnd()) & (cols == 8 ? 0xFF000000 : 0xFFFF0000);
			if (n % 7 == 0)
				rows[3] = cols == 8 ? 0xFF000000 : 0xFFFF0000;
			a = cells[range(0, 6)]; b = 16 * range(1, 3);
			old_shape(x, y, a, b, rows, cols, 16, col);
			CPUDrawEdges(xe, cols, a);
			CPUDrawEdges(ye, 16, b);
			CPUDrawMask(&v, x, y, rows, 16, xe, ye, col);
		}
		if (n % 40 && n < 59990)
			continue;
		for (unsigned i = 0; i < sizeof old_buf / 4; i++)
			if (old_buf[i] != new_buf[i]) {
				int at = (int)i - GUARD;
				printf("FAIL after %d (kind %d at %d,%d: %d %d %d): word %d of line %d is %08x, not %08x\n",
					n, kind, x, y, a, b, c, at % PITCH, at / PITCH, (unsigned)new_buf[i], (unsigned)old_buf[i]);
				return 1;
			}
	}
	printf("CPU menu drawing: 60000 shapes identical\n");
	return 0;
}
