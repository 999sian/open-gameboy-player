/*
 * libgcfrontend: opposite-direction cancelling (see socd.h).
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#include "socd.h"

unsigned SOCDBothPairs(unsigned dpad, const socd_keys_t *k)
{
	unsigned both = 0;
	if ((dpad & k->left) && (dpad & k->right))
		both |= k->left | k->right;
	if ((dpad & k->up) && (dpad & k->down))
		both |= k->up | k->down;
	return both;
}

unsigned SOCDCancel(unsigned keys, unsigned relaxed, const socd_keys_t *k)
{
	if ((keys & k->left) && (keys & k->right))
		keys &= ~(k->left | k->right);
	if ((keys & k->up) && (keys & k->down))
		keys &= ~(k->up | k->down);
	return keys | relaxed;
}
