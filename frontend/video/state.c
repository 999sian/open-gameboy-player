/* 
 * Copyright (c) 2015-2025, Extrems' Corner.org
 * 
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Modified for Open GameBoy Player: moved from frontend.c, where FrontendInit
 * copied state to default_state.
 */

#include "state.h"

/* Both from the start, not a copy made later: a program may set its colour
 * profile before FrontendInit, and Off means these. */
#define DEFAULTS { \
	.draw_osd       = true, \
	.draw_wait      = true, \
	.aspect         = { 4., 3. }, \
	.zoom           = { 2., 2. }, \
	.zoom_auto      = true, \
	.zoom_ratio     = .75, \
	.scale          = 1, \
	.poll           = 1, \
	.filter         = FILTER_NONE, \
	.filter_weight  = { 141./255., 141./255., 141./255. }, \
	.dither         = DITHER_THRESHOLD, \
	.scaler         = SCALER_AREA, \
	.profile_intent = INTENT_PERCEPTUAL, \
	.profile        = PROFILE_GBI, \
	.input_matrix   = MATRIX_IDENTITY, \
	.input_trc      = TRC_GAMMA22, \
	.input_gamma    = { 2.2, 2.2, 2.2 }, \
	.output_gamma   = 2.2, \
	.contrast       = { 1., 1., 1. }, \
}

const state_t default_state = DEFAULTS;
state_t state = DEFAULTS;
