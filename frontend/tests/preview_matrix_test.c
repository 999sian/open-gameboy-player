/*
 * Copyright (c) 2026 Open GameBoy Player contributors.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

/* Host test: the BT.709 colour matrix as the GPU's stages work it out. Up to
 * v0.2.0 greys came out green, and every colour was off. */
#include <stdio.h>
#include <stdlib.h>
#include "preview_matrix.h"
#include "profile.h"
#include "state.h"
#include "tables.h"

static int failures;

/* One TEV stage: 8-bit a, b and c, signed 10-bit d. */
static int stage(int d, int a, int b, int c, int shift)
{
	c += c >> 7;
	int v = d * (1 << shift) + (((a * (256 - c) + b * c) * (1 << shift) + 128) >> 8);
	return v < -1024 ? -1024 : v > 1023 ? 1023 : v;
}

static int clamp(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }

static void output(const preview_matrix_t *t, const int in[3], int out[3])
{
	for (int ch = 0; ch < 3; ch++) {
		int v = stage(t->offset[ch], t->a[1][ch], t->b[1][ch], in[1], 1);
		v = stage(v, t->a[0][ch], t->b[0][ch], in[0], 0);
		out[ch] = clamp(stage(v, t->a[2][ch], t->b[2][ch], in[2], 0));
	}
}

typedef struct { float r, g, b; } rgb_t;

/* Luma's shares of red and blue. */
static const float bt601[2] = { .299f, .114f }, bt709[2] = { .2126f, .0722f };

static void encode(const float k[2], rgb_t c, float ycc[3])
{
	ycc[0] = k[0] * c.r + (1 - k[0] - k[1]) * c.g + k[1] * c.b;
	ycc[1] = (c.b - ycc[0]) / (2 * (1 - k[1]));
	ycc[2] = (c.r - ycc[0]) / (2 * (1 - k[0]));
}

static float clip(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

/* As a TV shows it that decodes with those shares. */
static rgb_t decode(const float k[2], const float ycc[3])
{
	float r = ycc[0] + 2 * (1 - k[0]) * ycc[2], b = ycc[0] + 2 * (1 - k[1]) * ycc[1];
	return (rgb_t){ clip(r), clip((ycc[0] - k[0] * r - k[1] * b) / (1 - k[0] - k[1])), clip(b) };
}

/* The colour tables' curves (gx.c). */
static float curve(float v)
{
	v = state.brightness[0] + state.contrast[0] * v;
	switch (state.input_trc) {
		case TRC_LINEAR:   return clip(v);
		case TRC_SMPTE240: return v <= .0912f ? v / 4 : clip(powf((v + .1115f) / 1.1115f, 1 / .45f));
		default:           return clip(powf(v, state.input_gamma[0]));
	}
}

/* A few of the profiles' matrices (gx_preview.c): red and blue rows both
 * ways, and every output gamma. The last two: how far a colour may be off
 * its right place on the TV, on average and at worst, in 8-bit steps. */
static const struct { const char *name; int profile; float m[3][3], mean, worst; } profiles[] = {
	{ "off",      COLOUR_PROFILE_OFF,      { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } }, 3.5, 38 },
	{ "srgb",     COLOUR_PROFILE_SRGB,     { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } }, 3.5, 38 },
	{ "gambatte", COLOUR_PROFILE_GAMBATTE, { { .812f, .125f, .063f }, { 0, .749f, .251f }, { .188f, .125f, .686f } }, 1.5, 22 },
	{ "gba",      COLOUR_PROFILE_GBA,      { { .8f, .275f, -.075f }, { .133f, .639f, .224f }, { .196f, .157f, .651f } }, 4, 32 },
	{ "gbasp",    COLOUR_PROFILE_GBASP,    { { .835f, .098f, -.059f }, { .027f, .725f, .067f }, { .004f, -.027f, 1.f } }, 7, 38 },
	{ "gbi",      COLOUR_PROFILE_GBI,      { { .933f, .176f, -.106f }, { .047f, .765f, .188f }, { .027f, .035f, .937f } }, 5.5, 41 },
	{ "hicolour", COLOUR_PROFILE_HICOLOUR, { { .729f, .271f, 0 }, { .086f, .674f, .239f }, { .086f, .239f, .674f } }, 3.5, 11 },
	{ "psp",      COLOUR_PROFILE_PSP,      { { .965f, .184f, -.149f }, { .043f, .788f, .165f }, { .024f, .016f, .961f } }, 5.5, 42 },
};

/* A profile's matrix, then comp's. */
static void stages_for(preview_matrix_t *t, float m[3][3], const float comp[3][3], unsigned p)
{
	for (int i = 0; i < 3; i++)
		for (int j = 0; j < 3; j++) {
			m[i][j] = 0;
			for (int k = 0; k < 3; k++)
				m[i][j] += comp[i][k] * profiles[p].m[k][j];
		}
	PreviewMatrix(t, m);
}

/* What the stages make is what the matrix says. */
static void check_stages(const char *matrix, const float comp[3][3], unsigned p)
{
	float m[3][3];
	preview_matrix_t t;
	stages_for(&t, m, comp, p);

	int worst = 0, white = 0;
	for (int r = 0; r <= 255; r += 15)
		for (int g = 0; g <= 255; g += 15)
			for (int b = 0; b <= 255; b += 15) {
				int in[3] = { r, g, b }, out[3];
				output(&t, in, out);
				for (int ch = 0; ch < 3; ch++) {
					int want = clamp((int)lrintf(m[ch][0] * r + m[ch][1] * g + m[ch][2] * b));
					int off = abs(out[ch] - want);
					if (off > worst) worst = off;
					if (r == 255 && g == 255 && b == 255 && off > white) white = off;
				}
			}
	/* Rounding in three stages, and white exactly where it belongs. */
	if (worst > 2 || white > 0) {
		printf("FAIL %s, %s: off by up to %d, white by %d\n", profiles[p].name, matrix, worst, white);
		failures++;
	}
	if (!p) /* greys stay grey */
		for (int v = 0; v <= 255; v++) {
			int in[3] = { v, v, v }, out[3];
			output(&t, in, out);
			if (abs(out[0] - v) > 1 || abs(out[1] - v) > 1 || abs(out[2] - v) > 1) {
				printf("FAIL %s: grey %d became %d %d %d\n", matrix, v, out[0], out[1], out[2]);
				failures++;
				break;
			}
		}
}

/* Every colour of the GBA's through a profile and the stages, to a BT.709
 * TV, against the same without the stages on a BT.601 TV. */
static void check_tv(unsigned p)
{
	ProfileSet(profiles[p].profile, INTENT_PERCEPTUAL, CSPACE_YCC709);
	float gamma = 1 / state.output_gamma, m[3][3];
	preview_matrix_t t;
	stages_for(&t, m, Preview709(state.output_gamma), p);

	float sum = 0, worst = 0, worst_fitting = 0; /* the last: of those the EFB can hold */
	for (unsigned colour = 0; colour < 32768; colour++) {
		int in[3], out[3];
		rgb_t want;
		bool fits = true;
		for (int ch = 0; ch < 3; ch++) {
			unsigned five = colour >> 5 * ch & 31;
			in[ch] = (int)lrintf(curve((five << 3 | five >> 2) / 255.f) * 255);
		}
		output(&t, in, out);
		for (int ch = 0; ch < 3; ch++) {
			float needed = m[ch][0] * in[0] + m[ch][1] * in[1] + m[ch][2] * in[2];
			fits = fits && needed > -.5f && needed < 255.5f;
			const float *row = profiles[p].m[ch];
			(&want.r)[ch] = powf(clip((row[0] * in[0] + row[1] * in[1] + row[2] * in[2]) / 255), gamma);
		}
		rgb_t sent = { powf(out[0] / 255.f, gamma), powf(out[1] / 255.f, gamma), powf(out[2] / 255.f, gamma) };
		float ycc[3];
		encode(bt601, sent, ycc);
		rgb_t got = decode(bt709, ycc);
		float off = fmaxf(fabsf(got.r - want.r), fmaxf(fabsf(got.g - want.g), fabsf(got.b - want.b))) * 255;
		sum += off;
		worst = fmaxf(worst, off);
		if (fits)
			worst_fitting = fmaxf(worst_fitting, off);
	}
	if (gamma == 1 && worst_fitting > 4) { /* rounding in the stages and here */
		printf("FAIL %s on a BT.709 TV: off by up to %.1f\n", profiles[p].name, worst_fitting);
		failures++;
	}
	if (sum / 32768 > profiles[p].mean || worst > profiles[p].worst) {
		printf("FAIL %s on a BT.709 TV: off by %.1f on average (at most %.1f), %.1f at worst (at most %.0f)\n",
			profiles[p].name, sum / 32768, profiles[p].mean, worst, profiles[p].worst);
		failures++;
	}
}

int main(void)
{
	/* The matrix is BT.709's encoding, undone by BT.601's decoding. */
	for (int j = 0; j < 3; j++) {
		float ycc[3], r, b;
		encode(bt709, (rgb_t){ j == 0, j == 1, j == 2 }, ycc);
		r = ycc[0] + 2 * (1 - bt601[0]) * ycc[2];
		b = ycc[0] + 2 * (1 - bt601[1]) * ycc[1];
		float want[3] = { r, (ycc[0] - bt601[0] * r - bt601[1] * b) / (1 - bt601[0] - bt601[1]), b };
		for (int i = 0; i < 3; i++)
			if (fabsf(preview_709[i][j] - want[i]) > .0001f) {
				printf("FAIL preview_709[%d][%d] should be %.4f\n", i, j, want[i]);
				failures++;
			}
	}

	for (unsigned p = 0; p < sizeof profiles / sizeof profiles[0]; p++) {
		check_stages("preview_709", preview_709, p);
		check_stages("preview_709_linear", preview_709_linear, p);
		check_tv(p);
	}
	if (failures) {
		printf("preview matrix: %d failures\n", failures);
		return 1;
	}
	printf("preview matrix: all passed\n");
	return 0;
}
