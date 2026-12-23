/*
 * Copyright (c) 2026 SameBoy GC contributors.
 *
 * Moved from SameBoy GC into Open GameBoy Player's shared frontend
 * (libgcfrontend), used by both programs.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#ifndef SBGC_UI_DRAW_H
#define SBGC_UI_DRAW_H

#include <stdint.h>

/* Colours are 0xRRGGBBAA. */
#define UI_RGBA(r, g, b, a) (((uint32_t)(r) << 24) | ((g) << 16) | ((b) << 8) | (a))

/* Builds the font texture. Call once, after FrontendInit(). */
void UIDrawInit(void);

/* Between FrontendDrawStart and FrontendDrawEnd: records the overlay.
 * Coordinates are framebuffer pixels, origin top-left. */
void UIDrawBegin(void);
void UIDrawEnd(void);

/* Cache-aligned, tiled 128x128 RGB565 artwork. */
void UIDrawCover(int x, int y, int w, int h, void *pixels);
void UIDrawRect(int x, int y, int w, int h, uint32_t rgba);
/* Draws at most max_chars characters (0: no limit). Returns the width drawn. */
int UIDrawText(int x, int y, uint32_t rgba, const char *text, int max_chars);

/* Rounded rectangle; edge (alpha 0 for none) is a 2-pixel border. */
void UIDrawPanel(int x, int y, int w, int h, int radius, uint32_t fill, uint32_t edge);
/* An ICON_* (menu.h), one character cell in size. */
void UIDrawIcon(int x, int y, int icon, uint32_t rgba);
/* Text with the 8x16 glyph scaled sx by sy (sx: half cells wide). */
int UIDrawTextScaled(int x, int y, uint32_t rgba, const char *text, int max_chars, int sx, int sy);
/* Half-width text (UISmallCharWidth wide, a cell high). */
int UIDrawTextSmall(int x, int y, uint32_t rgba, const char *text, int max_chars);
/* The whole screen. */
void UIDrawShade(uint32_t rgba);
/* The background behind an opaque menu panel. */
void UIDrawBackdrop(int x, int y, int w, int h, uint32_t rgba);
/* Quads recorded since UIDrawBegin (the overlay list holds MAX_QUADS). */
unsigned UIDrawQuadsUsed(void);

/* Layout metrics: the overlay's size and one character cell. The font is
 * drawn 2x wide and 2x tall on 480/576-line framebuffers, 1x tall on
 * 240/288-line (single-field) ones, so it is the same size on screen; a
 * 16:9 picture narrows the cell to 12 pixels (MenuCellWidth) so the TV's
 * stretch brings it back to shape. */
int UIScreenWidth(void);
int UIScreenHeight(void);
int UICharWidth(void);
int UICharHeight(void);
int UISmallCharWidth(void);

#endif /* SBGC_UI_DRAW_H */
