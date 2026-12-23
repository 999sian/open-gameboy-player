/*
 * Copyright (c) 2015-2025, Extrems' Corner.org
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Modified for SameBoy GC: emgba main.c's --profile option handling, made a
 * function of (profile, intent) so it can change at run time. GBI uses the
 * same constants (GBI notes 07 section 4).
 */

#include <math.h>
#include <string.h>
#include <gccore.h>
#include "gx.h"
#include "profile.h"
#include "state.h"

static void set3(float v[3], float x)
{
	v[0] = v[1] = v[2] = x;
}

static void gamma_profile(int matrix, int trc, float in_gamma, float out_gamma)
{
	state.input_matrix = matrix;
	state.input_trc = trc;
	set3(state.input_gamma, in_gamma);
	set3(state.input_alpha, 0.);
	state.output_gamma = out_gamma;
	set3(state.brightness, 0.);
	set3(state.contrast, 1.);
}

/* Black level b and, for the perceptual intent, white level 1/w, both
 * through the input gamma; contrast is relative to the black level. */
static void levels(float black, float white, float gamma)
{
	set3(state.brightness, powf(black, 1. / gamma));
	set3(state.contrast, state.profile_intent == INTENT_PERCEPTUAL ? powf(white, 1. / gamma) : 1.);
	for (int i = 0; i < 3; i++)
		state.contrast[i] -= state.brightness[i];
}

/* The matrix for profiles with D50 (absolute) and D65 variants. */
static int pick(int absolute, int d65)
{
	switch (state.profile_intent) {
		case INTENT_SATURATION:            return MATRIX_IDENTITY;
		case INTENT_ABSOLUTE_COLORIMETRIC: return absolute;
		default:                           return d65;
	}
}

static int plain(int matrix)
{
	return state.profile_intent == INTENT_SATURATION ? MATRIX_IDENTITY : matrix;
}

bool ProfileSet(int profile, int intent)
{
	state_t before = state;

	state.profile_intent = intent;

	switch (profile) {
		case COLOUR_PROFILE_SRGB:
			state.profile = PROFILE_SRGB;
			gamma_profile(MATRIX_IDENTITY, TRC_LINEAR, 1., 1.);
			break;
		case COLOUR_PROFILE_GAMBATTE:
			state.profile = PROFILE_GAMBATTE;
			gamma_profile(plain(MATRIX_GAMBATTE), TRC_LINEAR, 1., 1.);
			break;
		case COLOUR_PROFILE_GBA:
			state.profile = PROFILE_GBA;
			gamma_profile(plain(MATRIX_GBA), TRC_GAMMA, 4., 2.2);
			levels(1. / 250., 1. / 1.075, 4.);
			break;
		case COLOUR_PROFILE_GBASP:
			state.profile = PROFILE_GBASP;
			gamma_profile(pick(MATRIX_GBASP, MATRIX_GBASP_D65), TRC_GAMMA, 2.2, 2.2);
			levels(1. / 600., 1. / 1.065 * 1.0275, 2.2);
			break;
		case COLOUR_PROFILE_GBC:
			state.profile = PROFILE_GBC;
			gamma_profile(plain(MATRIX_GBC), TRC_GAMMA, 2.2, 2.2);
			levels(1. / 75., 1. / 1.075, 2.2);
			break;
		case COLOUR_PROFILE_GBI:
			state.profile = PROFILE_GBI;
			gamma_profile(plain(MATRIX_GBI), TRC_SMPTE240, 1 / .45, 2.2);
			set3(state.input_alpha, .1115);
			break;
		case COLOUR_PROFILE_HICOLOUR:
			state.profile = PROFILE_HICOLOUR;
			gamma_profile(plain(MATRIX_HICOLOUR), TRC_LINEAR, 1., 1.7);
			set3(state.contrast, 1.12);
			break;
		case COLOUR_PROFILE_HIGAN:
			state.profile = PROFILE_HIGAN;
			gamma_profile(plain(MATRIX_HIGAN), TRC_GAMMA, 4., 2.2);
			set3(state.contrast, powf(255. / 280., 2.2 / 4.));
			break;
		case COLOUR_PROFILE_NDS:
			state.profile = PROFILE_NDS;
			gamma_profile(pick(MATRIX_NDS, MATRIX_NDS_D65), TRC_GAMMA, 2.2, 2.2);
			levels(1. / 600., 1. / 1.09, 2.2);
			break;
		case COLOUR_PROFILE_PALM:
			state.profile = PROFILE_PALM;
			gamma_profile(pick(MATRIX_PALM, MATRIX_PALM_D65), TRC_GAMMA, 2.2, 2.2);
			levels(1. / 75., 1. / 1.125, 2.2);
			break;
		case COLOUR_PROFILE_PSP:
			state.profile = PROFILE_PSP;
			gamma_profile(pick(MATRIX_PSP, MATRIX_PSP_D65), TRC_GAMMA, 2.2, 2.2);
			levels(1. / 750., 1. / 1.15, 2.2);
			break;
		default:
			/* The frontend's own defaults. */
			state.profile        = default_state.profile;
			state.profile_intent = default_state.profile_intent;
			state.input_matrix   = default_state.input_matrix;
			state.input_trc      = default_state.input_trc;
			state.output_gamma   = default_state.output_gamma;
			memcpy(state.input_gamma, default_state.input_gamma, sizeof state.input_gamma);
			memcpy(state.input_alpha, default_state.input_alpha, sizeof state.input_alpha);
			memcpy(state.brightness,  default_state.brightness,  sizeof state.brightness);
			memcpy(state.contrast,    default_state.contrast,    sizeof state.contrast);
	}

	return state.input_matrix != before.input_matrix || state.input_trc != before.input_trc ||
		state.output_gamma != before.output_gamma ||
		memcmp(state.input_gamma, before.input_gamma, sizeof state.input_gamma) ||
		memcmp(state.input_alpha, before.input_alpha, sizeof state.input_alpha) ||
		memcmp(state.brightness, before.brightness, sizeof state.brightness) ||
		memcmp(state.contrast, before.contrast, sizeof state.contrast);
}

void ProfileCommit(void)
{
	GXPreviewFreeState();
	GXPreviewAllocState();

	/* As GXInit: the display copy re-encodes linear light. */
	switch (lrintf(state.output_gamma * 10.)) {
		case 10: GX_SetDispCopyGamma(GX_GM_1_0); break;
		case 17: GX_SetDispCopyGamma(GX_GM_1_7); break;
		case 22: GX_SetDispCopyGamma(GX_GM_2_2); break;
	}
}
