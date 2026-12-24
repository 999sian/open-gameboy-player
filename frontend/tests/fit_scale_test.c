/*
 * Copyright (c) 2026 Open GameBoy Player contributors.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

/* Host test: a whole-number scale never cuts the picture off. In v0.2.0,
 * 3x with 240 lines showed only the middle third of the picture. */
#include <stdio.h>
#include <stdbool.h>
#include "fit_scale.h"

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

/* As frontend.c works it out: dots across per line of height, square on
 * screen. The screen is 480 units high, and 640 or 854 wide. */
static unsigned fit(unsigned want, unsigned w, unsigned h, unsigned lines, unsigned dots, bool wide)
{
	return FitWholeScale(want, w, h, lines, dots, 480.f * dots / ((float)lines * (wide ? 854 : 640)));
}

int main(void)
{
	/* 240p: one line per pixel is all that fits. */
	CHECK(fit(3, 240, 160, 240, 640, true) == 1);
	CHECK(fit(2, 240, 160, 240, 640, true) == 1);
	CHECK(fit(3, 240, 160, 240, 640, false) == 1);
	CHECK(fit(3, 160, 144, 240, 640, false) == 1);
	/* 480p on a 16:9 screen: all of 3x, and no more. */
	CHECK(fit(3, 240, 160, 480, 640, true) == 3);
	CHECK(fit(5, 240, 160, 480, 640, true) == 3);
	CHECK(fit(2, 240, 160, 480, 640, true) == 2);
	/* On a 4:3 screen 3x is too wide for the GBA, not for the Game Boy. */
	CHECK(fit(3, 240, 160, 480, 640, false) == 2);
	CHECK(fit(3, 160, 144, 480, 640, false) == 3);
	/* 288p, and a Super Game Boy border. */
	CHECK(fit(3, 160, 144, 288, 640, false) == 2);
	CHECK(fit(3, 256, 224, 480, 640, false) == 2);
	/* The width is per line, however many dots a line has. */
	CHECK(fit(3, 240, 160, 480, 1440, true) == 3);
	CHECK(fit(3, 240, 160, 480, 1440, false) == 2);
	/* The border setting leaves 8/9 of the lines. */
	CHECK(FitWholeScale(3, 240, 160, 480 * 8 / 9, 640, 640.f / 854) == 2);
	/* Never nothing. */
	CHECK(fit(1, 240, 160, 240, 640, false) == 1);
	CHECK(fit(3, 256, 224, 200, 640, false) == 1);
	CHECK(fit(0, 240, 160, 480, 640, true) == 1);
	CHECK(fit(3, 0, 0, 480, 640, true) == 1);
	if (failures)
		return 1;
	printf("fit_scale: all passed\n");
	return 0;
}
