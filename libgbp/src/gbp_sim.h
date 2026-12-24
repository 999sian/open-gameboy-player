/*
 * libgbp: a simulated Game Boy Player for testing without one (build with
 * -DGBP_SIMULATE=1 for GBA mode or 2 for GB mode).
 *
 * It stands in for the bus at the register level: the real service loop,
 * decoding and frame assembly all run; only the ARQ transfers are replaced.
 * The picture is a test pattern with a square moved by the D-pad, the GB
 * mode picture sits centred in a plain border (L or R "stretches" it, as the
 * GBA does, if they are passed through), the sound is a 440 Hz tone while A
 * is held, and holding B for two seconds puts the GBA to sleep until the
 * driver sends the wake combination. Holding Select for two seconds takes
 * the cartridge out for three.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#ifndef GBP_SIM_H
#define GBP_SIM_H

#include <stdbool.h>
#include <stdint.h>

void gbp_sim_read(uint32_t offset, uint8_t *buf, uint32_t len);
void gbp_sim_write(uint32_t offset, const uint8_t *buf, uint32_t len);

/* Whether the driver would have the console's interrupt unmasked. There is
 * none to raise here, but the tests check it. */
extern bool gbp_sim_irq;

/* What the tests change while it runs. All zero: a cartridge in the slot,
 * nothing on the link port. */
typedef struct {
	bool no_cart;
	bool cart_irq;        /* report GBP_IRQ_GAMEPAK once */
	uint8_t misread;      /* read these bits of CONTROL wrong, once, while the power is on */
	uint8_t upset;        /* the player itself changes these bits of CONTROL, once */
	uint8_t always_set;   /* these bits of CONTROL read as 1, whatever was written */
	bool link_port;
	bool no_video;        /* on, but it sends no picture */
	uint32_t motor_reply; /* GBP_SIMULATE=3: the game's answer to every motor
	                       * question (0: port 1's motor, every other second) */
} gbp_sim_hooks_t;
extern gbp_sim_hooks_t gbp_sim_hooks;

#endif /* GBP_SIM_H */
