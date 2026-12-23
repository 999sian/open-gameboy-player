/*
 * libgcfrontend: the menus' built-in icons and corner tile, as text art
 * ('#' on, '.' off) that ui_draw.c packs into its font texture.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#ifndef GCF_ICONS_H
#define GCF_ICONS_H

#include "menu.h"

/* 16 rows of 16 characters per ICON_* value; ICON_NONE is blank. */
extern const char *const ui_icons[ICON_COUNT][16];

/* An 8x8 quarter circle, filled towards the bottom right, with edge
 * coverage ' ' (none), '.', ':' and '#' (full). */
extern const char *const ui_corner[8];

#endif /* GCF_ICONS_H */
