/*
 * Copyright (c) 2015-2025, Extrems' Corner.org
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * SameBoy GC: GBI's --profile and --profile-intent (see profile.c).
 */

#ifndef SBGC_PROFILE_H
#define SBGC_PROFILE_H

#include <stdbool.h>

/* COLOUR_PROFILE_OFF keeps the frontend's defaults (a pure 2.2 gamma, no
 * matrix); the others are state.h's PROFILE_* plus one. */
enum {
	COLOUR_PROFILE_OFF = 0,
	COLOUR_PROFILE_SRGB, COLOUR_PROFILE_GAMBATTE, COLOUR_PROFILE_GBA, COLOUR_PROFILE_GBASP,
	COLOUR_PROFILE_GBC, COLOUR_PROFILE_GBI, COLOUR_PROFILE_HICOLOUR, COLOUR_PROFILE_HIGAN,
	COLOUR_PROFILE_NDS, COLOUR_PROFILE_PALM, COLOUR_PROFILE_PSP,
	COLOUR_PROFILE_COUNT
};

/* Sets state's matrix, transfer curve, gammas, brightness and contrast for a
 * profile, intent (state.h INTENT_*) and colour space (tables.h CSPACE_*).
 * For BT.709, Off is made as sRGB: neither changes the colours, but BT.709 can
 * only be right without a gamma (preview_matrix.h). Returns true if anything
 * changed; the GX surfaces must then be rebuilt and ProfileCommit called. */
bool ProfileSet(int profile, int intent, int colourspace);

/* Rebuilds the preview pass's matrix and sets the output gamma. Call with
 * the GPU idle (after FrontendFreeSource). */
void ProfileCommit(void);

#endif /* SBGC_PROFILE_H */
