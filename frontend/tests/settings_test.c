/*
 * libgcfrontend host tests: profiles and display presets, the GBI .cli
 * importer, SOCD cancelling, the reset hold and the copy-filter taps.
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
#include "cli.h"
#include "options.h"
#include "presets.h"
#include "tables.h"
#include "socd.h"
#include "reset_hold.h"
#include "help.h"
#include "game.h"
#include "display_auto.h"

static unsigned checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

/* A program's settings, as both programs lay theirs out. */
static int profile, display, interpolation, video_timing, scan_mode, clock2x, size2x, strobe, video_buffers,
	vfilter, blend, poll, socd, audio_buffer, reset_hold, input_viewer, frame_counter, colour_profile,
	colourspace, chroma, colour_output, scaler, dither, gb_crop, gb_lr, offset_x, offset_y, audio;

static const char *const scan_t[] = { "480i", "240p", "480p", "480i-field", "480i-quasi", "960i" };
static const char *const timing_t[] = {
	"auto", "gb", "gb-ntsc-line", "tv", "ntsc", "pal-60", "pal", "pal-m", "ntsc-50", "hd-gb", "hd60", "hd50", "hd48"
};
static const char *const switch_t[] = { "auto", "off", "on" };
static const char *const scaler_t[] = { "nearest", "bilinear", "area", "box", "sharp" };
static const char *const dither_t[] = { "none", "threshold", "bayer8x8", "bayer4x4", "bayer2x2", "cluster8x8", "cluster4x4" };
static const char *const crop_t[] = { "auto", "off", "on", "lines" };
static const char *const offx_t[] = { "-4", "-2", "0", "2", "4" };
static const char *const offy_t[] = { "-1", "0", "1" };
static const char *const audio_t[] = { "stereo", "mono" };

#define OPT(k, v, n, t) { k, k, "S", &v, n, t, t, 0, NULL, NULL }
#define TOPT(k, v, n, t) { k, k, "S", &v, n, t, t, 0, NULL, NULL }

static option_t opts[] = {
	{ "profile", "Profile", "S", &profile, PRESET_PROFILE_COUNT, preset_profile_tokens, preset_profile_names, 0, NULL, PresetsProfileValueName },
	{ "display", "Display", "S", &display, PRESET_DISPLAY_COUNT, preset_display_tokens, preset_display_names, 0, NULL, PresetsDisplayValueName },
	OPT("scan_mode", scan_mode, 6, scan_t),
	OPT("video_timing", video_timing, 13, timing_t),
	OPT("clock2x", clock2x, 3, switch_t),
	OPT("size2x", size2x, 3, switch_t),
	OPT("strobe", strobe, 2, table_onoff_tokens),
	OPT("interpolation", interpolation, TABLE_INTERP_COUNT, table_interp_tokens),
	OPT("video_buffers", video_buffers, VBUF_COUNT, table_buffers_tokens),
	OPT("vfilter", vfilter, VFILTER_COUNT, table_vfilter_tokens),
	OPT("blend", blend, IIR_COUNT, table_blend_tokens),
	OPT("poll", poll, POLL_COUNT, table_poll_tokens),
	OPT("socd", socd, SOCD_COUNT, table_socd_tokens),
	OPT("audio_buffer", audio_buffer, AUDIOBUF_COUNT, table_audio_buffer_tokens),
	OPT("reset_hold", reset_hold, RHOLD_COUNT, table_reset_hold_tokens),
	OPT("input_viewer", input_viewer, VIEWER_COUNT, table_viewer_tokens),
	OPT("frame_counter", frame_counter, 2, table_onoff_tokens),
	OPT("colour_profile", colour_profile, TABLE_PROFILE_COUNT, table_profile_tokens),
	OPT("colourspace", colourspace, CSPACE_COUNT, table_colourspace_tokens),
	OPT("chroma_location", chroma, CHROMA_COUNT, table_chroma_tokens),
	OPT("colour_output", colour_output, COUT_COUNT, table_colour_output_tokens),
	OPT("scaler", scaler, 5, scaler_t),
	OPT("dither", dither, 7, dither_t),
	OPT("gb_crop", gb_crop, 4, crop_t),
	OPT("gb_lr", gb_lr, 2, table_onoff_tokens),
	OPT("offset_x", offset_x, 5, offx_t),
	OPT("offset_y", offset_y, 3, offy_t),
	OPT("audio", audio, 2, audio_t),
};
#define NOPTS (sizeof opts / sizeof opts[0])

static const char *value(const char *key)
{
	const option_t *o = OptionsFind(opts, NOPTS, key);
	return o ? o->tokens[*o->value] : "?";
}

static const char *shown(const char *key)
{
	return OptionsValueName(OptionsFind(opts, NOPTS, key));
}

static void test_presets(void)
{
	PresetsInit(opts, NOPTS, PRESET_HOST_GBP, &profile, &display);

	/* Quick picture choices leave the timing alone. */
	int timing = video_timing;
	PresetsQuick(0);
	CHECK(!strcmp(value("colour_profile"), "gbc"));
	CHECK(!strcmp(value("blend"), "0.75"));
	PresetsQuick(1);
	CHECK(!strcmp(value("scaler"), "nearest"));
	PresetsQuick(2);
	CHECK(!strcmp(value("vfilter"), "scanlines"));
	PresetsQuick(3);
	CHECK(!strcmp(value("audio_buffer"), "low"));
	PresetsQuick(4);
	CHECK(!strcmp(value("interpolation"), "on"));
	PresetsQuick(5);
	CHECK(!strcmp(value("colour_output"), "cpu"));
	CHECK(!strcmp(value("interpolation"), "off"));
	CHECK(video_timing == timing);

	/* Standard on the GBP: interpolation on, GBI profile. */
	profile = PRESET_STANDARD;
	PresetsApplyProfile();
	CHECK(!strcmp(value("interpolation"), "on"));
	CHECK(!strcmp(value("colour_profile"), "gbi"));
	CHECK(PresetsProfileMatches());
	CHECK(!strcmp(shown("profile"), "Standard"));

	/* Speedrun through the menu path. */
	profile = PRESET_SPEEDRUN;
	CHECK(PresetsOptionChanged(OptionsFind(opts, NOPTS, "profile")));
	CHECK(!strcmp(value("interpolation"), "off"));
	CHECK(!strcmp(value("reset_hold"), "73"));
	CHECK(!strcmp(value("audio_buffer"), "low"));
	CHECK(!strcmp(value("socd"), "neutral"));
	CHECK(!strcmp(value("input_viewer"), "bottom"));
	CHECK(!strcmp(value("video_timing"), "gb"));
	CHECK(!strcmp(shown("profile"), "Speedrun"));

	/* Changing one setting: Custom. Back: Speedrun again. */
	blend = IIR_50;
	CHECK(!PresetsProfileMatches());
	CHECK(!strcmp(shown("profile"), "Custom"));
	blend = IIR_OFF;
	CHECK(!strcmp(shown("profile"), "Speedrun"));

	/* A display preset owns its keys: the profile ignores them. */
	display = 9; /* retrotink-4k */
	CHECK(!strcmp(preset_display_tokens[display], "retrotink-4k"));
	PresetsApplyDisplay();
	CHECK(!strcmp(value("colourspace"), "rgb709"));
	CHECK(!strcmp(value("colour_output"), "cpu"));
	CHECK(!strcmp(value("gb_crop"), "lines"));
	CHECK(!strcmp(value("scan_mode"), "480p"));
	CHECK(PresetsDisplayMatches());
	CHECK(PresetsProfileMatches()); /* colourspace differs from Speedrun's, but it is the display's */
	CHECK(!strcmp(shown("display"), "RetroTINK-4K"));
	/* Choosing the profile again keeps the display's keys. */
	PresetsApplyProfile();
	CHECK(!strcmp(value("colourspace"), "rgb709"));
	scan_mode = 1;
	CHECK(!strcmp(shown("display"), "Custom"));
	CHECK(!strcmp(shown("profile"), "Speedrun"));

	/* High-Fidelity: CPU output on the GBP, L/R passed. */
	display = 0;
	profile = PRESET_HIFI;
	PresetsApplyProfile();
	CHECK(!strcmp(value("colour_output"), "cpu"));
	CHECK(!strcmp(value("gb_lr"), "on"));
	CHECK(!strcmp(value("scaler"), "nearest"));
	CHECK(!strcmp(value("reset_hold"), "off"));

	/* The emulator: High-Fidelity keeps GX. */
	PresetsInit(opts, NOPTS, PRESET_HOST_EMU, &profile, &display);
	PresetsApplyProfile();
	CHECK(!strcmp(value("colour_output"), "gx"));
	profile = PRESET_STANDARD;
	PresetsApplyProfile();
	CHECK(!strcmp(value("interpolation"), "off"));
	CHECK(!strcmp(value("colour_profile"), "off"));

	/* settings.ini order: "profile" applies its bundle, later lines win. */
	CHECK(PresetsSet("profile", "speedrun"));
	CHECK(PresetsSet("blend", "0.5"));
	CHECK(!strcmp(value("blend"), "0.5"));
	CHECK(!strcmp(shown("profile"), "Custom"));
	CHECK(!PresetsSet("profile", "nonsense"));

	/* Refresh finds the bundle a loaded file matches. */
	blend = IIR_OFF;
	profile = PRESET_STANDARD;
	PresetsRefresh();
	CHECK(profile == PRESET_SPEEDRUN);

	/* Every bundle's keys and values exist in this table (a typo in a
	 * preset would silently do nothing). */
	for (int p = 0; p < PRESET_PROFILE_COUNT; p++)
		for (const preset_pair_t *q = preset_profiles[p].pairs; q->key; q++) {
			const option_t *o = OptionsFind(opts, NOPTS, q->key);
			if (!o)
				continue; /* SameBoy-only keys (run_ahead, frame_blending) */
			bool found = false;
			for (int v = 0; v < o->count; v++)
				found |= !strcmp(o->tokens[v], q->value);
			if (!found)
				printf("FAIL profile %s: %s = %s\n", preset_profiles[p].token, q->key, q->value);
			checks++;
			failures += !found;
		}
	for (int d = 0; d < PRESET_DISPLAY_COUNT; d++)
		for (const preset_pair_t *q = preset_displays[d].pairs; q->key; q++) {
			const option_t *o = OptionsFind(opts, NOPTS, q->key);
			checks++;
			if (!o) {
				failures++;
				printf("FAIL display %s: no key %s\n", preset_displays[d].token, q->key);
				continue;
			}
			bool found = false;
			for (int v = 0; v < o->count; v++)
				found |= !strcmp(o->tokens[v], q->value);
			if (!found)
				printf("FAIL display %s: %s = %s\n", preset_displays[d].token, q->key, q->value);
			failures += !found;
		}
}

static bool getenv_verbose(void) { return getenv("VERBOSE") != NULL; }

static unsigned notes_applied, notes_ignored;
static char last_ignored[128];
static void note(void *user, bool applied, const char *arg, const char *detail)
{
	(void)user;
	if (applied)
		notes_applied++;
	else {
		notes_ignored++;
		snprintf(last_ignored, sizeof last_ignored, "%s: %s", arg, detail);
	}
	if (getenv_verbose())
		printf("  %s %s (%s)\n", applied ? "+" : "-", arg, detail);
}

static cli_result_t import(const char *name, const char *text)
{
	notes_applied = notes_ignored = 0;
	last_ignored[0] = '\0';
	if (getenv_verbose())
		printf("%s:\n", name);
	return CLIImport(opts, NOPTS, name, text, strlen(text), note, NULL);
}

static void test_cli(void)
{
	PresetsInit(opts, NOPTS, PRESET_HOST_GBP, &profile, &display);
	profile = PRESET_STANDARD;
	PresetsApplyProfile();

	/* gbisr-ossc.cli as shipped (10 §6.1), with no final newline. */
	cli_result_t r = import("gbisr-ossc.cli",
		"--vfilter=.5:.5:.0:.5:.0:.5\n--format=custom,offset=0,scaled-size=0x0\n--scan-mode=non-interlace\n--\n##https://example/wiki");
	CHECK(profile == PRESET_SPEEDRUN || !strcmp(shown("profile"), "Custom"));
	CHECK(!strcmp(value("vfilter"), "2to1"));
	CHECK(!strcmp(value("video_timing"), "gb"));
	CHECK(!strcmp(value("scan_mode"), "240p"));
	CHECK(!strcmp(value("offset_x"), "0"));
	CHECK(r.ignored == 0);
	CHECK(r.applied == notes_applied && r.ignored == notes_ignored);
	CHECK(!strcmp(value("reset_hold"), "73")); /* the SR defaults underneath */

	/* gbihf-gem-hdr with CRLF, spaces, a value on the next line. */
	r = import("gbihf-gem-hdr.cli",
		"  --crop-auto \r\n--format=ntsc,offset=0,scaled-size=0x0\r\n--scan-mode=progressive\r\n--colorspace\r\nrgb2100\r\n--output-matrix=ycc601\r\n--\r\n");
	CHECK(!strcmp(value("colourspace"), "hlg601"));
	CHECK(!strcmp(value("colour_output"), "cpu"));
	CHECK(!strcmp(value("gb_crop"), "lines"));
	CHECK(!strcmp(value("video_timing"), "ntsc"));
	CHECK(!strcmp(value("scan_mode"), "480p"));
	CHECK(r.ignored == 0);
	CHECK(!strcmp(preset_display_tokens[display], "retrogem-hdr")); /* matched again */

	/* gbihf-direct-vga: strobe, poll 2, delay-video 2, hdcustom. */
	r = import("gbihf-direct-vga.cli",
		"--poll=2\n--delay-video=2\n--format=hdcustom\n--scan-mode=non-interlace,clock2x,no-size2x,strobe\n");
	CHECK(!strcmp(value("poll"), "500"));
	CHECK(!strcmp(value("video_buffers"), "2"));
	CHECK(!strcmp(value("video_timing"), "hd-gb"));
	CHECK(!strcmp(value("clock2x"), "on") && !strcmp(value("size2x"), "off") && !strcmp(value("strobe"), "on"));
	CHECK(r.ignored == 0);

	/* gbisr-vision: rotate and no-overlay are reported as ignored. */
	r = import("gbisr-vision.cli",
		"--zoom=4:2\n--rotate=90\n--poll=2\n--no-overlay\n--scaler=nearest\n--profile=srgb\n"
		"--format=custom,offset=0,scaled-size=0x0\n--scan-mode=non-interlace,clock2x\n");
	CHECK(r.ignored == 3);
	CHECK(!strcmp(value("scaler"), "nearest") && !strcmp(value("colour_profile"), "srgb"));

	/* Odd values: offset rounding and clamping, unknown options, a ROM. */
	r = import("custom.cli", "--format=custom,offset=3:-20\n--frobnicate\ngame.gba\n--sound=mono,analog\n--blend=.75\n--osd-input=-96:64\n");
	CHECK(!strcmp(value("offset_x"), "0")); /* -16 lines is outside this table: not applied */
	CHECK(!strcmp(value("audio"), "mono"));
	CHECK(!strcmp(value("blend"), "0.75"));
	CHECK(!strcmp(value("input_viewer"), "top-left"));
	CHECK(r.ignored == 4); /* the offset, --frobnicate, game.gba, analog */
	r = import("custom.cli", "--format=custom,offset=3:1\n");
	CHECK(!strcmp(value("offset_x"), "4") && !strcmp(value("offset_y"), "1") && r.ignored == 0);

	/* The hybrid scanline recipe, and an unsupported filter. */
	r = import("x.cli", "--gamma=2.2:1.\n");
	CHECK(!strcmp(value("vfilter"), "hybrid"));
	r = import("x.cli", "--vfilter=.3:.2\n");
	CHECK(r.ignored == 1);
	r = import("x.cli", "--vfilter=.5:.5:.0:.0\n");
	CHECK(!strcmp(value("vfilter"), "scanlines"));
	r = import("x.cli", "");
	CHECK(r.applied == 0 && r.ignored == 0);
}

static void test_socd(void)
{
	const socd_keys_t k = { .left = 0x20, .right = 0x10, .up = 0x40, .down = 0x80 };
	CHECK(SOCDCancel(0x30, 0, &k) == 0);           /* L+R from two sources: neutral */
	CHECK(SOCDCancel(0x31, 0, &k) == 0x01);        /* other keys stay */
	CHECK(SOCDCancel(0xC0 | 0x20, 0, &k) == 0x20); /* U+D cancel, L stays */
	CHECK(SOCDCancel(0x30, SOCDBothPairs(0x30, &k), &k) == 0x30); /* one D-pad: relaxed */
	CHECK(SOCDBothPairs(0x10, &k) == 0);
	CHECK(SOCDCancel(0x50, 0, &k) == 0x50);        /* a diagonal is fine */
}

static void test_reset_hold(void)
{
	reset_hold_t h = {0};
	CHECK(!ResetHoldTick(&h, false));
	ResetHoldPress(&h, 73);
	unsigned off = 0;
	while (ResetHoldTick(&h, off < 10)) /* released early: the 73 still count */
		off++;
	CHECK(off == 73);
	ResetHoldPress(&h, 3);
	off = 0;
	while (ResetHoldTick(&h, off < 100)) /* held longer: off while held */
		off++;
	CHECK(off == 100);
	CHECK(TableResetHoldFrames(RHOLD_73) == 73 && TableResetHoldFrames(RHOLD_OFF) == 0);
}

/* The button is down for the first frames, and its interrupt reports a press
 * in frame irq (-1: never). Returns how many frames the system is off, or 999
 * if it starts more than once. */
static unsigned frames_off(unsigned frames, unsigned down, int irq)
{
	reset_hold_t h = {0};
	unsigned off = 0, starts = 0;
	bool was = false;
	for (int f = 0; f < 300; f++) {
		bool now = ResetHoldFrame(&h, (unsigned)f < down, f == irq, frames);
		off += now;
		starts += was && !now;
		was = now;
	}
	return starts > 1 ? 999 : off;
}

static void test_reset_button(void)
{
	CHECK(frames_off(0, 0, -1) == 0);    /* nothing happens by itself */
	CHECK(frames_off(73, 0, -1) == 0);
	CHECK(frames_off(0, 1, -1) == 1);
	CHECK(frames_off(0, 100, -1) == 100); /* off while held, with no hold set, too */
	CHECK(frames_off(0, 100, 0) == 100);
	CHECK(frames_off(73, 100, 0) == 100);
	CHECK(frames_off(73, 5, 0) == 73);
	/* Pressed and let go between two frames: only the interrupt saw it. */
	CHECK(frames_off(0, 0, 0) == 1);
	CHECK(frames_off(73, 0, 0) == 73);
	/* The interrupt comes after the frame that saw the button first. */
	CHECK(frames_off(0, 3, 1) == 3);

	/* Down since before the first look, as when a menu closes: no press. */
	reset_hold_t h = { .down = true };
	CHECK(!ResetHoldFrame(&h, true, false, 73));
	CHECK(!ResetHoldFrame(&h, false, false, 73));
	CHECK(ResetHoldFrame(&h, true, false, 73));
}

static void test_tables(void)
{
	unsigned char t[7], e[7], o[7];
	bool dim;
	/* GBI's documented examples (10 §2.4). */
	TableVFilterTaps(1, 0, 0, t);
	CHECK(!memcmp(t, (unsigned char[]){ 0, 0, 21, 22, 21, 0, 0 }, 7));
	TableVFilterTaps(.5f, .25f, .25f, t);
	CHECK(!memcmp(t, (unsigned char[]){ 8, 8, 10, 12, 10, 8, 8 }, 7));
	TableVFilterTaps(.5f, .5f, 0, t);
	CHECK(!memcmp(t, (unsigned char[]){ 0, 0, 0, 16, 16, 16, 16 }, 7));
	CHECK(!TableVFilter(VFILTER_AUTO, e, o, &dim));
	CHECK(TableVFilter(VFILTER_2TO1, e, o, &dim) && memcmp(e, o, 7) && !dim);
	CHECK(TableVFilter(VFILTER_SCANLINES, e, o, &dim) && o[0] + o[1] + o[2] + o[3] + o[4] + o[5] + o[6] <= 1); /* GBI's taps: 1/64, near black */
	CHECK(TableVFilter(VFILTER_HYBRID, e, o, &dim) && dim);

	/* Poll: field-locked, and auto doubles the index at 120 Hz. */
	CHECK(TablePollRate(POLL_1000, 59.7) == 1);
	CHECK(TablePollRate(POLL_VSYNC, 59.7) == 0);
	CHECK(TablePollRate(POLL_AUTO, 59.7) == 1 && TablePollRate(POLL_AUTO, 119.5) == 2);
	CHECK(TablePollRate(POLL_100, 59.7) == 11);
	CHECK(TableBlendWeight(IIR_OFF) == 0 && TableBlendWeight(IIR_75) == 64);
}

static int v_a, v_b, v_c, v_d;
static bool hidden(void) { return false; }

static void test_help(void)
{
	CHECK(OptionsHelp("scan_mode") != NULL);
	CHECK(OptionsHelp("no_such_key") == NULL);
	for (unsigned i = 0; i < options_help_count; i++) {
		CHECK(options_help[i].key && options_help[i].text);
		CHECK(strlen(options_help[i].text) <= 70);
		for (unsigned j = 0; j < i; j++)
			CHECK(strcmp(options_help[i].key, options_help[j].key) != 0);
	}

	const option_t opts[] = {
		{ "a", "A", "V", &v_a, 2, NULL, NULL, 0, NULL, NULL },
		{ "b", "B", "P", &v_b, 2, NULL, NULL, 0, NULL, NULL },
		{ "c", "C", "V", &v_c, 2, NULL, NULL, 0, NULL, NULL },
		{ "d", "D", "S", &v_d, 2, NULL, NULL, 0, hidden, NULL },
	};
	const char *out[8];
	unsigned n = OptionsSections(opts, 4, out, 8);
	CHECK(n == 2 && !strcmp(out[0], "V") && !strcmp(out[1], "P"));
	n = OptionsSections(opts, 3, out, 1);
	CHECK(n == 1 && !strcmp(out[0], "V"));
}

static void test_display_auto(void)
{
	/* Scan mode Auto: 480p where the console is set to progressive scan
	 * and a component (or digital) cable is in; 480i otherwise. */
	CHECK(DisplayAutoScan(SCAN_AUTO, true, true) == SCAN_480P);
	CHECK(DisplayAutoScan(SCAN_AUTO, true, false) == SCAN_480I);
	CHECK(DisplayAutoScan(SCAN_AUTO, false, true) == SCAN_480I);
	CHECK(DisplayAutoScan(SCAN_240P, true, true) == SCAN_240P);
	CHECK(DisplayAutoScan(SCAN_480I, true, true) == SCAN_480I);
	/* Aspect Auto: 16:9 for what only modern displays take (31 kHz or HD
	 * timing), 4:3 for 15 kHz. */
	CHECK(DisplayAutoAspect(ASPECT_AUTO, SCAN_480P, false) == ASPECT_16_9);
	CHECK(DisplayAutoAspect(ASPECT_AUTO, SCAN_960I, false) == ASPECT_16_9);
	CHECK(DisplayAutoAspect(ASPECT_AUTO, SCAN_480I, true) == ASPECT_16_9);
	CHECK(DisplayAutoAspect(ASPECT_AUTO, SCAN_480I, false) == ASPECT_4_3);
	CHECK(DisplayAutoAspect(ASPECT_AUTO, SCAN_240P, false) == ASPECT_4_3);
	CHECK(DisplayAutoAspect(ASPECT_4_3, SCAN_480P, true) == ASPECT_4_3);
	CHECK(DisplayAutoAspect(ASPECT_16_9, SCAN_240P, false) == ASPECT_16_9);
	/* The launcher's VI: 480p is the 54 MHz clock with 480 active lines a
	 * field (VTR ACV, bits 4-13; EQU bits 0-3). The clock alone isn't
	 * enough: Dolphin presets it for NTSC whatever the mode. */
	CHECK(DisplayBootProgressive(480 << 4 | 12, 1));
	CHECK(!DisplayBootProgressive(240 << 4 | 6, 1));   /* 54 MHz, 480i timing */
	CHECK(!DisplayBootProgressive(0, 1));              /* Dolphin's preset */
	CHECK(!DisplayBootProgressive(480 << 4 | 12, 0));
	CHECK(!DisplayBootProgressive(240 << 4 | 6, 0));   /* plain 480i */
	/* Both read and written as "auto". */
	CHECK(!strcmp(display_scan_tokens[SCAN_AUTO], "auto"));
	CHECK(!strcmp(display_aspect_tokens[ASPECT_AUTO], "auto"));
}

static void test_game(void)
{
	static const char *const keys[] = { "scaler", "colour_profile", "not_here", "socd", NULL };
	unsigned n = sizeof opts / sizeof opts[0];
	char before[2048], text[2048], small[16];
	int len = OptionsFormat(opts, n, before, sizeof before);
	int normal_scaler = scaler, normal_poll = poll, normal_socd = socd;

	GameInit(opts, n, keys);
	CHECK(!GameActive());
	CHECK(GameHas(OptionsFind(opts, n, "scaler")) && !GameHas(OptionsFind(opts, n, "poll")) && !GameHas(NULL));
	GameClose(); /* nothing open: no change */
	CHECK(GameFormatNormal(text, sizeof text) == len && !strcmp(text, before));

	GameOpen();
	CHECK(GameActive());
	CHECK(GameSet("scaler", normal_scaler == 4 ? "nearest" : "sharp"));
	CHECK(!GameSet("poll", table_poll_tokens[0]) && poll == normal_poll);
	CHECK(!GameSet("nonsense", "1") && !GameSet("scaler", "nonsense") && scaler != normal_scaler);
	socd = !normal_socd; /* changed in the menu */
	CHECK(GameFormatNormal(text, sizeof text) == len && !strcmp(text, before));
	CHECK(GameFormat(text, sizeof text) == (int)strlen(text));
	CHECK(strstr(text, normal_scaler == 4 ? "scaler = nearest\n" : "scaler = sharp\n") && !strstr(text, "poll"));
	CHECK(GameFormat(small, sizeof small) == (int)strlen(text) && strlen(small) < sizeof small);
	CHECK(GameFormat(NULL, 0) == (int)strlen(text));

	/* A shared setting changed while a game is open stays changed. */
	poll = !normal_poll;
	GameOpen(); /* another game: starts from the normal values */
	CHECK(scaler == normal_scaler && socd == normal_socd && poll == !normal_poll);
	scaler = !normal_scaler;
	GameClose();
	CHECK(scaler == normal_scaler && socd == normal_socd && poll == !normal_poll && !GameActive());
	poll = normal_poll;

	CHECK(GameNameValid("TETRIS DX") && GameNameValid("a-1") && GameNameValid("ABCDEFGHIJKLMNOPQRSTUVWX"));
	CHECK(!GameNameValid("") && !GameNameValid(" A") && !GameNameValid("A ") && !GameNameValid("../A"));
	CHECK(!GameNameValid("A.B") && !GameNameValid("ABCDEFGHIJKLMNOPQRSTUVWXY"));

	char name[GAME_NAME_MAX + 1] = "";
	GameNameStep(name, 0, 1);
	CHECK(!strcmp(name, "A"));
	GameNameStep(name, 1, -1);
	CHECK(!strcmp(name, "A-"));
	GameNameStep(name, 1, 1);
	CHECK(!strcmp(name, "A "));
	GameNameStep(name, 5, 1); /* past the end */
	CHECK(!strcmp(name, "A "));
	GameNameTrim(name);
	CHECK(!strcmp(name, "A"));
	for (unsigned i = 0; i < GAME_NAME_MAX + 4; i++)
		GameNameStep(name, i, 1);
	CHECK(strlen(name) == GAME_NAME_MAX);
}

int main(void)
{
	test_presets();
	test_help();
	test_display_auto();
	test_cli();
	test_socd();
	test_reset_hold();
	test_reset_button();
	test_tables();
	test_game();
	printf("libgcfrontend settings: %u checks, %u failures\n", checks, failures);
	return failures != 0;
}
