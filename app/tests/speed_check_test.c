/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

/* Host test: the speed check blames the cartridge for repeated pictures and
 * the GameCube for lost or late ones, and never one for the other. */
#include <stdio.h>
#include <string.h>
#include "speed_check.h"

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

static char cart[SPEED_TEXT], cube[SPEED_TEXT];

static void says(int line, const speed_check_t *s, const char *want_cart, const char *want_cube)
{
	SpeedCheckText(s, cart, cube);
	if (strcmp(cart, want_cart) || strcmp(cube, want_cube)) {
		printf("FAIL line %d: \"%s\", \"%s\"\n", line, cart, cube);
		failures++;
	}
}
#define SAYS(want_cart, want_cube) says(__LINE__, &s, want_cart, want_cube)

/* The faults cover ten full seconds and the one still running. */
static void blames(int line, const speed_check_t *s, int l0, int l1, int g0, int g1)
{
	int lost = -1, gone = -1;
	SpeedCheckText(s, cart, cube);
	if (strcmp(cart, "Cartridge 60/60") || sscanf(cube, "GameCube lost %d, sound gaps %d", &lost, &gone) != 2 ||
	    lost < l0 || lost > l1 || gone < g0 || gone > g1) {
		printf("FAIL line %d: \"%s\", \"%s\"\n", line, cart, cube);
		failures++;
	}
}
#define BLAMES(l0, l1, g0, g1) blames(__LINE__, &s, l0, l1, g0, g1)

#define PICTURE_US 16742.706 /* 280896 cycles at 16.777216 MHz */

/* The GBA's own clock and the running totals, going on from one part of the
 * test to the next. */
static speed_check_t s;
static double now_us = 5e6;
static unsigned picture, captured, missed = 40, gaps = 5;

/* Seconds of play. The game makes fps new pictures a second. The player
 * draws once per `every` pictures, from the newest or (all) each of them,
 * and the sound breaks once per gap_each pictures. */
static void play(unsigned seconds, unsigned fps, unsigned every, bool all, unsigned gap_each)
{
	for (unsigned i = 1; i <= seconds * 60; i++, picture++) {
		now_us += PICTURE_US;
		captured++;
		uint32_t shown = picture * fps / 60;
		if (all || i % every == 0)
			SpeedCheckPicture(&s, shown * 0x9E3779B9u + 1, captured, (uint64_t)now_us, false);
		if (gap_each && i % gap_each == 0)
			gaps++;
		if (i % every == 0) {
			missed += every - 1;
			SpeedCheckDrawn(&s, every, 100, missed, gaps);
		}
	}
}

static uint16_t frame[240 * 160];

static uint32_t block_at(unsigned x, unsigned size, uint16_t colour)
{
	for (unsigned i = 0; i < 240 * 160; i++)
		frame[i] = 0x1111;
	for (unsigned y = 64; y < 64 + size; y++)
		for (unsigned i = 0; i < size; i++)
			frame[y * 240 + x + i] = colour;
	return SpeedCheckHash(frame, 240 * 160);
}

int main(void)
{
	/* Nothing to say before a whole second has been counted. */
	SAYS("Cartridge: measuring", "");
	play(3, 60, 1, false, 0);
	SAYS("Cartridge 60/60", "GameCube OK");

	/* The game slows down; the player shows all there is. */
	play(3, 30, 1, false, 0);
	SAYS("Cartridge 30/60", "GameCube OK");
	play(3, 45, 1, false, 0);
	SAYS("Cartridge 45/60", "GameCube OK");
	play(3, 0, 1, false, 0);
	SAYS("Cartridge 0/60", "GameCube OK");

	/* The player only manages every other refresh: half the pictures are
	 * lost, counted once each, and the cartridge isn't blamed. */
	play(12, 60, 2, false, 0);
	BLAMES(300, 330, 0, 0);
	/* It goes away ten good seconds later. */
	play(9, 60, 1, false, 0);
	BLAMES(30, 60, 0, 0);
	play(2, 60, 1, false, 0);
	SAYS("Cartridge 60/60", "GameCube OK");

	/* Interpolation uses every picture, but the draws are just as late. */
	play(12, 60, 2, true, 0);
	BLAMES(300, 330, 0, 0);
	play(11, 60, 1, false, 0);

	/* One slow draw: the refresh is missed first, and the next draw then
	 * finds two pictures waiting. One fault, not two. */
	missed++;
	SpeedCheckDrawn(&s, 0, 100, missed, gaps);
	now_us += PICTURE_US;
	picture++;
	captured++;
	play(5, 60, 1, false, 0);
	SAYS("Cartridge 60/60", "GameCube lost 1, sound gaps 0");
	play(11, 60, 1, false, 0);

	/* The sound breaks once a second, then stops doing so. */
	play(12, 60, 1, false, 60);
	BLAMES(0, 0, 10, 11);
	play(11, 60, 1, false, 0);
	SAYS("Cartridge 60/60", "GameCube OK");
	/* The sound's count starts at 0 again when it is stopped. */
	gaps = 0;
	play(2, 60, 1, false, 0);
	SAYS("Cartridge 60/60", "GameCube OK");

	/* Power off for two seconds: nobody's fault, so start over. */
	now_us += 2e6;
	gaps += 3;
	play(3, 60, 1, false, 0);
	SAYS("Cartridge 60/60", "GameCube OK");

	/* A 59.94 Hz display: one refresh in 280 has nothing new to show, and
	 * nothing is lost. */
	s = (speed_check_t){0};
	double start = now_us, refresh = now_us;
	unsigned taken = 0;
	for (unsigned i = 0; i < 60 * 30; i++) {
		refresh += 1e6 / (60000. / 1001.);
		unsigned have = (unsigned)((refresh - start) / PICTURE_US), came = have - taken;
		if (came) {
			CHECK(came == 1);
			SpeedCheckPicture(&s, have * 77 + 1, have, (uint64_t)(start + have * PICTURE_US), false);
			taken = have;
		}
		SpeedCheckDrawn(&s, came, 100, missed, gaps);
	}
	now_us = refresh;
	captured = taken;
	SAYS("Cartridge 60/60", "GameCube OK");

	/* A 50 Hz display can't show 60 pictures a second. The ones passed over
	 * arrived, and no refresh was missed: the GameCube did its part. */
	for (unsigned i = 0; i < 50 * 15; i++) {
		now_us += 20000.;
		unsigned have = (unsigned)((now_us - start) / PICTURE_US);
		SpeedCheckPicture(&s, have * 77 + 1, have, (uint64_t)(start + have * PICTURE_US), false);
		SpeedCheckDrawn(&s, have - captured, 100, missed, gaps);
		captured = have;
	}
	SAYS("Cartridge 60/60", "GameCube OK");

	/* Pictures and draws that take turns at being first: one picture is shown
	 * twice and the next passed over, though the TV has time for both. Each
	 * pair is a fault, unless the draws blend the pictures. */
	for (int blend = 1; blend >= 0; blend--) {
		s = (speed_check_t){0};
		play(2, 60, 1, false, 0);
		for (unsigned i = 0; i < 4; i++) {
			SpeedCheckDrawn(&s, blend ? -1 : 0, 100, missed, gaps);
			now_us += 2 * PICTURE_US;
			picture += 2;
			captured += 2;
			SpeedCheckPicture(&s, picture * 77 + 1, captured, (uint64_t)now_us, false);
			SpeedCheckDrawn(&s, blend ? -1 : 2, 100, missed, gaps);
			play(1, 60, 1, false, 0);
		}
		if (blend)
			SAYS("Cartridge 60/60", "GameCube OK");
		else
			SAYS("Cartridge 60/60", "GameCube lost 4, sound gaps 0");
	}
	play(11, 60, 1, false, 0);
	SAYS("Cartridge 60/60", "GameCube OK");

	/* The jitter: the most in ten seconds. A draw after a missed refresh
	 * starts whenever the last one was finished, which isn't jitter. */
	char line[SPEED_TEXT];
	s = (speed_check_t){0};
	play(2, 60, 1, false, 0);
	SpeedCheckJitter(&s, 3000, line, sizeof line);
	CHECK(!strcmp(line, "Jitter 0.00 + 0.10 of 3.00 ms"));
	now_us += PICTURE_US + 1230.;
	SpeedCheckPicture(&s, 5, ++captured, (uint64_t)now_us, false);
	SpeedCheckDrawn(&s, 1, 870, missed, gaps);
	SpeedCheckDrawn(&s, 1, 9000, ++missed, gaps);
	now_us -= 1230.;
	play(8, 60, 1, false, 0);
	SpeedCheckJitter(&s, 3000, line, sizeof line);
	CHECK(!strcmp(line, "Jitter 1.23 + 0.87 of 3.00 ms"));
	play(4, 60, 1, false, 0);
	SpeedCheckJitter(&s, 3000, line, sizeof line);
	CHECK(!strcmp(line, "Jitter 0.00 + 0.10 of 3.00 ms"));
	/* Whatever comes, it fits. */
	SpeedCheckDrawn(&s, 1, 4000000000u, missed, gaps);
	SpeedCheckJitter(&s, 3000, line, sizeof line);
	CHECK(!strcmp(line, "Jitter 0.00 + 65.53 of 3.00 ms"));
	s = (speed_check_t){0};

	/* A picture more than half a picture late, and the next one on time:
	 * the faults counted before are still there, and the game isn't slower. */
	play(2, 60, 1, false, 0);
	SpeedCheckDrawn(&s, 1, 100, missed += 2, gaps);
	play(2, 60, 1, false, 0);
	SAYS("Cartridge 60/60", "GameCube lost 2, sound gaps 0");
	for (int i = 0; i < 2; i++) {
		now_us += i ? PICTURE_US - 9000. : PICTURE_US + 9000.;
		SpeedCheckPicture(&s, ++picture * 77 + 1, ++captured, (uint64_t)now_us, false);
		SpeedCheckDrawn(&s, 1, 100, missed, gaps);
	}
	play(2, 60, 1, false, 0);
	BLAMES(2, 3, 0, 0);
	s = (speed_check_t){0};

	/* In Game Boy mode the pictures may stop while the game has switched its
	 * screen off, and come at other moments after it: start over then. A
	 * GBA's never do, so there it is a fault. */
	for (int gb = 0; gb < 2; gb++)
		for (int tenths = 3; tenths <= 40; tenths++) {
			s = (speed_check_t){0};
			play(3, 60, 1, false, 0);
			now_us += PICTURE_US * (1 + tenths / 10.);
			SpeedCheckPicture(&s, ++picture * 77 + 1, ++captured, (uint64_t)now_us, gb);
			SpeedCheckDrawn(&s, 1, 100, missed, gaps);
			if (gb)
				SAYS("Cartridge: measuring", "");
			else if (tenths > 5)
				BLAMES(1, 4, 0, 0);
			play(2, 60, 1, false, 0);
			if (gb)
				SAYS("Cartridge 60/60", "GameCube OK");
		}
	/* Its ordinary jitter doesn't. */
	s = (speed_check_t){0};
	for (unsigned i = 0; i < 180; i++) {
		now_us += PICTURE_US;
		SpeedCheckPicture(&s, ++picture * 77 + 1, ++captured, (uint64_t)now_us + (i % 2 ? 1500 : 0), true);
		SpeedCheckDrawn(&s, 1, 100, missed, gaps);
	}
	SAYS("Cartridge 60/60", "GameCube OK");
	s = (speed_check_t){0};

	/* Pictures the capture never delivered are the GameCube's fault too. */
	play(11, 60, 1, false, 0);
	for (unsigned i = 0; i < 3; i++) {
		now_us += PICTURE_US;
		picture++;
		play(1, 60, 1, false, 0);
	}
	SAYS("Cartridge 60/60", "GameCube lost 3, sound gaps 0");

	/* The longest text fits a 4:3 screen: 40 columns, the first 2 or 3 of
	 * them margin. */
	play(12, 60, 2, false, 6);
	BLAMES(300, 330, 100, 110);
	CHECK(strlen(cube) <= 35);

	/* A sprite moving over a flat background changes the hash, however far
	 * it goes and whichever bits its colour differs in. The capture's own
	 * checksums are plain sums and miss this. */
	static const uint16_t colours[] = { 0x1112, 0x5111, 0x7FFF, 0x0000, 0x1113, 0x3111 };
	for (unsigned c = 0; c < sizeof colours / sizeof colours[0]; c++)
		for (unsigned size = 1; size <= 8; size += 7)
			for (unsigned from = 16; from < 18; from++) { /* either half of a word */
				uint32_t before = block_at(from, size, colours[c]);
				CHECK(block_at(from, size, colours[c]) == before);
				for (unsigned x = 18; x <= 232; x++)
					CHECK(block_at(x, size, colours[c]) != before);
			}

	if (failures) {
		printf("speed check: %d failures\n", failures);
		return 1;
	}
	puts("speed check: all passed");
	return 0;
}
