/*
 * libgcfrontend: draws a menu_t (menu.h) as a rounded panel: a title band
 * (title, subtitle, clock), tabs for pages, the list with icons and a
 * highlight bar, a help line, and the hint as GameCube button badges.
 *
 * Laid out in character cells, so 240p/288p (16x16 cells) and 480i/576i
 * (16x32) look alike.
 *
 * Copyright (c) 2026 SameBoy GC contributors.
 * Copyright (c) 2026 Open GameBoy Player contributors.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include <stdio.h>
#include <string.h>
#include <time.h>
#include "menu.h"
#include "ui_draw.h"

/* The game behind is dimmed in linear light: 0xED leaves about 30%
 * perceived brightness. */
#define COL_SHADE      UI_RGBA(0x00, 0x00, 0x00, 0xED)
#define COL_BACKDROP   UI_RGBA(0x0A, 0x0C, 0x14, 0xFF)
#define COL_PANEL      UI_RGBA(0x1C, 0x20, 0x30, 0xFF)
#define COL_EDGE       UI_RGBA(0x3A, 0x42, 0x60, 0xFF)
#define COL_BAND       UI_RGBA(0x26, 0x2B, 0x40, 0xFF)
#define COL_SEL        UI_RGBA(0x34, 0x40, 0x6E, 0xFF)
#define COL_ACCENT     UI_RGBA(0x8F, 0xA8, 0xFF, 0xFF)
#define COL_TEXT       UI_RGBA(0xF2, 0xF4, 0xF8, 0xFF)
#define COL_DIM        UI_RGBA(0x80, 0x88, 0xA0, 0xFF)
#define COL_STATUS     UI_RGBA(0xFF, 0xD2, 0x7A, 0xFF)
#define COL_BADGE_TEXT UI_RGBA(0x10, 0x13, 0x18, 0xFF)
#define COL_BTN_A      UI_RGBA(0x19, 0xA9, 0x74, 0xFF)
#define COL_BTN_B      UI_RGBA(0xE0, 0x45, 0x3A, 0xFF)
#define COL_BTN_Z      UI_RGBA(0x6A, 0x5A, 0xCD, 0xFF)
#define COL_BTN_GREY   UI_RGBA(0xB8, 0xBC, 0xC8, 0xFF)

static uint32_t button_colour(const char *b)
{
	if (!strcmp(b, "A")) return COL_BTN_A;
	if (!strcmp(b, "B")) return COL_BTN_B;
	if (!strcmp(b, "Z")) return COL_BTN_Z;
	return COL_BTN_GREY;
}

/* Small text cut to `room` pixels, with a cut mark. */
static void small_fit(int x, int y, uint32_t rgba, const char *text, int room)
{
	int sw = UISmallCharWidth();
	int fit = room / sw;
	int len = strlen(text);
	if (fit <= 0)
		return;
	if (len <= fit) {
		UIDrawTextSmall(x, y, rgba, text, 0);
		return;
	}
	UIDrawTextSmall(x, y, rgba, text, fit - 1);
	UIDrawTextSmall(x + (fit - 1) * sw, y, COL_DIM, "\x10", 1);
}

/* A row of badges ("A select", "B back"). Returns the width used. */
static int draw_hint(const char *hint, int x, int y, int room)
{
	menu_hint_part_t parts[8];
	unsigned n = MenuHintParse(hint, parts, 8);
	int sw = UISmallCharWidth(), ch = UICharHeight();
	int x0 = x, end = x + room;

	for (unsigned i = 0; i < n && x < end; i++) {
		if (parts[i].button[0]) {
			const char *b = parts[i].button;
			int bw = (strlen(b) + 2) * sw;
			if (x + bw > end)
				break;
			uint32_t col = button_colour(b);
			UIDrawPanel(x, y + ch / 8, bw, ch - ch / 4, ch / 4, col, 0);
			UIDrawTextSmall(x + sw, y, col == COL_BTN_GREY ? COL_BADGE_TEXT : COL_TEXT, b, 0);
			x += bw + sw / 2;
		}
		if (parts[i].text[0]) {
			int room_left = end - x;
			small_fit(x, y, COL_DIM, parts[i].text, room_left);
			int len = strlen(parts[i].text);
			x += (len < room_left / sw ? len : room_left / sw) * sw;
		}
		x += sw * 2;
	}
	return x - x0;
}

void MenuDraw(menu_t *m, bool overlay)
{
	int W = UIScreenWidth(), H = UIScreenHeight();
	int cw = UICharWidth(), ch = UICharHeight(), sw = UISmallCharWidth();
	bool tall = ch >= 32;

	/* The panel. */
	int px = cw * 2, pw = W - cw * 4;
	int py = ch / 2, ph = H - ch;
	int radius = ch / 2;
	UIDrawBackdrop(px, py, pw, ph, overlay ? COL_SHADE : COL_BACKDROP);
	UIDrawPanel(px, py, pw, ph, radius, COL_PANEL, COL_EDGE);

	int left = px + cw, right = px + pw - cw;   /* content edges */
	int y = py + 2;

	/* Title band. */
	int band_h = ch * 2;
	UIDrawPanel(px + 2, y, pw - 4, band_h, radius - 2, COL_BAND, 0);
	UIDrawRect(px + 2, y + band_h - radius, pw - 4, radius, COL_BAND); /* square bottom */
	/* Half as big again as the list text (3x3 glyphs at 480 lines; 4x2 on
	 * 240-line framebuffers, whose pixels are twice as tall). */
	int tsx = tall ? 3 : 4, tsy = tall ? 3 : 2;
	int title_h = 16 * tsy;
	int ty = y + (band_h - title_h) / 2;

	char clock[8] = "";
	if (m->clock) {
		time_t now = time(NULL);
		struct tm *tm = localtime(&now);
		if (tm)
			snprintf(clock, sizeof clock, "%02d:%02d", tm->tm_hour, tm->tm_min);
	}
	int sy = y + (band_h - ch) / 2;
	int tcw = tsx * cw / 2;
	menu_band_t band;
	MenuFitBand(right - left, tcw, sw, strlen(m->title), strlen(m->subtitle), strlen(clock), &band);
	int rx = right;
	if (clock[0] && (int)(strlen(clock) + 2) * sw <= right - left) {
		rx -= strlen(clock) * sw;
		UIDrawTextSmall(rx, sy, COL_TEXT, clock, 0);
		rx -= sw * 2;
	}
	if (band.sub_chars) {
		rx -= band.sub_chars * sw;
		UIDrawTextSmall(rx, sy, COL_DIM, m->subtitle + band.sub_skip, band.sub_chars);
		if (band.sub_cut) {
			rx -= sw;
			UIDrawTextSmall(rx, sy, COL_DIM, "\x11", 1);
		}
	}
	UIDrawTextScaled(left, ty, COL_ACCENT, m->title, band.title_chars, tsx, tsy);
	if (band.title_cut)
		UIDrawTextScaled(left + band.title_chars * tcw, ty, COL_DIM, "\x10", 1, tsx, tsy);
	y += band_h;

	/* Tabs. */
	if (m->page_count > 1) {
		y += ch / 4;
		int x = left;
		UIDrawPanel(x, y + ch / 8, sw * 3, ch - ch / 4, ch / 4, COL_BTN_GREY, 0);
		UIDrawTextSmall(x + sw, y, COL_BADGE_TEXT, "L", 0);
		x += sw * 4;
		unsigned count = m->page_count < MENU_MAX_PAGES ? m->page_count : MENU_MAX_PAGES;
		unsigned lens[MENU_MAX_PAGES], first, last;
		for (unsigned i = 0; i < count; i++)
			lens[i] = m->pages[i] ? strlen(m->pages[i]) : 0;
		/* Between the badges, with room for the "more" marks. */
		int tab_room = (right - sw * 4 - x) / sw - 2;
		MenuTabsWindow(lens, count, m->page, tab_room, 3, &first, &last);
		if (first > 0)
			UIDrawTextSmall(x - sw, y, COL_DIM, "\x11", 1);
		for (unsigned i = first; i < last; i++) {
			const char *name = m->pages[i] ? m->pages[i] : "";
			int w = lens[i] * sw;
			bool cur = i == m->page;
			UIDrawTextSmall(x, y, cur ? COL_TEXT : COL_DIM, name, 0);
			if (cur)
				UIDrawRect(x, y + ch - 2, w, 2, COL_ACCENT);
			x += w + sw * 3;
		}
		if (last < count)
			UIDrawTextSmall(x - sw * 2, y, COL_DIM, "\x10", 1);
		UIDrawPanel(right - sw * 3, y + ch / 8, sw * 3, ch - ch / 4, ch / 4, COL_BTN_GREY, 0);
		UIDrawTextSmall(right - sw * 2, y, COL_BADGE_TEXT, "R", 0);
		y += ch;
		UIDrawRect(left, y + ch / 8, right - left, 1, COL_EDGE);
		y += ch / 4;
	}

	/* Footer: help line, rule, hint row. */
	int hint_y = py + ph - ch - ch / 4;
	int help_y = hint_y - ch - ch / 8;
	int list_top = y + ch / 8;
	int list_h = help_y - ch / 4 - list_top;

	if (m->cover && list_h >= 7 * ch) {
		int height = 3 * ch, width = 6 * cw;
		list_h -= height + ch / 4;
		int top = list_top + list_h + ch / 8;
		UIDrawCover(left, top, width, height, m->cover);
		small_fit(left + width + cw, top + ch, COL_TEXT, m->preview_text, right - left - width - cw);
	} else if (m->thumbnail && list_h >= 6 * ch) {
		int height = 2 * ch, width = 5 * cw;
		list_h -= height + ch / 4;
		int top = list_top + list_h + ch / 8;
		for (int y = 0; y < THUMB_H; y++) {
			for (int x = 0; x < THUMB_W; x++) {
				unsigned c = m->thumbnail[y * THUMB_W + x];
				int x0 = x * width / THUMB_W, y0 = y * height / THUMB_H;
				UIDrawRect(left + x0, top + y0, (x + 1) * width / THUMB_W - x0,
				           (y + 1) * height / THUMB_H - y0,
				           UI_RGBA((c & 31) * 255 / 31, ((c >> 5) & 31) * 255 / 31,
				                   ((c >> 10) & 31) * 255 / 31, 255));
			}
		}
		small_fit(left + width + cw, top + ch / 2, COL_TEXT, m->preview_text, right - left - width - cw);
	}

	MenuLayout(m, list_h, ch);
	int visible = MenuVisibleCount(m, list_h, ch);
	m->rows_hint = list_h / ch;

	if (!m->count && m->empty[0])
		small_fit(left, list_top, COL_DIM, m->empty, right - left);

	/* The list. */
	int ly = list_top - ch;
	int lx = left, next_x = left;
	for (int n = 0; n < visible; n++) {
		unsigned i = m->top + n;
		menu_item_t *it = &m->items[i];
		bool sel = i == m->sel && !it->header;

		if (!it->joined || n == 0) {
			ly += ch;
			if (it->gap_before && n > 0) {
				UIDrawRect(left + cw, ly + ch / 4, right - left - cw * 2, 1, COL_EDGE);
				ly += ch / 2;
			}
			lx = left;
		} else
			lx = next_x;

		int label_len = strlen(it->label), value_len = strlen(it->value);
		bool last_in_row = i + 1 >= m->count || !m->items[i + 1].joined;
		int text_x = lx + (it->icon ? cw * 2 : sw);
		if (text_x >= right)
			break;

		/* The label and (for a row's last item) the value, fitted. */
		unsigned lc, vc;
		bool lcut, vcut;
		int cells = (right - text_x - sw) / cw;
		MenuFitRow(cells, label_len, last_in_row ? value_len : 0, &lc, &lcut, &vc, &vcut);
		/* A joined item that isn't last takes only its label's width. */
		int item_w = last_in_row ? right - lx : (text_x - lx) + (int)(lc + lcut) * cw + cw / 2;

		if (sel) {
			UIDrawPanel(lx - sw, ly, item_w + sw, ch, ch / 4, COL_SEL, 0);
			UIDrawRect(lx - sw + 3, ly + ch / 4, 3, ch - ch / 2, COL_ACCENT);
		}

		uint32_t col = (it->dim && !sel) ? COL_DIM : it->header ? COL_ACCENT : COL_TEXT;
		if (it->icon)
			UIDrawIcon(lx + sw / 2, ly, it->icon, sel ? COL_ACCENT : col);

		UIDrawText(text_x, ly, col, it->label, lc);
		if (lcut)
			UIDrawText(text_x + lc * cw, ly, COL_DIM, "\x10", 1);

		if (vc) {
			int vx = right - sw - (int)(vc + vcut) * cw;
			UIDrawText(vx, ly, sel ? COL_TEXT : COL_DIM, it->value, vc);
			if (vcut)
				UIDrawText(vx + vc * cw, ly, COL_DIM, "\x10", 1);
		}

		next_x = lx + item_w + cw;
	}

	/* Scroll marks. */
	if (m->top > 0)
		UIDrawText(right - cw / 2, list_top, COL_DIM, "\x1E", 1);
	if (m->top + visible < m->count)
		UIDrawText(right - cw / 2, list_top + list_h - ch, COL_DIM, "\x1F", 1);

	/* Help line. */
	const char *help = MenuHelpLine(m);
	if (help[0])
		small_fit(left, help_y, COL_DIM, help, right - left);

	UIDrawRect(left, hint_y - ch / 8, right - left, 1, COL_EDGE);
	if (m->status_frames) {
		m->status_frames--;
		small_fit(left, hint_y, COL_STATUS, m->status, right - left);
	} else
		draw_hint(m->hint, left, hint_y, right - left);
}
