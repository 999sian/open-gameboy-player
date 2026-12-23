/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include <assert.h>
#include <stdio.h>
#include "frame_queue.h"

static gbp_frame_t frames[GBP_FRAME_RING];

static void capture(frame_queue_t *q, uint32_t n, uint64_t timestamp)
{
	gbp_frame_t *f = &frames[n % GBP_FRAME_RING];
	f->number = n;
	f->timestamp = timestamp;
	FrameQueuePush(q, f);
	/* The next slot belongs to the producer, even before it completes. */
	frames[(n + 1) % GBP_FRAME_RING].timestamp = 0;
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
	assert(!FrameQueueTake(&q, 0, false));
	/* Stall longer than the old queue. Capture slots 7, 8 and 9 are live. */
	for (unsigned i = 0; i < 10; ++i)
		capture(&q, i, 100 + i);
	assert(!FrameQueueTake(&q, 106, false));
	assert(FrameQueueTake(&q, 107, false)->number == 7);
	assert(!FrameQueueTake(&q, 107, false));
	assert(FrameQueueTake(&q, 108, false)->number == 8);
	assert(FrameQueueTake(&q, 109, false)->number == 9);
	assert(!FrameQueueTake(&q, 0, true));

	/* Latest-only mode coalesces pending frames in one draw. */
	for (unsigned i = 10; i < 100; ++i)
		capture(&q, i, i + 100);
	assert(FrameQueueTake(&q, 0, true)->number == 99);
	assert(!FrameQueueTake(&q, 0, false));

	/* A newer capture can evict a deferred one. The time cutoff still applies. */
	for (unsigned i = 0; i < 3; ++i)
		capture(&q, UINT32_MAX - 2 + i, 300 + i);
	assert(!FrameQueueTake(&q, 299, false));
	capture(&q, 0, 303);
	assert(!FrameQueueTake(&q, 300, false));
	assert(FrameQueueTake(&q, 301, false)->number == UINT32_MAX - 1);
	assert(FrameQueueTake(&q, 0, false)->number == UINT32_MAX);
	assert(FrameQueueTake(&q, 0, false)->number == 0);
	assert(!FrameQueueTake(&q, 0, false));
	puts("Frame queue tests passed");
	return 0;
}
