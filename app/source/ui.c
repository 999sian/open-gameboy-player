/*
 * Open GameBoy Player: menus — "no Game Boy Player", the in-game menu, settings.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <strings.h>
#include "cli.h"
#include "help.h"
#include "presets.h"
#include "menu.h"
#include "present.h"
#include "session.h"
#include "settings.h"
#include "frontend.h"
#include "ui.h"
#include "ui_draw.h"
#include "ui_input.h"

enum screen { SCREEN_NONE, SCREEN_NOT_FOUND, SCREEN_MENU, SCREEN_SETTINGS, SCREEN_IMPORT, SCREEN_IMPORTED,
              SCREEN_GAMES, SCREEN_GAME_NAME };
enum { ID_DETECT = 1000, ID_RESUME, ID_RESET, ID_POWER, ID_SETTINGS, ID_EXIT, ID_IMPORT, ID_GAMES,
       ID_GAME_NONE, ID_GAME_NEW };

static enum screen screen, settings_return;
char ui_probe_note[96], ui_test_note[96];
static menu_t menu;

static void select_id(int id)
{
	for (unsigned i = 0; i < menu.count; i++)
		if (menu.items[i].id == id && !menu.items[i].header)
			menu.sel = i;
}

static menu_item_t *add(const char *label, int id, int icon, const char *help)
{
	menu_item_t *it = MenuAdd(&menu, label, id);
	if (it) {
		it->icon = icon;
		it->help = help;
	}
	return it;
}

static void build_not_found(void)
{
	MenuClear(&menu);
	snprintf(menu.title, sizeof menu.title, "Open GameBoy Player");
	snprintf(menu.subtitle, sizeof menu.subtitle, "%s", settings_active_video);
	snprintf(menu.hint, sizeof menu.hint, "A:select");
	MenuAddHeader(&menu, "No Game Boy Player found.");
	menu_item_t *it = MenuAddHeader(&menu, "Attach one under the GameCube and put");
	if (it)
		it->dim = true;
	it = MenuAddHeader(&menu, "a GB, GBC or GBA cartridge in it.");
	if (it)
		it->dim = true;
	/* What the check found, and the self-test's result (hardware test T1). */
	if (ui_probe_note[0] && (it = MenuAddHeader(&menu, ui_probe_note)))
		it->dim = true;
	if (ui_test_note[0] && (it = MenuAddHeader(&menu, ui_test_note)))
		it->dim = true;
	MenuAddHeader(&menu, "");
	add("Detect again", ID_DETECT, ICON_RESET, "Looks for the Game Boy Player again.");
	add("Settings", ID_SETTINGS, ICON_SETTINGS, "Picture, sound and controls.");
	add("Exit", ID_EXIT, ICON_QUIT, "Back to the loader.");
	MenuSelect(&menu, 0);
}

void UIOpenNotFound(void)
{
	screen = SCREEN_NOT_FOUND;
	UIInputFlush();
	build_not_found();
}

/* The lines at the top of the menu: what is running, and counters for bug
 * reports. */
#define STATUS_LINES 6
_Static_assert(sizeof ((menu_item_t *)0)->label == 96, "status lines are labels");
static unsigned status_lines(char lines[STATUS_LINES][96])
{
	unsigned n = 0;
	SessionDescribe(lines[n++], sizeof lines[0]);
	SessionDiagnostics(lines[n++], sizeof lines[0]);
	SessionCounters(lines[n++], sizeof lines[0]);
	if (SessionCartridge(lines[n], sizeof lines[0]))
		n++;
	if (settings.clock_lock)
		FrontendLockStatus(lines[n++], sizeof lines[0]);
	if (settings.speed_check)
		SessionJitter(lines[n++], sizeof lines[0]);
	return n;
}

static unsigned status_count; /* in the open menu */

static void build_menu(int select)
{
	MenuClear(&menu);
	snprintf(menu.title, sizeof menu.title, "Open GameBoy Player");
	snprintf(menu.subtitle, sizeof menu.subtitle, "%s", SessionSubtitle());
	snprintf(menu.hint, sizeof menu.hint, "A:select B:resume");
	menu.clock = true;
	char lines[STATUS_LINES][96];
	unsigned count = status_count = status_lines(lines);
	for (unsigned i = 0; i < count; i++) {
		menu_item_t *it = MenuAddHeader(&menu, lines[i]);
		if (it)
			it->dim = i;
	}
	add("Resume", ID_RESUME, ICON_RESUME, "Back to the game. It kept running on the hardware.");
	add("Reset", ID_RESET, ICON_RESET, "Restarts the cartridge.");
	add(SessionPowered() ? "Power off" : "Power on", ID_POWER, ICON_POWER,
	    "Switches the Game Boy Player off or on, e.g. to swap cartridges.");
	menu_item_t *it = add("Game", ID_GAMES, ICON_CART, "Choose the game to give it its own filter, colours and controls.");
	if (it)
		snprintf(it->value, sizeof it->value, "%s", *SettingsGame() ? SettingsGame() : "Not chosen");
	add("Settings", ID_SETTINGS, ICON_SETTINGS, "Picture, sound and controls.");
	add("Exit", ID_EXIT, ICON_QUIT, "Stops the Game Boy Player and goes back to the loader.");
	MenuSelect(&menu, 0);
	select_id(select);
}

void UIOpenMenu(void)
{
	screen = SCREEN_MENU;
	UIInputFlush();
	build_menu(ID_RESUME);
}

#define ID_QUICK 1100
#define SETTINGS_PAGE_MORE "More"

static const char *settings_pages[MENU_MAX_PAGES];
static unsigned settings_page_count, settings_page;

/* The help line: what the selected setting does, and when it applies. */
static void settings_note(void)
{
	menu_item_t *it = MenuSelected(&menu);
	const option_t *o = it && it->id >= 0 && it->id < (int)settings_option_count ? &settings_options[it->id] : NULL;
	menu.note[0] = '\0';
	if (!o)
		return;
	const char *help = OptionsHelp(o->key);
	const char *when = o->apply == APPLY_RESTART ? " Next launch." :
		o->value == &settings.profile || o->value == &settings.display ? " Video mode: next launch." :
		GameActive() && GameHas(o) ? " This game only." : "";
	snprintf(menu.note, sizeof menu.note, "%s%s", help ? help : "", when);
}

static void build_settings(int select)
{
	settings_page_count = OptionsSections(settings_options, settings_option_count,
	                                      settings_pages + 1, MENU_MAX_PAGES - 2);
	settings_pages[0] = "Quick";
	settings_page_count++;
	settings_pages[settings_page_count++] = SETTINGS_PAGE_MORE;
	if (settings_page >= settings_page_count)
		settings_page = 0;

	MenuClear(&menu);
	snprintf(menu.title, sizeof menu.title, "Settings");
	snprintf(menu.subtitle, sizeof menu.subtitle, "now %s", settings_active_video);
	snprintf(menu.hint, sizeof menu.hint, "\x11\x10:change B:back");
	for (unsigned i = 0; i < settings_page_count; i++)
		menu.pages[i] = settings_pages[i];
	menu.page_count = settings_page_count;
	menu.page = settings_page;

	const char *page = settings_pages[settings_page];
	if (!strcmp(page, "Quick")) {
		for (unsigned i = 0; i < QUICK_COUNT; i++)
			add(quick_names[i], ID_QUICK + i, ICON_SETTINGS, quick_help[i]);
		snprintf(menu.hint, sizeof menu.hint, "A:apply L/R:advanced B:back");
	} else if (!strcmp(page, SETTINGS_PAGE_MORE)) {
		add("Import GBI .cli file...", ID_IMPORT, ICON_IMPORT,
		    "Copies the settings from a Game Boy Interface .cli file.");
	} else {
		for (unsigned i = 0; i < settings_option_count; i++) {
			const option_t *o = &settings_options[i];
			if ((o->available && !o->available()) || strcmp(o->section, page))
				continue;
			menu_item_t *it = MenuAdd(&menu, o->label, (int)i);
			if (it)
				snprintf(it->value, sizeof it->value, "\x11 %s \x10", OptionsValueName(o));
		}
	}
	MenuSelect(&menu, 0);
	if (select >= 0)
		select_id(select);
	settings_note();
}

static void open_settings(enum screen from)
{
	settings_return = from;
	screen = SCREEN_SETTINGS;
	build_settings(-1);
}

static void leave(void)
{
	SessionStop();
	SettingsSave();
	exit(0);
}

static void close_menu(void)
{
	screen = SCREEN_NONE;
	UIInputFlush();
}

static void detect(void)
{
	if (SessionStartTimed())
		close_menu();
	else
		MenuStatus(&menu, "Still no Game Boy Player.");
}

/* ---- Per-game settings ---------------------------------------------- */

static char games[SETTINGS_MAX_GAMES][GAME_NAME_MAX + 1];
static char new_name[GAME_NAME_MAX + 1];
static unsigned name_pos;

static void build_games(void)
{
	MenuClear(&menu);
	snprintf(menu.title, sizeof menu.title, "Choose game");
	snprintf(menu.subtitle, sizeof menu.subtitle, "Kept until you change it");
	snprintf(menu.hint, sizeof menu.hint, "A:select B:back");
	if (!SettingsDevice()) {
		snprintf(menu.empty, sizeof menu.empty, "Needs an SD card to keep each game's settings on.");
		return;
	}
	unsigned count = SettingsGames(games, SETTINGS_MAX_GAMES);
	int select = ID_GAME_NONE;
	add("None", ID_GAME_NONE, ICON_SETTINGS, "Use the normal settings.");
	add("New game...", ID_GAME_NEW, ICON_CART, "Name a game. It starts with the settings in use now.");
	for (unsigned i = 0; i < count; i++) {
		add(games[i], (int)i, ICON_CART, "Use this game's own picture and control settings.");
		if (!strcasecmp(games[i], SettingsGame()))
			select = (int)i;
	}
	MenuSelect(&menu, 0);
	select_id(select);
}

static void build_game_name(void)
{
	MenuClear(&menu);
	snprintf(menu.title, sizeof menu.title, "Name the game");
	snprintf(menu.subtitle, sizeof menu.subtitle, "Up to %d letters", GAME_NAME_MAX);
	snprintf(menu.hint, sizeof menu.hint, "\x1e\x1f:letter \x11\x10:move X:delete A:done B:back");
	char line[GAME_NAME_MAX + 8];
	size_t len = strlen(new_name);
	snprintf(line, sizeof line, "%.*s[%c]%s", (int)name_pos, new_name,
	         name_pos < len ? new_name[name_pos] : ' ', name_pos < len ? new_name + name_pos + 1 : "");
	MenuAddHeader(&menu, line);
}

static void choose_game(const char *name)
{
	if (!SettingsSetGame(name)) {
		MenuStatus(&menu, "Couldn't write to the SD card.");
		return;
	}
	PresentApplySettings();
	SessionSettingsChanged();
	screen = SCREEN_MENU;
	build_menu(ID_GAMES);
	if (*name)
		MenuStatus(&menu, "Settings for %s", name);
	else
		MenuStatus(&menu, "Normal settings");
}

static void update_games(unsigned pressed)
{
	MenuNavigate(&menu, pressed);
	if (pressed & UI_B) {
		screen = SCREEN_MENU;
		build_menu(ID_GAMES);
		return;
	}
	menu_item_t *it = MenuSelected(&menu);
	if (!it || !(pressed & UI_A))
		return;
	if (it->id == ID_GAME_NEW) {
		new_name[0] = '\0';
		name_pos = 0;
		screen = SCREEN_GAME_NAME;
		build_game_name();
	} else {
		choose_game(it->id == ID_GAME_NONE ? "" : games[it->id]);
	}
}

static void update_game_name(unsigned pressed)
{
	size_t len = strlen(new_name);
	if (pressed & UI_B) {
		screen = SCREEN_GAMES;
		build_games();
		return;
	}
	if (pressed & (UI_A | UI_START)) {
		char name[sizeof new_name];
		strcpy(name, new_name);
		GameNameTrim(name);
		if (GameNameValid(name))
			choose_game(name);
		else
			MenuStatus(&menu, "Press up or down to pick a letter.");
		return;
	}
	if (pressed & (UI_UP | UI_DOWN))
		GameNameStep(new_name, name_pos, pressed & UI_UP ? 1 : -1);
	else if ((pressed & UI_LEFT) && name_pos)
		name_pos--;
	else if ((pressed & UI_RIGHT) && name_pos < len && name_pos + 1 < GAME_NAME_MAX)
		name_pos++;
	else if ((pressed & UI_X) && len) {
		if (name_pos >= len)
			name_pos = len - 1;
		memmove(new_name + name_pos, new_name + name_pos + 1, len - name_pos);
	}
	if (pressed)
		build_game_name();
}

static void update_menu(unsigned pressed)
{
	static int confirm;
	if (pressed & ~UI_A) {
		bool cancel = confirm && menu.status_frames && (pressed & UI_B);
		confirm = 0;
		if (cancel) {
			menu.status_frames = 0;
			return;
		}
	}
	MenuNavigate(&menu, pressed);

	if (screen == SCREEN_MENU && (pressed & (UI_B | UI_START | UI_X))) {
		close_menu();
		return;
	}

	menu_item_t *it = MenuSelected(&menu);
	if (!it || !(pressed & UI_A))
		return;

	if (screen == SCREEN_MENU && SessionPowered() && (it->id == ID_POWER || it->id == ID_EXIT) &&
	    (confirm != it->id || !menu.status_frames)) {
		confirm = it->id;
		MenuStatus(&menu, "Power off cartridge? A:confirm B:cancel");
		return;
	}
	confirm = 0;
	switch (it->id) {
		case ID_DETECT:   detect(); break;
		case ID_RESUME:   close_menu(); break;
		case ID_RESET:    SessionReset(); close_menu(); break;
		case ID_POWER:    SessionTogglePower(); build_menu(ID_POWER); break;
		case ID_SETTINGS: open_settings(screen); break;
		case ID_GAMES:    screen = SCREEN_GAMES; build_games(); break;
		case ID_EXIT:     leave(); break;
	}
}

/* ---- GBI .cli import ------------------------------------------------ */

/* .cli files in apps/open-gameboy-player/, GBI's own folders and the
 * root of the settings device. */
#define MAX_CLI 48
static char cli_paths[MAX_CLI][96];
static unsigned cli_count;

static void scan_cli(const char *dir)
{
	DIR *d = opendir(dir);
	if (!d)
		return;
	struct dirent *e;
	while ((e = readdir(d)) && cli_count < MAX_CLI) {
		size_t n = strlen(e->d_name);
		if (n > 4 && !strcasecmp(e->d_name + n - 4, ".cli"))
			snprintf(cli_paths[cli_count++], sizeof cli_paths[0], "%s/%s", dir, e->d_name);
	}
	closedir(d);
}

static void build_import(void)
{
	MenuClear(&menu);
	snprintf(menu.title, sizeof menu.title, "Import GBI .cli");
	snprintf(menu.subtitle, sizeof menu.subtitle, "GBI's presets mapped onto these settings");
	snprintf(menu.hint, sizeof menu.hint, "A:import B:back");
	cli_count = 0;
	const char *dev = SettingsDevice();
	if (dev) {
		static const char *const dirs[] = {
			OGBP_DATA_DIR, "GBI", "apps/gbi", "apps/gbisr", "apps/gbihf",
		};
		char dir[64];
		for (unsigned i = 0; i < sizeof dirs / sizeof dirs[0]; i++) {
			snprintf(dir, sizeof dir, "%s:/%s", dev, dirs[i]);
			scan_cli(dir);
		}
		snprintf(dir, sizeof dir, "%s:", dev);
		scan_cli(dir);
	}
	if (!cli_count)
		snprintf(menu.empty, sizeof menu.empty, "No .cli files in apps/open-gameboy-player/, GBI/, apps/gbi*/ or the root.");
	for (unsigned i = 0; i < cli_count; i++) {
		menu_item_t *it = MenuAdd(&menu, strrchr(cli_paths[i], '/') + 1, (int)i);
		if (it) {
			it->icon = ICON_IMPORT;
			it->help = cli_paths[i];
		}
	}
	MenuSelect(&menu, 0);
}

static void import_note(void *user, bool applied, const char *arg, const char *detail)
{
	(void)user;
	/* The argument, then what became of it on a line of its own (the
	 * menu doesn't wrap). */
	char line[96];
	snprintf(line, sizeof line, "%c %s", applied ? '+' : '-', arg);
	menu_item_t *it = MenuAddHeader(&menu, line);
	if (it)
		it->dim = !applied;
	snprintf(line, sizeof line, "    %s", detail);
	it = MenuAddHeader(&menu, line);
	if (it)
		it->dim = !applied;
}

static void do_import(const char *path)
{
	FILE *f = fopen(path, "rb");
	char text[4096];
	size_t len = f ? fread(text, 1, sizeof text, f) : 0;
	if (f)
		fclose(f);

	const char *name = strrchr(path, '/') ? strrchr(path, '/') + 1 : path;
	MenuClear(&menu);
	snprintf(menu.title, sizeof menu.title, "Imported");
	snprintf(menu.hint, sizeof menu.hint, "A/B:back (video mode: next launch)");
	MenuAddHeader(&menu, name);
	if (!f) {
		MenuAddHeader(&menu, "Couldn't read the file.");
		return;
	}
	cli_result_t r = CLIImport(settings_options, settings_option_count, name, text, len, import_note, NULL);
	snprintf(menu.subtitle, sizeof menu.subtitle, "%u applied, %u ignored", r.applied, r.ignored);
	PresentApplySettings();
	SessionSettingsChanged();
	MenuAdd(&menu, "Back to settings", -1);
	MenuSelect(&menu, menu.count - 1);
}

static void update_import(unsigned pressed)
{
	MenuNavigate(&menu, pressed);
	if (pressed & UI_B) {
		screen = SCREEN_SETTINGS;
		build_settings(ID_IMPORT);
		return;
	}
	menu_item_t *it = MenuSelected(&menu);
	if (it && it->id >= 0 && (pressed & UI_A)) {
		do_import(cli_paths[it->id]);
		screen = SCREEN_IMPORTED;
	}
}

static void update_imported(unsigned pressed)
{
	MenuNavigate(&menu, pressed);
	if (pressed & (UI_A | UI_B)) {
		screen = SCREEN_SETTINGS;
		build_settings(ID_IMPORT);
	}
}

static void update_settings(unsigned pressed)
{
	if (MenuNavigate(&menu, pressed) == MENU_PAGE_CHANGED) {
		settings_page = menu.page;
		build_settings(-1);
		return;
	}

	if (pressed & UI_B) {
		bool ok = SettingsSave();
		screen = settings_return;
		if (screen == SCREEN_MENU)
			build_menu(ID_SETTINGS);
		else {
			build_not_found();
			select_id(ID_SETTINGS);
		}
		if (!ok)
			MenuStatus(&menu, "Couldn't write settings.ini.");
		return;
	}

	menu_item_t *it = MenuSelected(&menu);
	if (it && it->id >= ID_QUICK && it->id < ID_QUICK + QUICK_COUNT && (pressed & UI_A)) {
		unsigned i = it->id - ID_QUICK;
		PresetsQuick(i);
		PresentApplySettings();
		SessionSettingsChanged();
		MenuStatus(&menu, "%s applied", quick_names[i]);
		return;
	}
	if (it && it->id == ID_IMPORT && (pressed & UI_A)) {
		screen = SCREEN_IMPORT;
		build_import();
		return;
	}
	if (it && it->id >= 0 && it->id < (int)settings_option_count && (pressed & (UI_LEFT | UI_RIGHT | UI_A))) {
		const option_t *o = &settings_options[it->id];
		int dir = (pressed & UI_LEFT) ? -1 : 1;
		*o->value = (*o->value + dir + o->count) % o->count;
		/* A profile or display preset sets many settings at once. */
		bool bundle = PresetsOptionChanged(o);
		if (bundle || o->apply == APPLY_SOURCE || o->apply == APPLY_COLOUR)
			PresentApplySettings();
		else
			PresentApplyLive();
		SessionSettingsChanged();
	}
	build_settings(it ? it->id : 0);
}

bool UIActive(void)
{
	return screen != SCREEN_NONE;
}

void UIUpdate(bool menu_pressed)
{
	unsigned pressed = UIInputPoll();
	if (menu_pressed && screen == SCREEN_MENU) {
		close_menu();
		return;
	}

	switch (screen) {
		case SCREEN_NOT_FOUND:
		case SCREEN_MENU:     update_menu(pressed);     break;
		case SCREEN_SETTINGS: update_settings(pressed); break;
		case SCREEN_IMPORT:   update_import(pressed);   break;
		case SCREEN_IMPORTED: update_imported(pressed); break;
		case SCREEN_GAMES:    update_games(pressed);    break;
		case SCREEN_GAME_NAME: update_game_name(pressed); break;
		default: break;
	}

	/* Keep the status lines current. */
	static unsigned tick;
	if (screen == SCREEN_MENU && ++tick % 30 == 0) {
		char lines[STATUS_LINES][96];
		unsigned count = status_lines(lines);
		snprintf(menu.subtitle, sizeof menu.subtitle, "%s", SessionSubtitle());
		if (count != status_count && MenuSelected(&menu)) /* a line has come or gone */
			build_menu(MenuSelected(&menu)->id);
		else
			for (unsigned i = 0; i < count && i < (unsigned)menu.count && menu.items[i].header; i++)
				memcpy(menu.items[i].label, lines[i], sizeof lines[i]);
	}
}

void UIDraw(void)
{
	if (screen == SCREEN_NONE)
		return;
	UIDrawBegin();
	MenuDraw(&menu, SessionRunning());
	UIDrawEnd();
}
