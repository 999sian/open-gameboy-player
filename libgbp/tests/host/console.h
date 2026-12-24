/*
 * libgbp tests: runs the driver's service thread on a simulated clock.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#ifndef HOST_CONSOLE_H
#define HOST_CONSOLE_H

#include <stdint.h>

/* Lets this much time pass. The service thread runs only in here (and in
 * gbp_stop), and time stands still outside, so every run is the same. */
void console_run_us(uint64_t us);
static inline void console_run_ms(uint32_t ms)
{
	console_run_us(ms * 1000ull);
}

/* The time now. */
uint64_t console_us(void);

#endif /* HOST_CONSOLE_H */
