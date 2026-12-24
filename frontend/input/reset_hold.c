/*
 * libgcfrontend: reset hold (see reset_hold.h).
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#include "reset_hold.h"

void ResetHoldPress(reset_hold_t *h, unsigned frames)
{
	h->active = true;
	h->left = frames;
}

bool ResetHoldTick(reset_hold_t *h, bool held)
{
	if (!h->active)
		return false;
	/* As GBI: count down first, and only then look at the switch. */
	if (h->left) {
		h->left--;
		return true;
	}
	if (held)
		return true;
	h->active = false;
	return false;
}

bool ResetHoldFrame(reset_hold_t *h, bool down, bool pressed, unsigned frames)
{
	pressed |= down && !h->down;
	h->down = down;
	if (pressed)
		ResetHoldPress(h, frames);
	return ResetHoldTick(h, down || pressed);
}
