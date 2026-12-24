/*
 * libgcfrontend: whole TV lines per source pixel, without cutting the
 * picture off. Both picture writers use it (frontend.c, colour.c).
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#ifndef GCF_FIT_SCALE_H
#define GCF_FIT_SCALE_H

#include <math.h>

/* The most lines per pixel, up to `want`, at which a w x h picture fits
 * `lines` lines of `dots` dots. aspect: the dots as wide as a line is
 * high, for square pixels on screen. At least 1. */
static inline unsigned FitWholeScale(unsigned want, unsigned w, unsigned h, unsigned lines, unsigned dots, float aspect)
{
	unsigned scale = h ? lines / h : 1;
	if (scale > want)
		scale = want;
	while (scale > 1 && lrintf(w * scale * aspect) > (long)dots)
		scale--;
	return scale ? scale : 1;
}

#endif /* GCF_FIT_SCALE_H */
