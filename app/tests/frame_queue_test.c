/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include <assert.h>
#include <stdio.h>
#include "frame_queue.h"

static gbp_frame_t frames[GBP_FRAME_RING];
static int failures;

static void capture(frame_queue_t *q, uint32_t n, uint64_t timestamp)
{
	gbp_frame_t *f = &frames[n % GBP_FRAME_RING];
	f->number = n;
	f->timestamp = timestamp;
	FrameQueuePush(q, f);
	/* The next slot belongs to the producer, even before it completes. */
	frames[(n + 1) % GBP_FRAME_RING].timestamp = 0;
}

/* The GBA and the display on their own clocks, for two minutes. Pictures
 * arrive up to JITTER_US late, and so do draws. */
#define GBA_US 16742.706
#define JITTER_US 1300

typedef struct { unsigned repeats, losses; double wait; } pacing_t;

static double jitter(void)
{
	static uint32_t seed = 1;
	seed = seed * 1103515245u + 12345u;
	return (seed >> 16) % JITTER_US;
}

static pacing_t pace(double display_hz, double phase_us)
{
	frame_queue_t q = {0};
	pacing_t p = {0};
	uint32_t made = 0, next = 0;
	unsigned shown = 0;
	double due = GBA_US + jitter();
	for (double t = 20000. + phase_us; t < 120e6; t += 1e6 / display_hz) {
		double now = t + jitter();
		for (; due <= now; due = (made + 1) * GBA_US + jitter())
			capture(&q, made++, (uint64_t)due);
		const gbp_frame_t *f = FrameQueueNewest(&q, (uint64_t)now - GBP_FRAME_SETTLE_US);
		if (!f) {
			p.repeats++;
			continue;
		}
		p.losses += FrameAdvance(&next, f->number) - 1;
		p.wait += now - f->timestamp;
		shown++;
	}
	p.wait /= shown;
	return p;
}

static void pacing(void)
{
	/* The clocks pass each other once in 1 / (difference) seconds. A faster
	 * display then repeats one picture, and a slower one loses one. Taking
	 * the newest every time did both, over and over. */
	static const struct { const char *name; double hz; } rates[] = {
		{ "PAL-60 240p", 59.826 }, { "NTSC", 59.94 }, { "HD 60", 60. }, { "GB line rate", 59.7126 },
		{ "GB HD", 59.7245 }, { "GB 480p", 59.7276 }, { "PAL 50", 50. }, { "a slow one", 59.5 },
	};
	for (unsigned i = 0; i < sizeof rates / sizeof rates[0]; i++)
		for (unsigned phase = 0; phase < 16; phase++) {
			double beats = 120. * (rates[i].hz - 1e6 / GBA_US);
			pacing_t p = pace(rates[i].hz, phase * 1000. + 500.);
			unsigned repeats = beats > 0 ? beats + 2 : 1, losses = beats < 0 ? 2 - beats : 1;
			/* How old the pictures are, on average: half a beat, and the
			 * settle time at most. At equal rates it can be anything. */
			double wait = GBA_US / 2 + GBP_FRAME_SETTLE_US + 500. + (beats > -2 && beats < 2 ? 7000. : 0.);
			if (p.repeats > repeats || p.losses > losses || p.wait > wait) {
				printf("FAIL %s, phase %u ms: %u repeats (at most %u), %u losses (at most %u), wait %.1f ms\n",
					rates[i].name, phase, p.repeats, repeats, p.losses, losses, p.wait / 1000.);
				failures++;
				break;
			}
		}
}

int main(void)
{
	frame_queue_t q = {0};
	uint32_t next = 0;
	assert(FrameAdvance(&next, 0) == 1);
	assert(FrameAdvance(&next, 9) == 9);
	assert(next == 10);
	next = UINT32_MAX - 1;
	assert(FrameAdvance(&next, 0) == 3);
	assert(FrameAdvance(&next, 1) == 1);
	assert(!FrameQueueTake(&q, 0));
	assert(!FrameQueueNewest(&q, UINT64_MAX));
	/* Stall longer than the old queue. Capture slots 7, 8 and 9 are live. */
	for (unsigned i = 0; i < 10; ++i)
		capture(&q, i, 100 + i);
	assert(!FrameQueueTake(&q, 106));
	assert(FrameQueueTake(&q, 107)->number == 7);
	assert(!FrameQueueTake(&q, 107));
	assert(FrameQueueTake(&q, 108)->number == 8);
	assert(FrameQueueTake(&q, 109)->number == 9);
	assert(!FrameQueueNewest(&q, UINT64_MAX));

	/* Latest-only mode coalesces pending frames in one draw. */
	for (unsigned i = 10; i < 100; ++i)
		capture(&q, i, i + 100);
	assert(FrameQueueNewest(&q, 199)->number == 99);
	assert(!FrameQueueTake(&q, 0));

	/* A picture that has only just come leaves the draw to the one before,
	 * and is there for the next draw. Alone, it is shown at once. */
	for (unsigned i = 100; i < 103; ++i)
		capture(&q, i, i + 100);
	assert(FrameQueueNewest(&q, 201)->number == 101);
	assert(FrameQueueNewest(&q, 201)->number == 102);
	assert(!FrameQueueNewest(&q, 201));

	/* A newer capture can evict a deferred one. The time cutoff still applies. */
	for (unsigned i = 0; i < 3; ++i)
		capture(&q, UINT32_MAX - 2 + i, 300 + i);
	assert(!FrameQueueTake(&q, 299));
	capture(&q, 0, 303);
	assert(!FrameQueueTake(&q, 300));
	assert(FrameQueueTake(&q, 301)->number == UINT32_MAX - 1);
	assert(FrameQueueTake(&q, 0)->number == UINT32_MAX);
	assert(FrameQueueTake(&q, 0)->number == 0);
	assert(!FrameQueueTake(&q, 0));
	pacing();
	if (failures)
		return 1;
	puts("Frame queue tests passed");
	return 0;
}
