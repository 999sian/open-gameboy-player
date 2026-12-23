/*
 * Open GameBoy Player: controllers to GBA keys, and the menu/reset combos.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#ifndef OGBP_KEYS_H
#define OGBP_KEYS_H

#include <stdbool.h>
#include <stdint.h>
#include <gbp/gbp_rumble.h>

typedef struct {
	uint16_t keys;   /* GBA key mask for the Game Boy Player */
	bool menu;       /* open the menu */
	bool power_hold; /* B+X+Start held: the GBA's power is off meanwhile */
	bool exit;       /* B+X+Start held for half a second: leave the program */
} keys_t;

/* Reads the controllers (calls InputRead). */
keys_t KeysPoll(bool menu_active);
/* Sets the motor of the GameCube pad used last. */
void KeysRumble(gbp_motor_t motor);

#endif /* OGBP_KEYS_H */
