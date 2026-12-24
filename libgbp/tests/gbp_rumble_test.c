/*
 * libgbp host tests: logo detection and the rumble conversation, against a
 * game that answers as GBATEK's table says. Run with: make -C libgbp test
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gbp/gbp_regs.h"
#include "gbp/gbp_rumble.h"

static unsigned checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static uint16_t picture[GBP_WIDTH * GBP_HEIGHT];

/* A picture with the logo's block averages, not the logo itself. */
static void draw(int shift, unsigned noise)
{
	for (unsigned y = 0; y < GBP_HEIGHT; y++) {
		for (unsigned x = 0; x < GBP_WIDTH; x++) {
			unsigned want = gbp_player_logo_block(x / 16, y / 16);
			/* Dither between two levels for the fraction. */
			int g = (int)(want / 16) + ((x % 16) < want % 16) + shift;
			if (noise)
				g += rand() % (2 * noise + 1) - noise;
			g = g < 0 ? 0 : g > 31 ? 31 : g;
			picture[y * GBP_WIDTH + x] = (uint16_t)((rand() & 31) << 10 | g << 5 | (rand() & 31));
		}
	}
}

static void test_logo(void)
{
	draw(0, 0);
	CHECK(gbp_is_player_logo(picture));
	draw(-1, 0);
	CHECK(gbp_is_player_logo(picture));
	draw(0, 1);
	CHECK(gbp_is_player_logo(picture));
	draw(-4, 0); /* still fading in */
	CHECK(!gbp_is_player_logo(picture));
	draw(0, 0); /* one letter's block missing, in turn */
	for (unsigned by = 3; by < 7; by++) {
		for (unsigned bx = 0; bx < 15; bx++) {
			if (gbp_player_logo_block(bx, by) > 460)
				continue;
			draw(0, 0);
			for (unsigned i = 0; i < 256; i++)
				picture[(by * 16 + i / 16) * GBP_WIDTH + bx * 16 + i % 16] = 0x7FFF;
			CHECK(!gbp_is_player_logo(picture));
		}
	}
	draw(0, 0); /* something in an outer block */
	for (unsigned i = 0; i < 64; i++)
		picture[(150 + i / 16) * GBP_WIDTH + 200 + i % 16] = 0;
	CHECK(!gbp_is_player_logo(picture));

	for (unsigned v = 0; v < 32; v++) {
		for (unsigned i = 0; i < GBP_WIDTH * GBP_HEIGHT; i++)
			picture[i] = (uint16_t)(v * 0x421);
		CHECK(!gbp_is_player_logo(picture));
	}
	for (unsigned n = 0; n < 50; n++) {
		for (unsigned i = 0; i < GBP_WIDTH * GBP_HEIGHT; i++)
			picture[i] = (uint16_t)(rand() & 0x7FFF);
		CHECK(!gbp_is_player_logo(picture));
	}
	CHECK(gbp_player_logo_keys(0) == 0 && gbp_player_logo_keys(1) == 0 && gbp_player_logo_keys(2) == 0xF0);
	CHECK(gbp_player_logo_keys(3) == 0 && gbp_player_logo_keys(5) == 0xF0);
}

/* The game's side, from GBATEK: the reply it gives to each word. Checks the
 * words as strictly as a game could. */
static struct {
	unsigned step;
	uint32_t motor;
} game;
static const uint32_t game_expects[] = {
	0x494E, 0x494E, 0xB6B1494E, 0xB6B1544E, 0xABB1544E, 0xABB14E45, 0xB1BA4E45, 0xB1BA4F44,
	0xB0BB4F44, 0xB0BB8002, 0x10000010, 0x20000013,
};
static const uint32_t game_replies[] = {
	0x494EB6B1, 0x494EB6B1, 0x544EB6B1, 0x544EABB1, 0x4E45ABB1, 0x4E45B1BA, 0x4F44B1BA, 0x4F44B0BB,
	0x8000B0BB, 0x10000010, 0x20000013, 0x40000004,
};

static uint32_t game_reply(uint32_t word)
{
	if (game.step == 12 && word == 0x30000003)
		return 0x40000000 | game.motor;
	if (game.step < 12 && word == game_expects[game.step])
		return game_replies[game.step++];
	game.step = word == 0x494E ? 1 : 0;
	return 0x494EB6B1;
}

typedef struct {
	bool listening;
	uint64_t blocked, open; /* no word can go from the one time to the other */
	unsigned words, polls;
	uint64_t last, shortest;
} link_t;

/* Runs until `end` in passes of 150 us, replies arriving two passes later. */
static uint64_t run(gbp_rumble_t *r, link_t *l, uint64_t now, uint64_t end)
{
	uint32_t pending[2] = {0};
	bool has[2] = {0};
	for (; now < end; now += 150) {
		if (has[1])
			gbp_rumble_reply(r, now, pending[1]);
		has[1] = has[0];
		pending[1] = pending[0];
		uint32_t word;
		has[0] = false;
		if (now >= l->blocked && now < l->open) {
			gbp_rumble_blocked(r, now);
		} else if (gbp_rumble_next(r, now, &word)) {
			if (l->last && now - l->last < l->shortest)
				l->shortest = now - l->last;
			l->last = now;
			l->words++;
			l->polls += word == 0x30000003;
			if (l->listening) {
				pending[0] = game_reply(word);
				has[0] = true;
			}
		}
	}
	return now;
}

static void test_conversation(void)
{
	gbp_rumble_t r;
	link_t l = { .listening = true, .shortest = ~0ull };
	uint32_t word;
	game.motor = 0x04;
	game.step = 0;

	gbp_rumble_reset(&r);
	CHECK(!gbp_rumble_next(&r, 1000000, &word)); /* never without a logo */
	gbp_rumble_reply(&r, 1000000, 0x40000026);
	CHECK(r.motors.port[0] == GBP_MOTOR_STOP);
	gbp_rumble_blocked(&r, 1000000);
	CHECK(!gbp_rumble_next(&r, 1000000, &word));

	uint64_t t = 1000000;
	gbp_rumble_logo(&r, t);
	t = run(&r, &l, t, t + 60000);
	CHECK(r.motors.connected && r.motors.port[0] == GBP_MOTOR_STOP);
	CHECK(l.shortest >= 400);

	/* About once a frame, from now on. */
	l.words = l.polls = 0;
	t = run(&r, &l, t, t + 1000000);
	CHECK(l.words == l.polls && l.polls >= 58 && l.polls <= 60);

	game.motor = 0x26;
	t = run(&r, &l, t, t + 20000);
	CHECK(r.motors.port[0] == GBP_MOTOR_RUMBLE);
	game.motor = 0x15;
	t = run(&r, &l, t, t + 20000);
	CHECK(r.motors.port[0] == GBP_MOTOR_STOP_HARD);

	/* The game stops listening with the motor on: it must stop soon, and
	 * come back when the game does. */
	game.motor = 0x26;
	t = run(&r, &l, t, t + 20000);
	CHECK(r.motors.port[0] == GBP_MOTOR_RUMBLE);
	l.listening = false;
	t = run(&r, &l, t, t + 80000);
	CHECK(!r.motors.connected && r.motors.port[0] == GBP_MOTOR_STOP);
	t = run(&r, &l, t, t + 20000000);
	CHECK(r.active && !r.motors.connected);
	l.words = 0;
	t = run(&r, &l, t, t + 1000000); /* backed off */
	CHECK(l.words && l.words < 150);
	l.listening = true;
	t = run(&r, &l, t, t + 400000);
	CHECK(r.motors.connected && r.motors.port[0] == GBP_MOTOR_RUMBLE);

	/* Nonsense in place of an answer. */
	game.step = 0;
	t = run(&r, &l, t, t + 17500);
	CHECK(r.motors.port[0] == GBP_MOTOR_STOP);
	t = run(&r, &l, t, t + 100000);
	CHECK(r.motors.connected && r.motors.port[0] == GBP_MOTOR_RUMBLE);

	/* Power off; the logo again. */
	gbp_rumble_reset(&r);
	CHECK(r.motors.port[0] == GBP_MOTOR_STOP && !gbp_rumble_next(&r, t, &word));
	gbp_rumble_logo(&r, t);
	t = run(&r, &l, t, t + 100000);
	CHECK(r.motors.connected);
}

#define STOP GBP_MOTOR_STOP
#define ON   GBP_MOTOR_RUMBLE
#define HARD GBP_MOTOR_STOP_HARD

/* Asks the next question, after greeting the game if need be. Returns the
 * time. */
static uint64_t ask(gbp_rumble_t *r)
{
	static uint64_t t = 1000000;
	uint32_t sent = 0;
	for (unsigned i = 0; i < 1000 && sent != 0x30000003; i++) {
		t += 400;
		gbp_rumble_next(r, t, &sent);
	}
	return t;
}

/* The answer to the next question is this word. */
static void answer(int line, gbp_rumble_t *r, uint32_t word, bool connected, const gbp_motor_t port[4])
{
	gbp_rumble_reply(r, ask(r), word);

	const gbp_motors_t *m = &r->motors;
	checks++;
	if (m->connected != connected || memcmp(m->port, port, sizeof m->port)) {
		failures++;
		printf("FAIL %s:%d: %08X: connected %d, motors %d %d %d %d\n", __FILE__, line, (unsigned)word,
			m->connected, m->port[0], m->port[1], m->port[2], m->port[3]);
	}
}
#define ANSWER(...) answer(__LINE__, &r, __VA_ARGS__)

static void test_answers(void)
{
	/* In this order: a port with "no command" (3) stays as it was. */
	static const struct { uint32_t word; gbp_motor_t port[4]; } good[] = {
		/* GBATEK's three, for port 1. */
		{ 0x40000026, { ON } },
		{ 0x40000015, { HARD } },
		{ 0x40000004, { STOP } },
		/* The other ports. */
		{ 0x4000008C, { STOP, ON } },
		{ 0x40000040, { STOP, HARD } },
		{ 0x40000206, { STOP, STOP, ON } },
		{ 0x4000080C, { STOP, STOP, STOP, ON } },
		{ 0x400000AE, { ON, ON } },
		{ 0x40000AA4, { ON, ON, ON, ON } },
		/* No command for any, for port 1, and for port 1 again. */
		{ 0x40000FF4, { ON, ON, ON, ON } },
		{ 0x40000037, { ON } },
		{ 0x40000004, { STOP } },
		{ 0x400000BF, { STOP, ON } },
		/* The upper 16 data bits count for the check digit only. */
		{ 0x41234022, { ON } },
		{ 0x4FFFF08C, { STOP, ON } },
	};
	const unsigned count = sizeof good / sizeof good[0];
	static const gbp_motor_t all[4] = { ON, ON, ON, ON }, none[4];
	gbp_rumble_t r;
	gbp_rumble_logo(&r, 0);
	for (unsigned i = 0; i < count; i++)
		ANSWER(good[i].word, true, good[i].port);

	/* Any other word stops all motors, and the game is greeted again. */
	static const uint32_t bad[] = {
		0x00000000, 0xFFFFFFFF, /* nobody there */
		0x30000003, 0x50000027, /* another command, with the right check digit */
	};
	for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; i++) {
		ANSWER(0x40000AA4, true, all);
		ANSWER(bad[i], false, none);
	}
	/* A game that has started over replies to the greeting. Those words are
	 * no answers, though five of them have the right command number and check
	 * digit. */
	for (unsigned i = 0; i < 11; i++) {
		ANSWER(0x40000AA4, true, all);
		ANSWER(game_replies[i], false, none);
	}
	/* One wrong bit, anywhere in the word. */
	for (unsigned i = 0; i < count; i++)
		for (unsigned bit = 0; bit < 32; bit++)
			ANSWER(good[i].word ^ 1u << bit, false, none);
}

/* The link is blocked for a while, from any moment on: in the greeting, the
 * pause after it, or between two questions. */
static void test_blocked(void)
{
	static const uint32_t lengths[] = { 150, 300, 5000, 29000, 50000, 1000000 };
	for (unsigned i = 0; i < sizeof lengths / sizeof lengths[0]; i++) {
		unsigned stuck = 0, lost = 0, repeated = 0;
		for (unsigned at = 0; at < 45000; at += 150) {
			uint64_t t = 1000000;
			gbp_rumble_t r;
			link_t l = { .listening = true, .blocked = t + at, .open = t + at + lengths[i] };
			game.motor = 0x26;
			game.step = 0;
			gbp_rumble_logo(&r, t);
			if (lengths[i] < 30000) {
				/* Too short to matter: every word goes once, if a little late. */
				t = run(&r, &l, t, l.open + 25000);
				repeated += l.words - l.polls != 12;
			} else {
				/* The motors stop, and the game is greeted again. If it has
				 * had one word only, it takes the new first word for the
				 * second, and needs one more greeting: hence 50 ms. */
				t = run(&r, &l, t, l.blocked + 50000);
				stuck += r.motors.connected || r.motors.port[0] != GBP_MOTOR_STOP;
				t = run(&r, &l, t, l.open + 50000);
			}
			lost += !r.motors.connected || r.motors.port[0] != GBP_MOTOR_RUMBLE;
		}
		if (stuck || lost || repeated)
			printf("blocked for %u us, from 300 moments: %u times not stopped, %u times no rumble after, %u times greeted again\n",
				(unsigned)lengths[i], stuck, lost, repeated);
		CHECK(!stuck);
		CHECK(!lost);
		CHECK(!repeated);
	}
}

/* Whatever comes and goes on the link, no motor may stay on. */
static void test_nothing_sticks(void)
{
	static const gbp_motor_t none[4];
	gbp_rumble_t r;

	/* Blocked right after a question, whose answer starts all motors, at any
	 * time from then on. */
	unsigned stuck = 0;
	for (unsigned late = 150; late < 100000; late += 150) {
		gbp_rumble_logo(&r, 0);
		uint64_t asked = ask(&r);
		for (unsigned us = 150; us < 150000; us += 150) {
			gbp_rumble_blocked(&r, asked + us);
			if (us == late)
				gbp_rumble_reply(&r, asked + us, 0x40000AA4);
			if (us > 50000 && memcmp(r.motors.port, none, sizeof none)) {
				stuck++;
				break;
			}
		}
	}
	if (stuck)
		printf("%u of 666 late answers left a motor on\n", stuck);
	CHECK(!stuck);

	/* The game stops answering, and the link opens for just one pass now and
	 * then. A question may go 47 ms after the one before, not later, and the
	 * motors stop when a fourth would go. */
	stuck = 0;
	for (unsigned gap = 150; gap < 100000; gap += 150) {
		gbp_rumble_logo(&r, 0);
		uint64_t asked = ask(&r);
		gbp_rumble_reply(&r, asked, 0x40000AA4);
		for (unsigned us = 150; us < 190000; us += 150) {
			uint32_t word;
			if (us % gap)
				gbp_rumble_blocked(&r, asked + us);
			else
				gbp_rumble_next(&r, asked + us, &word);
		}
		stuck += memcmp(r.motors.port, none, sizeof none) != 0;
	}
	if (stuck)
		printf("a silent game left the motors on with %u of 666 gaps\n", stuck);
	CHECK(!stuck);
}

int main(void)
{
	test_logo();
	test_conversation();
	test_answers();
	test_blocked();
	test_nothing_sticks();
	printf("rumble: %u checks, %u failures\n", checks, failures);
	return failures != 0;
}
