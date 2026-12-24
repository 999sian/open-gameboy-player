/*
 * libgcfrontend: the preview pass's colour matrix as three TEV stages, for
 * matrices that emgba's stages can't make (colour.h's BT.709 output).
 *
 * emgba's first stage adds C0 + K0 * red, so red can't be subtracted, and
 * no stage can multiply by more than 1. The BT.709 matrix needs both: its
 * green row is about -0.10 red + 1.17 green - 0.07 blue. Here green comes
 * first in a doubled stage, and each stage has an A and a B value:
 *
 *   2 * (offset + lerp(a[1], b[1], green)) + lerp(a[0], b[0], red)
 *     + lerp(a[2], b[2], blue)
 *
 * with offset cancelling the A values.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#ifndef GCF_PREVIEW_MATRIX_H
#define GCF_PREVIEW_MATRIX_H

#include <math.h>
#include <stdint.h>

typedef struct {
	int16_t offset[3];        /* by output channel */
	uint8_t a[3][3], b[3][3]; /* by source plane, then output channel */
} preview_matrix_t;

/* What to do to a picture that the display copy will encode as BT.601, so
 * that it comes out as BT.709: M601^-1 * M709. This is right for encoded
 * colours, as in a picture without an output gamma. The strongest colours, a
 * sixth of the GBA's, stay up to 37 steps of 255 off: they need more than the
 * EFB's full green, or less than none. Only the CPU writer sends those. */
static const float preview_709[3][3] = {
	{ .9136f, .0785f, .0079f }, { -.1050f, 1.1722f, -.0672f }, { .0096f, .0322f, .9582f }
};
/* With an output gamma the EFB holds linear light, where no matrix does it:
 * the one above would be up to 69 steps off. This one has the smallest mean
 * square error over all the GBA's colours and the profiles that have a gamma:
 * about 4 steps on average, 40 at worst. */
static const float preview_709_linear[3][3] = {
	{ .9469f, .0596f, -.0065f }, { -.0505f, 1.0884f, -.0379f }, { .0051f, .0152f, .9797f }
};

/* The one for a picture with that output gamma (state.h). */
static inline const float (*Preview709(float output_gamma))[3]
{
	return output_gamma > 1.f ? preview_709_linear : preview_709;
}

/* m: rows are output channels, columns source planes. Red and blue columns
 * from -1 to 1, green from -2 to 2. */
static inline void PreviewMatrix(preview_matrix_t *t, const float m[3][3])
{
	for (int ch = 0; ch < 3; ch++) {
		/* Whole steps of 1/255, 2/255 for green. What green's rounding
		 * leaves goes to the other two, so that white comes out exact. */
		float r = m[ch][0] * 255.f, g = m[ch][1] * 255.f, b = m[ch][2] * 255.f;
		int green = (int)lrintf(g / 2.f);
		int red = (int)lrintf(r + (g - 2 * green) / 2.f);
		int blue = (int)lrintf(r + g + b) - 2 * green - red;

		/* lerp(a, b, x) is a + (b - a) * x: a negative step starts high. */
		int step[3] = { red, green, blue };
		for (int p = 0; p < 3; p++) {
			t->a[p][ch] = step[p] < 0 ? -step[p] : 0;
			t->b[p][ch] = step[p] < 0 ? 0 : step[p];
		}
		/* The offset is doubled too, so it can only cancel an even sum. */
		if ((t->a[0][ch] + t->a[2][ch]) & 1) {
			int p = t->a[0][ch] < 255 && t->b[0][ch] < 255 ? 0 : 2;
			t->a[p][ch]++;
			t->b[p][ch]++;
		}
		t->offset[ch] = -(t->a[1][ch] + (t->a[0][ch] + t->a[2][ch]) / 2);
	}
}

#endif /* GCF_PREVIEW_MATRIX_H */
