/*
 * libgbp host tests: power cycles, cartridge changes and wrong readings of
 * CONTROL, with the whole driver and a simulated Game Boy Player (see
 * gbp_driver_test.c). The rules for the power are tested in gbp_power_test.c.
 * Run with: make -C libgbp test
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
#define TAKEN    499.9, 501
#define PUT_IN   19.9, 21

/* CONTROL, as the simulated player has it. */
static uint8_t control(void)
{
	uint8_t line[GBP_LINE];
	gbp_sim_read(GBP_REG_CONTROL, line, GBP_LINE);
	return gbp_decode8(line);
}

static bool supply(void)
{
	return control() & GBP_CTRL_POWER_MASK;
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

static uint32_t replies;

static void on_link(uint32_t word, void *user)
{
	(void)word; (void)user;
	replies++;
}

static void start(bool cart, bool watch)
{
	const gbp_config_t config = { .cart_watch = watch, .on_link = on_link };
	gbp_sim_hooks = (gbp_sim_hooks_t){ .no_cart = !cart };
	CHECK(gbp_probe() && gbp_start(&config));
}

static void play(bool cart)
{
	start(cart, false);
	until(true, 2000);
	console_run_ms(50);
}

/* With the cartridge watch, which begins after 2 s if the slot is empty. */
static void play_watched(bool cart)
{
	start(cart, true);
	until(true, 2000);
	console_run_ms(cart ? 50 : 2050);
}

static gbp_stats_t stats(void)
{
	gbp_stats_t st;
	gbp_get_stats(&st);
	return st;
}

/* The state, and what goes with it: gbp_power(), the power itself, and the
 * interrupt, which would cost frames if it stayed masked (guard.c checks that
 * it is masked before a cut). */
static void is(int line, gbp_state_t want)
{
	gbp_state_t got = gbp_get_state();
	bool on = want == GBP_STATE_ON;
	checks++;
	if (got != want || gbp_power() != on || supply() != on || gbp_sim_irq != on) {
		failures++;
		printf("FAIL %s:%d: state %d, not %d; gbp_power() %d, supply %d, interrupt %d\n",
			__FILE__, line, got, want, gbp_power(), supply(), gbp_sim_irq);
	}
}
#define IS(state) is(__LINE__, GBP_STATE_##state)

/* Must come first: every later start follows a stop. */
static void test_the_first_power_on_does_not_wait(void)
{
	start(true, false);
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
	start(true, false);
	IS(RESTARTING);
	WITHIN(400 + until(true, 4000), SECOND);
	IS(ON);

	/* gbp_detach() leaves the power on, so there is nothing to wait for. */
	gbp_detach();
	CHECK(supply() && !gbp_sim_irq);
	start(true, false);
	console_run_ms(1);
	IS(ON);
	gbp_stop();
}

/* ---- The cartridge ------------------------------------------------------- */

static void test_the_cartridge_is_taken_out(void)
{
	play_watched(true);
	CHECK(gbp_get_control().cart && stats().cart_cuts == 0);
	gbp_sim_hooks.no_cart = true;
	WITHIN(until(false, 1000), TAKEN);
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
	CHECK(!stats().cart_unsteady);
	IS(ON);

	/* The next one goes in 600 ms after the cut: only the second is left. */
	gbp_sim_hooks.no_cart = true;
	until(false, 1000);
	console_run_ms(600);
	gbp_sim_hooks.no_cart = false;
	WITHIN(600 + until(true, 4000), SECOND);
	CHECK(stats().cart_cuts == 2 && !stats().cart_unsteady);
	gbp_stop();
}

static void test_a_cartridge_is_put_in(void)
{
	play_watched(false);
	IS(ON); /* without a cartridge from the start, it plays on */
	CHECK(!gbp_get_control().cart && stats().cart_cuts == 0);

	gbp_sim_hooks.no_cart = false;
	WITHIN(until(false, 500), PUT_IN);
	IS(RESTARTING);
	WITHIN(until(true, 4000), SECOND);
	console_run_ms(100);
	IS(ON);
	CHECK(stats().power_ons == 2 && stats().cart_cuts == 1);
	gbp_stop();

	/* Taken out again before it came back: there is nothing to start. */
	console_run_ms(1000);
	play_watched(false);
	gbp_sim_hooks.no_cart = false;
	until(false, 500);
	console_run_ms(500);
	IS(RESTARTING);
	gbp_sim_hooks.no_cart = true;
	console_run_ms(1500);
	IS(NO_CART);
	gbp_sim_hooks.no_cart = false;
	WITHIN(until(true, 4000), SETTLED);
	CHECK(stats().cart_cuts == 1 && !stats().cart_unsteady);
	gbp_stop();
}

/* The watch is off unless the program asks for it. The counters aren't. */
static void test_without_the_watch(void)
{
	play(true);
	gbp_sim_hooks.no_cart = true;
	console_run_ms(700);
	IS(ON);
	gbp_stats_t st = stats();
	CHECK(st.cart_drops == 1);
	WITHIN(st.cart_drop_us / 1000., 699, 700);
	gbp_sim_hooks.no_cart = false;
	console_run_ms(100);
	IS(ON);
	st = stats();
	CHECK(st.cart_drops == 1 && st.cart_cuts == 0 && !st.cart_unsteady && st.power_ons == 1);
	WITHIN(st.cart_drop_us / 1000., 699.8, 700.2);
	gbp_stop();
	play(true);
	CHECK(stats().cart_drops == 0 && stats().cart_drop_us == 0);
	gbp_stop();
}

static void test_the_watch_has_a_switch(void)
{
	play(true);
	gbp_set_cart_watch(true);
	console_run_ms(1);
	gbp_sim_hooks.no_cart = true;
	WITHIN(until(false, 1000), TAKEN);
	IS(NO_CART);

	/* Without it, an empty slot gets power. */
	console_run_ms(300);
	gbp_set_cart_watch(false);
	IS(RESTARTING);
	WITHIN(300 + until(true, 4000), SECOND);
	gbp_sim_hooks.no_cart = false;
	console_run_ms(1000);
	IS(ON);
	CHECK(stats().cart_cuts == 1 && stats().power_ons == 2);
	gbp_stop();
}

static void test_short_pulses_do_not_matter(void)
{
	/* As from a cartridge that uses the line for interrupts. */
	play_watched(true);
	for (unsigned i = 0; i < 40; i++) {
		gbp_sim_hooks.no_cart = !(i & 1);
		console_run_ms(5);
	}
	gbp_sim_hooks.no_cart = true;
	console_run_ms(490);
	gbp_sim_hooks.no_cart = false;
	console_run_ms(50);
	IS(ON);
	CHECK(stats().power_ons == 1 && stats().cart_cuts == 0 && stats().cart_drops == 21);
	gbp_stop();
}

/* A cartridge whose signal depends on the power: there without it, or not,
 * and from so many milliseconds after power-on. Without a picture, which
 * takes the simulation most of its time. */
static void run_odd(bool without_power, uint32_t late, uint32_t ms)
{
	static uint32_t on_for;
	gbp_sim_hooks.no_video = true;
	while (ms--) {
		on_for = supply() ? on_for + 1 : 0;
		gbp_sim_hooks.no_cart = !(on_for ? on_for > late : without_power);
		console_run_ms(1);
		CHECK(gbp_get_state() != GBP_STATE_NO_CART || stats().cart_cuts);
	}
	gbp_sim_hooks.no_video = false;
}

static void test_a_signal_that_follows_the_power(void)
{
	for (int without_power = 0; without_power < 2; without_power++) {
		uint32_t late = without_power ? UINT32_MAX : 0;
		console_run_ms(1000); /* so that the power comes on at once */
		start(true, true);
		run_odd(without_power, late, 1900);
		CHECK(!stats().cart_unsteady);
		run_odd(without_power, late, 200);
		IS(ON);
		CHECK(stats().power_ons == 1 && stats().cart_cuts == 0 && stats().cart_unsteady);
		gbp_reset();
		run_odd(without_power, late, 1500);
		IS(ON);
		CHECK(stats().power_ons == 2 && stats().cart_cuts == 0);
		gbp_stop();
	}
}

/* One restart at the most, and then it plays on. */
static void test_no_endless_restarts(void)
{
	/* The cartridge only shows up 2.5 s after power-on, and goes with it. */
	console_run_ms(1000);
	start(true, true);
	run_odd(false, 2500, 6500);
	IS(ON);
	CHECK(stats().power_ons == 2 && stats().cart_cuts == 1 && stats().cart_unsteady);
	uint32_t before = stats().frames;
	console_run_ms(1000);
	CHECK(stats().frames >= before + 58);
	gbp_stop();

	/* A contact that comes loose by itself for 0.7 s. The next start trusts
	 * the signal again. */
	console_run_ms(1000);
	play_watched(true);
	CHECK(!stats().cart_unsteady);
	for (unsigned i = 0; i < 2; i++) {
		gbp_sim_hooks.no_cart = true;
		console_run_ms(700);
		gbp_sim_hooks.no_cart = false;
		console_run_ms(1000);
		IS(ON);
		CHECK(stats().power_ons == 2 && stats().cart_cuts == 1 && stats().cart_unsteady);
	}
	gbp_stop();
}

static void test_a_request_needs_no_cartridge(void)
{
	/* A reset, which still waits for the rest of the second. */
	play_watched(true);
	gbp_sim_hooks.no_cart = true;
	until(false, 1000);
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

static void test_the_cartridges_interrupts_are_counted(void)
{
	play(true);
	CHECK(stats().cart_irqs == 0);
	for (unsigned i = 1; i <= 3; i++) {
		gbp_sim_hooks.cart_irq = true;
		console_run_ms(5);
		CHECK(stats().cart_irqs == i);
	}
	IS(ON);
	gbp_stop();
}

/* For trying all this in an emulator: hold Select for two seconds. */
static void test_the_simulated_cartridge_comes_out(void)
{
	play_watched(true);
	gbp_set_keys(GBP_KEY_SELECT);
	WITHIN(until(false, 4000), 2500, 2550);
	IS(NO_CART);
	WITHIN(until(true, 6000), 2780, 2820); /* out for three seconds, and settled */
	console_run_ms(100);
	IS(ON);
	CHECK(stats().cart_cuts == 1);
	gbp_stop();
}

/* ---- CONTROL is written back as read ------------------------------------- */

/* The supply, one bit of it, the interrupt mask, and all of them: written back
 * wrong, they would switch the GBA off or silence it. */
static const uint8_t bits[] = {
	GBP_CTRL_POWER_MASK, 0x04, 0x08, GBP_CTRL_IRQ_MASK, GBP_CTRL_POWER_MASK | GBP_CTRL_IRQ_MASK,
};
#define BITS (sizeof bits)

/* Runs until the driver has read CONTROL, with these bits wrong. */
static void misread(uint8_t wrong)
{
	gbp_sim_hooks.misread = wrong;
	for (unsigned i = 0; i < 10 && gbp_sim_hooks.misread; i++)
		console_run_us(STEP_US);
	CHECK(!gbp_sim_hooks.misread);
}

static void test_one_wrong_reading_changes_nothing(void)
{
	play(true);
	uint8_t was = control();
	for (unsigned i = 0; i < BITS; i++) {
		misread(bits[i]);
		CHECK(gbp_get_control().raw == (was ^ bits[i])); /* reported as it is */
		CHECK(control() == was);
		uint32_t before = stats().frames;
		console_run_ms(200);
		CHECK(stats().frames >= before + 10 && stats().power_ons == 1 && control() == was);
		CHECK(gbp_get_control().raw == was);
		IS(ON);
	}
	gbp_stop();
}

static void test_no_word_is_lost_to_a_wrong_reading(void)
{
	/* The simulated game replies once it has seen the keys for its logo. */
	play(true);
	gbp_set_enhance(true);
	console_run_ms(500);
	gbp_set_enhance(false); /* from now on the driver asks nothing by itself */
	gbp_link_enable(true);
	console_run_ms(50);
	for (unsigned i = 0; i < BITS; i++) {
		replies = 0;
		CHECK(gbp_link_send(0x0000494E));
		misread(bits[i]);
		CHECK(replies == 0);
		console_run_ms(1);
		CHECK(replies == 1);
	}
	gbp_stop();
}

/* Nobody knows whether the player ever clears these bits itself. If it does,
 * no write brings them back: off is off for a second at least. */
static void test_the_player_switches_itself_off(void)
{
	for (unsigned i = 0; i < BITS; i++) {
		play(true);
		uint8_t was = control();
		gbp_sim_hooks.upset = bits[i];
		console_run_ms(300);
		CHECK(control() == (was ^ bits[i]) && stats().power_ons == 1);

		/* A reset does. The first pass after it may read what the last
		 * one before it did, but that is a change, too: power_on() has
		 * written something else in between. */
		gbp_reset();
		console_run_ms(1);
		IS(RESTARTING);
		gbp_sim_hooks.misread = bits[i];
		WITHIN(1 + until(true, 4000), SECOND);
		CHECK(gbp_get_control().raw == (was ^ bits[i]));
		uint32_t before = stats().frames;
		console_run_ms(200);
		IS(ON);
		CHECK(control() == was && stats().frames >= before + 10);
		gbp_stop();
	}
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
	test_a_cartridge_is_put_in();
	test_without_the_watch();
	test_the_watch_has_a_switch();
	test_short_pulses_do_not_matter();
	test_a_signal_that_follows_the_power();
	test_no_endless_restarts();
	test_a_request_needs_no_cartridge();
	test_swapping_while_switched_off();
	test_the_cartridges_interrupts_are_counted();
	test_the_simulated_cartridge_comes_out();
	test_one_wrong_reading_changes_nothing();
	test_no_word_is_lost_to_a_wrong_reading();
	test_the_player_switches_itself_off();
	printf("driver, power: %u checks, %u failures\n", checks, failures);
	return failures != 0;
}
