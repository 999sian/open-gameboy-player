/*
 * libgcfrontend: GBI's --delay-reset (gbi-notes/10 §3.E). After a reset
 * press the system stays off (the Game Boy Player's GBA powered down, or
 * the emulated Game Boy held in reset) for at least N displayed frames,
 * and for as long as the button is held. GBI's Speedrunning Edition holds
 * 73 frames, about 1.22 s at 59.73 Hz: the official Start-up Disc's
 * reset-to-power-on time, so runs timed from reset compare with it.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#ifndef GCF_RESET_HOLD_H
#define GCF_RESET_HOLD_H

#include <stdbool.h>

typedef struct {
	bool active;
	unsigned left;   /* frames still to wait */
	bool down;       /* the button, one frame ago */
} reset_hold_t;

/* A reset press (or a new one while holding): off for frames from now. */
void ResetHoldPress(reset_hold_t *h, unsigned frames);

/* Once per displayed frame. held: the reset button (or combo) is down.
 * True while the system must stay off; false from the frame it may start. */
bool ResetHoldTick(reset_hold_t *h, bool held);

/* Both of these for a program's main loop, once per displayed frame. down:
 * the reset button (or combo) as it is now. pressed: its interrupt has
 * reported a press since the last frame, and it may be up again already.
 * frames: the shortest time off. A press takes at least one frame. */
bool ResetHoldFrame(reset_hold_t *h, bool down, bool pressed, unsigned frames);

#endif /* GCF_RESET_HOLD_H */
