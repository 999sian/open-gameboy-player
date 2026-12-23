/*
 * libgcfrontend host tests: the menu model (ui/menu.c) and the icon art
 * (ui/icons.c). make -C frontend/tests
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include <stdio.h>
#include <string.h>
#include "menu.h"
#include "ui_input.h"
#include "icons.h"
#include "atlas.h"

static unsigned checks, failures;

#define CHECK(cond) do { \
	checks++; \
	if (!(cond)) { failures++; printf("%s:%d: %s: FAILED %s\n", __FILE__, __LINE__, __func__, #cond); } \
} while (0)

static menu_t m;

static void fresh(void)
{
	MenuFree(&m);
	memset(&m, 0, sizeof m);
	MenuClear(&m);
}

static void gap_from_empty_header(void)
{
	fresh();
	MenuAdd(&m, "A", 1);
	CHECK(MenuAddHeader(&m, "") == NULL);
	MenuAdd(&m, "B", 2);
	CHECK(m.count == 2);
	CHECK(!m.items[0].gap_before);
	CHECK(m.items[1].gap_before);
}

static void joined_row_moves_left_right(void)
{
	fresh();
	MenuAdd(&m, "Cheats", 1);
	MenuAdd(&m, "Shot", 2);
	menu_item_t *rec = MenuAddJoined(&m, "Rec", 3);
	rec->dim = true;
	MenuAddJoined(&m, "Movie", 4);
	MenuAdd(&m, "Settings", 5);
	m.sel = 1;

	MenuNavigate(&m, UI_RIGHT); CHECK(MenuSelected(&m)->id == 3);
	MenuNavigate(&m, UI_RIGHT); CHECK(MenuSelected(&m)->id == 4);
	MenuNavigate(&m, UI_RIGHT); CHECK(MenuSelected(&m)->id == 4);
	MenuNavigate(&m, UI_LEFT);  CHECK(MenuSelected(&m)->id == 3);
	MenuNavigate(&m, UI_DOWN);  CHECK(MenuSelected(&m)->id == 5);
	MenuNavigate(&m, UI_UP);    CHECK(MenuSelected(&m)->id == 2);
	MenuNavigate(&m, UI_UP);    CHECK(MenuSelected(&m)->id == 1);
}

static void left_right_ignored_on_single_rows(void)
{
	fresh();
	MenuAdd(&m, "Save state", 1);
	MenuAdd(&m, "Load state", 2);
	m.sel = 0;
	MenuNavigate(&m, UI_RIGHT); CHECK(m.sel == 0);
	MenuNavigate(&m, UI_LEFT);  CHECK(m.sel == 0);
}

static void page_change_resets_selection(void)
{
	fresh();
	m.pages[0] = "Video";
	m.pages[1] = "Picture";
	m.page_count = 2;
	m.page = 0;
	for (int i = 0; i < 30; i++)
		MenuAdd(&m, "x", i);
	m.sel = 3;
	CHECK(MenuNavigate(&m, UI_R) == MENU_PAGE_CHANGED);
	CHECK(m.page == 1);
	CHECK(m.sel == 3); /* the app rebuilds; navigation doesn't scroll */
	MenuNavigate(&m, UI_L);
	MenuNavigate(&m, UI_L);
	CHECK(m.page == 1);

	fresh();
	for (int i = 0; i < 30; i++)
		MenuAdd(&m, "x", i);
	m.rows_hint = 9;
	CHECK(MenuNavigate(&m, UI_R) == 0);
	CHECK(m.sel == 8);
}

static void navigate_empty(void)
{
	fresh();
	CHECK(MenuNavigate(&m, UI_UP) == 0);
	CHECK(MenuNavigate(&m, UI_DOWN | UI_LEFT | UI_RIGHT | UI_L | UI_R) == 0);
	CHECK(m.sel == 0);
	CHECK(MenuSelected(&m) == NULL);
}

static void layout_keeps_selection_visible(void)
{
	fresh();
	for (int i = 0; i < 20; i++)
		MenuAdd(&m, "x", i);
	m.sel = 15;
	MenuLayout(&m, 9 * 32, 32);
	CHECK(m.top <= 15);
	CHECK((int)m.top + MenuVisibleCount(&m, 9 * 32, 32) > 15);
	m.sel = 0;
	MenuLayout(&m, 9 * 32, 32);
	CHECK(m.top == 0);
}

static void layout_counts_gaps(void)
{
	fresh();
	for (int i = 0; i < 10; i++) {
		if (i == 2 || i == 5)
			MenuAddHeader(&m, "");
		MenuAdd(&m, "x", i);
	}
	m.sel = 0;
	MenuLayout(&m, 9 * 32, 32);
	CHECK(MenuVisibleCount(&m, 9 * 32, 32) == 8);
}

static void layout_joined_cost_nothing(void)
{
	fresh();
	MenuAdd(&m, "a", 0);
	MenuAddJoined(&m, "b", 1);
	MenuAddJoined(&m, "c", 2);
	MenuAdd(&m, "d", 3);
	m.sel = 0;
	MenuLayout(&m, 2 * 32, 32);
	CHECK(MenuVisibleCount(&m, 2 * 32, 32) == 4);
}

static void layout_truncates(void)
{
	fresh();
	MenuAdd(&m, "x", 0);
	MenuLayout(&m, 10, 32);
	CHECK(MenuVisibleCount(&m, 10, 32) == 0);
}

static void hint_parse_basic(void)
{
	menu_hint_part_t p[8];
	unsigned n = MenuHintParse("A:select B:back (next launch)", p, 8);
	CHECK(n == 2);
	CHECK(!strcmp(p[0].button, "A") && !strcmp(p[0].text, "select"));
	CHECK(!strcmp(p[1].button, "B") && !strcmp(p[1].text, "back (next launch)"));
}

static void hint_parse_dpad(void)
{
	menu_hint_part_t p[8];
	unsigned n = MenuHintParse("\x11\x10:change B:back", p, 8);
	CHECK(n == 2);
	CHECK(!strcmp(p[0].button, "\x11\x10") && !strcmp(p[0].text, "change"));
	n = MenuHintParse("Start:settings", p, 8);
	CHECK(n == 1 && !strcmp(p[0].button, "Start"));
}

static void hint_parse_plain_and_long(void)
{
	menu_hint_part_t p[4];
	unsigned n = MenuHintParse("Loading Tobu ...", p, 4);
	CHECK(n == 1);
	CHECK(p[0].button[0] == '\0' && !strcmp(p[0].text, "Loading Tobu ..."));

	char lng[220];
	memset(lng, 'x', sizeof lng - 1);
	lng[sizeof lng - 1] = '\0';
	for (int i = 10; i < 200; i += 11)
		lng[i] = ' ';
	n = MenuHintParse(lng, p, 4);
	CHECK(n >= 1 && n <= 4);
	CHECK(strlen(p[0].text) < sizeof p[0].text);

	/* "No:colon" isn't a button; nor is a lone ':'. */
	n = MenuHintParse("No:colon :x", p, 4);
	CHECK(n == 1 && p[0].button[0] == '\0' && !strcmp(p[0].text, "No:colon :x"));
}

static void icons_well_formed(void)
{
	for (int i = 0; i < ICON_COUNT; i++) {
		int on = 0;
		bool ok = true;
		for (int r = 0; r < 16; r++) {
			const char *row = ui_icons[i][r];
			ok &= row && strlen(row) == 16 && strspn(row, "#.") == 16;
			if (row)
				for (const char *c = row; *c; c++)
					on += *c == '#';
		}
		CHECK(ok);
		if (i == ICON_NONE)
			CHECK(on == 0);
		else
			CHECK(on >= 12);
	}
	for (int r = 0; r < 8; r++)
		CHECK(strlen(ui_corner[r]) == 8 && strspn(ui_corner[r], " .:#") == 8);
	/* Filled towards the bottom right. */
	CHECK(ui_corner[7][7] == '#' && ui_corner[0][0] == ' ');
}

static void icons_fit_atlas(void)
{
	CHECK(ATLAS_H % 8 == 0 && ATLAS_W % 8 == 0);
	CHECK(CORNER_Y + CORNER_SIZE <= ATLAS_H);
	for (int i = 1; i < ICON_COUNT; i++) {
		int s, t;
		AtlasIcon(i, &s, &t);
		CHECK(s >= 0 && s + ICON_SIZE <= ATLAS_W);
		CHECK(t >= ICON_Y && t + ICON_SIZE <= CORNER_Y);
		for (int j = 1; j < i; j++) {
			int s2, t2;
			AtlasIcon(j, &s2, &t2);
			CHECK(s != s2 || t != t2);
		}
	}
}

static void help_line_falls_back_to_note(void)
{
	fresh();
	snprintf(m.note, sizeof m.note, "SHA-1 abc");
	menu_item_t *a = MenuAdd(&m, "Resume", 1);
	menu_item_t *b = MenuAdd(&m, "Reset", 2);
	b->help = "Restarts the game.";
	(void)a;
	m.sel = 0;
	CHECK(!strcmp(MenuHelpLine(&m), "SHA-1 abc"));
	m.sel = 1;
	CHECK(!strcmp(MenuHelpLine(&m), "Restarts the game."));
	fresh();
	CHECK(MenuHelpLine(&m)[0] == '\0');
}

/* 480i: content 592 px, title glyphs 24 px, small text 8 px. */
static void band_cuts_long_title_keeps_subtitle(void)
{
	menu_band_t b;
	MenuFitBand(592, 24, 8, 47, 6, 5, &b);
	CHECK(b.sub_chars == 6 && b.sub_skip == 0 && !b.sub_cut);
	CHECK(b.title_cut && b.title_chars >= 8);
	/* Title, a mark, a gap, the subtitle, a gap, the clock: within room. */
	CHECK((b.title_chars + 1) * 24 + 8 * 3 + 6 * 8 + 8 * 2 + 5 * 8 <= 592);
}

static void band_keeps_end_of_long_path(void)
{
	menu_band_t b;
	MenuFitBand(592, 24, 8, 10, 80, 0, &b);
	CHECK(b.title_chars == 10 && !b.title_cut);
	CHECK(b.sub_cut && b.sub_chars > 10);
	CHECK(b.sub_skip + b.sub_chars == 80);       /* keeps the end */
	CHECK(10 * 24 + 8 * 3 + (b.sub_chars + 1) * 8 <= 592);
}

static void band_all_fits(void)
{
	menu_band_t b;
	MenuFitBand(592, 24, 8, 4, 6, 5, &b);
	CHECK(b.title_chars == 4 && !b.title_cut && b.sub_chars == 6 && !b.sub_cut);
	/* 240p Open GameBoy Player: 19 chars of 32-px glyphs in 592. */
	MenuFitBand(592, 32, 8, 19, 15, 0, &b);
	CHECK(b.title_chars * 32 + (b.title_cut ? 32 : 0) + 8 * 3 + (b.sub_chars + b.sub_cut) * 8 <= 592);
	CHECK(b.sub_chars >= 6);
}

static void row_cuts_value_not_whole_label(void)
{
	unsigned lc, vc;
	bool lcut, vcut;
	/* 384-px framebuffer: 24 cells. */
	MenuFitRow(24, 9, 33, &lc, &lcut, &vc, &vcut);
	CHECK(lc == 9 && !lcut);
	CHECK(vcut && lc + 1 + vc + 1 <= 24);
	/* Plenty of room. */
	MenuFitRow(37, 9, 26, &lc, &lcut, &vc, &vcut);
	CHECK(lc == 9 && !lcut && vc == 26 && !vcut);
	/* A long label with no value is cut with a mark. */
	MenuFitRow(10, 30, 0, &lc, &lcut, &vc, &vcut);
	CHECK(lcut && lc + 1 <= 10 && vc == 0);
	/* No room at all. */
	MenuFitRow(0, 5, 5, &lc, &lcut, &vc, &vcut);
	CHECK(lc == 0 && vc == 0);
}

static void tabs_window_shows_current(void)
{
	const unsigned lens[] = { 8, 5, 7, 8, 8, 5, 4 };
	unsigned first, last;
	/* 384-px content less the L and R badges: 30 small chars. */
	for (unsigned cur = 0; cur < 7; cur++) {
		MenuTabsWindow(lens, 7, cur, 30, 3, &first, &last);
		CHECK(first <= cur && cur < last);
		unsigned used = 0;
		for (unsigned i = first; i < last; i++)
			used += lens[i] + (i > first ? 3 : 0);
		CHECK(used <= 30);
	}
	MenuTabsWindow(lens, 7, 0, 200, 3, &first, &last);
	CHECK(first == 0 && last == 7);
}

static void cell_width_follows_aspect(void)
{
	/* 4:3, 480 lines: the font's 2x cell. */
	CHECK(MenuCellWidth(640, 480, 640, 480, 32) == 16);
	/* 16:9 (screen 854 wide): the TV stretches each pixel by 4/3. */
	CHECK(MenuCellWidth(640, 480, 854, 480, 32) == 12);
	/* 240p: half the lines, cells half as tall, same shape. */
	CHECK(MenuCellWidth(640, 240, 854, 480, 16) == 12);
	CHECK(MenuCellWidth(640, 240, 640, 480, 16) == 16);
	/* 576 lines, 720 wide: near enough 4:3 keeps whole pixels. */
	CHECK(MenuCellWidth(720, 576, 768, 576, 32) == 16);
	CHECK(MenuCellWidth(720, 480, 640, 480, 32) == 16);
	CHECK(MenuCellWidth(720, 576, 1024, 576, 32) == 12);
	/* Always even (small text is half a cell); no screen yet: 16. */
	for (int w = 640; w <= 1200; w += 7)
		CHECK(MenuCellWidth(640, 480, w, 480, 32) % 2 == 0);
	CHECK(MenuCellWidth(640, 480, 0, 0, 32) == 16);
}

int main(void)
{
	gap_from_empty_header();
	joined_row_moves_left_right();
	left_right_ignored_on_single_rows();
	page_change_resets_selection();
	navigate_empty();
	layout_keeps_selection_visible();
	layout_counts_gaps();
	layout_joined_cost_nothing();
	layout_truncates();
	hint_parse_basic();
	hint_parse_dpad();
	hint_parse_plain_and_long();
	icons_well_formed();
	icons_fit_atlas();
	help_line_falls_back_to_note();
	band_cuts_long_title_keeps_subtitle();
	band_keeps_end_of_long_path();
	band_all_fits();
	row_cuts_value_not_whole_label();
	tabs_window_shows_current();
	cell_width_follows_aspect();
	MenuFree(&m);

	if (failures) {
		printf("menu: %u of %u checks failed\n", failures, checks);
		return 1;
	}
	printf("menu: all %u checks passed\n", checks);
	return 0;
}
