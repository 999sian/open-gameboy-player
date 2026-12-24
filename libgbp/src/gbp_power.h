/*
 * libgbp: when the GBA may have power: the shortest time off, and what a
 * cartridge change does. These are only the decisions; gbp.c reads the
 * cartridge bit, asks here in every pass, and does the switching. Internal.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#ifndef GBP_POWER_H
#define GBP_POWER_H

#include "gbp/gbp.h"

typedef struct {
	gbp_state_t state;     /* read it with gbp_power_state() */
	bool supply;           /* the power is on */
	uint64_t off_until;    /* set by each cut; gbp_power_start() keeps it */

	bool cart;             /* the cartridge bit, as last read; clear at power-on, until read again */
	uint64_t changed_at;   /* its last change */
	uint64_t settled_at;   /* a cartridge just put in may have power from then on */
	bool dropped;          /* the bit went away while the GBA was on, and isn't back yet */

	bool watch;            /* the cartridge watch is switched on */
	bool had_cart;         /* what the slot holds, as far as it knows */
	bool started;          /* a change of that cuts the power */
	uint64_t start_by;     /* if it hasn't started by then, it gives up */
	bool before;           /* the bit before this power-on, */
	bool compare;          /* if there is one: not if it was switched on during play */
	uint64_t undone_until; /* after its cut: if the bit goes back before then, no hand did that */

	/* See gbp_stats_t. */
	uint32_t cart_cuts, cart_drops, cart_drop_us;
	bool cart_unsteady;
} gbp_power_t;

/* The driver starts: the program wants the power on. The watch is off. */
void gbp_power_start(gbp_power_t *p, uint64_t now_us);
/* The program wants the power on or off. */
void gbp_power_request(gbp_power_t *p, uint64_t now_us, bool on);
/* The program wants the cartridge watched, or not. */
void gbp_power_watch(gbp_power_t *p, uint64_t now_us, bool on);
/* In every pass, with the cartridge bit. Returns whether the power should be
 * on now. */
bool gbp_power_step(gbp_power_t *p, uint64_t now_us, bool cart);
/* The driver has just switched the power. */
void gbp_power_switched(gbp_power_t *p, uint64_t now_us, bool on);
/* For gbp_get_state(). */
gbp_state_t gbp_power_state(const gbp_power_t *p);

#endif /* GBP_POWER_H */
