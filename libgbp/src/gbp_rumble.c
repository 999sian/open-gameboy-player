/*
 * libgbp: Game Boy Player logo detection and the rumble conversation (see
 * gbp_rumble.h).
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#include <string.h>
#include "gbp/gbp_regs.h"
#include "gbp/gbp_rumble.h"

/* ---- The logo --------------------------------------------------------- */

#define BLOCK      16
#define COLUMNS    (GBP_WIDTH / BLOCK)
#define ROWS       (GBP_HEIGHT / BLOCK)
#define FIRST_ROW  3      /* the lettering is in rows 3 to 6 */
#define LAST_ROW   6
#define WHITE      496u   /* the background: 31 * 16 */
#define TOLERANCE  24u    /* about 5% */

/* Mean green of each block, times 16. */
static const uint16_t lettering[LAST_ROW - FIRST_ROW + 1][COLUMNS] = {
	{ 496, 496, 462, 318, 375, 398, 376, 339, 392, 355, 353, 381, 410, 496, 496 },
	{ 496, 496, 300, 313, 107, 166, 120, 203, 304, 206, 302, 136, 452, 496, 496 },
	{ 496, 496, 394, 254, 386, 410, 312, 317, 344, 318, 330, 323, 443, 496, 496 },
	{ 496, 496, 465, 496, 432, 469, 398, 493, 463, 440, 459, 451, 467, 496, 496 },
};

unsigned gbp_player_logo_block(unsigned bx, unsigned by)
{
	return by >= FIRST_ROW && by <= LAST_ROW ? lettering[by - FIRST_ROW][bx] : WHITE;
}

bool gbp_is_player_logo(const uint16_t *pixels)
{
	/* From the middle of the densest row, so most pictures fail at once. */
	const unsigned count = COLUMNS * ROWS, start = 4 * COLUMNS + 4;
	for (unsigned i = 0; i < count; i++) {
		unsigned block = (start + i) % count, bx = block % COLUMNS, by = block / COLUMNS;
		const uint16_t *row = pixels + by * BLOCK * GBP_WIDTH + bx * BLOCK;
		unsigned sum = 0;
		for (unsigned y = 0; y < BLOCK; y++, row += GBP_WIDTH)
			for (unsigned x = 0; x < BLOCK; x++)
				sum += row[x] >> 5 & 31;
		unsigned mean = sum / BLOCK, want = gbp_player_logo_block(bx, by);
		if (mean + TOLERANCE < want || mean > want + TOLERANCE)
			return false;
	}
	return true;
}

uint16_t gbp_player_logo_keys(uint32_t n)
{
	return n % 3 == 2 ? GBP_KEY_RIGHT | GBP_KEY_LEFT | GBP_KEY_UP | GBP_KEY_DOWN : 0;
}

/* ---- The conversation ------------------------------------------------- */

/* "NINTENDO", two letters at a time, each with the complement of the pair
 * before it; then three set-up words. */
static const uint32_t greeting[] = {
	0x0000494Eu, 0x0000494Eu, 0xB6B1494Eu, 0xB6B1544Eu, 0xABB1544Eu, 0xABB14E45u,
	0xB1BA4E45u, 0xB1BA4F44u, 0xB0BB4F44u, 0xB0BB8002u, 0x10000010u, 0x20000013u,
};
#define GREETING_WORDS  (sizeof greeting / sizeof greeting[0])

#define WORD_GAP_US     400
#define POLL_US         16742     /* once a GBA frame */
#define MISSED_MAX      3
/* A game that isn't listening (it may take a while after the logo) is asked
 * again at once at first, then ten times a second. */
#define EAGER_ATTEMPTS  120
#define RETRY_US        100000
/* How late a blocked link may make a word before the conversation is given up.
 * Not at once: CONTROL 0x40 might come and go while words are under way, and
 * GBI only skips the passes in which it is set. With a question every 16.7 ms,
 * a lasting block then stops the motors within 50 ms. */
#define BLOCKED_US      30000

void gbp_rumble_reset(gbp_rumble_t *r)
{
	memset(r, 0, sizeof *r);
}

void gbp_rumble_logo(gbp_rumble_t *r, uint64_t now_us)
{
	gbp_rumble_reset(r);
	r->active = true;
	r->next = now_us;
}

void gbp_rumble_blocked(gbp_rumble_t *r, uint64_t now_us)
{
	if (now_us < r->next + BLOCKED_US)
		return;
	bool active = r->active;
	gbp_rumble_reset(r);
	r->active = active;
}

static void greet_again(gbp_rumble_t *r, uint64_t now_us)
{
	memset(&r->motors, 0, sizeof r->motors);
	r->waiting = false;
	r->step = r->missed = 0;
	if (r->failures < EAGER_ATTEMPTS)
		r->failures++;
	r->next = now_us + (r->failures < EAGER_ATTEMPTS ? WORD_GAP_US : RETRY_US);
}

bool gbp_rumble_next(gbp_rumble_t *r, uint64_t now_us, uint32_t *word)
{
	if (!r->active || now_us < r->next)
		return false;

	if (r->step < GREETING_WORDS) {
		*word = greeting[r->step++];
		r->next = now_us + (r->step < GREETING_WORDS ? WORD_GAP_US : POLL_US);
		return true;
	}

	if (r->waiting && ++r->missed >= MISSED_MAX) {
		greet_again(r, now_us);
		return false;
	}
	*word = GBP_RUMBLE_POLL;
	r->waiting = true;
	r->next = now_us + POLL_US;
	return true;
}

static bool is_motor_reply(uint32_t word)
{
	/* A game that is still being greeted, or has started over, replies with
	 * two of the greeting's letters in the upper half. [GBATEK] Most of those
	 * words pass the test below: 494EB6B1 would shake ports 2 and 3, and the
	 * game would never be greeted. */
	for (unsigned i = 0; i < GREETING_WORDS; i++)
		if (word >> 16 == (greeting[i] & 0xFFFF))
			return false;

	uint32_t digits = word ^ word >> 16;
	digits ^= digits >> 8;
	digits ^= digits >> 4;
	return word >> 28 == GBP_RUMBLE_REPLY && !(digits & 0xF);
}

void gbp_rumble_reply(gbp_rumble_t *r, uint64_t now_us, uint32_t word)
{
	/* The replies to the greeting don't matter. */
	if (!r->active || !r->waiting)
		return;
	if (!is_motor_reply(word)) {
		greet_again(r, now_us);
		return;
	}
	for (unsigned i = 0; i < GBP_MOTOR_PORTS; i++) {
		switch (GBP_RUMBLE_MOTOR(word, i)) {
			case GBP_RUMBLE_MOTOR_STOP: r->motors.port[i] = GBP_MOTOR_STOP;      break;
			case GBP_RUMBLE_MOTOR_HARD: r->motors.port[i] = GBP_MOTOR_STOP_HARD; break;
			case GBP_RUMBLE_MOTOR_ON:   r->motors.port[i] = GBP_MOTOR_RUMBLE;    break;
			case GBP_RUMBLE_MOTOR_KEEP: break;
		}
	}
	r->waiting = false;
	r->motors.connected = true;
	r->missed = 0;
	r->failures = 0;
}
