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
/* The same, as steps from one XFB pixel pair to the next: two bits a pair,
 * from the top, 16 pairs a word. The first: take the next source pixel. The
 * second: the pair is half the last one, half that new one. NULL if the
 * picture is less than two XFB pixels per source pixel wide. */
static uint32_t *steps;

static void plan_steps(void)
{
	unsigned pairs = pic_w / 2;
	steps = calloc(pairs / 16 + 1, sizeof *steps);
	if (!steps)
		return;
	int last = -1;
	for (unsigned j = 0; j < pairs; j++) {
		int a = src_x[2 * j], b = src_x[2 * j + 1];
		uint32_t s;
		if (a == last && b == last)
			s = 0;
		else if (a == last + 1 && b == a)
			s = 2;
		else if (j && a == last && b == last + 1)
			s = 3;
		else {
			free(steps);
			steps = NULL;
			return;
		}
		steps[j / 16] |= s << (30 - j % 16 * 2);
		last = b;
	}
}

static bool layout(unsigned w, unsigned h)
{
	unsigned fbw = rmode.fbWidth, xfbh = rmode.xfbHeight;
	if (src_x && w == geo_w && h == geo_h && fbw == geo_fbw && xfbh == geo_xfbh && state.scaled == geo_scaled)
		return true;

	free(src_x);
	free(steps);
	src_x = NULL;
	steps = NULL;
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
	plan_steps();
	return true;
}

static inline unsigned pixel(const uint8_t *row, unsigned bpp, unsigned x)
{
	return (bpp == 4 ? ((const uint32_t *)row)[x] : ((const uint16_t *)row)[x]) & 0x7FFF;
}

/* The word for a pair of two source pixels: a's luma, then b's. */
static inline uint32_t mix(uint32_t a, uint32_t b, int siting)
{
	if (siting == CHROMA_LEFT)
		return (a & 0xFFFF00FF) | (b & 0x0000FF00);
	if (siting == CHROMA_RIGHT)
		return (b & 0x00FFFFFF) | (a & 0xFF000000);
	/* Both chroma bytes' averages at once, rounded up. */
	uint32_t c = (a | b) - (((a ^ b) & 0x00FE00FE) >> 1);
	return (a & 0xFF000000) | (b & 0x0000FF00) | (c & 0x00FF00FF);
}

/* Any width: looks each XFB pixel up. */
static void write_any(uint32_t *out, const uint8_t *row, unsigned bpp)
{
	for (unsigned j = 0; j < pic_w / 2; j++) {
		uint32_t a = lut[pixel(row, bpp, src_x[2 * j])], b = lut[pixel(row, bpp, src_x[2 * j + 1])];
		out[j] = mix(a, b, chroma);
	}
}

/* By steps: each source pixel is read and looked up once. */
static void write_steps(uint32_t *out, const uint8_t *row, unsigned bpp)
{
	const uint32_t *step = steps, *table = lut;
	unsigned pairs = pic_w / 2;
	uint32_t last = 0;
	int siting = chroma;

#ifdef __PPC__
	/* 16 pairs' steps go into the condition register at once, so testing
	 * one is only a branch: C needs another instruction for each. */
	if (pairs >= 16) {
		const uint8_t *in = row - bpp;
		uint32_t *to = out - 1, next, t, mixed;
		unsigned blocks = pairs / 16;
#define STEPS16(LOAD, MIX) \
	__asm__ ( \
		"0:	lwz %[t],0(%[step])\n" \
		"	addi %[step],%[step],4\n" \
		"	mtcrf 0xff,%[t]\n" \
		"	.irp n,0,2,4,6,8,10,12,14,16,18,20,22,24,26,28,30\n" \
		"	bf \\n,2\\n\\()f\n" \
		"	" LOAD "\n" \
		"	rlwinm %[next],%[next],2,15,29\n" \
		"	bt \\n+1,1\\n\\()f\n" \
		"	lwzx %[last],%[table],%[next]\n" \
		"2\\n:	stwu %[last],4(%[to])\n" \
		"3\\n:\n" \
		"	.endr\n" \
		"	bdnz 0b\n" \
		"	b 9f\n" \
		/* mix(), out of the way of the common case */ \
		"	.irp n,0,2,4,6,8,10,12,14,16,18,20,22,24,26,28,30\n" \
		"1\\n:	lwzx %[next],%[table],%[next]\n" \
		MIX \
		"	mr %[last],%[next]\n" \
		"	stwu %[mixed],4(%[to])\n" \
		"	b 3\\n\\()b\n" \
		"	.endr\n" \
		"9:\n" \
		: [step] "+b" (step), [in] "+b" (in), [to] "+b" (to), [last] "+r" (last), \
		  [blocks] "+c" (blocks), [next] "=&r" (next), [t] "=&r" (t), [mixed] "=&r" (mixed) \
		: [table] "b" (table), [mask] "r" (0x00FE00FE) \
		: "cr0", "cr1", "cr2", "cr3", "cr4", "cr5", "cr6", "cr7", "memory")
#define MIX_CENTER \
		"	xor %[t],%[last],%[next]\n" \
		"	and %[t],%[t],%[mask]\n" \
		"	or %[mixed],%[last],%[next]\n" \
		"	srwi %[t],%[t],1\n" \
		"	subf %[mixed],%[t],%[mixed]\n" \
		"	rlwimi %[mixed],%[last],0,0,7\n" \
		"	rlwimi %[mixed],%[next],0,16,23\n"
#define MIX_LEFT \
		"	mr %[mixed],%[last]\n" \
		"	rlwimi %[mixed],%[next],0,16,23\n"
#define MIX_RIGHT \
		"	mr %[mixed],%[next]\n" \
		"	rlwimi %[mixed],%[last],0,0,7\n"
#define STEPS16_SITED(LOAD) \
		do { \
			if (siting == CHROMA_LEFT) \
				STEPS16(LOAD, MIX_LEFT); \
			else if (siting == CHROMA_RIGHT) \
				STEPS16(LOAD, MIX_RIGHT); \
			else \
				STEPS16(LOAD, MIX_CENTER); \
		} while (0)
		if (bpp == 4)
			STEPS16_SITED("lwzu %[next],4(%[in])");
		else
			STEPS16_SITED("lhzu %[next],2(%[in])");
#undef STEPS16_SITED
#undef STEPS16
		out = to + 1;
		row = in + bpp;
		pairs %= 16;
	}
#endif

	while (pairs) {
		uint32_t s = *step++;
		unsigned n = pairs < 16 ? pairs : 16;
		pairs -= n;
		for (; n; n--, s <<= 2) {
			if (s & 0x80000000) {
				uint32_t w = table[pixel(row, bpp, 0)];
				row += bpp;
				*out++ = s & 0x40000000 ? mix(last, w, siting) : w;
				last = w;
			} else {
				*out++ = last;
			}
		}
	}
}

/* Each luma averaged with the next one, or with the one before, rounded up,
 * two at a time. The one at the end stays. `with` is each word with its
 * neighbours' lumas in place of its own, so chroma averages to itself. */
static void shift_luma(uint32_t *out, unsigned words, bool next)
{
	if (next) {
		uint32_t w = out[0];
		for (unsigned i = 1; i <= words; i++) {
			uint32_t after = i < words ? out[i] : w << 16;
			uint32_t with = (w & 0x00FF00FF) | (w << 16 & 0xFF000000) | (after >> 16 & 0x0000FF00);
			out[i - 1] = (w | with) - (((w ^ with) & 0xFE00FE00) >> 1);
			w = after;
		}
	} else {
		uint32_t before = out[0] >> 16;
		for (unsigned i = 0; i < words; i++) {
			uint32_t w = out[i];
			uint32_t with = (w & 0x00FF00FF) | (before << 16 & 0xFF000000) | (w >> 16 & 0x0000FF00);
			out[i] = (w | with) - (((w ^ with) & 0xFE00FE00) >> 1);
			before = w;
		}
	}
}

/* One picture line: pic_w / 2 words from a source row. A pair inside one
 * source pixel is that pixel's word: exact 4:4:4. */
static void write_line(uint32_t *out, const uint8_t *row, unsigned bpp)
{
	if (steps)
		write_steps(out, row, bpp);
	else
		write_any(out, row, bpp);

	/* Off-centre siting with exact chroma: move luma half a sample so a
	 * receiver that expects it there rebuilds it in place (10 §4.2). */
	if (chroma != CHROMA_CENTER && pic_w > 2)
		shift_luma(out, pic_w / 2, chroma == CHROMA_LEFT);
}

static void fill(uint32_t *out, unsigned words, uint32_t word)
{
	for (unsigned i = 0; i < words; i++)
		out[i] = word;
}

/* ---- Whole lines ----------------------------------------------------- */

/* The frame is written from end to end and is far bigger than the cache.
 * dcbz makes each 32-byte cache line without reading the old frame's from
 * memory first. It needs whole lines of cached memory: an XFB is both (its
 * width is padded to 16 pixels, and FrontendCPUFrame gives the cached
 * address). The FPU moves 8 bytes at a time. */
#ifdef __PPC__
#define CACHE_WORDS 8
typedef struct { double d[4]; } __attribute__((may_alias)) block_t;

static inline void new_block(block_t *b)
{
	__asm__ volatile ("dcbz 0,%1" : "=m" (*b) : "r" (b));
}
#endif

static void start_line(uint32_t *line, unsigned words)
{
#ifdef __PPC__
	for (block_t *b = (block_t *)line; words; words -= CACHE_WORDS)
		new_block(b++);
#endif
}

static void copy_line(uint32_t *line, const uint32_t *from, unsigned words)
{
#ifdef __PPC__
	block_t *to = (block_t *)line;
	const block_t *b = (const block_t *)from;
	for (; words; words -= CACHE_WORDS, to++, b++) {
		double d0 = b->d[0], d1 = b->d[1], d2 = b->d[2], d3 = b->d[3];
		new_block(to);
		to->d[0] = d0;
		to->d[1] = d1;
		to->d[2] = d2;
		to->d[3] = d3;
	}
#else
	memcpy(line, from, words * 4);
#endif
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
		bool picture = y >= pic_y && y < pic_y + pic_h;
		if (picture ? (y - pic_y) % line_scale : y && y != pic_y + pic_h) {
			copy_line(line, line - words, words); /* the same again */
			continue;
		}
		start_line(line, words);
		if (!picture) {
			fill(line, words, black);
			continue;
		}
		unsigned sy = (y - pic_y) / line_scale;
		fill(line, left, black);
		write_line(line + left, src + sy * stride * bpp, bpp);
		fill(line + left + pic_w / 2, right, black);
	}
}
