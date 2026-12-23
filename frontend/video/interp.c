/*
 * SameBoy GC: frame interpolation, after GBI notes 07 section 2 (GBI's
 * Standard Edition renderer and emgba's gx_prescale.c blends).
 *
 * GBI timestamps each Game Boy Player frame as it arrives and, for every
 * display refresh, blends the frames that arrived during the previous
 * refresh interval [T0, T0 + P]: a frame arriving at t covers the frames
 * before it by 1 - w, w = floor(256 (t - T0) / P) / 256, so each shows for
 * the fraction of the interval it was current (a box filter in time). The
 * last frame of an interval is the base of the next.
 *
 * Here the frames come from the emulator, so their times are virtual: the
 * game runs at its own 59.73 Hz against the measured display rate, and the
 * k-th frame of a display interval completes at a phase that advances by
 * display_period / frame_period per frame. Emulation stays in step with the
 * display (one interval's frames are run before each draw), so a slow
 * emulator slows the game rather than piling up work.
 *
 * Copyright (c) 2026 SameBoy GC contributors.
 *
 * Moved from SameBoy GC into Open GameBoy Player's shared frontend; the
 * source frame rate now comes from FrontendSourceRate().
 *
 * Blend (GBI SR's --blend, gbi-notes/10 §2.4) uses the same ring: every
 * frame covers the ones before it by a constant weight, and the window is
 * kept from draw to draw instead of starting again from the last frame, so
 * the picture is a one-pole IIR, out = a * new + (1 - a) * old, truncated
 * to the ring's FRONTEND_RING_MAX frames (the oldest stands in for all
 * before it).
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include <stdint.h>
#include "frontend.h"
#include "interp.h"
#include "video.h"


typedef struct {
	uint8_t slot, weight;
	bool filtered;
} entry_t;

static bool enabled;
static unsigned blend; /* the weight each frame leaves the ones before it, 0 for off */
static entry_t window[FRONTEND_RING_MAX];
static unsigned count, last_slot;

static uint8_t planned[FRONTEND_RING_MAX];
static unsigned planned_count, planned_used;
static double phase; /* next frame's completion, in display intervals from this one's start */

bool InterpActive(void)
{
	return enabled || blend;
}

bool InterpTiming(void)
{
	return enabled;
}

void InterpEnable(bool on)
{
	enabled = on;
	FrontendSetFrameRing(enabled || blend ? FRONTEND_RING_MAX : 1);
}

void InterpSetBlend(unsigned weight)
{
	blend = weight > 255 ? 255 : weight;
	FrontendSetFrameRing(enabled || blend ? FRONTEND_RING_MAX : 1);
}

void InterpReset(unsigned slot)
{
	last_slot = slot;
	window[0] = (entry_t){ .slot = slot, .weight = 0, .filtered = false };
	count = 1;
	planned_count = planned_used = 0;
	phase = 0.;
}

unsigned InterpFramesThisDraw(void)
{
	double hz = viclock.hz > 0 ? viclock.hz : VideoRefreshRate();
	/* Display interval / frame period: Game Boy frames per drawn frame. */
	double frames = FrontendSourceRate() * VideoRetracesPerDraw() / hz;
	double step = 1. / frames;

	planned_count = planned_used = 0;
	while (phase < 1. && planned_count < FRONTEND_RING_MAX - 1) {
		int w = (int)(phase * 256.);
		planned[planned_count++] = w < 0 ? 0 : w > 255 ? 255 : w;
		phase += step;
	}
	/* More frames than slots (only if the display ran at under half the
	 * Game Boy rate): the rest of this interval is skipped. */
	if (phase < 1.)
		phase = 1.;
	phase -= 1.;

	return planned_count;
}

unsigned InterpPeekSlot(void)
{
	return (last_slot + 1) % FrontendFrameRing();
}

unsigned InterpNextSlot(void)
{
	unsigned ring = FrontendFrameRing();

	/* The window is consecutive slots ending at last_slot; when it fills
	 * the ring, the oldest frame gives up its slot. */
	if (count >= ring) {
		for (unsigned i = 1; i < count; i++)
			window[i - 1] = window[i];
		count--;
	}
	return (last_slot + 1) % ring;
}

void InterpFrameDoneAt(uint8_t weight)
{
	unsigned slot = InterpNextSlot();

	if (blend)
		weight = blend;
	window[count++] = (entry_t){ .slot = slot, .weight = weight, .filtered = false };
	last_slot = slot;
}

void InterpFrameSkipped(void)
{
	/* Its time slot passes: the next drawn frame keeps its own weight. */
	if (planned_used < planned_count)
		planned_used++;
}

void InterpFrameDone(void)
{
	InterpFrameDoneAt(planned_used < planned_count ? planned[planned_used++] : 0);
}

void InterpDraw(bool faded, void (*convert)(unsigned slot))
{
	uint8_t slots[FRONTEND_RING_MAX], weights[FRONTEND_RING_MAX];

	if (!count)
		return;

	/* A frame at the very start of the interval hides all before it (and
	 * run-ahead's frame hides the real ones), so those aren't drawn. */
	unsigned first = 0;
	for (unsigned i = 1; i < count && !blend; i++)
		if (window[i].weight == 0)
			first = i;

	for (unsigned i = first; i < count; i++) {
		if (!window[i].filtered) {
			convert(window[i].slot);
			FrontendFilterFrame(window[i].slot);
			window[i].filtered = true;
		}
	}

	unsigned n = 0;
	for (unsigned i = first; i < count; i++, n++) {
		slots[n] = window[i].slot;
		weights[n] = window[i].weight;
	}
	FrontendComposite(slots, weights, n, faded);

	/* The last frame is the next interval's base; blending keeps them all
	 * (InterpNextSlot drops the oldest once the ring is full). */
	if (blend) {
		window[0].weight = 0;
		return;
	}
	window[0] = window[count - 1];
	window[0].weight = 0;
	count = 1;
}
