/*
 * Copyright (c) 2026 Open GameBoy Player contributors.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

/* Host test: L + R and R + Z open the menu in Game Boy mode and reach the
 * game in GBA mode. Up to v0.2.0 no GBA game ever got L + R, so a flash
 * cart's L + R + Start menu couldn't be opened. */
#include <stdio.h>
#include <gbp/gbp_regs.h>
#include "menu_chord.h"

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

#define LR (GBP_KEY_L | GBP_KEY_R)

int main(void)
{
	menu_chord_t c = {0};
	uint16_t k;

	/* A GBA game: L + R + Start arrives whole, and no menu opens. */
	k = LR | GBP_KEY_START;
	CHECK(!MenuChord(&c, &k, false, true));
	CHECK(k == (LR | GBP_KEY_START));
	/* So does R + Select, from R + Z. */
	c = (menu_chord_t){0};
	k = GBP_KEY_R | GBP_KEY_SELECT;
	CHECK(!MenuChord(&c, &k, true, true));
	CHECK(k == (GBP_KEY_R | GBP_KEY_SELECT));

	/* Game Boy mode, or our menu is open: once per press, and the chord's
	 * keys (only those) are kept from the game while it is held. */
	c = (menu_chord_t){0};
	for (int i = 0; i < 3; i++) {
		k = LR | GBP_KEY_A;
		CHECK(MenuChord(&c, &k, false, false) == (i == 0));
		CHECK(k == GBP_KEY_A);
	}
	k = GBP_KEY_A;
	CHECK(!MenuChord(&c, &k, false, false));
	k = LR;
	CHECK(MenuChord(&c, &k, false, false));
	c = (menu_chord_t){0};
	k = GBP_KEY_R | GBP_KEY_SELECT | GBP_KEY_UP;
	CHECK(MenuChord(&c, &k, true, false));
	CHECK(k == GBP_KEY_UP);

	/* One shoulder alone is only a key. */
	c = (menu_chord_t){0};
	k = GBP_KEY_L;
	CHECK(!MenuChord(&c, &k, false, false));
	CHECK(k == GBP_KEY_L);

	/* X opens the menu while a game's L + R is held: that chord isn't a new
	 * press, so it must not close the menu again. */
	c = (menu_chord_t){0};
	k = LR;
	CHECK(!MenuChord(&c, &k, false, true));
	k = LR;
	CHECK(!MenuChord(&c, &k, false, false));

	if (failures)
		return 1;
	printf("menu_chord: all passed\n");
	return 0;
}
