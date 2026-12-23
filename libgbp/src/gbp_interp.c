/*
 * libgbp: frame timing for temporal interpolation (pure C).
 * See gbp_interp.h; the rule follows gbi-notes/07 §2.1.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#include "gbp/gbp_interp.h"

void gbp_interp_begin(gbp_interp_t *in, uint64_t t0, uint64_t period)
{
	in->t0 = t0;
	in->period = period;
	in->weight[0] = 0;
	in->count = 1;
	in->reset = false;
}

bool gbp_interp_add(gbp_interp_t *in, uint64_t t)
{
	if (!in->period || t < in->t0 || t > in->t0 + in->period) {
		/* Outside the window (or no window yet): this frame alone. */
		in->weight[0] = 0;
		in->count = 1;
		in->reset = true;
		return true;
	}

	if (in->count >= GBP_INTERP_MAX)
		return false;

	/* Low byte of floor(256 * elapsed / period): a frame exactly at the end
	 * of the window wraps to 0 and so covers everything. */
	in->weight[in->count++] = (uint8_t)(((t - in->t0) << 8) / in->period);
	return true;
}

void gbp_interp_coefficients(const gbp_interp_t *in, float out[GBP_INTERP_MAX])
{
	float cum = 1.f;

	for (int i = (int)in->count - 1; i >= 0; i--) {
		float w = i == 0 ? 0.f : in->weight[i] / 256.f;
		out[i] = (1.f - w) * cum;
		cum *= w;
	}
	for (unsigned i = in->count; i < GBP_INTERP_MAX; i++)
		out[i] = 0.f;
}
