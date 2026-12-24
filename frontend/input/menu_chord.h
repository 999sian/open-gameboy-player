/*
 * libgcfrontend: the chords that open Open GameBoy Player's menu, besides
 * X: L + R, or R + Z (R + Select) on a GameCube pad.
 *
 * Game Boy games have no shoulder buttons, so both are free there. A Game
 * Boy Advance game gets them itself, as with GBI: games use them, and so
 * do flash carts for their own menus (SuperFW's is L + R + Start).
 *
 * The keys are the Game Boy Player's (GBP_KEY_*, from the includer).
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#ifndef GCF_MENU_CHORD_H
#define GCF_MENU_CHORD_H

#include <stdbool.h>
#include <stdint.h>

typedef struct { bool held; } menu_chord_t;

/* Once per poll. keys: all pads' keys; rz: R and Z are held on a GameCube
 * pad; for_game: a GBA game is being played. True when a chord is newly
 * pressed and is the menu's; its keys are then taken out for as long as
 * it is held. */
static inline bool MenuChord(menu_chord_t *c, uint16_t *keys, bool rz, bool for_game)
{
	const uint16_t both = GBP_KEY_L | GBP_KEY_R;
	bool lr = (*keys & both) == both;
	bool chord = lr || rz, fresh = chord && !c->held;
	c->held = chord;
	if (for_game)
		return false;
	if (lr)
		*keys &= ~both;
	if (rz)
		*keys &= ~(GBP_KEY_R | GBP_KEY_SELECT);
	return fresh;
}

#endif /* GCF_MENU_CHORD_H */
