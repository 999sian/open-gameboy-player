/*
 * Copyright (c) 2026 Open GameBoy Player contributors.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

/* Host test: analog triggers count as L / R (BlueRetro and other adapters
 * that send only the analog part of a Bluetooth pad's trigger). */
#include <stdio.h>
#include <stdint.h>
#define PAD_TRIGGER_L 0x0040
#define PAD_TRIGGER_R 0x0020
#define PAD_BUTTON_A  0x0100
#include "trigger.h"

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

int main(void)
{
	/* Resting triggers add nothing. */
	CHECK(InputTriggerButtons(PAD_BUTTON_A, 0, 0, false) == PAD_BUTTON_A);
	/* A light touch doesn't press. */
	CHECK(InputTriggerButtons(0, TRIGGER_PRESS - 1, TRIGGER_PRESS - 1, false) == 0);
	/* Past the threshold, analog-only triggers press L and R. */
	CHECK(InputTriggerButtons(0, TRIGGER_PRESS, 0, false) == PAD_TRIGGER_L);
	CHECK(InputTriggerButtons(0, 0, 255, false) == PAD_TRIGGER_R);
	CHECK(InputTriggerButtons(PAD_BUTTON_A, 255, 255, false) == (PAD_BUTTON_A | PAD_TRIGGER_L | PAD_TRIGGER_R));
	/* The digital click still counts with no analog value. */
	CHECK(InputTriggerButtons(PAD_TRIGGER_L, 0, 0, false) == PAD_TRIGGER_L);
	/* DK Bongos: the trigger values are the microphone, not buttons. */
	CHECK(InputTriggerButtons(0, 255, 255, true) == 0);
	if (failures)
		return 1;
	printf("trigger: all passed\n");
	return 0;
}
