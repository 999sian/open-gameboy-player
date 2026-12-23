/*
 * libgcfrontend: output colour space and the CPU XFB writer (see colour.h).
 *
 * The pipeline per 15-bit pixel follows gbi-notes/10 §4.1 with HF's
 * defaults (identity matrix, pure 2.2 in and out, no lift or gain):
 *   1. decode each 5-bit channel with gamma 2.2 to linear light;
 *   2. convert BT.709/sRGB primaries to the target's (BT.2020 for the
 *      2020 and HLG spaces);
 *   3. encode with 1/2.2, or the HLG OETF (SDR white to HLG 1.0, §4.7);
 *   4. apply the output matrix: BT.601, BT.709 or BT.2020 limited-range
 *      YCbCr, or limited-range R'G'B' packed G->Y, B->Cb, R->Cr (§4.1 c94
 *      row 4, which RetroTINK-4K and Datapath read as "RGB limited").
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#include <math.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include <gccore.h>
#include "colour.h"
#include "frontend.h"
#include "state.h"
#include "tables.h"
#include "video.h"

enum { OUT_601, OUT_709, OUT_2020, OUT_RGB };

typedef struct {
	bool p2020;     /* BT.2020 primaries */
	bool hlg;       /* HLG transfer */
	int out;        /* OUT_* */
} space_t;

static const space_t spaces[CSPACE_COUNT] = {
	[CSPACE_YCC601]  = { false, false, OUT_601 },
	[CSPACE_YCC709]  = { false, false, OUT_709 },
	[CSPACE_RGB709]  = { false, false, OUT_RGB },
	[CSPACE_YCC2020] = { true,  false, OUT_2020 },
	[CSPACE_RGB2020] = { true,  false, OUT_RGB },
	[CSPACE_HLG601]  = { true,  true,  OUT_601 },
	[CSPACE_HLG2020] = { true,  true,  OUT_2020 },
};

static int space = CSPACE_YCC601, chroma = CHROMA_CENTER;
static bool want_cpu, red_high;
static uint32_t *lut;

/* ---- Colour maths ---------------------------------------------------- */

static void luma_coeffs(int out, float *kr, float *kb)
{
	switch (out) {
		case OUT_709:  *kr = .2126f; *kb = .0722f; break;
		case OUT_2020: *kr = .2627f; *kb = .0593f; break;
		default:       *kr = .299f;  *kb = .114f;
	}
}

/* Full-range YCbCr (Y in [0,1], C in [-.5,.5]) matrix of a luma pair. */
static void ycc_matrix(int out, float m[3][3])
{
	float kr, kb;
	luma_coeffs(out, &kr, &kb);
	float kg = 1.f - kr - kb;
	m[0][0] = kr; m[0][1] = kg; m[0][2] = kb;
	m[1][0] = -kr / (2.f * (1.f - kb)); m[1][1] = -kg / (2.f * (1.f - kb)); m[1][2] = .5f;
	m[2][0] = .5f; m[2][1] = -kg / (2.f * (1.f - kr)); m[2][2] = -kb / (2.f * (1.f - kr));
}

static void invert3(const float a[3][3], float r[3][3])
{
	float det = a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1]) -
	            a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0]) +
	            a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0]);
	for (int i = 0; i < 3; i++)
		for (int j = 0; j < 3; j++) {
			int i1 = (j + 1) % 3, i2 = (j + 2) % 3, j1 = (i + 1) % 3, j2 = (i + 2) % 3;
			r[i][j] = (a[i1][j1] * a[i2][j2] - a[i1][j2] * a[i2][j1]) / det;
		}
}

static void mul3(const float a[3][3], const float b[3][3], float r[3][3])
{
	for (int i = 0; i < 3; i++)
		for (int j = 0; j < 3; j++)
			r[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j];
}

static float hlg_oetf(float e)
{
	const float a = .17883277f, b = .28466892f, c = .55991073f;
	if (e <= 0.f)
		return 0.f;
	return e <= 1.f / 12.f ? sqrtf(3.f * e) : a * logf(12.f * e - b) + c;
}

static uint8_t code(float v)
{
	/* 1-254: 0 and 255 are timing codes on digital links. */
	int c = (int)lrintf(v);
	return c < 1 ? 1 : c > 254 ? 254 : c;
}

/* One colour (channels in [0,1], encoded sRGB) to its XFB word. */
static uint32_t encode(const space_t *sp, float r, float g, float b)
{
	/* BT.709 to BT.2020 primaries (BT.2087), in linear light. */
	static const float to2020[3][3] = {
		{ .6274f, .3293f, .0433f }, { .0691f, .9195f, .0114f }, { .0164f, .0880f, .8956f }
	};
	float c[3] = { r, g, b };

	if (sp->p2020 || sp->hlg) {
		float l[3], t[3];
		for (int i = 0; i < 3; i++)
			l[i] = powf(c[i], 2.2f);
		for (int i = 0; i < 3; i++) {
			t[i] = sp->p2020 ? to2020[i][0] * l[0] + to2020[i][1] * l[1] + to2020[i][2] * l[2] : l[i];
			t[i] = t[i] < 0.f ? 0.f : t[i] > 1.f ? 1.f : t[i];
			c[i] = sp->hlg ? hlg_oetf(t[i]) : powf(t[i], 1.f / 2.2f);
		}
	}
	/* Pure 2.2 in and out cancel for the SDR 709 spaces (HF's default). */

	uint8_t y, cb, cr;
	if (sp->out == OUT_RGB) {
		y  = code(16.f + 219.f * c[1]);
		cb = code(16.f + 219.f * c[2]);
		cr = code(16.f + 219.f * c[0]);
	} else {
		float m[3][3];
		ycc_matrix(sp->out, m);
		y  = code(16.f + 219.f * (m[0][0] * c[0] + m[0][1] * c[1] + m[0][2] * c[2]));
		cb = code(128.f + 224.f * (m[1][0] * c[0] + m[1][1] * c[1] + m[1][2] * c[2]));
		cr = code(128.f + 224.f * (m[2][0] * c[0] + m[2][1] * c[1] + m[2][2] * c[2]));
	}
	return (uint32_t)y << 24 | (uint32_t)cb << 16 | (uint32_t)y << 8 | cr;
}

uint32_t ColourEncode(uint8_t r, uint8_t g, uint8_t b)
{
	return encode(&spaces[space], r / 255.f, g / 255.f, b / 255.f);
}

static void build_lut(void)
{
	const space_t *sp = &spaces[space];
	for (unsigned v = 0; v < 32768; v++) {
		unsigned lo = v & 31, mid = (v >> 5) & 31, hi = v >> 10;
		unsigned r = red_high ? hi : lo, b = red_high ? lo : hi;
		lut[v] = encode(sp, r / 31.f, mid / 31.f, b / 31.f);
	}
}

/* ---- GX compensation for YCC709 -------------------------------------- */

static float comp[3][3];
static bool comp_on;

const float (*ColourGXCompensation(void))[3]
{
	return comp_on ? (const float (*)[3])comp : NULL;
}

static void build_comp(void)
{
	/* RGB'' = M601^-1 * M709 * RGB': the copy engine's BT.601 then
	 * produces BT.709 codes (the limited-range scaling is the same). */
	float m601[3][3], m709[3][3], inv[3][3];
	ycc_matrix(OUT_601, m601);
	ycc_matrix(OUT_709, m709);
	invert3(m601, inv);
	mul3(inv, m709, comp);
}

/* ---- Setup ----------------------------------------------------------- */

bool ColourSetup(int colourspace, int chroma_location, bool cpu, bool r_high)
{
	if (colourspace < 0 || colourspace >= CSPACE_COUNT)
		colourspace = CSPACE_YCC601;
	bool need_cpu = cpu || !TABLE_CSPACE_GX(colourspace);
	bool changed = colourspace != space || r_high != red_high;
	bool was_comp = comp_on;

	space = colourspace;
	chroma = chroma_location;
	red_high = r_high;
	want_cpu = need_cpu;

	if (need_cpu) {
		if (!lut) {
			lut = memalign(32, 32768 * sizeof *lut);
			changed = true;
		}
		if (lut && changed)
			build_lut();
	} else if (lut) {
		free(lut);
		lut = NULL;
	}

	comp_on = !need_cpu && colourspace == CSPACE_YCC709;
	if (comp_on)
		build_comp();
	return comp_on != was_comp;
}

bool ColourCPU(void)
{
	return want_cpu && lut;
}

/* ---- The writer ------------------------------------------------------ */

/* Geometry, kept while the picture size and VI mode are the same. */
static unsigned geo_w, geo_h, geo_fbw, geo_xfbh, geo_scaled;
static unsigned pic_x, pic_w, pic_y, pic_h, line_scale;
static uint16_t *src_x;   /* source column of each XFB pixel of the picture */

static bool layout(unsigned w, unsigned h)
{
	unsigned fbw = rmode.fbWidth, xfbh = rmode.xfbHeight;
	if (src_x && w == geo_w && h == geo_h && fbw == geo_fbw && xfbh == geo_xfbh && state.scaled == geo_scaled)
		return true;

	free(src_x);
	src_x = NULL;
	geo_w = w; geo_h = h; geo_fbw = fbw; geo_xfbh = xfbh; geo_scaled = state.scaled;

	/* XFB pixels per line for square pixels on screen (screen and
	 * viewport as the GX path sees them). */
	float aspect = (float)screen.h * viewport.w / ((float)viewport.h * screen.w);
	unsigned sy = h ? xfbh / h : 1;
	if (state.scaled && state.scaled < sy)
		sy = state.scaled;
	for (; sy > 1; sy--)
		if (lrintf(w * sy * aspect) <= (long)fbw)
			break;
	if (!sy)
		sy = 1;

	unsigned pw = lrintf(w * sy * aspect);
	if (pw > fbw)
		pw = fbw;
	pw &= ~1u;
	line_scale = sy;
	pic_w = pw;
	pic_h = h * sy > xfbh ? xfbh : h * sy;
	pic_x = ((fbw - pw) / 2) & ~1u;
	pic_y = (xfbh - pic_h) / 2;

	src_x = malloc(pw * sizeof *src_x);
	if (!src_x)
		return false;
	for (unsigned x = 0; x < pw; x++)
		src_x[x] = x * w / pw;
	return true;
}

static inline unsigned pixel(const uint8_t *row, unsigned bpp, unsigned x)
{
	return (bpp == 4 ? ((const uint32_t *)row)[x] : ((const uint16_t *)row)[x]) & 0x7FFF;
}

/* One picture line: pic_w / 2 words from a source row. */
static void write_line(uint32_t *out, const uint8_t *row, unsigned bpp)
{
	unsigned pairs = pic_w / 2;
	for (unsigned j = 0; j < pairs; j++) {
		unsigned a = pixel(row, bpp, src_x[2 * j]), b = pixel(row, bpp, src_x[2 * j + 1]);
		uint32_t wa = lut[a];
		if (a == b) {
			out[j] = wa; /* one source pixel: exact 4:4:4 */
			continue;
		}
		uint32_t wb = lut[b];
		uint32_t cb, cr;
		switch (chroma) {
			case CHROMA_LEFT:  cb = (wa >> 16) & 0xFF; cr = wa & 0xFF; break;
			case CHROMA_RIGHT: cb = (wb >> 16) & 0xFF; cr = wb & 0xFF; break;
			default:
				cb = (((wa >> 16) & 0xFF) + ((wb >> 16) & 0xFF) + 1) / 2;
				cr = ((wa & 0xFF) + (wb & 0xFF) + 1) / 2;
		}
		out[j] = (wa & 0xFF000000) | cb << 16 | (wb & 0x0000FF00) | cr;
	}

	/* Off-centre siting with exact chroma: move luma half a sample so a
	 * receiver that expects it there rebuilds it in place (10 §4.2). */
	if (chroma != CHROMA_CENTER && pairs > 1) {
		uint8_t *y = (uint8_t *)out;
		unsigned n = pairs * 2;
		if (chroma == CHROMA_LEFT)
			for (unsigned k = 0; k + 1 < n; k++)
				y[k * 2] = (y[k * 2] + y[k * 2 + 2] + 1) / 2;
		else
			for (unsigned k = n - 1; k > 0; k--)
				y[k * 2] = (y[k * 2] + y[k * 2 - 2] + 1) / 2;
	}
}

static void fill(uint32_t *out, unsigned words, uint32_t word)
{
	for (unsigned i = 0; i < words; i++)
		out[i] = word;
}

void ColourWrite(const void *pixels, unsigned bpp, unsigned w, unsigned h, unsigned stride)
{
	if (!ColourCPU() || !w || !h || !layout(w, h))
		return;

	uint32_t *xfb = FrontendCPUFrame();
	unsigned words = rmode.fbWidth / 2, left = pic_x / 2, right = words - left - pic_w / 2;
	uint32_t black = lut[0];
	const uint8_t *src = pixels;

	for (unsigned y = 0; y < rmode.xfbHeight; y++) {
		uint32_t *line = xfb + y * words;
		if (y < pic_y || y >= pic_y + pic_h) {
			fill(line, words, black);
			continue;
		}
		unsigned sy = (y - pic_y) / line_scale;
		if (y > pic_y && (y - pic_y) % line_scale) {
			memcpy(line, line - words, words * 4); /* the same source line */
			continue;
		}
		fill(line, left, black);
		write_line(line + left, src + sy * stride * bpp, bpp);
		fill(line + left + pic_w / 2, right, black);
	}
}
