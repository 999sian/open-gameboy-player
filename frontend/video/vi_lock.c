/*
 * libgcfrontend: display lock (see vi_lock.h).
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#include "vi_lock.h"

#define LEAD_START   8   /* ms, until drawing has been timed */
#define LEAD_MIN     3
#define LEAD_MAX     12
#define DRAW_WINDOW  64  /* pictures */
#define GOOD_TO_LOCK 30  /* retraces */

void ViLockInit(vi_lock_t *l, int32_t period, int32_t line, int32_t ms)
{
	*l = (vi_lock_t){ .period = period, .line = line, .ms = ms, .lead = LEAD_START * ms, .target = LEAD_START * ms };
}

static int32_t wrap(const vi_lock_t *l, int64_t t)
{
	t %= l->period;
	if (t > l->period / 2)
		t -= l->period;
	if (t < -l->period / 2)
		t += l->period;
	return (int32_t)t;
}

int ViLockRetrace(vi_lock_t *l, uint64_t now, uint64_t arrival)
{
	int64_t since = (int64_t)(now - arrival);

	l->trim = 0;
	if (!arrival || since < 0 || since > 3 * (int64_t)l->period) {
		/* Powered off, asleep or resetting: run at the mode's own rate. */
		l->tracking = l->locked = false;
		l->good = l->jumps = 0;
		return 0;
	}

	if (!l->tracking) {
		l->tracking = true;
		l->error = wrap(l, since - l->lead);
	} else {
		/* Arrivals jitter by the driver's service time: average them. The
		 * error isn't wrapped itself, so that starting half a frame out
		 * doesn't make it turn back and forth. */
		int32_t change = wrap(l, since - l->lead - (int64_t)l->error);
		if (change < l->ms && change > -l->ms) {
			l->error += change / 8;
			l->jumps = 0;
		} else if (++l->jumps >= 3) {
			/* Not one late frame: the source restarted. */
			l->error = wrap(l, since - l->lead);
			l->jumps = 0;
		}
	}

	/* At most half a line a retrace, so that the lock holds on the way. */
	int32_t move = l->target - l->lead, most = l->line / 2;
	move = move > most ? most : move < -most ? -most : move;
	l->lead += move;
	l->error -= move;

	int32_t size = l->error < 0 ? -l->error : l->error;
	if (l->locked) {
		if (size > l->ms) {
			l->locked = false;
			l->good = 0;
		}
	} else {
		l->good = size < l->ms / 4 ? l->good + 1 : 0;
		if (l->good >= GOOD_TO_LOCK)
			l->locked = true;
	}

	/* More than half a line, so that one step never calls for the reverse. */
	if (size > l->line * 3 / 4) {
		l->trim = l->error > 0 ? -1 : 1;
		l->error += l->trim * l->line; /* what the filter will see later */
		if (l->locked)
			l->trims++;
	}
	return l->trim;
}

void ViLockDrawn(vi_lock_t *l, int64_t time)
{
	if (time < 0 || time > l->period * 2)
		return;
	if (time > l->longest) {
		l->second = l->longest;
		l->longest = (int32_t)time;
	} else if (time > l->second)
		l->second = (int32_t)time;
	if (++l->draws < DRAW_WINDOW)
		return;

	/* A single slow picture (a menu opening) doesn't count. Steps of half a
	 * millisecond; earlier at once, later only if it is well worth it. */
	int32_t step = l->ms / 2;
	int32_t lead = (l->second + l->ms * 3 / 2 + step - 1) / step * step;
	if (lead < LEAD_MIN * l->ms) lead = LEAD_MIN * l->ms;
	if (lead > LEAD_MAX * l->ms) lead = LEAD_MAX * l->ms;
	if (lead > l->target || lead + l->ms <= l->target)
		l->target = lead;
	l->longest = l->second = 0;
	l->draws = 0;
}
