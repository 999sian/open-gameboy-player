/*
 * Copyright (c) 2026 Open GameBoy Player contributors.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

/* Host test: every colour profile gives a picture, whenever it is set. Up to
 * v0.2.0, starting with the profile Off gave a black picture (contrast 0)
 * and a white menu (gamma 0), as the defaults it stands for were only
 * recorded later. */
#include <stdio.h>
#include "profile.h"
#include "state.h"
#include "tables.h"

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d, profile %d after %d: %s\n", \
	__LINE__, now, before, #c); failures++; } } while (0)

static void check(int now, int before)
{
	/* The display copy has these three gammas. */
	CHECK(state.output_gamma > .99f && state.output_gamma < 2.21f);
	for (int i = 0; i < 3; i++) {
		CHECK(state.input_gamma[i] >= 1.f);
		CHECK(state.contrast[i] > .5f && state.contrast[i] < 1.5f);
		CHECK(state.brightness[i] >= 0.f && state.brightness[i] < .5f);
	}
	if (now == COLOUR_PROFILE_OFF) {
		/* No matrix and a pure 2.2 gamma, both ways. */
		CHECK(state.input_matrix == MATRIX_IDENTITY);
		CHECK(state.input_trc == TRC_GAMMA22);
		CHECK(state.input_gamma[0] == 2.2f && state.output_gamma == 2.2f);
		CHECK(state.contrast[0] == 1.f && state.brightness[0] == 0.f && state.input_alpha[0] == 0.f);
	}
}

int main(void)
{
	/* First thing at start-up, as Open GameBoy Player does. */
	ProfileSet(COLOUR_PROFILE_OFF, INTENT_PERCEPTUAL, CSPACE_YCC601);
	check(COLOUR_PROFILE_OFF, -1);

	/* Then from each to each, as in the menu. */
	for (int before = 0; before < COLOUR_PROFILE_COUNT; before++)
		for (int now = 0; now < COLOUR_PROFILE_COUNT; now++) {
			ProfileSet(before, INTENT_PERCEPTUAL, CSPACE_YCC601);
			ProfileSet(now, INTENT_PERCEPTUAL, CSPACE_YCC601);
			check(now, before);
		}

	/* BT.709 is only right without a gamma, so Off, which has one, is made
	 * as sRGB there. Nothing else depends on the colour space. */
	for (int space = 0; space < CSPACE_COUNT; space++)
		for (int now = 0, before = space; now < COLOUR_PROFILE_COUNT; now++) {
			int same_as = now == COLOUR_PROFILE_OFF && space == CSPACE_YCC709 ? COLOUR_PROFILE_SRGB : now;
			ProfileSet(same_as, INTENT_PERCEPTUAL, CSPACE_YCC601);
			CHECK(!ProfileSet(now, INTENT_PERCEPTUAL, space));
			if (now == COLOUR_PROFILE_OFF)
				CHECK(state.output_gamma == (space == CSPACE_YCC709 ? 1.f : 2.2f));
		}

	if (failures) {
		printf("profile: %d failures\n", failures);
		return 1;
	}
	printf("profile: all passed\n");
	return 0;
}
