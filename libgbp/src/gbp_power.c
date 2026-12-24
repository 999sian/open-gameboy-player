/*
 * libgbp: when the GBA may have power (see gbp_power.h).
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#include "gbp_power.h"

#define MS 1000u /* us */

/* A cartridge whose bit changes by itself during play would restart for ever.
 * After this many cuts in a row, each this soon after power-on, the cartridge
 * isn't watched any more until the driver is started again. [our choice] */
#define QUICK_CUTS 3u
#define QUICK_MS   60000u

static void while_off(gbp_power_t *p, uint64_t now_us)
{
	bool ready = now_us >= p->off_until && now_us >= p->settled_at;
	if (p->state == GBP_STATE_OFF)
		return;
	/* Cut because of a cartridge change: it takes a cartridge to come back. */
	if (p->state == GBP_STATE_NO_CART && !(p->cart && ready))
		return;
	p->state = ready ? GBP_STATE_ON : GBP_STATE_RESTARTING;
}

/* Compares the slot only with what it held since this power-on. The bit may
 * read differently while the power is off, and a game would then restart
 * for ever. */
static void while_on(gbp_power_t *p, uint64_t now_us)
{
	if (now_us < p->steady_at)
		return;
	if (!p->known) {
		p->known = true;
		p->had_cart = p->cart;
	} else if (GBP_CART_WATCH && p->quick_cuts < QUICK_CUTS &&
	           p->cart != p->had_cart && p->state == GBP_STATE_ON) {
		p->state = GBP_STATE_NO_CART;
		p->cart_cuts++;
		p->quick_cuts = now_us < p->quick_until ? p->quick_cuts + 1 : 0;
	}
}

void gbp_power_start(gbp_power_t *p, uint64_t now_us)
{
	/* A cartridge that is in from the start doesn't have to settle. */
	*p = (gbp_power_t){ .off_until = p->off_until, .cart = true };
	gbp_power_request(p, now_us, true);
}

void gbp_power_request(gbp_power_t *p, uint64_t now_us, bool on)
{
	if (on == (p->state != GBP_STATE_OFF))
		return;
	/* On again before the driver has cut the power: it still has to, or a
	 * quick off and on would do nothing. */
	p->state = on ? GBP_STATE_RESTARTING : GBP_STATE_OFF;
	if (!p->supply)
		while_off(p, now_us);
}

bool gbp_power_step(gbp_power_t *p, uint64_t now_us, bool cart)
{
	if (cart != p->cart) {
		p->cart = cart;
		p->steady_at = now_us + GBP_CART_STEADY_MS * MS;
		p->settled_at = cart ? now_us + GBP_CART_SETTLE_MS * MS : 0;
	}
	if (p->supply)
		while_on(p, now_us);
	else
		while_off(p, now_us);
	return p->state == GBP_STATE_ON;
}

void gbp_power_switched(gbp_power_t *p, uint64_t now_us, bool on)
{
	p->supply = on;
	if (on) {
		p->known = false;
		p->steady_at = now_us + GBP_CART_STEADY_MS * MS;
		p->quick_until = now_us + QUICK_MS * MS;
	} else {
		p->off_until = now_us + GBP_RESET_OFF_MS * MS;
	}
}

gbp_state_t gbp_power_state(const gbp_power_t *p)
{
	/* With a cartridge in, only the waiting is left. */
	return p->state == GBP_STATE_NO_CART && p->cart ? GBP_STATE_RESTARTING : p->state;
}
