/*
 * Pending captures for the Open GameBoy Player renderer.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#ifndef OGBP_FRAME_QUEUE_H
#define OGBP_FRAME_QUEUE_H

#include <stddef.h>
#include <gbp/gbp.h>

/* Keep one slot empty. The driver starts writing that frame as soon as
 * it publishes the preceding one. The caller serialises push and take. */
typedef struct {
	const gbp_frame_t *frames[GBP_FRAME_RING];
	unsigned read, write;
} frame_queue_t;

/* A display update can represent several captures. Subtract in the
 * driver's 32-bit sequence space so a rollover is just another frame. */
static inline uint32_t FrameAdvance(uint32_t *next, uint32_t number)
{
	uint32_t elapsed = number + 1u - *next;
	*next = number + 1u;
	return elapsed;
}

static inline void FrameQueuePush(frame_queue_t *q, const gbp_frame_t *f)
{
	q->frames[q->write] = f;
	q->write = (q->write + 1) % GBP_FRAME_RING;
	if (q->write == q->read)
		q->read = (q->read + 1) % GBP_FRAME_RING;
}

/* A zero cutoff accepts any timestamp. Only skip straight to the latest
 * picture when the renderer does not use history or a time window. */
static inline const gbp_frame_t *FrameQueueTake(frame_queue_t *q, uint64_t cutoff, bool latest)
{
	if (q->read == q->write)
		return NULL;
	unsigned i = latest && !cutoff ? (q->write + GBP_FRAME_RING - 1) % GBP_FRAME_RING : q->read;
	const gbp_frame_t *f = q->frames[i];
	if (cutoff && f->timestamp > cutoff)
		return NULL;
	q->read = (i + 1) % GBP_FRAME_RING;
	return f;
}

#endif
