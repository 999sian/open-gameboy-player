/*
 * Open GameBoy Player: which GameCube pads shake.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#ifndef OGBP_PAD_MOTORS_H
#define OGBP_PAD_MOTORS_H

#include <gbp/gbp_rumble.h>

/* The known games only have commands for port 1. Those go to the pad used last,
 * so that someone playing on port 2 feels them too. While any of ports 2 to 4
 * has one, every pad gets its own port's instead, as on the Start-up Disc.
 *
 * pads is what each was last told, and is updated. Returns the pads to tell
 * something new, a bit each. */
static inline unsigned PadMotors(gbp_motor_t pads[GBP_MOTOR_PORTS], const gbp_motors_t *game, unsigned last_used)
{
	bool own = false;
	for (unsigned i = 1; i < GBP_MOTOR_PORTS; i++)
		if (game->port[i] != GBP_MOTOR_STOP)
			own = true;

	unsigned changed = 0;
	for (unsigned i = 0; i < GBP_MOTOR_PORTS; i++) {
		gbp_motor_t motor = own ? game->port[i] : i == last_used ? game->port[0] : GBP_MOTOR_STOP;
		if (motor != pads[i])
			changed |= 1u << i;
		pads[i] = motor;
	}
	return changed;
}

#endif /* OGBP_PAD_MOTORS_H */
