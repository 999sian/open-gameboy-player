/*
 * libgcfrontend: holds the display in step with a picture source that has its
 * own clock (the Game Boy Player), by making a field one line longer or
 * shorter now and then.
 *
 * This is only the arithmetic, so that it can be tested on a PC; frontend.c
 * feeds it and vi_rice.c changes the VI's timing. All times are in time base
 * ticks. Integers only: it runs in the retrace interrupt.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#ifndef GCF_VI_LOCK_H
#define GCF_VI_LOCK_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
	int32_t period, line, ms; /* source frame, display line, a millisecond */
	int32_t lead;    /* wanted: from a frame's arrival to the next retrace */
	int32_t target;  /* what lead is moving to, a line at a time */
	int32_t error;   /* filtered: how much longer than that it is now */
	bool tracking;   /* error means something */
	bool locked;
	unsigned good;   /* retraces in a row close to the target */
	unsigned jumps;  /* retraces in a row far from what was expected */
	int trim;        /* the last answer */
	uint32_t trims;  /* lines added or dropped while locked */
	/* Drawing times in this window: the longest, and the next longest. */
	int32_t longest, second;
	unsigned draws;
} vi_lock_t;

void ViLockInit(vi_lock_t *l, int32_t period, int32_t line, int32_t ms);

/* At each retrace. arrival is when the newest source frame was complete, 0
 * for none yet. Returns the lines to add to the field now starting: -1, 0, 1. */
int ViLockRetrace(vi_lock_t *l, uint64_t now, uint64_t arrival);

/* How long a picture took from its frame's arrival to being ready to show.
 * Sets how early frames should arrive. */
void ViLockDrawn(vi_lock_t *l, int64_t time);

#endif /* GCF_VI_LOCK_H */
