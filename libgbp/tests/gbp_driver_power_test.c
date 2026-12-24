/*
 * libgbp host tests: power cycles and cartridge changes, with the whole
 * driver and a simulated Game Boy Player (see gbp_driver_test.c). The rules
 * themselves are tested in gbp_power_test.c. Run with: make -C libgbp test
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

/* A time in ms, and what it should be. */
static void within(int line, const char *what, double ms, double least, double most)
{
	checks++;
	if (ms < least || ms > most) {
		failures++;
		printf("FAIL %s:%d: %s took %.1f ms, not %.1f to %.1f\n", __FILE__, line, what, ms, least, most);
	}
}
#define WITHIN(ms, ...) within(__LINE__, #ms, ms, __VA_ARGS__)

/* Times are measured in steps of 0.1 ms, so 1000 ms can read as 999.9. The
 * driver looks every 10 ms while the power is off. */
#define STEP_US  100
#define SECOND   999.9, 1010.1
#define SETTLED  304.9, 325.1  /* 10 ms to see the cartridge, 10 to see the time */
#define NOTICED  19.9, 30

/* The power bits, as the simulated player has them. */
static bool supply(void)
{
	uint8_t line[GBP_LINE];
	gbp_sim_read(GBP_REG_CONTROL, line, GBP_LINE);
	return gbp_decode8(line) & GBP_CTRL_POWER_MASK;
}

/* Lets time pass until the power is on (or off). Returns how long that took,
 * or limit if it didn't happen. */
static double until(bool on, double limit)
{
	double ms = 0;
	for (; supply() != on && ms < limit; ms += STEP_US / 1000.)
		console_run_us(STEP_US);
	return ms;
}

/* The power should go off now, and come back: how long it was off. */
static double off_time(void)
{
	return until(false, 100) < 100 ? until(true, 4000) : 0;
}

static void start(bool cart)
{
	const gbp_config_t config = {0};
	gbp_sim_hooks = (gbp_sim_hooks_t){ .no_cart = !cart };
	CHECK(gbp_probe() && gbp_start(&config));
}

static void play(bool cart)
{
	start(cart);
	until(true, 2000);
	console_run_ms(50);
}

static gbp_stats_t stats(void)
{
	gbp_stats_t st;
	gbp_get_stats(&st);
	return st;
}

/* The state, and what goes with it: gbp_power(), and the power itself. */
static void is(int line, gbp_state_t want)
{
	gbp_state_t got = gbp_get_state();
	bool on = want == GBP_STATE_ON;
	checks++;
	if (got != want || gbp_power() != on || supply() != on) {
		failures++;
		printf("FAIL %s:%d: state %d, not %d; gbp_power() %d, supply %d\n",
			__FILE__, line, got, want, gbp_power(), supply());
	}
}
#define IS(state) is(__LINE__, GBP_STATE_##state)

/* Must come first: every later start follows a stop. */
static void test_the_first_power_on_does_not_wait(void)
{
	start(true);
	CHECK(gbp_power());
	WITHIN(until(true, 2000), 0, .1);
	IS(ON);
	gbp_stop();
}

static void test_reset_from_the_menu(void)
{
	play(true);
	gbp_reset();
	CHECK(gbp_get_state() == GBP_STATE_RESTARTING && !gbp_power());
	WITHIN(until(false, 100), 0, 1);
	IS(RESTARTING);
	WITHIN(until(true, 4000), SECOND);
	IS(ON);

	uint32_t before = stats().frames;
	console_run_ms(200);
	CHECK(stats().frames >= before + 10 && stats().power_ons == 2);
	gbp_stop();
}

static void test_a_tap_of_the_reset_button(void)
{
	play(true);
	gbp_set_power(false);
	console_run_us(16742);
	IS(OFF);
	gbp_set_power(true);
	IS(RESTARTING);
	WITHIN(16.742 + until(true, 4000), SECOND);
	IS(ON);

	/* Nor does it get lost if the service thread never saw it off. */
	gbp_set_power(false);
	gbp_set_power(true);
	WITHIN(off_time(), SECOND);
	gbp_stop();
}

static void test_a_longer_hold(void)
{
	play(true);
	gbp_set_power(false);
	console_run_ms(1);
	WITHIN(until(true, 3000), 3000, 3001);
	IS(OFF);
	/* The time is up already: on at once. */
	gbp_set_power(true);
	CHECK(gbp_power());
	WITHIN(until(true, 2000), 0, .1);
	IS(ON);
	gbp_stop();
}

static void test_asking_again_does_not_extend_it(void)
{
	play(true);
	gbp_reset();
	until(false, 100);
	console_run_ms(400);
	gbp_reset();
	console_run_ms(400);
	gbp_set_power(false);
	console_run_ms(100);
	gbp_set_power(true);
	gbp_set_power(true);
	WITHIN(900 + until(true, 4000), SECOND);
	gbp_stop();
}

static void test_stop_and_start(void)
{
	play(true);
	gbp_stop();
	CHECK(!supply() && !gbp_power() && gbp_get_state() == GBP_STATE_OFF);
	console_run_ms(400);
	start(true);
	IS(RESTARTING);
	WITHIN(400 + until(true, 4000), SECOND);
	IS(ON);

	/* gbp_detach() leaves the power on, so there is nothing to wait for. */
	gbp_detach();
	CHECK(supply());
	start(true);
	console_run_ms(1);
	IS(ON);
	gbp_stop();
}

static void test_the_cartridge_is_taken_out(void)
{
	play(true);
	CHECK(gbp_get_control().cart && stats().cart_cuts == 0);
	gbp_sim_hooks.no_cart = true;
	WITHIN(until(false, 500), NOTICED);
	IS(NO_CART);
	CHECK(stats().cart_cuts == 1);
	gbp_control_t c = gbp_get_control();
	CHECK(!c.cart && !(c.raw & GBP_CTRL_CART) && !c.powered);
	WITHIN(until(true, 4000), 4000, 4001);
	IS(NO_CART);

	/* Put back with a contact that bounces: the wait starts again each time. */
	for (unsigned i = 0; i < 20; i++) {
		gbp_sim_hooks.no_cart = i & 1;
		console_run_ms(i == 10 ? 290 : 20);
		if (i & 1)
			IS(NO_CART);
		else
			IS(RESTARTING);
	}
	gbp_sim_hooks.no_cart = false;
	WITHIN(until(true, 4000), SETTLED);
	IS(ON);

	uint32_t before = stats().frames;
	console_run_ms(200);
	CHECK(stats().frames >= before + 10 && stats().power_ons == 2 && stats().cart_cuts == 1);
	IS(ON);
	gbp_stop();
}

static void test_put_back_soon(void)
{
	/* Settled long before the second is over. */
	play(true);
	gbp_sim_hooks.no_cart = true;
	until(false, 500);
	console_run_ms(100);
	gbp_sim_hooks.no_cart = false;
	WITHIN(100 + until(true, 4000), SECOND);
	console_run_ms(50);

	/* And only after it. */
	gbp_sim_hooks.no_cart = true;
	until(false, 500);
	console_run_ms(900);
	gbp_sim_hooks.no_cart = false;
	WITHIN(until(true, 4000), SETTLED);
	gbp_stop();
}

static void test_a_cartridge_is_put_in(void)
{
	play(false);
	console_run_ms(200);
	IS(ON); /* without a cartridge from the start, it plays on */
	CHECK(!gbp_get_control().cart && stats().cart_cuts == 0);

	gbp_sim_hooks.no_cart = false;
	WITHIN(until(false, 500), NOTICED);
	IS(RESTARTING);
	WITHIN(until(true, 4000), SECOND);
	console_run_ms(100);
	IS(ON);
	CHECK(stats().power_ons == 2 && stats().cart_cuts == 1);

	/* Taken out again before it came back: there is nothing to start. */
	gbp_sim_hooks.no_cart = true;
	until(false, 500);
	gbp_sim_hooks.no_cart = false;
	console_run_ms(500);
	IS(RESTARTING);
	gbp_sim_hooks.no_cart = true;
	console_run_ms(1500);
	IS(NO_CART);
	gbp_stop();
}

static void test_short_pulses_do_not_matter(void)
{
	/* As from a cartridge that uses the line for interrupts. */
	play(true);
	for (unsigned i = 0; i < 40; i++) {
		gbp_sim_hooks.no_cart = !(i & 1);
		console_run_ms(5);
	}
	gbp_sim_hooks.no_cart = true;
	console_run_ms(15);
	gbp_sim_hooks.no_cart = false;
	console_run_ms(50);
	IS(ON);
	CHECK(stats().power_ons == 1 && stats().cart_cuts == 0);
	gbp_stop();
}

/* The cartridge bit follows the power, for a cartridge that reads
 * differently on and off. */
static void follow_power(bool set_while_on, uint32_t ms)
{
	while (ms--) {
		gbp_sim_hooks.no_cart = supply() != set_while_on;
		console_run_ms(1);
	}
}

static void test_a_bit_that_follows_the_power(void)
{
	for (int set_while_on = 0; set_while_on < 2; set_while_on++) {
		start(true);
		follow_power(set_while_on, 1500);
		IS(ON);
		CHECK(stats().power_ons == 1 && stats().cart_cuts == 0);
		gbp_reset();
		follow_power(set_while_on, 1500);
		IS(ON);
		CHECK(stats().power_ons == 2 && stats().cart_cuts == 0);
		gbp_stop();
	}
}

/* The cartridge bit changes by itself 100 ms after every power-on. */
static void test_no_endless_restarts(void)
{
	start(true);
	for (uint32_t ms = 0, on = 0; ms < 5000; ms++) {
		on = supply() ? on + 1 : 0;
		gbp_sim_hooks.no_cart = on > 100;
		console_run_ms(1);
	}
	/* Three restarts, and then it plays on. */
	IS(ON);
	CHECK(stats().power_ons == 4 && stats().cart_cuts == 3);
	uint32_t before = stats().frames;
	console_run_ms(1000);
	CHECK(stats().frames >= before + 58);
	gbp_stop();

	/* The next start watches the cartridge again. */
	console_run_ms(1000);
	play(true);
	gbp_sim_hooks.no_cart = true;
	WITHIN(until(false, 500), NOTICED);
	gbp_stop();
}

static void test_a_request_needs_no_cartridge(void)
{
	/* A reset, which still waits for the rest of the second. */
	play(true);
	gbp_sim_hooks.no_cart = true;
	until(false, 500);
	console_run_ms(300);
	IS(NO_CART);
	gbp_reset();
	IS(RESTARTING);
	WITHIN(300 + until(true, 4000), SECOND);
	console_run_ms(200);
	IS(ON);
	CHECK(stats().cart_cuts == 1);

	/* The switch. */
	gbp_set_power(false);
	console_run_ms(1500);
	IS(OFF);
	gbp_set_power(true);
	WITHIN(until(true, 4000), 0, .1);
	IS(ON);
	gbp_stop();
}

static void test_swapping_while_switched_off(void)
{
	play(true);
	gbp_set_power(false);
	console_run_ms(500);
	CHECK(gbp_get_control().cart && gbp_get_control().raw & GBP_CTRL_CART);
	gbp_sim_hooks.no_cart = true;
	console_run_ms(1000);
	IS(OFF);
	CHECK(!gbp_get_control().cart && !(gbp_get_control().raw & GBP_CTRL_CART));

	/* Switched on just after the next one went in. */
	gbp_sim_hooks.no_cart = false;
	console_run_ms(50);
	IS(OFF);
	CHECK(gbp_get_control().cart && gbp_get_control().raw & GBP_CTRL_CART);
	gbp_set_power(true);
	IS(RESTARTING);
	WITHIN(50 + until(true, 4000), SETTLED);
	IS(ON);
	CHECK(stats().cart_cuts == 0);
	gbp_stop();
}

/* For trying all this in an emulator: hold Select for two seconds. */
static void test_the_simulated_cartridge_comes_out(void)
{
	play(true);
	gbp_set_keys(GBP_KEY_SELECT);
	WITHIN(until(false, 4000), 2000, 2050);
	IS(NO_CART);
	WITHIN(until(true, 6000), 3280, 3320); /* out for three seconds, and settled */
	console_run_ms(100);
	IS(ON);
	CHECK(stats().cart_cuts == 1);
	gbp_stop();
}

int main(void)
{
	test_the_first_power_on_does_not_wait();
	test_reset_from_the_menu();
	test_a_tap_of_the_reset_button();
	test_a_longer_hold();
	test_asking_again_does_not_extend_it();
	test_stop_and_start();
	test_the_cartridge_is_taken_out();
	test_put_back_soon();
	test_a_cartridge_is_put_in();
	test_short_pulses_do_not_matter();
	test_a_bit_that_follows_the_power();
	test_no_endless_restarts();
	test_a_request_needs_no_cartridge();
	test_swapping_while_switched_off();
	test_the_simulated_cartridge_comes_out();
	printf("driver, power: %u checks, %u failures\n", checks, failures);
	return failures != 0;
}
