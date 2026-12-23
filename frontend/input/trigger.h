/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */
#ifndef GCFRONTEND_TRIGGER_H
#define GCFRONTEND_TRIGGER_H
#include <stdbool.h>
#include <stdint.h>

/* A GameCube trigger is an analog part with a digital click at the end.
 * Adapters such as BlueRetro (by default since 25.x) send a Bluetooth
 * pad's trigger as the analog part only, so a trigger pressed past half
 * way counts as L or R too. A real pad clicks near full travel, so
 * nothing changes for it. On the DK Bongos the trigger values are the
 * microphone, not buttons. */
#define TRIGGER_PRESS 128

static inline uint16_t InputTriggerButtons(uint16_t held, uint8_t l, uint8_t r, bool barrel)
{
	if (barrel)
		return held;
	if (l >= TRIGGER_PRESS) held |= PAD_TRIGGER_L;
	if (r >= TRIGGER_PRESS) held |= PAD_TRIGGER_R;
	return held;
}
#endif
