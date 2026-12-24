/*
 * libgbp host tests: rumble through the whole driver (gbp.c), with a
 * simulated game that uses it. Run with: make -C libgbp test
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

#define PASS_US 150 /* the simulation has no interrupt: a pass this often */

#define STOP GBP_MOTOR_STOP
#define ON   GBP_MOTOR_RUMBLE
#define HARD GBP_MOTOR_STOP_HARD

static unsigned loop; /* a test's loop counter, for the message */

/* What the driver tells the program, ports 1 to 4. */
static void expect(int line, bool connected, gbp_motor_t a, gbp_motor_t b, gbp_motor_t c, gbp_motor_t d)
{
	gbp_motors_t m = gbp_get_motors();
	checks++;
	if (m.connected == connected && m.port[0] == a && m.port[1] == b && m.port[2] == c && m.port[3] == d)
		return;
	failures++;
	printf("FAIL %s:%d (loop %u): connected %d, motors %d %d %d %d\n", __FILE__, line, loop,
		m.connected, m.port[0], m.port[1], m.port[2], m.port[3]);
}
#define EXPECT(...) expect(__LINE__, __VA_ARGS__)
#define EXPECT_STOPPED() EXPECT(false, STOP, STOP, STOP, STOP)

/* The game's words. */
static uint32_t words, first_word;

static void on_link(uint32_t word, void *user)
{
	(void)user;
	if (!words++)
		first_word = word;
}

/* A game that gives every question this answer. Its logo shows for three
 * seconds, and it has been greeted long before that. */
static void start(uint32_t answer)
{
	const gbp_config_t config = { .enhance = true, .on_link = on_link };
	gbp_sim_hooks = (gbp_sim_hooks_t){ .motor_reply = answer };
	loop = 0;
	CHECK(gbp_probe() && gbp_start(&config));
	while (!gbp_power()) /* it stays off for a second after the last test */
		console_run_ms(1);
}

static uint32_t logos(void)
{
	gbp_stats_t st;
	gbp_get_stats(&st);
	return st.logos;
}

/* Whether the last pass sent a word: the simulated game replies at once, and
 * the next pass fetches the reply. */
static bool word_sent(void)
{
	static uint8_t line[GBP_LINE] __attribute__((aligned(32)));
	gbp_sim_read(GBP_REG_IRQ, line, GBP_LINE);
	return gbp_decode16(line) & GBP_IRQ_LINK_RX;
}

/* Ends right after a question. Its answer is settled, but not fetched. */
static void run_to_a_question(void)
{
	unsigned passes = 0;
	do
		console_run_us(PASS_US);
	while (!word_sent() && ++passes < 1000);
	CHECK(word_sent());
}

/* Something on the link port blocks the link. No question can be asked then,
 * so none goes unanswered either: the motors must stop by themselves. */
static void test_a_blocked_link_stops_the_motors(void)
{
	start(0x40000026);
	console_run_ms(3500); /* the logo has gone */
	EXPECT(true, ON, STOP, STOP, STOP);
	uint32_t logos_before = logos();

	/* Within 50 ms, wherever it begins between two questions. */
	for (loop = 0; loop < 112; loop += 10) {
		run_to_a_question();
		console_run_us(loop * PASS_US);
		EXPECT(true, ON, STOP, STOP, STOP);
		gbp_sim_hooks.link_port = true;
		console_run_ms(50);
		EXPECT_STOPPED();
		gbp_sim_hooks.link_port = false;
		console_run_ms(25);
		EXPECT(true, ON, STOP, STOP, STOP);
	}

	/* And they stay off. Unplugged, the game is greeted again without a new
	 * logo, and at once: ten seconds of waiting were no failed attempts, so
	 * there is no 100 ms pause. */
	gbp_sim_hooks.link_port = true;
	for (loop = 0; loop < 10; loop++) {
		console_run_ms(1000);
		EXPECT_STOPPED();
	}
	words = 0;
	gbp_sim_hooks.link_port = false;
	console_run_ms(25);
	EXPECT(true, ON, STOP, STOP, STOP);
	CHECK(first_word == 0x494EB6B1);
	CHECK(logos_before && logos() == logos_before);
	gbp_stop();
}

/* If a question has just been asked, its answer still comes. It counts, as
 * the block may be a short one, but it can't keep a motor on for longer than
 * those 50 ms. */
static void test_a_late_answer(void)
{
	start(0x40000004);
	console_run_ms(500);
	run_to_a_question();
	gbp_sim_hooks.motor_reply = 0x40000026;
	run_to_a_question();
	EXPECT(true, STOP, STOP, STOP, STOP);
	gbp_sim_hooks.link_port = true;
	console_run_us(PASS_US);
	EXPECT(true, ON, STOP, STOP, STOP);
	console_run_us(50000 - PASS_US);
	EXPECT_STOPPED();
	console_run_ms(1000);
	EXPECT_STOPPED();
	gbp_stop();
}

/* Runs with the link blocked now and then: in this many passes after each
 * word, or (0) in every other pass. */
static void flicker(unsigned after_a_word, unsigned ms)
{
	static unsigned passes, left;
	for (unsigned us = 0; us < ms * 1000; us += PASS_US) {
		if (word_sent())
			left = after_a_word;
		gbp_sim_hooks.link_port = after_a_word ? left != 0 : ++passes % 2;
		if (left)
			left--;
		console_run_us(PASS_US);
	}
}

/* Nobody has seen yet what the bit does on hardware while words are under
 * way. If it comes and goes, rumble must work all the same. */
static void test_a_flickering_bit_does_no_harm(void)
{
	for (unsigned after_a_word = 0; after_a_word <= 2; after_a_word++) {
		start(0x40000026);
		loop = after_a_word;
		flicker(after_a_word, 500);
		EXPECT(true, ON, STOP, STOP, STOP);
		unsigned wrong = 0;
		for (unsigned i = 0; i < 40; i++) {
			gbp_motor_t want = i % 2 ? ON : STOP;
			gbp_sim_hooks.motor_reply = i % 2 ? 0x40000026 : 0x40000004;
			flicker(after_a_word, 20);
			gbp_motors_t m = gbp_get_motors();
			wrong += !m.connected || m.port[0] != want;
		}
		if (wrong)
			printf("blocked %u passes after each word (0: every other pass): wrong %u times of 40\n", after_a_word, wrong);
		CHECK(!wrong);
		gbp_stop();
	}
}

/* Blocked after each word of the greeting in turn (they go in every third
 * pass), for a moment or for long. It may take one more greeting then (see
 * gbp_rumble_test.c), so 50 ms. */
static void test_a_block_during_the_greeting(void)
{
	start(0x40000026);
	console_run_ms(500);
	for (loop = 0; loop < 24; loop++) {
		gbp_sim_hooks.link_port = true;
		console_run_ms(100);
		gbp_sim_hooks.link_port = false;
		console_run_us((3 * (loop / 2) + 1) * PASS_US);
		CHECK(word_sent());
		gbp_sim_hooks.link_port = true;
		console_run_ms(loop % 2 ? 100 : 5);
		EXPECT_STOPPED();
		gbp_sim_hooks.link_port = false;
		console_run_ms(50);
		EXPECT(true, ON, STOP, STOP, STOP);
	}
	gbp_stop();
}

/* Nobody has a reading of CONTROL in normal play from a real player. The driver
 * doesn't write it back in a pass in which 0x10 has changed, but a player that
 * always shows it must be able to rumble all the same. */
static void test_a_player_that_always_reads_0x10_as_1(void)
{
	start(0x40000026);
	gbp_sim_hooks.always_set = GBP_CTRL_IRQ_MASK;
	gbp_reset();
	console_run_ms(1500); /* off for a second, and then the greeting */
	CHECK(gbp_power() && gbp_get_control().raw & GBP_CTRL_IRQ_MASK);
	EXPECT(true, ON, STOP, STOP, STOP);
	gbp_stop();
}

/* Each controller has its own command in an answer. None of these words may
 * break the connection. */
static void test_every_port(void)
{
	static const struct { uint32_t answer; gbp_motor_t port[4]; } games[] = {
		{ 0x40000026, { ON } },
		{ 0x4000008C, { STOP, ON } },
		{ 0x40000206, { STOP, STOP, ON } },
		{ 0x4000080C, { STOP, STOP, STOP, ON } },
		{ 0x400000AE, { ON, ON } },
		{ 0x40000AA4, { ON, ON, ON, ON } },
		{ 0x40000040, { STOP, HARD } },
	};
	start(0x40000004);
	console_run_ms(500);
	for (unsigned i = 0; i < sizeof games / sizeof games[0]; i++) {
		const gbp_motor_t *p = games[i].port;
		gbp_sim_hooks.motor_reply = games[i].answer;
		console_run_ms(20);
		unsigned down = 0;
		for (unsigned ms = 0; ms < 250; ms++) {
			console_run_ms(1);
			down += !gbp_get_motors().connected;
		}
		if (down)
			printf("%08X: no connection for %u of 250 ms\n", (unsigned)games[i].answer, down);
		CHECK(!down);
		EXPECT(true, p[0], p[1], p[2], p[3]);
	}
	gbp_stop();
	EXPECT_STOPPED();
}

int main(void)
{
	test_a_blocked_link_stops_the_motors();
	test_a_late_answer();
	test_a_flickering_bit_does_no_harm();
	test_a_block_during_the_greeting();
	test_a_player_that_always_reads_0x10_as_1();
	test_every_port();
	printf("driver rumble: %u checks, %u failures\n", checks, failures);
	return failures != 0;
}
