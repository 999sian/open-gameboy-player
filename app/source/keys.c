/*
 * Open GameBoy Player: controllers to GBA keys, and the menu/reset combos.
 *
 * Layout as GBI's (wiki, Standard Edition): A/B, Z or Y = Select, Start,
 * L/R, D-pad or stick. A GBA on the link cable sends its own keys. The menu
 * opens on X released on its own (GBI's on-screen-display button), or on C
 * left on an N64 pad, which has no X. In Game Boy mode, where games have no
 * L and R, L+R or R+Z held together open it too (menu_chord.h). As on GBI,
 * B+X+Start switches the GBA off while held (so a tap power-cycles it), and
 * held for half a second exits.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#include <gccore.h>
#include <ogc/lwp_watchdog.h>
#include <gbp/gbp_regs.h>
#include "gba.h"
#include "input.h"
#include "keys.h"
#include "link.h"
#include "menu_chord.h"
#include "pad_motors.h"
#include "settings.h"
#include "socd.h"

#define STICK_THRESHOLD 50
#define N64_THRESHOLD   40
#define WHEEL_THRESHOLD 25
#define PEDAL_THRESHOLD 50

#define COMBO_RESET (PAD_BUTTON_B | PAD_BUTTON_X | PAD_BUTTON_START)
#define EXIT_HOLD_MS 500

static uint16_t axis(int x, int y, int t)
{
	uint16_t k = 0;
	if (x >= t)  k |= GBP_KEY_RIGHT;
	if (x <= -t) k |= GBP_KEY_LEFT;
	if (y >= t)  k |= GBP_KEY_UP;
	if (y <= -t) k |= GBP_KEY_DOWN;
	return k;
}

static uint16_t pad_keys(uint16_t b)
{
	uint16_t k = 0;
	if (b & PAD_BUTTON_A)     k |= GBP_KEY_A;
	if (b & PAD_BUTTON_B)     k |= GBP_KEY_B;
	if (b & (PAD_TRIGGER_Z | PAD_BUTTON_Y)) k |= GBP_KEY_SELECT;
	if (b & PAD_BUTTON_START) k |= GBP_KEY_START;
	if (b & PAD_BUTTON_RIGHT) k |= GBP_KEY_RIGHT;
	if (b & PAD_BUTTON_LEFT)  k |= GBP_KEY_LEFT;
	if (b & PAD_BUTTON_UP)    k |= GBP_KEY_UP;
	if (b & PAD_BUTTON_DOWN)  k |= GBP_KEY_DOWN;
	if (b & PAD_TRIGGER_R)    k |= GBP_KEY_R;
	if (b & PAD_TRIGGER_L)    k |= GBP_KEY_L;
	return k;
}

static uint16_t n64_keys(uint16_t b)
{
	uint16_t k = 0;
	if (b & N64_BUTTON_A)     k |= GBP_KEY_A;
	if (b & N64_BUTTON_B)     k |= GBP_KEY_B;
	if (b & N64_BUTTON_Z)     k |= GBP_KEY_SELECT;
	if (b & N64_BUTTON_START) k |= GBP_KEY_START;
	if (b & N64_BUTTON_RIGHT) k |= GBP_KEY_RIGHT;
	if (b & N64_BUTTON_LEFT)  k |= GBP_KEY_LEFT;
	if (b & N64_BUTTON_UP)    k |= GBP_KEY_UP;
	if (b & N64_BUTTON_DOWN)  k |= GBP_KEY_DOWN;
	if (b & N64_BUTTON_R)     k |= GBP_KEY_R;
	if (b & N64_BUTTON_L)     k |= GBP_KEY_L;
	return k;
}

static uint16_t gba_keys(uint16_t b)
{
	uint16_t k = 0;
	if (b & SBGC_LINK_KEY_A)      k |= GBP_KEY_A;
	if (b & SBGC_LINK_KEY_B)      k |= GBP_KEY_B;
	if (b & SBGC_LINK_KEY_SELECT) k |= GBP_KEY_SELECT;
	if (b & SBGC_LINK_KEY_START)  k |= GBP_KEY_START;
	if (b & SBGC_LINK_KEY_RIGHT)  k |= GBP_KEY_RIGHT;
	if (b & SBGC_LINK_KEY_LEFT)   k |= GBP_KEY_LEFT;
	if (b & SBGC_LINK_KEY_UP)     k |= GBP_KEY_UP;
	if (b & SBGC_LINK_KEY_DOWN)   k |= GBP_KEY_DOWN;
	if (b & SBGC_LINK_KEY_R)      k |= GBP_KEY_R; /* the other way round on the Game Boy Player */
	if (b & SBGC_LINK_KEY_L)      k |= GBP_KEY_L;
	return k;
}

void KeysInit(void)
{
	InputInit();
	/* Starts pads plugged in later, and reads N64 pads and GBAs. */
	GBAInit();
}

/* The pad used last: usually the one to shake (pad_motors.h). */
static int active_pad;

void KeysRumble(gbp_motors_t game)
{
	static gbp_motor_t pads[GBP_MOTOR_PORTS];
	unsigned changed = PadMotors(pads, &game, active_pad);
	for (int pad = 0; pad < GBP_MOTOR_PORTS; pad++)
		if (changed & 1u << pad)
			PAD_ControlMotor(pad, pads[pad]); /* gbp_motor_t uses its numbers */
}

keys_t KeysPoll(bool menu_active, bool gba_game)
{
	static bool x_alone, x_was, c_was;
	static menu_chord_t chord;
	static uint64_t combo_since;
	keys_t out = {0};
	uint16_t held_all = 0;
	bool c_left = false;
	unsigned relaxed = 0; /* pairs one D-pad holds both halves of */
	static const socd_keys_t dirs = { GBP_KEY_LEFT, GBP_KEY_RIGHT, GBP_KEY_UP, GBP_KEY_DOWN };

	InputRead();

	for (int chan = 0; chan < SI_MAX_CHAN; chan++) {
		uint16_t b = gc_controller.data[chan].held;
		held_all |= b;
		if (b)
			active_pad = chan;
		out.keys |= pad_keys(b);
		relaxed |= SOCDBothPairs(pad_keys(b), &dirs);
		out.keys |= axis(gc_controller.data[chan].stick.x, gc_controller.data[chan].stick.y, STICK_THRESHOLD);
		if ((b & COMBO_RESET) == COMBO_RESET)
			out.power_hold = true;

		uint16_t w = gc_steering.data[chan].held;
		held_all |= w;
		out.keys |= pad_keys(w) | axis(gc_steering.data[chan].wheel, 0, WHEEL_THRESHOLD);
		if (gc_steering.data[chan].pedal.l >= PEDAL_THRESHOLD) out.keys |= GBP_KEY_A;
		if (gc_steering.data[chan].pedal.r >= PEDAL_THRESHOLD) out.keys |= GBP_KEY_B;

		uint16_t n = n64_controller.data[chan].held;
		out.keys |= n64_keys(n);
		relaxed |= SOCDBothPairs(n64_keys(n), &dirs);
		out.keys |= axis(n64_controller.data[chan].stick.x, n64_controller.data[chan].stick.y, N64_THRESHOLD);
		if (n & N64_BUTTON_C_LEFT)
			c_left = true;

		uint16_t g = gba_keys(GBAKeys(chan));
		out.keys |= g;
		relaxed |= SOCDBothPairs(g, &dirs);
	}

	/* X on its own, released: the menu. */
	bool x = held_all & PAD_BUTTON_X;
	if (x && !x_was)
		x_alone = !menu_active;
	if (menu_active || (x && (held_all & (PAD_BUTTON_B | PAD_BUTTON_START))))
		x_alone = false;
	bool x_release = !x && x_was && x_alone;
	x_was = x;

	if (!out.power_hold)
		combo_since = 0;
	else if (!combo_since)
		combo_since = gettime();
	else if (ticks_to_millisecs(diff_ticks(combo_since, gettime())) >= EXIT_HOLD_MS)
		out.exit = true;

	if (settings.socd == SOCD_NEUTRAL)
		out.keys = SOCDCancel(out.keys, relaxed, &dirs);

	/* R + Z: one hand on the right shoulder, as in SameBoy GC. */
	bool rz = (held_all & (PAD_TRIGGER_R | PAD_TRIGGER_Z)) == (PAD_TRIGGER_R | PAD_TRIGGER_Z);
	out.menu = MenuChord(&chord, &out.keys, rz, gba_game && !menu_active);
	if (x_release || (c_left && !c_was))
		out.menu = true;
	c_was = c_left;
	return out;
}
