/*
 * libgbp host tests: the rules for the GBA's power and the cartridge watch, to
 * the exact time. The whole driver is tested in gbp_driver_power_test.c. Run
 * with: make -C libgbp test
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
/* For every pass, so it speaks up only once. */
#define ALWAYS(c) do { static bool said; if (!(c) && !said) { said = true; failures++; printf("FAIL %s:%d: not always %s\n", __FILE__, __LINE__, #c); } } while (0)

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
static uint64_t now = 1234567890123;
static long step = PASS;
static bool cart;          /* the signal */

/* Kept here as well, to compare. */
static bool was;           /* the signal in the last pass; none yet at power-on */
static uint64_t on_at, off_at, came_at;
static uint64_t gone_at, longest; /* the drop that is going on (or 0), and the longest */
static unsigned ons, drops;

/* What the driver does in each pass, and what must hold whatever happens. */
static void pass(void)
{
	if (gone_at && now - gone_at > longest)
		longest = now - gone_at;
	if (cart && !was) {
		came_at = now;
		gone_at = 0;
	}
	if (!cart && was && p.supply) {
		gone_at = now;
		drops++;
	}
	was = cart;

	uint32_t cuts = p.cart_cuts;
	bool on = gbp_power_step(&p, now, cart), watched = p.watch && !p.cart_unsteady;
	ALWAYS(watched || p.cart_cuts == cuts);
	ALWAYS(watched || gbp_power_state(&p) != GBP_STATE_NO_CART);
	ALWAYS(p.cart_drops == drops);
	ALWAYS(p.cart_drop_us == (longest < UINT32_MAX ? longest : UINT32_MAX));
	if (on == p.supply)
		return;

	gbp_power_switched(&p, now, on);
	if (on) {
		ALWAYS(now >= off_at + 1000 * MS);
		ALWAYS(now >= came_at + 305 * MS);
		on_at = now;
		ons++;
		was = false;
	} else {
		off_at = now;
	}
}

static void run(long us)
{
	for (; us > 0; us -= step) {
		now += step;
		pass();
	}
}

/* Runs until the power is on (or off). Returns how long that took, in us. */
static long until(bool on)
{
	long us = 0;
	for (pass(); p.supply != on && us < NEVER; us += step)
		run(step);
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

static void set_watch(bool on)
{
	gbp_power_watch(&p, now, on);
}

/* Starts long after the last cut. The power comes on at once. */
static void start(bool with_cart, bool watch)
{
	now += 2000 * MS;
	cart = was = with_cart; /* in from the start: it doesn't have to settle */
	came_at = gone_at = longest = 0;
	ons = drops = 0;
	gbp_power_start(&p, now);
	set_watch(watch);
	EQUAL(until(true), 0);
}

/* The same, and plays for a while, */
static void play(bool with_cart)
{
	start(with_cart, false);
	run(100 * MS);
	IS(ON);
}

/* here for as long as the watch needs to begin with an empty slot. */
static void play_watched(bool with_cart)
{
	start(with_cart, true);
	run(2100 * MS);
	IS(ON);
}

/* The power stays on, whatever the signal does. */
static void plays_on(void)
{
	for (unsigned i = 0; i < 4; i++) {
		cart = !cart;
		EQUAL(until(false), NEVER);
		IS(ON);
	}
}

/* ---- With and without the watch ---------------------------------------- */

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

	/* An empty slot has nothing to settle. */
	request(false);
	run(1500 * MS);
	request(true);
	cart = false;
	pass();
	IS(ON);

	/* It settles while the second runs, not after it. */
	play(true);
	reset();
	run(200 * MS);
	cart = false;
	run(200 * MS);
	cart = true;
	EQUAL(until(true), 600 * MS + PASS);
}

/* Contacts that bounce: on 305 ms after the last one. */
static void test_bouncing_contacts(void)
{
	/* After a request. Each break is 0.1 ms, and it doesn't end the wait. */
	play(true);
	request(false);
	run(1500 * MS);
	cart = false;
	run(500 * MS);
	request(true);
	IS(ON); /* but the driver hasn't switched it on yet */
	for (unsigned i = 0; i < 20; i++) {
		cart = !(i & 1);
		run(cart ? 304 * MS : PASS);
		IS(RESTARTING);
		CHECK(!p.supply);
		request(false);
		request(true);
		IS(RESTARTING);
	}
	cart = true;
	pass();
	EQUAL(until(true), 305 * MS);

	/* The last contact was a short one: the slot is empty, and gets its
	 * power only then. */
	reset();
	run(900 * MS);
	cart = false;
	run(50 * MS);
	cart = true;
	run(200 * MS);
	IS(RESTARTING);
	cart = false;
	EQUAL(until(true), 105 * MS + PASS);
	IS(ON);

	/* After a cut. */
	play_watched(true);
	cart = false;
	until(false);
	run(2000 * MS);
	for (unsigned i = 0; i < 20; i++) {
		cart = !(i & 1);
		run(cart ? 304 * MS : PASS);
		if (cart)
			IS(RESTARTING);
		else
			IS(NO_CART);
		CHECK(!p.supply);
	}
	run(1000 * MS);
	IS(NO_CART); /* the short contacts were none */
	cart = true;
	pass();
	EQUAL(until(true), 305 * MS);
	CHECK(!p.cart_unsteady);
}

static void test_empty_slot(void)
{
	for (int watch = 0; watch < 2; watch++) {
		start(false, watch);
		run(3000 * MS);
		IS(ON);
		reset();
		pass();
		EQUAL(until(true), 1000 * MS);
		run(3000 * MS);
		IS(ON);
		EQUAL(p.cart_cuts, 0);
		EQUAL(p.cart_drops, 0);
		CHECK(!p.cart_unsteady);
	}
}

static void test_without_the_watch(void)
{
	play(true);
	for (unsigned i = 1; i <= 10; i++) {
		cart = i & 1 ? false : true;
		run(1000 * MS);
		IS(ON);
		CHECK(p.supply);
	}
	EQUAL(p.cart_cuts, 0);
	EQUAL(p.cart_drops, 5);
	EQUAL(p.cart_drop_us, 1000 * MS);
	CHECK(!p.cart_unsteady);
}

/* ---- The counters ------------------------------------------------------- */

static void test_counting_drops(void)
{
	for (int watch = 0; watch < 2; watch++) {
		/* At once, with the time so far. */
		start(true, watch);
		run(100 * MS);
		EQUAL(p.cart_drops, 0);
		cart = false;
		run(PASS);
		EQUAL(p.cart_drops, 1);
		EQUAL(p.cart_drop_us, 0);
		run(3 * PASS);
		EQUAL(p.cart_drop_us, 3 * PASS);
		cart = true;
		run(100 * MS);
		EQUAL(p.cart_drops, 1);
		EQUAL(p.cart_drop_us, 4 * PASS);

		/* The longest one. */
		cart = false;
		run(25 * MS);
		cart = true;
		run(100 * MS);
		cart = false;
		run(PASS);
		cart = true;
		run(100 * MS);
		EQUAL(p.cart_drops, 3);
		EQUAL(p.cart_drop_us, 25 * MS);

		/* Until the signal is back, although the watch cuts the power, */
		cart = false;
		run(3000 * MS);
		cart = true;
		run(2100 * MS);
		EQUAL(p.cart_drops, 4);
		EQUAL(p.cart_drop_us, 3000 * MS);

		/* or the program does, and has it back on with an empty slot. */
		cart = false;
		run(100 * MS);
		reset();
		run(3900 * MS);
		CHECK(p.supply);
		cart = true;
		run(2100 * MS);
		EQUAL(p.cart_drops, 5);
		EQUAL(p.cart_drop_us, 4000 * MS);

		/* Lost with the power, and not back at once: no drop. */
		start(true, watch);
		run(100 * MS);
		EQUAL(p.cart_drop_us, 0);
		reset();
		until(false);
		cart = false;
		until(true);
		run(1000 * MS);
		cart = true;
		run(100 * MS);
		EQUAL(p.cart_drops, 0);
		EQUAL(p.cart_drop_us, 0);

		/* Two hours are more than fits. */
		start(true, watch);
		run(100 * MS);
		cart = false;
		step = 1000 * MS;
		run(7200 * step);
		EQUAL(p.cart_drop_us, UINT32_MAX);
		cart = true;
		run(10 * step);
		EQUAL(p.cart_drop_us, UINT32_MAX);
		EQUAL(p.cart_drops, 1);
		step = PASS;
	}
}

/* ---- The watch, rule by rule -------------------------------------------- */

static void test_the_watch_begins(void)
{
	/* A cartridge before power-on and after it: as soon as the signal has
	 * been there for 20 ms. The first pass sees it after 0.1 ms. */
	start(true, true);
	run(20 * MS + PASS);
	cart = false;
	EQUAL(until(false), 500 * MS);

	/* Less isn't enough. It may come later, up to 2 s after power-on. */
	start(true, true);
	run(20 * MS);
	cart = false;
	run(1500 * MS);
	IS(ON);
	cart = true;
	run(20 * MS + PASS);
	cart = false;
	EQUAL(until(false), 500 * MS);

	/* After that, a signal that is gone depends on the power, */
	start(true, true);
	cart = false;
	run(2000 * MS - PASS);
	CHECK(!p.cart_unsteady);
	run(PASS);
	CHECK(p.cart_unsteady);
	IS(ON);
	EQUAL(p.cart_cuts, 0);

	/* and so does one that only came with it. */
	start(false, true);
	cart = true;
	run(2000 * MS - PASS);
	CHECK(!p.cart_unsteady);
	run(PASS);
	CHECK(p.cart_unsteady);
	IS(ON);
	EQUAL(p.cart_cuts, 0);

	/* None before and none after: an empty slot, from those 2 s on. */
	start(false, true);
	run(2000 * MS);
	cart = true;
	EQUAL(until(false), 20 * MS);
	EQUAL(p.cart_cuts, 1);

	/* A first try with the cartridge before that isn't held against it. */
	start(false, true);
	run(300 * MS);
	cart = true;
	run(700 * MS);
	cart = false;
	run(2000 * MS);
	CHECK(!p.cart_unsteady);
	cart = true;
	EQUAL(until(false), 20 * MS);
	EQUAL(p.cart_cuts, 1);
}

static void test_taken_out(void)
{
	/* 0.1 ms too short, */
	play_watched(true);
	cart = false;
	run(500 * MS);
	cart = true;
	run(1000 * MS);
	IS(ON);
	EQUAL(p.cart_cuts, 0);

	/* and long enough. */
	cart = false;
	EQUAL(until(false), 500 * MS);
	IS(NO_CART);
	EQUAL(p.cart_cuts, 1);
	EQUAL(until(true), NEVER);
	IS(NO_CART);
	cart = true;
	pass();
	IS(RESTARTING);
	EQUAL(until(true), 305 * MS);
	run(1000 * MS);
	IS(ON);
	EQUAL(p.cart_cuts, 1);

	/* In again long before the second is over: that still has to pass. */
	cart = false;
	until(false);
	run(600 * MS);
	cart = true;
	EQUAL(until(true), 400 * MS);
	EQUAL(p.cart_cuts, 2);
	CHECK(!p.cart_unsteady);
}

static void test_put_in(void)
{
	/* 0.1 ms too short, */
	play_watched(false);
	cart = true;
	run(20 * MS);
	cart = false;
	run(1000 * MS);
	IS(ON);
	EQUAL(p.cart_cuts, 0);

	/* and long enough. */
	cart = true;
	EQUAL(until(false), 20 * MS);
	IS(RESTARTING);
	EQUAL(until(true), 1000 * MS);
	run(1000 * MS);
	IS(ON);
	EQUAL(p.cart_cuts, 1);
	CHECK(!p.cart_unsteady);

	/* It is watched from then on. */
	cart = false;
	EQUAL(until(false), 500 * MS);
	EQUAL(p.cart_cuts, 2);

	/* Out again before the power is back: nothing to start yet. */
	play_watched(false);
	cart = true;
	until(false);
	run(500 * MS);
	cart = false;
	EQUAL(until(true), NEVER);
	IS(NO_CART);
	cart = true;
	pass();
	EQUAL(until(true), 305 * MS);
	EQUAL(p.cart_cuts, 1);
	CHECK(!p.cart_unsteady);
}

static void test_undone_after_taken_out(void)
{
	/* Back for good less than 500 ms after the cut. */
	play_watched(true);
	cart = false;
	until(false);
	run(500 * MS - PASS);
	cart = true;
	pass();
	IS(RESTARTING);
	EQUAL(until(true), 500 * MS + PASS);
	CHECK(p.cart_unsteady);
	plays_on();
	EQUAL(p.cart_cuts, 1);

	/* Later than that, it was a hand. */
	play_watched(true);
	cart = false;
	until(false);
	run(500 * MS);
	cart = true;
	pass();
	EQUAL(until(true), 500 * MS);
	CHECK(!p.cart_unsteady);
	run(1000 * MS);
	cart = false;
	EQUAL(until(false), 500 * MS);

	/* A contact that doesn't stay isn't "back". */
	play_watched(true);
	cart = false;
	until(false);
	run(100 * MS);
	cart = true;
	run(305 * MS);
	cart = false;
	EQUAL(until(true), NEVER);
	IS(NO_CART);
	CHECK(!p.cart_unsteady);
	cart = true;
	pass();
	EQUAL(until(true), 305 * MS);
	CHECK(!p.cart_unsteady);

	/* A reset in between doesn't change what the signal did. */
	play_watched(true);
	cart = false;
	until(false);
	run(200 * MS);
	reset();
	cart = true;
	EQUAL(until(true), 800 * MS);
	CHECK(p.cart_unsteady);
}

static void test_undone_after_put_in(void)
{
	/* Gone less than 100 ms after the cut, and it stays away. */
	play_watched(false);
	cart = true;
	until(false);
	run(100 * MS - PASS);
	cart = false;
	pass();
	EQUAL(until(true), 900 * MS + PASS);
	IS(ON);
	CHECK(p.cart_unsteady);
	plays_on();
	EQUAL(p.cart_cuts, 1);

	/* Later than that, it was a hand. */
	play_watched(false);
	cart = true;
	until(false);
	run(100 * MS);
	cart = false;
	EQUAL(until(true), NEVER);
	IS(NO_CART);
	CHECK(!p.cart_unsteady);

	/* The contacts bounced first, and then it was taken out again. */
	play_watched(false);
	cart = true;
	until(false);
	run(30 * MS);
	cart = false;
	run(30 * MS);
	cart = true;
	run(500 * MS);
	cart = false;
	EQUAL(until(true), NEVER);
	IS(NO_CART);
	CHECK(!p.cart_unsteady);
}

static void test_given_up_until_the_next_start(void)
{
	play_watched(true);
	cart = false;
	until(false);
	cart = true;
	EQUAL(until(true), 1000 * MS);
	CHECK(p.cart_unsteady);

	/* Not by a reset, the power switch, or the watch's own switch. */
	reset();
	EQUAL(until(false), 0);
	EQUAL(until(true), 1000 * MS);
	plays_on();
	request(false);
	run(3000 * MS);
	request(true);
	EQUAL(until(true), 0);
	plays_on();
	set_watch(false);
	run(1000 * MS);
	set_watch(true);
	plays_on();
	CHECK(p.cart_unsteady);
	EQUAL(p.cart_cuts, 1);

	play_watched(true);
	CHECK(!p.cart_unsteady);
	EQUAL(p.cart_cuts, 0);
	cart = false;
	EQUAL(until(false), 500 * MS);
}

static void test_short_changes_only_count(void)
{
	/* However many: as from a cartridge that uses the line for interrupts. */
	play_watched(true);
	for (unsigned i = 0; i < 1000; i++) {
		cart = i & 1;
		run(5 * MS);
	}
	IS(ON);
	EQUAL(p.cart_cuts, 0);
	EQUAL(p.cart_drops, 500);
	EQUAL(p.cart_drop_us, 5 * MS);

	play_watched(false);
	for (unsigned i = 0; i < 1000; i++) {
		cart = !(i & 1);
		run(5 * MS);
	}
	IS(ON);
	EQUAL(p.cart_cuts, 0);
	EQUAL(p.cart_drops, 500);
}

static void test_a_request_wins(void)
{
	/* An empty slot, and the player asks for a reset. */
	play_watched(true);
	cart = false;
	until(false);
	run(400 * MS);
	reset();
	IS(RESTARTING);
	EQUAL(until(true), 600 * MS);
	run(3000 * MS);
	IS(ON);
	EQUAL(p.cart_cuts, 1);

	/* But only a new request: the program still has it switched on. */
	play_watched(true);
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
	play_watched(true);
	cart = false;
	run(500 * MS);
	request(false);
	run(50 * MS);
	IS(OFF);
	EQUAL(p.cart_cuts, 0);
	play_watched(true);
	cart = false;
	run(500 * MS);
	reset();
	run(50 * MS);
	IS(RESTARTING);
	EQUAL(until(true), 950 * MS + PASS);
	EQUAL(p.cart_cuts, 0);
}

static void test_the_switch(void)
{
	/* Off while the slot is empty: on with an empty slot, */
	play_watched(true);
	cart = false;
	until(false);
	run(300 * MS);
	IS(NO_CART);
	set_watch(false);
	IS(RESTARTING);
	EQUAL(until(true), 700 * MS);
	plays_on();
	EQUAL(p.cart_cuts, 1);
	/* and long after the second is over. */
	play_watched(true);
	cart = false;
	until(false);
	run(3000 * MS);
	IS(NO_CART);
	set_watch(false);
	IS(RESTARTING);
	EQUAL(until(true), 0);
	IS(ON);

	/* On again at once: the slot is watched from 2 s after power-on. */
	play_watched(true);
	cart = false;
	until(false);
	run(3000 * MS);
	set_watch(false);
	set_watch(true);
	IS(RESTARTING);
	EQUAL(until(true), 0);
	run(2000 * MS);
	IS(ON);
	cart = true;
	EQUAL(until(false), 20 * MS);
	EQUAL(p.cart_cuts, 2);

	/* While the next cartridge settles: on, whatever becomes of it. */
	play_watched(true);
	cart = false;
	until(false);
	run(2000 * MS);
	cart = true;
	run(100 * MS);
	IS(RESTARTING);
	set_watch(false);
	IS(RESTARTING);
	cart = false;
	EQUAL(until(true), 205 * MS + PASS);
	IS(ON);

	/* Right after a cut that undoes itself: without the watch that doesn't
	 * matter. */
	play_watched(true);
	cart = false;
	until(false);
	set_watch(false);
	cart = true;
	EQUAL(until(true), 1000 * MS);
	CHECK(!p.cart_unsteady);

	/* While the driver is cutting the power. */
	play_watched(true);
	cart = false;
	run(500 * MS);
	now += PASS;
	CHECK(!gbp_power_step(&p, now, cart));
	set_watch(false);
	gbp_power_switched(&p, now, false);
	IS(RESTARTING);
	EQUAL(until(true), 1000 * MS);
	EQUAL(p.cart_cuts, 1);

	/* In play, off and on again: a cartridge is watched at once, */
	play_watched(true);
	set_watch(false);
	plays_on();
	set_watch(true);
	pass();
	cart = false;
	EQUAL(until(false), 500 * MS);
	EQUAL(p.cart_cuts, 1);

	/* an empty slot from 2 s later. */
	play(false);
	set_watch(true);
	run(2000 * MS);
	cart = true;
	EQUAL(until(false), 20 * MS);
	/* There is nothing to compare a cartridge with that comes sooner. */
	play(false);
	set_watch(true);
	run(1000 * MS);
	cart = true;
	EQUAL(until(false), NEVER);
	CHECK(!p.cart_unsteady);
	cart = false;
	EQUAL(until(false), 500 * MS);
	EQUAL(p.cart_cuts, 1);

	/* While the GBA is off, or restarting: with the next power-on, as usual. */
	for (int off = 0; off < 2; off++) {
		play(true);
		if (off) {
			request(false);
			run(3000 * MS);
			set_watch(true);
			request(true);
		} else {
			reset();
			run(300 * MS);
			set_watch(true);
		}
		until(true);
		run(20 * MS + PASS);
		cart = false;
		EQUAL(until(false), 500 * MS);

		play(true);
		if (off)
			request(false);
		else
			reset();
		until(false);
		cart = false; /* it is only there with the power on */
		run(300 * MS);
		set_watch(true);
		request(true);
		until(true);
		cart = true;
		run(2000 * MS);
		CHECK(p.cart_unsteady);
		EQUAL(p.cart_cuts, 0);
	}

	/* Set to what it is already: nothing changes. */
	start(false, true);
	run(1500 * MS);
	set_watch(true);
	run(500 * MS);
	cart = true;
	EQUAL(until(false), 20 * MS);
	play_watched(true);
	cart = false;
	run(300 * MS);
	set_watch(true);
	EQUAL(until(false), 200 * MS + PASS);
	set_watch(true);
	IS(NO_CART);
	play(true);
	reset();
	run(300 * MS);
	set_watch(false);
	IS(RESTARTING);
	EQUAL(until(true), 700 * MS + PASS);
}

/* ---- A signal that no hand touches --------------------------------------- */

static const struct signal {
	const char *what;
	bool without_power;     /* there with the power off */
	long before, from;      /* after power-on: there until then, and again from then on (ms) */
	long drop;              /* away for so long every 90 s (ms) */
	unsigned hours;         /* 0: ten seconds, a reset, and ten more */
	unsigned cuts;          /* with the watch */
	bool unsteady;
	unsigned drops, drops_without; /* with the watch, and without it */
} signals[] = {
	{ "25 ms drops",                       true,    0,       0,  25, 2, 0, false, 80, 80 },
	{ "700 ms drops",                      true,    0,       0, 700, 2, 1, true,  80, 80 },
	{ "comes 30 ms after power-on",        true,    0,      30,   0, 0, 0, false,  0,  0 },
	{ "comes 300 ms after power-on",       true,    0,     300,   0, 0, 0, false,  0,  0 },
	{ "comes 1.5 s after power-on",        true,    0,    1500,   0, 0, 0, false,  0,  0 },
	{ "stutters at power-on",              true,   15,    1200,   0, 0, 0, false,  2,  2 },
	{ "only with the power on",            false,   0,       0,   0, 0, 0, true,   0,  0 },
	{ "only with the power on, 0.1 s late", false,  0,     100,   0, 0, 0, true,   0,  0 },
	{ "only with the power off",           true,    0, INT32_MAX, 0, 0, 0, true,   0,  0 },
	{ "only with it off, and 60 ms more",  true,   60, INT32_MAX, 0, 0, 1, true,   3,  2 },
	{ "only with the power on, 5 s late",  false,   0,    5000,   0, 0, 1, true,   0,  0 },
};

static bool there(const struct signal *s, uint64_t began)
{
	long on_for = (long)(now - on_at) / MS, t = (long)(now - began) / MS;
	if ((t + 45000) % 90000 < s->drop)
		return false;
	return p.supply ? on_for < s->before || on_for >= s->from : s->without_power;
}

static void test_signals(void)
{
	step = 5 * MS;
	for (unsigned i = 0; i < 2 * sizeof signals / sizeof *signals; i++) {
		const struct signal *s = &signals[i / 2];
		bool watch = i % 2, no_cart = false;
		unsigned before = failures;
		start(s->without_power, watch);
		uint64_t began = now;
		for (long seconds = s->hours ? s->hours * 3600 : 20; now < began + seconds * 1000 * MS; ) {
			cart = there(s, began);
			if (!s->hours && now == began + 10000 * MS)
				reset();
			run(step);
			no_cart |= gbp_power_state(&p) == GBP_STATE_NO_CART;
		}
		IS(ON);
		EQUAL(p.cart_cuts, watch ? s->cuts : 0);
		EQUAL(p.cart_unsteady, watch && s->unsteady);
		EQUAL(p.cart_drops, watch ? s->drops : s->drops_without);
		if (s->drop)
			EQUAL(p.cart_drop_us, s->drop * MS);
		CHECK(!no_cart || p.cart_cuts);
		EQUAL(ons, 1 + !s->hours + p.cart_cuts);

		/* A swap still counts, unless the watch has given up. */
		bool counts = watch && !s->unsteady;
		cart = false;
		EQUAL(until(false), counts ? 500 * MS : NEVER);
		run(1000 * MS);
		CHECK(p.supply == !counts);
		for (began = now; now < began + 5000 * MS; run(step))
			cart = there(s, began);
		IS(ON);
		EQUAL(p.cart_cuts, (watch ? s->cuts : 0) + counts);
		EQUAL(p.cart_unsteady, watch && s->unsteady);
		if (failures != before)
			printf("  %s, watch %s\n", s->what, watch ? "on" : "off");
	}
	step = PASS;
}

/* ---- A hand -------------------------------------------------------------- */

static uint32_t seed = 1;

static long any(long most)
{
	seed = seed * 1103515245 + 12345;
	return (seed >> 8) % (most + 1);
}

/* Puts the cartridge in or takes it out, with contacts that bounce for up to
 * this long (ms). Returns how long they did. */
static long hand(bool in, long bounce)
{
	long ms = any(bounce);
	cart = in;
	for (long left = ms; left > 0; cart = !cart) {
		long part = 1 + any(39);
		run((part < left ? part : left) * MS);
		left -= part;
	}
	cart = in;
	return ms;
}

static void swap_five_times(bool watch, long bounce)
{
	start(true, watch);
	run(5000 * MS);
	for (unsigned i = 1; i <= 5; i++) {
		long ms = hand(false, bounce);
		run((1500 - ms) * MS);
		CHECK(p.supply == !watch); /* with the watch, never into a live slot */
		ms = hand(true, bounce);
		CHECK(p.supply == !watch);
		run((5000 - ms) * MS);
		IS(ON);
		EQUAL(p.cart_cuts, watch ? i : 0);
	}
	CHECK(!p.cart_unsteady);
	CHECK(p.cart_drops >= 5);
	if (!bounce) {
		EQUAL(p.cart_drops, 5);
		EQUAL(p.cart_drop_us, 1500 * MS);
	}
}

static void put_into_an_empty_slot(bool watch, long bounce)
{
	start(false, watch);
	run(3000 * MS);
	hand(true, bounce);
	run(2000 * MS);
	IS(ON);
	EQUAL(p.cart_cuts, watch);
	EQUAL(ons, 1 + watch);
	CHECK(!p.cart_unsteady);

	/* The same, but it only stays in with the second try. */
	start(false, watch);
	run(3000 * MS);
	long ms = hand(true, bounce);
	run((600 - ms) * MS);
	ms = hand(false, bounce);
	run((2400 - ms) * MS);
	EQUAL(gbp_power_state(&p), watch ? GBP_STATE_NO_CART : GBP_STATE_ON);
	CHECK(p.supply == !watch);
	hand(true, bounce);
	CHECK(p.supply == !watch);
	run(2000 * MS);
	IS(ON);
	EQUAL(p.cart_cuts, watch);
	EQUAL(ons, 1 + watch);
	CHECK(!p.cart_unsteady);
}

static void test_hands(void)
{
	for (int watch = 0; watch < 2; watch++) {
		swap_five_times(watch, 0);
		put_into_an_empty_slot(watch, 0);
		step = MS;
		for (unsigned i = 0; i < 50; i++) {
			swap_five_times(watch, 300);
			put_into_an_empty_slot(watch, 300);
		}
		step = PASS;

		/* Loosened first, and then pulled. */
		start(true, watch);
		run(3000 * MS);
		cart = false;
		run(50 * MS);
		cart = true;
		run(400 * MS);
		cart = false;
		EQUAL(until(false), watch ? 500 * MS : NEVER);
		EQUAL(p.cart_cuts, watch);
		EQUAL(p.cart_drops, 2);

		/* Pulled soon after power-on. */
		static const struct { long out, in; } soon[] = { { 700, 4000 }, { 100, 1300 } };
		for (unsigned i = 0; i < 2; i++) {
			start(true, watch);
			run(soon[i].out * MS);
			cart = false;
			long us = until(false);
			EQUAL(us, watch ? 500 * MS : NEVER);
			EQUAL(gbp_power_state(&p), watch ? GBP_STATE_NO_CART : GBP_STATE_ON);
			if (watch)
				run(soon[i].in * MS - us);
			cart = true;
			pass();
			EQUAL(until(true), watch ? 305 * MS : 0);
			run(3000 * MS);
			IS(ON);
			EQUAL(p.cart_cuts, watch);
			EQUAL(p.cart_drops, 1);
			CHECK(!p.cart_unsteady);
		}
	}
}

/* Everything at once: what pass() checks holds then, too. */
static void test_anything(void)
{
	step = MS;
	start(true, true);
	for (unsigned i = 0; i < 4000; i++) {
		long what = any(9), yes = any(1), some = any(3);
		switch (what) {
			case 0:  request(yes); break;
			case 1:  reset(); break;
			case 2:  set_watch(yes); break;
			case 3:  start(yes, some); break;
			default: hand(yes, some > 1 ? 300 : 0);
		}
		run(any(some & 1 ? 3000 : 300) * MS);
	}
	step = PASS;
}

#define RUN(test) do { \
	unsigned before = failures; \
	test(); \
	if (failures != before) \
		printf("  ^ %s\n", #test); \
} while (0)

int main(void)
{
	RUN(test_shortest_time_off);
	RUN(test_requests_in_the_middle_of_a_switch);
	RUN(test_settling);
	RUN(test_bouncing_contacts);
	RUN(test_empty_slot);
	RUN(test_without_the_watch);
	RUN(test_counting_drops);
	RUN(test_the_watch_begins);
	RUN(test_taken_out);
	RUN(test_put_in);
	RUN(test_undone_after_taken_out);
	RUN(test_undone_after_put_in);
	RUN(test_given_up_until_the_next_start);
	RUN(test_short_changes_only_count);
	RUN(test_a_request_wins);
	RUN(test_the_switch);
	RUN(test_signals);
	RUN(test_hands);
	RUN(test_anything);
	printf("power: %u checks, %u failures\n", checks, failures);
	return failures != 0;
}
