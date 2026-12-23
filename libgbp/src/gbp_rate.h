/*
 * Capture rate measurement, with a one-second window per stream.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#ifndef GBP_RATE_H
#define GBP_RATE_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
	uint64_t start, last;
	uint32_t count;
	bool active;
	double hz;
} gbp_rate_t;

static inline void gbp_rate_reset(gbp_rate_t *r)
{
	*r = (gbp_rate_t){0};
}

/* A quarter second without an event is a break in capture, even when
 * no sleep IRQ arrived. Don't turn that silence into a lower DSP pitch. */
static inline bool gbp_rate_stale(const gbp_rate_t *r, uint64_t now, uint64_t second)
{
	return !r->active || now - r->last >= second / 4;
}

static inline double gbp_rate_read(const gbp_rate_t *r, uint64_t now, uint64_t second)
{
	return gbp_rate_stale(r, now, second) ? 0. : r->hz;
}

static inline void gbp_rate_tick(gbp_rate_t *r, uint32_t n, uint64_t now, uint64_t second)
{
	if (gbp_rate_stale(r, now, second)) {
		*r = (gbp_rate_t){ .start = now, .last = now, .active = true };
		return;
	}
	r->count += n;
	r->last = now;
	uint64_t span = now - r->start;
	if (span >= second) {
		r->hz = (double)second * r->count / span;
		r->start = now;
		r->count = 0;
	}
}

#endif
