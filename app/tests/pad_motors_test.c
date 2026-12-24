/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

/* Host test: the right pads shake, none is left shaking, and a pad is only
 * told something when it is new. */
#include <stdio.h>
#include <string.h>
#include "pad_motors.h"

#define STOP GBP_MOTOR_STOP
#define ON   GBP_MOTOR_RUMBLE
#define HARD GBP_MOTOR_STOP_HARD

/* The pads told something. */
#define P1 1u
#define P2 2u
#define P3 4u
#define P4 8u

/* One after the other, as frames follow each other. */
static const struct {
	const char *what;
	gbp_motor_t game[GBP_MOTOR_PORTS];
	unsigned last_used;
	gbp_motor_t pads[GBP_MOTOR_PORTS];
	unsigned told;
} steps[] = {
	{ "nothing yet",                         { STOP },           0, { STOP },                 0 },
	/* The known games: port 1 only. */
	{ "port 1's goes to the pad used last",  { ON },             0, { ON },                   P1 },
	{ "it is told once",                     { ON },             0, { ON },                   0 },
	{ "another pad is used: the old one stops", { ON },          2, { STOP, STOP, ON },       P1 | P3 },
	{ "hard stop",                           { HARD },           2, { STOP, STOP, HARD },     P3 },
	{ "stop",                                { STOP },           2, { STOP },                 P3 },
	{ "another pad is used, motor off",      { STOP },           1, { STOP },                 0 },
	{ "player 2 feels port 1's",             { ON },             1, { STOP, ON },             P2 },
	{ "the menu opens",                      { STOP },           1, { STOP },                 P2 },
	/* A game that knows all four, whichever pad was used last. */
	{ "port 2's goes to pad 2",              { STOP, ON },       0, { STOP, ON },             P2 },
	{ "another pad is used: no change",      { STOP, ON },       3, { STOP, ON },             0 },
	{ "ports 1 and 2",                       { ON, ON },         3, { ON, ON },               P1 },
	{ "port 3 alone",                        { STOP, STOP, ON }, 0, { STOP, STOP, ON },       P1 | P2 | P3 },
	{ "port 4 alone",                        { STOP, STOP, STOP, ON }, 0, { STOP, STOP, STOP, ON }, P3 | P4 },
	{ "all four",                            { ON, ON, ON, ON }, 0, { ON, ON, ON, ON },       P1 | P2 | P3 },
	{ "a hard stop is a command too",        { ON, HARD },       1, { ON, HARD },             P2 | P3 | P4 },
	{ "port 1's only again",                 { ON },             1, { STOP, ON },             P1 | P2 },
	{ "all four again",                      { ON, ON, ON, ON }, 1, { ON, ON, ON, ON },       P1 | P3 | P4 },
	{ "the session ends",                    { STOP },           1, { STOP },                 P1 | P2 | P3 | P4 },
	{ "and stays that way",                  { STOP },           0, { STOP },                 0 },
};

int main(void)
{
	int failures = 0;
	gbp_motor_t last[GBP_MOTOR_PORTS] = {0}, pads[GBP_MOTOR_PORTS] = {0};
	for (unsigned i = 0; i < sizeof steps / sizeof steps[0]; i++) {
		gbp_motors_t game = { .connected = true };
		memcpy(game.port, steps[i].game, sizeof game.port);
		unsigned told = PadMotors(last, &game, steps[i].last_used);
		for (unsigned p = 0; p < GBP_MOTOR_PORTS; p++)
			if (told & 1u << p)
				pads[p] = last[p];
		if (told != steps[i].told || memcmp(pads, steps[i].pads, sizeof pads)) {
			printf("FAIL %s: pads %d %d %d %d, told %X\n", steps[i].what, pads[0], pads[1], pads[2], pads[3], told);
			failures++;
		}
	}
	if (failures) {
		printf("pad motors: %d failures\n", failures);
		return 1;
	}
	puts("pad motors: all passed");
	return 0;
}
