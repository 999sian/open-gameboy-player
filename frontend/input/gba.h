/* 
 * Copyright (c) 2015-2025, Extrems' Corner.org
 * 
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Modified for SameBoy GC: dropped the GBA video converter declaration and
 * emgba's button bits; added GBAKeys().
 * Moved from SameBoy GC into Open GameBoy Player's shared frontend.
 */

#ifndef GBI_GBA_H
#define GBI_GBA_H

#include <stdint.h>

uint32_t GBAResetCommand(int32_t chan);
uint32_t GBAStatusCommand(int32_t chan);
uint32_t GBAReadCommand(int32_t chan);
void GBAWriteCommand(int32_t chan, uint32_t val);
/* Starts the SI hot-plug thread, which also multiboots the GBA controller
 * program (gba/) and polls it once a frame. */
void GBAInit(void);
/* Buttons held on the GBA controller on chan (SBGC_LINK_KEY_*, link.h); 0
 * if there isn't one. Just a load. */
uint16_t GBAKeys(int32_t chan);

#endif /* GBI_GBA_H */
