/*
 * libgcfrontend: what scan mode and aspect Auto become. A GameCube can't
 * ask the TV its shape (the cable carries no EDID back), so Auto goes by
 * what the console and output say about the display:
 *
 *   scan mode Auto: 480p when the console is set to progressive scan
 *   (SRAM, as the IPL and games set it) or the launcher (Swiss) was
 *   showing 480p, and a component or digital cable (GCVideo reports one)
 *   is in; 480i otherwise.
 *   aspect Auto: 16:9 for 31 kHz (480p, 960i) or HD timing, which only
 *   modern displays take; 4:3 for 15 kHz.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#ifndef GCF_DISPLAY_AUTO_H
#define GCF_DISPLAY_AUTO_H

#include <stdbool.h>
#include <stdint.h>
#include "display.h"

/* scan unless it is SCAN_AUTO. */
int DisplayAutoScan(int scan, bool progressive_set, bool component);

/* Whether the VI the launcher left (VTR at 0xCC002000, CLK at 0xCC00206C)
 * was showing 480p: the 54 MHz clock and 480 active lines a field. */
bool DisplayBootProgressive(uint16_t vtr, uint16_t clk);

/* aspect unless it is ASPECT_AUTO; scan is the resolved scan mode,
 * hd_timing whether the VI runs an HD format. */
int DisplayAutoAspect(int aspect, int scan, bool hd_timing);

#endif
