/*
 * libgbp host tests: the rules for the GBA's power, to the exact time. The
 * whole driver is tested in gbp_driver_power_test.c. Built a second time with
 * GBP_CART_WATCH=0. Run with: make -C libgbp test
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#include <stdio.h>
#include "gbp_power.h"

static unsigned checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static void equal(int line, const char *what, long got, long want)
{
	checks++;
	if (got != want) {
		failures++;
		printf("FAIL %s:%d: %s is %ld, not %ld\n", __FILE__, line, what, got, want);
	}
}
#define EQUAL(got, want) equal(__LINE__, #got, got, want)
#define IS(want) equal(__LINE__, "the state", gbp_power_state(&p), GBP_STATE_##want)

#define MS     1000
#define PASS   100         /* us */
#define NEVER  (5000 * MS) /* as long as until() waits */

static gbp_power_t p;
static uint64_t now = 1234567890123, on_at;
static bool cart;

/* What the driver does in each pass. */
static void pass(void)
{
	bool on = gbp_power_step(&p, now, cart);
	if (on == p.supply)
		return;
	gbp_power_switched(&p, now, on);
	if (on)
		on_at = now;
}

static void run(long us)
{
	for (; us > 0; us -= PASS) {
		now += PASS;
		pass();
	}
}

/* Runs until the power is on (or off). Returns how long that took, in us. */
static long until(bool on)
{
	long us = 0;
	for (pass(); p.supply != on && us < NEVER; us += PASS)
		run(PASS);
	return us;
}

static void request(bool on)
{
	gbp_power_request(&p, now, on);
}

static void reset(void)
{
	request(false);
	request(true);
}

/* Starts long after the last cut, and plays for a while. */
static void play(bool with_cart)
{
	now += 2000 * MS;
	cart = with_cart;
	gbp_power_start(&p, now);
	EQUAL(until(true), 0);
	run(100 * MS);
	IS(ON);
}

static void test_shortest_time_off(void)
{
	play(true);
	reset();
	IS(RESTARTING);
	EQUAL(until(false), 0);
	EQUAL(until(true), 1000 * MS);
	IS(ON);

	/* A tap of the Reset button. */
	request(false);
	run(16700);
	IS(OFF);
	request(true);
	IS(RESTARTING);
	EQUAL(until(true), 1000 * MS - 16600);
	IS(ON);

	/* Asking again doesn't extend it, and the last word counts. */
	reset();
	run(400 * MS);
	reset();
	run(300 * MS);
	request(true);
	run(200 * MS);
	request(false);
	IS(OFF);
	run(50 * MS);
	request(true);
	EQUAL(until(true), 50 * MS + PASS);

	/* Held for longer, and then on at once. */
	request(false);
	EQUAL(until(true), NEVER);
	IS(OFF);
	request(true);
	IS(ON);
	EQUAL(until(true), 0);

	/* The driver was stopped and started again. */
	request(false);
	pass();
	run(300 * MS);
	gbp_power_start(&p, now);
	IS(RESTARTING);
	EQUAL(until(true), 700 * MS);
}

static void test_requests_in_the_middle_of_a_switch(void)
{
	/* The driver has been told to cut the power, and is doing it. */
	play(true);
	request(false);
	CHECK(!gbp_power_step(&p, now, cart));
	request(true);
	IS(RESTARTING);
	gbp_power_switched(&p, now, false);
	EQUAL(until(true), 1000 * MS);

	/* It is switching it on: off again, and that is a cut like any other. */
	request(false);
	run(1500 * MS);
	request(true);
	CHECK(gbp_power_step(&p, now, cart));
	request(false);
	gbp_power_switched(&p, now, true);
	EQUAL(until(false), 0);
	IS(OFF);
	request(true);
	EQUAL(until(true), 1000 * MS);
}

static void test_settling(void)
{
	/* A new cartridge put in while the power is off. */
	play(true);
	request(false);
	run(1500 * MS);
	cart = false;
	run(500 * MS);
	cart = true;
	pass();
	request(true);
	IS(RESTARTING);
	EQUAL(until(true), 305 * MS);

	/* With a bouncing contact the wait starts again each time. */
	request(false);
	run(1500 * MS);
	request(true);
	cart = false;
	pass();
	IS(ON); /* an empty slot has nothing to settle */
	request(false);
	run(1500 * MS);
	for (unsigned i = 0; i < 20; i++) {
		cart = !(i & 1);
		run(cart ? 304 * MS : PASS);
		request(true);
		if (cart)
			IS(RESTARTING);
		CHECK(!p.supply);
		request(false);
	}
	cart = true;
	pass();
	request(true);
	EQUAL(until(true), 305 * MS);

	/* It settles while the second runs, not after it. */
	reset();
	run(200 * MS);
	cart = false;
	run(200 * MS);
	cart = true;
	EQUAL(until(true), 600 * MS + PASS);

	/* Taken out while it waits, after a request: nothing to wait for. */
	reset();
	run(900 * MS);
	cart = false;
	run(50 * MS);
	cart = true;
	run(200 * MS);
	IS(RESTARTING);
	cart = false;
	EQUAL(until(true), 0);
	IS(ON);
}

static void test_empty_slot(void)
{
	play(false);
	run(3000 * MS);
	IS(ON);
	EQUAL(p.cart_cuts, 0);
	reset();
	pass();
	EQUAL(until(true), 1000 * MS);
	run(1000 * MS);
	IS(ON);
	EQUAL(p.cart_cuts, 0);
}

#if GBP_CART_WATCH
static void test_taken_out(void)
{
	play(true);
	cart = false;
	EQUAL(until(false), 20 * MS);
	IS(NO_CART);
	EQUAL(p.cart_cuts, 1);
	EQUAL(until(true), NEVER);
	IS(NO_CART);

	/* Only on without being asked to: for a cartridge that stays. */
	for (unsigned i = 0; i < 20; i++) {
		cart = !(i & 1);
		run(cart ? 305 * MS : PASS);
		if (cart)
			IS(RESTARTING);
		else
			IS(NO_CART);
		CHECK(!p.supply);
	}
	cart = true;
	pass();
	IS(RESTARTING);
	EQUAL(until(true), 305 * MS);
	IS(ON);
	run(1000 * MS);
	IS(ON);
	EQUAL(p.cart_cuts, 1);

	/* Put back at once: the second still has to pass. */
	cart = false;
	until(false);
	run(10 * MS);
	cart = true;
	EQUAL(until(true), 990 * MS);
	EQUAL(p.cart_cuts, 2);
}

static void test_put_in(void)
{
	play(false);
	cart = true;
	EQUAL(until(false), 20 * MS);
	IS(RESTARTING);
	EQUAL(until(true), 1000 * MS);
	run(1000 * MS);
	IS(ON);
	EQUAL(p.cart_cuts, 1);

	/* Taken out again before the power is back. */
	play(false);
	cart = true;
	until(false);
	run(500 * MS);
	cart = false;
	EQUAL(until(true), NEVER);
	IS(NO_CART);
	cart = true;
	pass();
	EQUAL(until(true), 305 * MS);
}

static void test_a_request_wins(void)
{
	/* An empty slot, and the player asks for a reset. */
	play(true);
	cart = false;
	until(false);
	run(400 * MS);
	reset();
	IS(RESTARTING);
	EQUAL(until(true), 600 * MS);
	run(1000 * MS);
	IS(ON);
	EQUAL(p.cart_cuts, 1);

	/* But only a new request: the program still has it switched on. */
	play(true);
	cart = false;
	until(false);
	request(true);
	IS(NO_CART);
	EQUAL(until(true), NEVER);
	request(false);
	IS(OFF);
	cart = true;
	EQUAL(until(true), NEVER); /* switched off is off */
	IS(OFF);

	/* Even in the pass in which the change would count. */
	play(true);
	cart = false;
	run(20 * MS);
	request(false);
	run(50 * MS);
	IS(OFF);
	EQUAL(p.cart_cuts, 0);
	play(true);
	cart = false;
	run(20 * MS);
	reset();
	run(50 * MS);
	IS(RESTARTING);
	EQUAL(until(true), 950 * MS + PASS);
	EQUAL(p.cart_cuts, 0);
}

static void test_false_alarms(void)
{
	/* Pulses, however many. */
	play(true);
	for (unsigned i = 0; i < 1000; i++) {
		cart = i & 1;
		run(5 * MS);
	}
	cart = false;
	run(20 * MS); /* the first of these passes sees the change */
	cart = true;
	run(100 * MS);
	IS(ON);
	EQUAL(p.cart_cuts, 0);

	/* A bit that reads differently with the power off. */
	for (int with_power = 0; with_power < 2; with_power++) {
		play(with_power);
		reset();
		for (unsigned i = 0; i < 5000; i++) {
			cart = p.supply == with_power;
			run(MS);
		}
		IS(ON);
		EQUAL(p.cart_cuts, 0);
	}

	/* What the slot held is only known once it has been steady. */
	play(true);
	reset();
	until(false);
	until(true);
	run(10 * MS);
	cart = false;
	run(19 * MS);
	cart = true;
	run(19 * MS);
	cart = false;
	run(1000 * MS);
	IS(ON);
	EQUAL(p.cart_cuts, 0);
	cart = true; /* an empty slot, then */
	run(21 * MS);
	EQUAL(p.cart_cuts, 1);
}

/* The bit changes by itself, and that cuts the power this long after it came
 * on. */
static void false_alarm(long after)
{
	until(true);
	run(after - 20 * MS - (long)(now - on_at));
	cart = false;
	EQUAL(until(false), 20 * MS);
	EQUAL((long)(now - on_at), after);
	cart = true;
}

/* The power stays on, whatever the bit does, and for more than a minute. */
static void plays_on(void)
{
	EQUAL(until(true), p.supply ? 0 : 1000 * MS);
	for (unsigned i = 0; i < 14; i++) {
		cart = !cart;
		EQUAL(until(false), NEVER);
		IS(ON);
	}
}

static void test_no_endless_restarts(void)
{
	/* Three cuts in a row, each within a minute of power-on. */
	play(true);
	false_alarm(200 * MS);
	false_alarm(15000 * MS);
	false_alarm(60000 * MS - PASS);
	plays_on();
	EQUAL(p.cart_cuts, 3);

	/* A reset and the power switch leave it at that. */
	reset();
	EQUAL(until(false), 0);
	plays_on();
	request(false);
	run(60000 * MS);
	request(true);
	EQUAL(until(true), 0);
	plays_on();
	EQUAL(p.cart_cuts, 3);

	/* The next start doesn't. */
	play(true);
	false_alarm(1000 * MS);
	EQUAL(p.cart_cuts, 1);

	/* A minute or more before a cut, and the count starts again. */
	play(true);
	false_alarm(1000 * MS);
	false_alarm(1000 * MS);
	false_alarm(60000 * MS);
	false_alarm(1000 * MS);
	false_alarm(1000 * MS);
	false_alarm(1000 * MS);
	plays_on();
	EQUAL(p.cart_cuts, 6);

	/* A reset in between changes nothing. */
	play(true);
	false_alarm(1000 * MS);
	false_alarm(1000 * MS);
	until(true);
	run(1000 * MS);
	reset();
	EQUAL(until(false), 0);
	false_alarm(1000 * MS);
	plays_on();
	EQUAL(p.cart_cuts, 3);
}
#else
static void test_the_watch_left_out(void)
{
	play(true);
	for (unsigned i = 0; i < 10; i++) {
		cart = i & 1;
		run(1000 * MS);
		IS(ON);
		CHECK(p.supply);
	}
	EQUAL(p.cart_cuts, 0);
}
#endif

int main(void)
{
	test_shortest_time_off();
	test_requests_in_the_middle_of_a_switch();
	test_settling();
	test_empty_slot();
#if GBP_CART_WATCH
	test_taken_out();
	test_put_in();
	test_a_request_wins();
	test_false_alarms();
	test_no_endless_restarts();
#else
	test_the_watch_left_out();
#endif
	printf("power: %u checks, %u failures\n", checks, failures);
	return failures != 0;
}
