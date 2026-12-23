/*
 * SameBoy GC: menu navigation from the controllers (GameCube pads, wheels,
 * N64 pads and GBA controllers on the link cable, see gba.c).
 *
 * Copyright (c) 2026 SameBoy GC contributors.
 *
 * Moved from SameBoy GC into Open GameBoy Player's shared frontend
 * (libgcfrontend), used by both programs.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include <gccore.h>
#include <stdlib.h>
#include "ui_input.h"
#include "input.h"
#include "gba.h"
#include "link.h"

#define STICK_THRESHOLD 50
#define REPEAT_DELAY    20 /* frames before a held direction repeats */
#define REPEAT_RATE     4  /* frames between repeats */
#define REPEATING       (UI_UP | UI_DOWN | UI_LEFT | UI_RIGHT | UI_L | UI_R)

static unsigned last, ignore;
static int device;
int UIInputDevice(void) { return device; }
static unsigned hold_frames;

static unsigned read_held(void)
{
	unsigned held = 0;

	for (int chan = 0; chan < SI_MAX_CHAN; chan++) {
		uint16_t b = gc_controller.data[chan].held | gc_steering.data[chan].held;
		int x = gc_controller.data[chan].stick.x;
		int y = gc_controller.data[chan].stick.y;

		if (b || abs(x) >= STICK_THRESHOLD || abs(y) >= STICK_THRESHOLD)
			device = UI_PAD;
		if (b & PAD_BUTTON_UP    || y >= +STICK_THRESHOLD) held |= UI_UP;
		if (b & PAD_BUTTON_DOWN  || y <= -STICK_THRESHOLD) held |= UI_DOWN;
		if (b & PAD_BUTTON_LEFT  || x <= -STICK_THRESHOLD) held |= UI_LEFT;
		if (b & PAD_BUTTON_RIGHT || x >= +STICK_THRESHOLD) held |= UI_RIGHT;
		if (b & PAD_BUTTON_A)     held |= UI_A;
		if (b & PAD_BUTTON_B)     held |= UI_B;
		if (b & PAD_BUTTON_X)     held |= UI_X;
		if (b & PAD_BUTTON_Y)     held |= UI_Y;
		if (b & PAD_BUTTON_START) held |= UI_START;
		if (b & PAD_TRIGGER_L)    held |= UI_L;
		if (b & PAD_TRIGGER_R)    held |= UI_R;
		if (b & PAD_TRIGGER_Z)    held |= UI_Z;

		uint16_t n = n64_controller.data[chan].held;
		x = n64_controller.data[chan].stick.x;
		y = n64_controller.data[chan].stick.y;
		if (n || abs(x) >= 40 || abs(y) >= 40)
			device = UI_N64;
		if (n & N64_BUTTON_UP    || y >= +40) held |= UI_UP;
		if (n & N64_BUTTON_DOWN  || y <= -40) held |= UI_DOWN;
		if (n & N64_BUTTON_LEFT  || x <= -40) held |= UI_LEFT;
		if (n & N64_BUTTON_RIGHT || x >= +40) held |= UI_RIGHT;
		if (n & N64_BUTTON_A)     held |= UI_A;
		if (n & N64_BUTTON_B)     held |= UI_B;
		if (n & N64_BUTTON_START) held |= UI_START;
		if (n & N64_BUTTON_L)     held |= UI_L;
		if (n & N64_BUTTON_R)     held |= UI_R;
		if (n & N64_BUTTON_Z)     held |= UI_Z;

		/* GBA: A, B, Start and the D-pad as on a pad; L / R page. */
		uint16_t g = GBAKeys(chan);
		if (g)
			device = UI_GBA;
		if (g & SBGC_LINK_KEY_SELECT) held |= UI_Z;
		if (g & SBGC_LINK_KEY_UP)    held |= UI_UP;
		if (g & SBGC_LINK_KEY_DOWN)  held |= UI_DOWN;
		if (g & SBGC_LINK_KEY_LEFT)  held |= UI_LEFT;
		if (g & SBGC_LINK_KEY_RIGHT) held |= UI_RIGHT;
		if (g & SBGC_LINK_KEY_A)     held |= UI_A;
		if (g & SBGC_LINK_KEY_B)     held |= UI_B;
		if (g & SBGC_LINK_KEY_START) held |= UI_START;
		if (g & SBGC_LINK_KEY_L)     held |= UI_L;
		if (g & SBGC_LINK_KEY_R)     held |= UI_R;
	}

	return held;
}

unsigned UIInputPoll(void)
{
	unsigned held = read_held();

	ignore &= held;
	held &= ~ignore;

	unsigned pressed = held & ~last;

	if (held & REPEATING & last) {
		if (++hold_frames >= REPEAT_DELAY && (hold_frames - REPEAT_DELAY) % REPEAT_RATE == 0)
			pressed |= held & REPEATING;
	} else
		hold_frames = 0;

	last = held;
	return pressed;
}

void UIInputFlush(void)
{
	ignore = read_held();
	last = 0;
	hold_frames = 0;
}
