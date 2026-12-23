/*
 * libgcfrontend: where things sit in the menus' I4 texture (ui_draw.c):
 * 256 glyphs of 8x16, then the icons, then the corner tile. Here so the
 * host tests can check the layout (tests/menu_test.c).
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#ifndef GCF_ATLAS_H
#define GCF_ATLAS_H

#define ATLAS_W 128
#define ATLAS_H 296
#define GLYPH_W 8
#define GLYPH_H 16
#define ICON_SIZE 16
#define ICON_Y 256
#define CORNER_SIZE 8
#define CORNER_Y 288

/* The top-left texel of icon (ICON_*, not ICON_NONE, which has no
 * place): icons 1-16 fill two rows of eight. */
static inline void AtlasIcon(int icon, int *s, int *t)
{
	*s = ((icon - 1) % 8) * ICON_SIZE;
	*t = ICON_Y + ((icon - 1) / 8) * ICON_SIZE;
}

#endif /* GCF_ATLAS_H */
