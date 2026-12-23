/*
 * Open GameBoy Player: menus.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#ifndef OGBP_UI_H
#define OGBP_UI_H

#include <stdbool.h>

/* An extra line for the start screen (the probe time, a self-test result). */
extern char ui_probe_note[96], ui_test_note[96];

/* The start screen when no Game Boy Player answers. */
void UIOpenNotFound(void);
/* The menu over the running picture. */
void UIOpenMenu(void);
bool UIActive(void);
/* Per frame while active (controllers already read). */
void UIUpdate(bool menu_pressed);
/* Between PresentBegin and PresentEnd, after the picture. */
void UIDraw(void);

#endif /* OGBP_UI_H */
