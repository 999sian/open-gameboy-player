/*
 * libgbp: frame timing for temporal interpolation (pure C).
 *
 * The GBA's 59.7275 Hz frames and the GameCube's refresh are not locked.
 * Following GBI's Standard Edition (gbi-notes/02 §3, 07 §2.1): each displayed
 * picture blends the frames that arrived during the previous display
 * interval, each weighted by how much of the interval was left when it
 * arrived. The frames form a list, oldest first: entry 0 is the "base" (the
 * newest frame from before the window), and every later entry i covers the
 * composite so far by (256 - w[i]) / 256, where w[i] = 256 * (arrival - T0) / P.
 * With a refresh matched to the GBA, nearly every interval holds one frame
 * and the blend collapses to plain presentation.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#ifndef GBP_INTERP_H
#define GBP_INTERP_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* GBI drains at most 8 frames per picture. */
#define GBP_INTERP_MAX 8

typedef struct {
	uint64_t t0, period;              /* the window [t0, t0 + period] */
	uint8_t weight[GBP_INTERP_MAX];   /* weight[0] is always 0 (the base) */
	unsigned count;                   /* entries, including the base */
	bool reset;                       /* a frame outside the window restarted the list */
} gbp_interp_t;

/* Starts a picture: the window is [t0, t0 + period], in any time unit. The
 * list holds just the base (the newest frame shown before). */
void gbp_interp_begin(gbp_interp_t *in, uint64_t t0, uint64_t period);

/* Adds a frame that completed at time t. A frame outside the window becomes
 * the new base on its own (weight 0, reset set). Returns false, adding
 * nothing, when the list is full. */
bool gbp_interp_add(gbp_interp_t *in, uint64_t t);

/* The effective share of each entry in the final picture (sums to 1), for
 * tests and for blending on the CPU. */
void gbp_interp_coefficients(const gbp_interp_t *in, float out[GBP_INTERP_MAX]);

#ifdef __cplusplus
}
#endif

#endif /* GBP_INTERP_H */
