/*
 * Copyright (c) 2026 SameBoy GC contributors.
 *
 * Moved from SameBoy GC into Open GameBoy Player's shared frontend
 * (libgcfrontend), used by both programs.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#ifndef SBGC_UI_INPUT_H
#define SBGC_UI_INPUT_H

enum {
	UI_UP     = 1 << 0,
	UI_DOWN   = 1 << 1,
	UI_LEFT   = 1 << 2,
	UI_RIGHT  = 1 << 3,
	UI_A      = 1 << 4,
	UI_B      = 1 << 5,
	UI_X      = 1 << 6,
	UI_Y      = 1 << 7,
	UI_START  = 1 << 8,
	UI_L      = 1 << 9,  /* page up */
	UI_R      = 1 << 10, /* page down */
	UI_Z      = 1 << 11,
};

/* Menu buttons from every controller, from the state InputRead() last
 * fetched. Returns the buttons newly pressed this frame; held directions
 * and L/R repeat. */
unsigned UIInputPoll(void);
/* Most recent menu input device. */
enum { UI_PAD, UI_GBA, UI_N64 };
int UIInputDevice(void);

/* Swallows buttons that are still held, so the press that opened a menu
 * (or closed one) doesn't also act on the next screen. */
void UIInputFlush(void);

#endif /* SBGC_UI_INPUT_H */
