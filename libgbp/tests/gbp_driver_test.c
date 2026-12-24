/*
 * libgbp host tests: the driver (gbp.c) with a simulated Game Boy Player, on
 * a stand-in for libogc2 (tests/host). Run with: make -C libgbp test
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#include <stdio.h>
#include "console.h"
#include "gbp/gbp.h"
#include "gbp_sim.h"

static unsigned checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static void start(void)
{
	const gbp_config_t config = { .enhance = true };
	gbp_sim_hooks = (gbp_sim_hooks_t){0};
	CHECK(gbp_probe() && gbp_start(&config));
}

static uint32_t frames(void)
{
	gbp_stats_t st;
	gbp_get_stats(&st);
	return st.frames;
}

static void test_a_game_runs(void)
{
	start();
	console_run_ms(1000);
	CHECK(frames() >= 58 && frames() <= 60);
	gbp_control_t c = gbp_get_control();
	CHECK(c.valid && c.powered && c.cart && !c.gb_mode && !c.link_port);
	gbp_stop();
	CHECK(!gbp_running());
}

static void test_the_power_switch(void)
{
	start();
	console_run_ms(200);
	gbp_set_power(false);
	console_run_ms(20);
	uint32_t before = frames();
	console_run_ms(3000);
	CHECK(frames() == before && !gbp_get_control().powered);
	gbp_set_power(true);
	console_run_ms(3000);
	CHECK(frames() > before + 60 && gbp_get_control().powered);
	gbp_stop();
}

int main(void)
{
	test_a_game_runs();
	test_the_power_switch();
	printf("driver: %u checks, %u failures\n", checks, failures);
	return failures != 0;
}
