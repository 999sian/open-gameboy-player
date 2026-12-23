/*
 * SameBoy GC: the menu model shared by every screen: items, navigation,
 * scrolling and hint parsing. Drawing is in menu_draw.c, so this part is
 * tested on the host (tests/menu_test.c).
 *
 * Copyright (c) 2026 SameBoy GC contributors.
 *
 * Moved from SameBoy GC into Open GameBoy Player's shared frontend
 * (libgcfrontend), used by both programs.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "menu.h"
#include "ui_input.h"

#define STATUS_FRAMES 150

void MenuClear(menu_t *m)
{
	m->cover = NULL;
	m->thumbnail = NULL;
	m->preview_text[0] = 0;
	m->count = 0;
	m->sel = m->top = 0;
	m->empty[0] = '\0';
	m->note[0] = '\0';
	m->status_frames = 0;
	m->clock = false;
	m->page_count = m->page = 0;
	m->pending_gap = false;
}

void MenuFree(menu_t *m)
{
	m->cover = NULL;
	m->thumbnail = NULL;
	free(m->items);
	m->items = NULL;
	m->count = m->capacity = 0;
}

menu_item_t *MenuAdd(menu_t *m, const char *label, int id)
{
	if (m->count == m->capacity) {
		unsigned cap = m->capacity ? m->capacity * 2 : 32;
		menu_item_t *items = realloc(m->items, cap * sizeof *items);
		if (!items)
			return NULL;
		m->items = items;
		m->capacity = cap;
	}

	menu_item_t *it = &m->items[m->count++];
	memset(it, 0, sizeof *it);
	snprintf(it->label, sizeof it->label, "%s", label);
	it->id = id;
	it->gap_before = m->pending_gap;
	m->pending_gap = false;
	return it;
}

menu_item_t *MenuAddJoined(menu_t *m, const char *label, int id)
{
	menu_item_t *it = MenuAdd(m, label, id);
	if (it && m->count > 1)
		it->joined = true;
	return it;
}

menu_item_t *MenuAddHeader(menu_t *m, const char *label)
{
	if (!label[0]) {
		if (m->count)
			m->pending_gap = true;
		return NULL;
	}
	menu_item_t *it = MenuAdd(m, label, -1);
	if (it)
		it->header = true;
	return it;
}

void MenuStatus(menu_t *m, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(m->status, sizeof m->status, fmt, ap);
	va_end(ap);
	m->status_frames = STATUS_FRAMES;
}

menu_item_t *MenuSelected(menu_t *m)
{
	if (m->sel < m->count && !m->items[m->sel].header)
		return &m->items[m->sel];
	return NULL;
}

void MenuSelect(menu_t *m, unsigned index)
{
	for (unsigned i = index; i < m->count; i++) {
		if (!m->items[i].header) {
			m->sel = i;
			return;
		}
	}
	m->sel = 0;
}

/* ---- Rows ---------------------------------------------------------------- */

static unsigned row_start(const menu_t *m, unsigned i)
{
	while (i > 0 && m->items[i].joined)
		i--;
	return i;
}

/* The first item of the row after the one starting at i (or count). */
static unsigned next_row(const menu_t *m, unsigned i)
{
	for (i++; i < m->count && m->items[i].joined; i++)
		;
	return i;
}

static bool row_has_several(const menu_t *m, unsigned start)
{
	return start + 1 < m->count && m->items[start + 1].joined;
}

/* The first selectable item of the row starting at start, or -1. */
static int row_target(const menu_t *m, unsigned start)
{
	for (unsigned i = start; i < m->count && (i == start || m->items[i].joined); i++)
		if (!m->items[i].header)
			return (int)i;
	return -1;
}

/* Moves to the next selectable row up (dir -1) or down (+1). */
static void step_row(menu_t *m, int dir, bool wrap)
{
	if (!m->count)
		return;

	unsigned start = row_start(m, m->sel);
	for (unsigned n = 0; n <= m->count; n++) {
		if (dir > 0) {
			start = next_row(m, start);
			if (start >= m->count) {
				if (!wrap)
					return;
				start = 0;
			}
		} else {
			if (start == 0) {
				if (!wrap)
					return;
				start = row_start(m, m->count - 1);
			} else
				start = row_start(m, start - 1);
		}
		int t = row_target(m, start);
		if (t >= 0) {
			m->sel = t;
			return;
		}
	}
}

static void step_within_row(menu_t *m, int dir)
{
	unsigned start = row_start(m, m->sel);
	if (!row_has_several(m, start))
		return;
	unsigned end = next_row(m, start);
	for (int i = (int)m->sel + dir; i >= (int)start && i < (int)end; i += dir) {
		if (!m->items[i].header) {
			m->sel = i;
			return;
		}
	}
}

int MenuNavigate(menu_t *m, unsigned pressed)
{
	if (m->page_count > 1 && (pressed & (UI_L | UI_R))) {
		if (pressed & UI_L) m->page = (m->page + m->page_count - 1) % m->page_count;
		if (pressed & UI_R) m->page = (m->page + 1) % m->page_count;
		return MENU_PAGE_CHANGED;
	}
	if (!m->count)
		return 0;

	if (pressed & UI_UP)    step_row(m, -1, true);
	if (pressed & UI_DOWN)  step_row(m, +1, true);
	if (pressed & UI_LEFT)  step_within_row(m, -1);
	if (pressed & UI_RIGHT) step_within_row(m, +1);

	int page = m->rows_hint > 1 ? (int)m->rows_hint - 1 : 8;
	if (m->page_count <= 1) {
		if (pressed & UI_L)
			for (int i = 0; i < page; i++) step_row(m, -1, false);
		if (pressed & UI_R)
			for (int i = 0; i < page; i++) step_row(m, +1, false);
	}
	return 0;
}

/* ---- Layout -------------------------------------------------------------- */

int MenuVisibleCount(const menu_t *m, int area_h, int row_h)
{
	int used = 0, n = 0;
	for (unsigned i = m->top; i < m->count; i++) {
		const menu_item_t *it = &m->items[i];
		if (!it->joined || i == m->top) {
			used += row_h + (it->gap_before && i != m->top ? row_h / 2 : 0);
			if (used > area_h)
				break;
		}
		n++;
	}
	return n;
}

void MenuLayout(menu_t *m, int area_h, int row_h)
{
	if (m->top >= m->count)
		m->top = 0;
	m->top = row_start(m, m->top);
	if (!m->count)
		return;
	if (m->sel < m->top)
		m->top = row_start(m, m->sel);

	/* Scroll down until the selection fits. */
	while (m->top < m->sel) {
		int n = MenuVisibleCount(m, area_h, row_h);
		if (n <= 0 || m->top + (unsigned)n > m->sel)
			break;
		m->top = next_row(m, m->top);
	}

	/* Don't leave space at the bottom when earlier rows would fit. */
	while (m->top > 0) {
		unsigned was = m->top;
		m->top = row_start(m, was - 1);
		int n = MenuVisibleCount(m, area_h, row_h);
		if (m->top + (unsigned)n < m->count || m->top + (unsigned)n <= m->sel) {
			m->top = was;
			break;
		}
	}
}

/* ---- Hints --------------------------------------------------------------- */

static bool is_button(const char *s, size_t n)
{
	static const char *const buttons[] = { "A", "B", "X", "Y", "Z", "L", "R", "Start", "Select", "\x11\x10", "\x1E\x1F" };
	for (unsigned i = 0; i < sizeof buttons / sizeof buttons[0]; i++)
		if (strlen(buttons[i]) == n && !memcmp(buttons[i], s, n))
			return true;
	return false;
}

static void append(char *dst, size_t size, const char *src, size_t n)
{
	size_t len = strlen(dst);
	if (len && len + 1 < size)
		dst[len++] = ' ';
	if (len + n >= size)
		n = len < size - 1 ? size - 1 - len : 0;
	memcpy(dst + len, src, n);
	dst[len + n] = '\0';
}

unsigned MenuHintParse(const char *hint, menu_hint_part_t *parts, unsigned max)
{
	unsigned n = 0;
	if (!max)
		return 0;

	for (const char *p = hint; *p;) {
		while (*p == ' ')
			p++;
		if (!*p)
			break;
		const char *end = strchr(p, ' ');
		size_t len = end ? (size_t)(end - p) : strlen(p);
		const char *colon = memchr(p, ':', len);

		if (colon && colon > p && is_button(p, colon - p) && n < max) {
			menu_hint_part_t *part = &parts[n++];
			size_t blen = colon - p;
			memcpy(part->button, p, blen);
			part->button[blen] = '\0';
			part->text[0] = '\0';
			append(part->text, sizeof part->text, colon + 1, len - blen - 1);
		} else {
			if (!n) {
				parts[0].button[0] = '\0';
				parts[0].text[0] = '\0';
				n = 1;
			}
			append(parts[n - 1].text, sizeof parts[n - 1].text, p, len);
		}
		p += len;
	}
	return n;
}

/* ---- Fitting text -------------------------------------------------------- */

const char *MenuHelpLine(const menu_t *m)
{
	if (m->sel < m->count && !m->items[m->sel].header && m->items[m->sel].help)
		return m->items[m->sel].help;
	return m->note;
}

void MenuFitBand(int room, int title_cw, int small_cw, unsigned title_len, unsigned sub_len,
                 unsigned clock_len, menu_band_t *b)
{
	memset(b, 0, sizeof *b);
	if (room <= 0 || title_cw <= 0 || small_cw <= 0)
		return;

	/* The clock, and a gap before it. */
	if (clock_len && (int)(clock_len + 2) * small_cw <= room)
		room -= (clock_len + 2) * small_cw;

	/* The title keeps up to half the room (at least 8 characters), then
	 * the subtitle (after a 3-character gap). */
	unsigned title_min = (room / 2) / title_cw;
	if (title_min < 8)
		title_min = 8;
	if (title_min > title_len)
		title_min = title_len;
	int sub_room = (room - (int)title_min * title_cw - 3 * small_cw) / small_cw;
	if (sub_len && sub_room > 1) {
		if (sub_len <= (unsigned)sub_room) {
			b->sub_chars = sub_len;
		} else {
			/* Keep the end; the mark takes a character. */
			b->sub_chars = sub_room - 1;
			b->sub_skip = sub_len - b->sub_chars;
			b->sub_cut = true;
		}
		room -= (b->sub_chars + b->sub_cut + 3) * small_cw;
	}

	/* The title gets the rest. */
	int fit = room / title_cw;
	if (fit < 0)
		fit = 0;
	if (title_len <= (unsigned)fit) {
		b->title_chars = title_len;
	} else if (fit > 1) {
		b->title_chars = fit - 1;
		b->title_cut = true;
	} else
		b->title_chars = fit;
}

void MenuFitRow(int room, unsigned label_len, unsigned value_len,
                unsigned *label_chars, bool *label_cut, unsigned *value_chars, bool *value_cut)
{
	*label_chars = *value_chars = 0;
	*label_cut = *value_cut = false;
	if (room <= 0)
		return;

	unsigned keep = label_len;
	unsigned cap = room * 2 / 5;
	if (value_len && keep > cap)
		keep = cap;

	/* The value: what's left after the label and a gap. */
	if (value_len) {
		int vroom = room - (int)keep - 1;
		if ((int)value_len <= vroom)
			*value_chars = value_len;
		else if (vroom > 1) {
			*value_chars = vroom - 1;
			*value_cut = true;
		}
		room -= *value_chars + *value_cut + (*value_chars ? 1 : 0);
	}

	if ((int)label_len <= room)
		*label_chars = label_len;
	else if (room > 1) {
		*label_chars = room - 1;
		*label_cut = true;
	}
}

void MenuTabsWindow(const unsigned *name_len, unsigned count, unsigned current, int room, int gap,
                    unsigned *first, unsigned *last)
{
	*first = *last = 0;
	if (!count)
		return;
	if (current >= count)
		current = count - 1;

	/* Grow around the current tab: right first, then left. */
	unsigned f = current, l = current + 1;
	int used = name_len[current];
	if (used > room) {
		*first = current;
		*last = current + 1;
		return;
	}
	for (;;) {
		bool grew = false;
		if (l < count && used + gap + (int)name_len[l] <= room) {
			used += gap + name_len[l++];
			grew = true;
		}
		if (f > 0 && used + gap + (int)name_len[f - 1] <= room) {
			used += gap + name_len[--f];
			grew = true;
		}
		if (!grew)
			break;
	}
	*first = f;
	*last = l;
}

int MenuCellWidth(int view_w, int view_h, int screen_w, int screen_h, int char_h)
{
	if (view_w <= 0 || view_h <= 0 || screen_w <= 0 || screen_h <= 0)
		return 16;
	/* Cell height in picture units, half of it as width, back to pixels. */
	double w = (double)char_h * screen_h / view_h / 2. * view_w / screen_w;
	if (w > 16 * .85 && w < 16 * 1.15)
		return 16;
	int even = (int)(w / 2. + .5) * 2;
	return even < 4 ? 4 : even;
}
