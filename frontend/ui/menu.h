/*
 * Copyright (c) 2026 SameBoy GC contributors.
 *
 * Moved from SameBoy GC into Open GameBoy Player's shared frontend
 * (libgcfrontend), used by both programs. Later: icons, gaps, rows of
 * several items, pages and help lines for the panel menus (menu_draw.c).
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#ifndef SBGC_MENU_H
#define SBGC_MENU_H

#include <stdbool.h>
#include <stdint.h>

/* Built-in 16x16 icons (icons.c). */
enum {
	ICON_NONE, ICON_RESUME, ICON_RESET, ICON_SAVE, ICON_LOAD, ICON_CHEATS, ICON_CAMERA,
	ICON_RECORD, ICON_MOVIE, ICON_SETTINGS, ICON_QUIT, ICON_POWER, ICON_CROP, ICON_FOLDER,
	ICON_CART, ICON_IMPORT, ICON_DEVICE, ICON_COUNT
};

/* A list of items: one highlighted, scrolled to keep it visible. */
typedef struct {
	char label[96];
	char value[48];   /* right-aligned; empty for none */
	bool header;      /* a section title: drawn differently, never selected */
	bool dim;         /* drawn greyed (e.g. an empty save slot) */
	bool joined;      /* on the same row as the item before it */
	bool gap_before;  /* half a row of space (and a rule) above it */
	uint8_t icon;     /* ICON_*, or ICON_NONE */
	const char *help; /* a line about it, shown while it is selected; static */
	int id;
} menu_item_t;

#define MENU_MAX_PAGES 8

#define THUMB_W 24
#define THUMB_H 20
typedef struct {
	void *cover; /* optional tiled RGB565 browser artwork */
	const uint16_t *thumbnail; /* optional BGR555 preview above footer */
	char preview_text[64];
	char title[64];
	char subtitle[64];
	char hint[96];
	menu_item_t *items;
	unsigned count, capacity;
	unsigned sel, top;
	char status[96];
	unsigned status_frames;
	char empty[96];   /* shown when the list is empty */
	char note[96];    /* the help line when the selected item has none */
	bool clock;       /* show the time in the title band */
	/* Pages (tabs): with more than one, L/R switch pages. The program
	 * lists the items of `page` and rebuilds when it changes (keeping the
	 * page itself, as MenuClear resets it). */
	const char *pages[MENU_MAX_PAGES];
	unsigned page_count, page;
	unsigned rows_hint; /* rows the last draw fitted; 0 before the first */
	bool pending_gap;
} menu_t;

/* Empties the list and resets everything per screen (empty, note, clock,
 * pages); title, subtitle and hint are the builder's to set. */
void MenuClear(menu_t *m);
menu_item_t *MenuAdd(menu_t *m, const char *label, int id);
/* Adds an item on the same row as the previous one. */
menu_item_t *MenuAddJoined(menu_t *m, const char *label, int id);
/* A section title. An empty label adds no item: the next item gets a gap
 * above it instead (and NULL is returned). */
menu_item_t *MenuAddHeader(menu_t *m, const char *label);
void MenuFree(menu_t *m);

/* Shows a message on the hint line for a few seconds. */
void MenuStatus(menu_t *m, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

#define MENU_PAGE_CHANGED 1

/* Moves the selection for the UI_* bits in `pressed`, skipping headers:
 * Up/Down between rows (to a row's first item), Left/Right within a row of
 * several items. L/R switch pages when there are pages (returning
 * MENU_PAGE_CHANGED), otherwise scroll a page. Returns 0 otherwise. */
int MenuNavigate(menu_t *m, unsigned pressed);
/* Selects the first selectable item at or after index. */
void MenuSelect(menu_t *m, unsigned index);
menu_item_t *MenuSelected(menu_t *m);

/* Scrolls (sets top) so the selection fits in area_h pixels of rows
 * row_h high; a gap costs half a row. */
void MenuLayout(menu_t *m, int area_h, int row_h);
/* The number of items, from top, that fit (joined ones included). */
int MenuVisibleCount(const menu_t *m, int area_h, int row_h);

/* A hint such as "A:select B:back" split into button badges and text. */
typedef struct {
	char button[8];   /* "A", "Start", "\x11\x10"...; empty for plain text */
	char text[64];
} menu_hint_part_t;
unsigned MenuHintParse(const char *hint, menu_hint_part_t *parts, unsigned max);

/* The help line: the selected item's help, else the menu's note. */
const char *MenuHelpLine(const menu_t *m);

/* The title band's text, fitted into room pixels: the clock (clock_len
 * small characters) first, then the subtitle (cut at the start, keeping
 * its end, with a mark) and the title (title_cw per character, cut at the
 * end with a mark). The title keeps up to half the room, and at least 8
 * characters, before the subtitle is cut. */
typedef struct {
	unsigned title_chars, sub_chars, sub_skip;
	bool title_cut, sub_cut;
} menu_band_t;
void MenuFitBand(int room, int title_cw, int small_cw, unsigned title_len, unsigned sub_len,
                 unsigned clock_len, menu_band_t *b);

/* A row of room cells: the label keeps its length up to 2/5 of the row,
 * the value (after a cell's gap) gets the rest; what doesn't fit is cut
 * and marked (each cut length excludes its mark's cell). */
void MenuFitRow(int room, unsigned label_len, unsigned value_len,
                unsigned *label_chars, bool *label_cut, unsigned *value_chars, bool *value_cut);

/* The run of tabs [first, last) to show in room characters (gap between
 * names): as many as fit, always including current. */
void MenuTabsWindow(const unsigned *name_len, unsigned count, unsigned current, int room, int gap,
                    unsigned *first, unsigned *last);

/* The width in framebuffer pixels of a character cell char_h lines tall,
 * shaped as the 2x font is on a 4:3 picture (half as wide as tall on
 * screen), for a framebuffer view_w x view_h shown as a screen_w x
 * screen_h picture (video.c's viewport and screen). Within 15% of 16 it
 * is 16, for whole font pixels; otherwise the nearest even width (16:9:
 * 12). */
int MenuCellWidth(int view_w, int view_h, int screen_w, int screen_h, int char_h);

/* Draws the menu into the overlay (menu_draw.c). overlay: over the game
 * frame, which is dimmed; otherwise on a plain background. Between
 * UIDrawBegin/End. */
void MenuDraw(menu_t *m, bool overlay);

#endif /* SBGC_MENU_H */
