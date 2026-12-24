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

/* The cartridge bit can't be trusted: until the driver is started again, no
 * change of it cuts the power, and the last one doesn't keep the GBA off. */
static void give_up(gbp_power_t *p)
{
	p->cart_unsteady = true;
	if (p->state == GBP_STATE_NO_CART)
		p->state = GBP_STATE_RESTARTING;
}

/* It begins at power-on, or when it is switched on during play. */
static void start_watch(gbp_power_t *p, uint64_t now_us, bool compare)
{
	p->started = p->had_cart = false;
	p->start_by = now_us + GBP_CART_START_MS * MS;
	p->compare = compare;
	p->undone_until = 0;
}

static void while_on(gbp_power_t *p, uint64_t now_us)
{
	/* The bit has held for long enough to count. */
	bool sure = now_us >= p->changed_at + (p->cart ? GBP_CART_STEADY_MS : GBP_CART_OUT_MS) * MS;
	if (!p->watch || p->cart_unsteady)
		return;
	if (!p->started) {
		/* The bit may take a while to come after power-on. If it keeps
		 * reading differently from before, it follows the power, not the
		 * cartridge, and a game would restart for ever. */
		bool late = now_us >= p->start_by;
		if (sure)
			p->had_cart = p->cart;
		if ((p->had_cart == p->before || !p->compare) && (p->had_cart || late))
			p->started = true;
		else if (late)
			give_up(p);
	} else if (sure && p->cart != p->had_cart && p->state == GBP_STATE_ON) {
		p->state = GBP_STATE_NO_CART;
		p->had_cart = p->cart;
		p->undone_until = now_us + (p->cart ? GBP_CART_GONE_MS : GBP_CART_BACK_MS) * MS;
		p->cart_cuts++;
	}
}

static void while_off(gbp_power_t *p, uint64_t now_us)
{
	bool ready = now_us >= p->off_until && now_us >= p->settled_at;
	if (p->state == GBP_STATE_OFF)
		return;
	/* The bit went back right after the cut, and stayed there. The power or
	 * a loose contact did that, not a hand. */
	if (ready && p->cart != p->had_cart && p->changed_at < p->undone_until)
		give_up(p);
	/* Cut because of a cartridge change: it takes a cartridge to come back. */
	if (p->state == GBP_STATE_NO_CART && !(p->cart && ready))
		return;
	p->state = ready ? GBP_STATE_ON : GBP_STATE_RESTARTING;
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

void gbp_power_watch(gbp_power_t *p, uint64_t now_us, bool on)
{
	if (on == p->watch)
		return;
	p->watch = on;
	start_watch(p, now_us, false);
	if (!on && p->state == GBP_STATE_NO_CART) /* nothing waits for a cartridge now */
		p->state = GBP_STATE_RESTARTING;
}

bool gbp_power_step(gbp_power_t *p, uint64_t now_us, bool cart)
{
	uint64_t away = p->dropped ? now_us - p->changed_at : 0;
	if (away > p->cart_drop_us)
		p->cart_drop_us = away < UINT32_MAX ? (uint32_t)away : UINT32_MAX;
	if (cart != p->cart) {
		p->cart = cart;
		p->changed_at = now_us;
		if (cart) /* a bounce, too: each contact starts the wait again */
			p->settled_at = now_us + GBP_CART_SETTLE_MS * MS;
		p->dropped = !cart && p->supply;
		p->cart_drops += p->dropped;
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
		p->before = p->cart;
		p->cart = false; /* not a drop if it comes late */
		start_watch(p, now_us, true);
	} else {
		p->off_until = now_us + GBP_RESET_OFF_MS * MS;
	}
}

gbp_state_t gbp_power_state(const gbp_power_t *p)
{
	/* With a cartridge in, only the waiting is left. */
	return p->state == GBP_STATE_NO_CART && p->cart ? GBP_STATE_RESTARTING : p->state;
}
