/*
 * libgbp tests: what the driver must get right whatever the test does. The
 * linker puts these functions in front of the real ones (--wrap, see the
 * Makefile), and a driver that breaks a rule stops the test.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#include <stdio.h>
#include <stdlib.h>
#include <gccore.h>
#include "gbp_power.h"
#include "gbp_sim.h"

static void must(bool ok, const char *what)
{
	if (ok)
		return;
	printf("FAIL: %s\n", what);
	fflush(stdout);
	_Exit(1);
}

/* Both threads use the power's state, and the service thread can cut in
 * anywhere. So these may only be called with interrupts off. */
#define WITH_INTERRUPTS_OFF(type, name, parameters, arguments) \
	type __real_##name parameters; \
	type __wrap_##name parameters \
	{ \
		must(console_isr_off, #name "() was called with interrupts on"); \
		return __real_##name arguments; \
	}
WITH_INTERRUPTS_OFF(void, gbp_power_request, (gbp_power_t *p, uint64_t now, bool on), (p, now, on))
WITH_INTERRUPTS_OFF(void, gbp_power_watch, (gbp_power_t *p, uint64_t now, bool on), (p, now, on))
WITH_INTERRUPTS_OFF(bool, gbp_power_step, (gbp_power_t *p, uint64_t now, bool cart), (p, now, cart))
WITH_INTERRUPTS_OFF(void, gbp_power_switched, (gbp_power_t *p, uint64_t now, bool on), (p, now, on))
WITH_INTERRUPTS_OFF(gbp_state_t, gbp_power_state, (const gbp_power_t *p), (p))

static bool powered(void)
{
	uint8_t line[GBP_LINE];
	gbp_sim_read(GBP_REG_CONTROL, line, GBP_LINE);
	return (gbp_decode8(line) & GBP_CTRL_POWER_MASK) == GBP_CTRL_POWER_MASK;
}

/* The Game Boy Player mustn't be able to interrupt when the driver takes its
 * power away. */
void __real_gbp_sim_write(uint32_t offset, const uint8_t *buf, uint32_t len);
void __wrap_gbp_sim_write(uint32_t offset, const uint8_t *buf, uint32_t len)
{
	bool was_on = GBP_REG_INDEX(offset) == GBP_IDX_CONTROL && powered();
	__real_gbp_sim_write(offset, buf, len);
	must(!(was_on && !powered() && gbp_sim_irq), "the power is cut with the player's interrupt unmasked");
}
