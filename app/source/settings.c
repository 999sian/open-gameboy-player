/*
 * Open GameBoy Player: user settings and settings.ini (apps/open-gameboy-player/ on the boot
 * device or the first SD card found). Plain "key = value" lines; unknown keys and values are ignored.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#include <math.h>
#include "safe_file.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <dirent.h>
#include <sys/stat.h>
#include <gccore.h>
#include <dvm.h>
#include <fat.h>
#include <sdcard/gcsd.h>
#include <ogc/dvd.h>
#include "settings.h"
#include "frontend.h"
#include "state.h"
#include "presets.h"
#include "session.h"
#include "profile.h"
#include "video.h"
#include "osd.h"

#define N(a) (int)(sizeof(a) / sizeof((a)[0]))

settings_t settings = {
	.profile      = PRESET_STANDARD,
	.display      = 0,
	.scan_mode    = SCAN_AUTO,
	.video_timing = TIMING_GB,     /* the GBA's own 59.73 Hz */
	.clock2x      = SWITCH_AUTO,
	.size2x       = SWITCH_AUTO,
	.aspect       = ASPECT_AUTO,
	.screen_mode  = SM_DEFAULT,
	.filter       = FILTER_NONE,
	.scaler       = SCALER_AREA,
	.dither       = DITHER_THRESHOLD,
	.interpolation = INTERP_ON,
	.colour_profile = COLOUR_PROFILE_GBI,
	.gb_crop      = CROP_AUTO,
	.video_buffers = VBUF_DOUBLE,
	.vfilter      = VFILTER_AUTO,
	.colourspace  = CSPACE_YCC601,
	.chroma       = CHROMA_CENTER,
	.poll         = POLL_1000,
	.mono         = 0,
	.audio_window = AUDIO_WINDOW_AUTO,
	.audio_swap   = 0,
	.rumble       = 1,
	.gb_lr        = 0,
	.cart_watch   = 0,
};

char settings_active_video[48];
static settings_t saved;
static const char *device;
static char game[GAME_NAME_MAX + 1], saved_game[GAME_NAME_MAX + 1];

/* What a game can have its own value of. The rest depends on the TV and the
 * console, not the game. */
static const char *const game_keys[] = {
	"auto_lcd", "scaled_size", "screen", "filter", "scaler", "dither", "interpolation", "blend",
	"colour_profile", "gb_crop", "gb_lr", "socd", NULL
};

static const char *const onoff_tokens[]  = { "off", "on" };
static const char *const onoff_names[]   = { "Off", "On" };
static const char *const crop_tokens[] = { "auto", "off", "on", "lines" };
static const char *const crop_names[]  = {
	"Auto (unless stretched)", "Off (240x160)", "On (160x144)", "Black lines only (240x144)"
};
static const char *const zoom_tokens[] = { "auto", "1x", "2x", "3x" };
static const char *const audio_tokens[] = { "stereo", "mono" };
static const char *const audio_names[]  = { "Stereo", "Mono" };
static const char *const window_tokens[] = { "auto", "256", "512" };
static const char *const window_names[]  = { "Auto (512 GBA, 256 GB)", "256 cycles", "512 cycles" };
static const char *const lr_names[]      = { "Off", "On (GBA stretch)" };
static const char *const osd_names[]     = { "Off", "Frame rate" };

/* What a scale too large for the video mode comes down to. */
static const char *scale_name(void)
{
	static char name[24];
	unsigned fits = settings.scaled_size ? FrontendWholeScale(settings.scaled_size) : 0;
	if (fits == (unsigned)settings.scaled_size)
		return zoom_tokens[settings.scaled_size];
	snprintf(name, sizeof name, "%s (%ux fits)", zoom_tokens[settings.scaled_size], fits);
	return name;
}

static const char *watch_name(void)
{
	return settings.cart_watch && SessionCartUnsteady() ? "On (signal unsteady)" : onoff_names[settings.cart_watch];
}

static bool strobe_available(void)    { return VideoRefreshRate() > 90.; }
static bool chroma_available(void)    { return settings.colour_output == COUT_CPU || !TABLE_CSPACE_GX(settings.colourspace); }

const option_t settings_options[] = {
	{ "profile",      "Profile",          "Profiles", &settings.profile,      PRESET_PROFILE_COUNT, preset_profile_tokens, preset_profile_names, APPLY_COLOUR, NULL, PresetsProfileValueName },
	{ "display",      "Display preset",   "Profiles", &settings.display,      PRESET_DISPLAY_COUNT, preset_display_tokens, preset_display_names, APPLY_COLOUR, NULL, PresetsDisplayValueName },
	{ "scan_mode",    "Scan mode",        "Video",   &settings.scan_mode,    SCAN_COUNT,       display_scan_tokens, display_scan_names,    APPLY_RESTART },
	{ "video_timing", "Refresh rate",     "Video",   &settings.video_timing, TIMING_COUNT,     display_timing_tokens, display_timing_names,  APPLY_RESTART },
	{ "clock2x",      "54 MHz clock",     "Video",   &settings.clock2x,      SWITCH_COUNT,     display_switch_tokens, display_switch_names,  APPLY_RESTART },
	{ "size2x",       "Double width",     "Video",   &settings.size2x,       SWITCH_COUNT,     display_switch_tokens, display_switch_names,  APPLY_RESTART },
	{ "aspect",       "Aspect ratio",     "Video",   &settings.aspect,       ASPECT_COUNT,     display_aspect_tokens, display_aspect_names,  APPLY_RESTART },
	{ "clock_lock",   "Lock to Game Boy Player", "Video", &settings.clock_lock, 2,           table_onoff_tokens, table_onoff_names, APPLY_LIVE, FrontendLockAvailable },
	{ "strobe",       "Strobe (BFI)",     "Video",   &settings.strobe,       2,                table_onoff_tokens, table_onoff_names, APPLY_LIVE, strobe_available },
	{ "video_buffers","Video buffering",  "Video",   &settings.video_buffers,VBUF_COUNT,       table_buffers_tokens, table_buffers_names, APPLY_LIVE },
	{ "vfilter",      "Copy filter",      "Video",   &settings.vfilter,      VFILTER_COUNT,    table_vfilter_tokens, table_vfilter_names, APPLY_LIVE },
	{ "auto_lcd", "Match cartridge LCD", "Picture", &settings.auto_lcd, 2, onoff_tokens, onoff_names, APPLY_COLOUR },
	{ "scaled_size", "Integer scale", "Picture", &settings.scaled_size, N(zoom_tokens), zoom_tokens, zoom_tokens, APPLY_SOURCE, NULL, scale_name },
	{ "screen",       "Screen size",      "Picture", &settings.screen_mode,  DISPLAY_SCREEN_COUNT, display_screen_tokens, display_screen_names,  APPLY_SOURCE },
	{ "filter",       "Filter",           "Picture", &settings.filter,       DISPLAY_FILTER_COUNT, display_filter_tokens, display_filter_names,  APPLY_SOURCE },
	{ "scaler",       "Scaler",           "Picture", &settings.scaler,       DISPLAY_SCALER_COUNT, display_scaler_tokens, display_scaler_names,  APPLY_COLOUR },
	{ "dither",       "Dither",           "Picture", &settings.dither,       DISPLAY_DITHER_COUNT, display_dither_tokens, display_dither_names,  APPLY_COLOUR },
	{ "interpolation","Interpolation",    "Picture", &settings.interpolation,TABLE_INTERP_COUNT, table_interp_tokens, table_interp_names, APPLY_LIVE },
	{ "blend",        "Blend (LCD trail)","Picture", &settings.blend,        IIR_COUNT,        table_blend_tokens, table_blend_names, APPLY_LIVE },
	{ "colour_profile","Colour profile",  "Picture", &settings.colour_profile,TABLE_PROFILE_COUNT, table_profile_tokens, table_profile_names, APPLY_COLOUR },
	{ "gb_crop",      "Game Boy crop",    "Picture", &settings.gb_crop,      N(crop_tokens),    crop_tokens,    crop_names,    APPLY_LIVE },
	{ "colourspace",  "Colour space",     "Video", &settings.colourspace, CSPACE_COUNT, table_colourspace_tokens, table_colourspace_names, APPLY_COLOUR },
	{ "colour_output","Picture writer",   "Video", &settings.colour_output, COUT_COUNT, table_colour_output_tokens, table_colour_output_names, APPLY_COLOUR },
	{ "chroma_location","Chroma siting",  "Video", &settings.chroma, CHROMA_COUNT,     table_chroma_tokens, table_chroma_names, APPLY_COLOUR, chroma_available },
	{ "speed_check",  "Speed check",      "Picture", &settings.speed_check, 2,               table_onoff_tokens, table_onoff_names, APPLY_LIVE },
	{ "osd",          "Frame rate",       "Picture", &settings.osd,        2,                table_onoff_tokens, osd_names, APPLY_LIVE },
	{ "input_viewer", "Input viewer",     "Picture", &settings.input_viewer, VIEWER_COUNT,   table_viewer_tokens, table_viewer_names, APPLY_LIVE },
	{ "frame_counter","Frame counter",    "Picture", &settings.frame_counter, 2,             table_onoff_tokens, table_onoff_names, APPLY_LIVE },
	{ "audio",        "Sound",            "Sound",   &settings.mono,         N(audio_tokens),   audio_tokens,   audio_names,   APPLY_LIVE },
	{ "audio_window", "Sound decoder",    "Sound",   &settings.audio_window, N(window_tokens),  window_tokens,  window_names,  APPLY_LIVE },
	{ "audio_swap",   "Swap left/right",  "Sound",   &settings.audio_swap,   N(onoff_tokens),   onoff_tokens,   onoff_names,   APPLY_LIVE },
	{ "audio_buffer", "Sound buffer",     "Sound",   &settings.audio_buffer, AUDIOBUF_COUNT,    table_audio_buffer_tokens, table_audio_buffer_names, APPLY_LIVE },
	{ "gb_lr",        "L/R in GB mode",   "Controls", &settings.gb_lr,       N(onoff_tokens),   onoff_tokens,   lr_names,      APPLY_LIVE },
	{ "rumble",       "Rumble",           "Controls", &settings.rumble,      N(onoff_tokens),   onoff_tokens,   onoff_names,   APPLY_LIVE },
	{ "socd",         "Opposite directions", "Controls", &settings.socd,     SOCD_COUNT,        table_socd_tokens, table_socd_names, APPLY_LIVE },
	{ "poll",         "Controller polling", "Controls", &settings.poll,      POLL_COUNT,        table_poll_tokens, table_poll_names, APPLY_LIVE },
	{ "reset_hold",   "Reset hold",       "Controls", &settings.reset_hold,  RHOLD_COUNT,       table_reset_hold_tokens, table_reset_hold_names, APPLY_LIVE },
	{ "cart_watch",   "Cartridge watch",  "Controls", &settings.cart_watch,  N(onoff_tokens),   onoff_tokens,   onoff_names,   APPLY_LIVE, NULL, watch_name },
};
const unsigned settings_option_count = N(settings_options);

const char *SettingsDevice(void)
{
	return device;
}

extern unsigned g_dvmDefaultCachePages;
extern unsigned g_dvmDefaultSectorsPerPage;

static void mount(const char *boot_path)
{
	dvmRegisterFsDriver(&g_vfatFsDriver);
	dvmRegisterFsDriver(&g_exfatFsDriver);

	/* Swiss passes "dvd:/..." when it booted us from a GC Loader. Only try
	 * the drive then: __io_gcode's startup waits on the drive, and a
	 * missing one would stall start-up. It checks for a GC Loader itself. */
	if (boot_path && !strncmp(boot_path, "dvd:", 4) &&
	    dvmProbeMountDiscIface("dvd", &__io_gcode, g_dvmDefaultCachePages, g_dvmDefaultSectorsPerPage) > 0) {
		device = "dvd";
		return;
	}

	static const struct { const char *name; DISC_INTERFACE *(*iface)(void); } devs[] = {
		{ "sd", get_io_gcsd2 }, { "carda", get_io_gcsda }, { "cardb", get_io_gcsdb },
	};
	for (unsigned i = 0; i < sizeof devs / sizeof devs[0]; i++) {
		DISC_INTERFACE *iface = devs[i].iface();
		if (iface && dvmProbeMountDiscIface(devs[i].name, iface, g_dvmDefaultCachePages, g_dvmDefaultSectorsPerPage) > 0) {
			device = devs[i].name;
			return;
		}
	}
}

/* One settings.ini line. A "profile" or "display" line sets its bundle, so
 * the lines after it (which the file has) win. Before 2026-12 "profile"
 * was the colour profile and "interpolate" an on/off switch. */
static void parse(const char *key, const char *value)
{
	if (!strcmp(key, "game")) {
		if (GameNameValid(value))
			snprintf(game, sizeof game, "%s", value);
		return;
	}
	if (PresetsSet(key, value))
		return;
	if (!strcmp(key, "profile"))
		OptionsSet(settings_options, settings_option_count, "colour_profile", value);
	else if (!strcmp(key, "interpolate"))
		OptionsSet(settings_options, settings_option_count, "interpolation", value);
}

bool SettingsInterpolate(void)
{
	switch (settings.interpolation) {
		case INTERP_ON:
			return true;
		case INTERP_AUTO: {
			double hz = VideoRefreshRate() / VideoRetracesPerDraw();
			return !(hz > 0) || fabs(hz / (4194304. / 70224.) - 1.) > .001;
		}
		default:
			return false;
	}
}

/* Test builds: settings.ini lines compiled in, after the file's, e.g.
 * EXTRA_CFLAGS='-DOGBP_TEST_SETTINGS="profile=speedrun,osd=on"' (Dolphin
 * has no GameCube SD card). */
static void test_settings(void)
{
#ifdef OGBP_TEST_SETTINGS
	char lines[] = OGBP_TEST_SETTINGS, *save, *line;
	for (line = strtok_r(lines, ",", &save); line; line = strtok_r(NULL, ",", &save)) {
		char *key, *value;
		if (OptionsSplit(line, &key, &value))
			parse(key, value);
	}
	PresetsRefresh();
#endif
}

/* ---- Per-game settings ---------------------------------------------- */

static void game_path(char *out, size_t size, const char *name)
{
	snprintf(out, size, "%s:/" OGBP_DATA_DIR "/games/%s.ini", device, name);
}

static bool make_dirs(bool games)
{
	static const char *const dirs[] = { "apps", OGBP_DATA_DIR, OGBP_DATA_DIR "/games" };
	char path[64];
	if (!device)
		return false;
	for (int i = 0; i < (games ? 3 : 2); i++) {
		snprintf(path, sizeof path, "%s:/%s", device, dirs[i]);
		mkdir(path, 0777);
	}
	return true;
}

/* Opens the game's file over the normal settings. */
static bool load_game(const char *name)
{
	char path[96], line[128];
	game_path(path, sizeof path, name);
	StorageRecover(path);
	FILE *f = fopen(path, "r");
	if (!f)
		return false;
	GameOpen();
	while (fgets(line, sizeof line, f)) {
		char *key, *value;
		if (OptionsSplit(line, &key, &value))
			GameSet(key, value);
	}
	bool ok = !ferror(f);
	fclose(f);
	if (!ok)
		GameClose();
	return ok;
}

static bool save_game(const char *name)
{
	char path[96], text[1024] = "# Open GameBoy Player settings for one game\n";
	size_t offset = strlen(text);
	game_path(path, sizeof path, name);
	int n = GameFormat(text + offset, sizeof text - offset);
	return n > 0 && (size_t)n < sizeof text - offset && make_dirs(true) && StorageReplace(path, text, offset + n);
}

const char *SettingsGame(void)
{
	return game;
}

bool SettingsSetGame(const char *name)
{
	if (!device || (*name && !GameNameValid(name)) || !SettingsSave())
		return false;
	if (!strcasecmp(name, game))
		return true;
	if (*name) {
		char path[96];
		struct stat st;
		game_path(path, sizeof path, name);
		StorageRecover(path);
		if (stat(path, &st) && !save_game(name))
			return false;
	}

	settings_t was = settings;
	GameClose();
	if (*name && !load_game(name)) {
		/* Back to the game before, whose settings were just saved. */
		if (*game)
			GameOpen();
		settings = was;
		return false;
	}
	snprintf(game, sizeof game, "%s", name);
	return SettingsSave();
}

static int by_name(const void *a, const void *b)
{
	return strcasecmp(a, b);
}

unsigned SettingsGames(char names[][GAME_NAME_MAX + 1], unsigned max)
{
	char path[64];
	unsigned count = 0;
	if (!device)
		return 0;
	snprintf(path, sizeof path, "%s:/" OGBP_DATA_DIR "/games", device);
	DIR *d = opendir(path);
	if (!d)
		return 0;
	struct dirent *e;
	while (count < max && (e = readdir(d))) {
		size_t n = strlen(e->d_name);
		if (n < 5 || n - 4 > GAME_NAME_MAX || strcasecmp(e->d_name + n - 4, ".ini"))
			continue;
		memcpy(names[count], e->d_name, n - 4);
		names[count][n - 4] = '\0';
		if (GameNameValid(names[count]))
			count++;
	}
	closedir(d);
	qsort(names, count, sizeof names[0], by_name);
	return count;
}

void SettingsLoad(const char *boot_path)
{
	PresetsInit(settings_options, settings_option_count, PRESET_HOST_GBP, &settings.profile, &settings.display);
	GameInit(settings_options, settings_option_count, game_keys);
	mount(boot_path);
	saved = settings;
	if (!device) {
		test_settings();
		return;
	}

	char path[64];
	snprintf(path, sizeof path, "%s:/" OGBP_DATA_DIR "/settings.ini", device);
	StorageRecover(path);
	FILE *f = fopen(path, "r");
	if (!f) {
		test_settings();
		return;
	}

	char line[128];
	while (fgets(line, sizeof line, f)) {
		char *key, *value;
		if (OptionsSplit(line, &key, &value))
			parse(key, value);
	}
	fclose(f);
	PresetsRefresh();
	snprintf(saved_game, sizeof saved_game, "%s", game);
	if (*game && !load_game(game))
		game[0] = '\0';
	saved = settings;
	test_settings();
}

bool SettingsSave(void)
{
	if (!memcmp(&saved, &settings, sizeof settings) && !strcmp(saved_game, game))
		return true;
	if (!make_dirs(false))
		return false;

	char path[64];
	snprintf(path, sizeof path, "%s:/" OGBP_DATA_DIR "/settings.ini", device);

	char text[3072] = "# Open GameBoy Player settings\n";
	size_t offset = strlen(text);
	if (*game)
		offset += snprintf(text + offset, sizeof text - offset, "game = %s\n", game);
	int n = GameFormatNormal(text + offset, sizeof text - offset);
	bool ok = n > 0 && (size_t)n < sizeof text - offset && StorageReplace(path, text, offset + n);
	if (ok && *game)
		ok = save_game(game);
	if (ok) {
		saved = settings;
		strcpy(saved_game, game);
	}
	return ok;
}
