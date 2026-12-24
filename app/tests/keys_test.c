/*
 * Copyright (c) 2026 Open GameBoy Player contributors.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

/* Host test: what each kind of controller sends to the GBA, and what opens
 * the menu. Up to v0.2.0 N64 pads did nothing, and neither did a pad plugged
 * in after the start: the thread that looks for them was never started. */
#include <stdio.h>
#include <string.h>
#include <gccore.h>
#include <gbp/gbp_regs.h>
#include "input.h"
#include "gba.h"
#include "keys.h"
#include "link.h"
#include "settings.h"

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

/* The console's side. */
settings_t settings;
gc_controller_t gc_controller;
gc_steering_t gc_steering;
n64_controller_t n64_controller;
static uint16_t gba_held[SI_MAX_CHAN];
static uint64_t now_us = 1000000;
static unsigned pads_started, finder_started;

void InputInit(void) { pads_started = 1; }
void GBAInit(void) { finder_started = pads_started; /* it needs the pads set up */ }
void InputRead(void) {}
uint16_t GBAKeys(int32_t chan) { return gba_held[chan]; }
void PAD_ControlMotor(int32_t chan, uint32_t cmd) { (void)chan; (void)cmd; }
uint64_t gettime(void) { return now_us; }

static void release(void)
{
	memset(&gc_controller, 0, sizeof gc_controller);
	memset(&gc_steering, 0, sizeof gc_steering);
	memset(&n64_controller, 0, sizeof n64_controller);
	memset(gba_held, 0, sizeof gba_held);
}

/* One frame, and what it gave. */
static keys_t poll_as(bool menu_active, bool gba_game)
{
	now_us += 16743;
	return KeysPoll(menu_active, gba_game);
}

/* All released for a frame, so that the next press is a new one. */
static void between(bool gba_game)
{
	release();
	keys_t k = poll_as(false, gba_game);
	CHECK(!k.keys && !k.power_hold && !k.exit);
}

#define LR (GBP_KEY_L | GBP_KEY_R)

int main(void)
{
	KeysInit();
	CHECK(pads_started && finder_started);

	/* Every button of every kind of controller, in any port. */
	static const struct { uint16_t pad, n64, gba, key; } map[] = {
		{ PAD_BUTTON_A,     N64_BUTTON_A,     SBGC_LINK_KEY_A,      GBP_KEY_A },
		{ PAD_BUTTON_B,     N64_BUTTON_B,     SBGC_LINK_KEY_B,      GBP_KEY_B },
		{ PAD_TRIGGER_Z,    N64_BUTTON_Z,     SBGC_LINK_KEY_SELECT, GBP_KEY_SELECT },
		{ PAD_BUTTON_Y,     N64_BUTTON_Z,     SBGC_LINK_KEY_SELECT, GBP_KEY_SELECT },
		{ PAD_BUTTON_START, N64_BUTTON_START, SBGC_LINK_KEY_START,  GBP_KEY_START },
		{ PAD_BUTTON_RIGHT, N64_BUTTON_RIGHT, SBGC_LINK_KEY_RIGHT,  GBP_KEY_RIGHT },
		{ PAD_BUTTON_LEFT,  N64_BUTTON_LEFT,  SBGC_LINK_KEY_LEFT,   GBP_KEY_LEFT },
		{ PAD_BUTTON_UP,    N64_BUTTON_UP,    SBGC_LINK_KEY_UP,     GBP_KEY_UP },
		{ PAD_BUTTON_DOWN,  N64_BUTTON_DOWN,  SBGC_LINK_KEY_DOWN,   GBP_KEY_DOWN },
		{ PAD_TRIGGER_R,    N64_BUTTON_R,     SBGC_LINK_KEY_R,      GBP_KEY_R },
		{ PAD_TRIGGER_L,    N64_BUTTON_L,     SBGC_LINK_KEY_L,      GBP_KEY_L },
	};
	for (unsigned i = 0; i < sizeof map / sizeof map[0]; i++)
		for (unsigned port = 0; port < SI_MAX_CHAN; port++)
			for (int kind = 0; kind < 3; kind++) {
				between(true);
				if (kind == 0) gc_controller.data[port].held = map[i].pad;
				if (kind == 1) n64_controller.data[port].held = map[i].n64;
				if (kind == 2) gba_held[port] = map[i].gba;
				keys_t k = poll_as(false, true);
				if (k.keys != map[i].key || k.menu) {
					printf("FAIL button %u, port %u, kind %d: keys %03X, menu %d\n", i, port, kind, k.keys, k.menu);
					failures++;
				}
			}

	/* L + R + Start: a GBA game gets it from each kind (flash carts open
	 * their menu with it). A Game Boy game has no L and R, so it is ours,
	 * once per press. */
	for (int gba_game = 0; gba_game < 2; gba_game++)
		for (int kind = 0; kind < 3; kind++) {
			between(gba_game);
			if (kind == 0) gc_controller.data[0].held = PAD_TRIGGER_L | PAD_TRIGGER_R | PAD_BUTTON_START;
			if (kind == 1) n64_controller.data[0].held = N64_BUTTON_L | N64_BUTTON_R | N64_BUTTON_START;
			if (kind == 2) gba_held[0] = SBGC_LINK_KEY_L | SBGC_LINK_KEY_R | SBGC_LINK_KEY_START;
			for (int frame = 0; frame < 3; frame++) {
				keys_t k = poll_as(false, gba_game);
				CHECK(k.menu == (!gba_game && !frame));
				CHECK(k.keys == (gba_game ? LR | GBP_KEY_START : GBP_KEY_START));
			}
		}

	/* In our menu they are ours in any game, and close it. */
	between(true);
	gc_controller.data[0].held = PAD_TRIGGER_L | PAD_TRIGGER_R;
	CHECK(poll_as(true, true).menu);

	/* The menu's own buttons, in every game: X released, and C left on an
	 * N64 pad, which has no X. Neither is a key of the game's. */
	for (int gba_game = 0; gba_game < 2; gba_game++) {
		between(gba_game);
		gc_controller.data[1].held = PAD_BUTTON_X;
		for (int frame = 0; frame < 3; frame++) {
			keys_t k = poll_as(false, gba_game);
			CHECK(!k.menu && !k.keys);
		}
		release();
		CHECK(poll_as(false, gba_game).menu);
		CHECK(!poll_as(false, gba_game).menu);

		between(gba_game);
		n64_controller.data[1].held = N64_BUTTON_C_LEFT;
		for (int frame = 0; frame < 3; frame++) {
			keys_t k = poll_as(false, gba_game);
			CHECK(k.menu == !frame && !k.keys);
		}
		/* And again, to close it. */
		release();
		CHECK(!poll_as(true, gba_game).menu);
		n64_controller.data[1].held = N64_BUTTON_C_LEFT;
		CHECK(poll_as(true, gba_game).menu);
	}

	/* B + X + Start is the power switch, and after half a second the way
	 * out. X is then not the menu's. */
	between(true);
	gc_controller.data[0].held = PAD_BUTTON_B | PAD_BUTTON_X | PAD_BUTTON_START;
	for (int ms = 0; ms < 450; ms += 17) {
		keys_t k = poll_as(false, true);
		CHECK(k.power_hold && !k.exit && !k.menu);
	}
	now_us += 100000;
	CHECK(poll_as(false, true).exit);
	release();
	CHECK(!poll_as(false, true).menu);

	/* Opposite directions from two controllers cancel. One D-pad that holds
	 * both itself passes them on, whichever controller it is on. */
	settings.socd = SOCD_NEUTRAL;
	between(true);
	gc_controller.data[0].held = PAD_BUTTON_LEFT;
	gba_held[2] = SBGC_LINK_KEY_RIGHT | SBGC_LINK_KEY_UP;
	CHECK(poll_as(false, true).keys == GBP_KEY_UP);
	between(true);
	gba_held[2] = SBGC_LINK_KEY_RIGHT | SBGC_LINK_KEY_LEFT;
	CHECK(poll_as(false, true).keys == (GBP_KEY_RIGHT | GBP_KEY_LEFT));

	if (failures) {
		printf("keys: %d failures\n", failures);
		return 1;
	}
	puts("keys: all passed");
	return 0;
}
