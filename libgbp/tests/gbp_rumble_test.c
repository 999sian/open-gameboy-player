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
		if (gbp_rumble_next(r, now, &word)) {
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
	CHECK(r.motor == GBP_MOTOR_STOP);

	uint64_t t = 1000000;
	gbp_rumble_logo(&r, t);
	t = run(&r, &l, t, t + 60000);
	CHECK(r.connected && r.motor == GBP_MOTOR_STOP);
	CHECK(l.shortest >= 400);

	/* About once a frame, from now on. */
	l.words = l.polls = 0;
	t = run(&r, &l, t, t + 1000000);
	CHECK(l.words == l.polls && l.polls >= 58 && l.polls <= 60);

	game.motor = 0x26;
	t = run(&r, &l, t, t + 20000);
	CHECK(r.motor == GBP_MOTOR_RUMBLE);
	game.motor = 0x15;
	t = run(&r, &l, t, t + 20000);
	CHECK(r.motor == GBP_MOTOR_STOP_HARD);

	/* The game stops listening with the motor on: it must stop soon, and
	 * come back when the game does. */
	game.motor = 0x26;
	t = run(&r, &l, t, t + 20000);
	CHECK(r.motor == GBP_MOTOR_RUMBLE);
	l.listening = false;
	t = run(&r, &l, t, t + 80000);
	CHECK(!r.connected && r.motor == GBP_MOTOR_STOP);
	t = run(&r, &l, t, t + 20000000);
	CHECK(r.active && !r.connected);
	l.words = 0;
	t = run(&r, &l, t, t + 1000000); /* backed off */
	CHECK(l.words && l.words < 150);
	l.listening = true;
	t = run(&r, &l, t, t + 400000);
	CHECK(r.connected && r.motor == GBP_MOTOR_RUMBLE);

	/* Nonsense in place of an answer. */
	game.step = 0;
	t = run(&r, &l, t, t + 17500);
	CHECK(r.motor == GBP_MOTOR_STOP);
	t = run(&r, &l, t, t + 100000);
	CHECK(r.connected && r.motor == GBP_MOTOR_RUMBLE);

	/* Power off; the logo again. */
	gbp_rumble_reset(&r);
	CHECK(r.motor == GBP_MOTOR_STOP && !gbp_rumble_next(&r, t, &word));
	gbp_rumble_logo(&r, t);
	t = run(&r, &l, t, t + 100000);
	CHECK(r.connected);
}

int main(void)
{
	test_logo();
	test_conversation();
	printf("rumble: %u checks, %u failures\n", checks, failures);
	return failures != 0;
}
