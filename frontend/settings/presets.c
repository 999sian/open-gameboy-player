/*
 * libgcfrontend: profiles and display presets (see presets.h).
 *
 * The bundles follow gbi-notes/10: §8.2 (Speedrun), §8.3 (High-Fidelity),
 * §6 (GBI's shipped .cli presets, which the display presets reproduce),
 * and §1 (the editions' defaults). Standard is both programs' defaults, as
 * GBI's Standard Edition is.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#include <string.h>
#include <strings.h>
#include "presets.h"

#define EMU PRESET_HOST_EMU
#define GBP PRESET_HOST_GBP

/* Settings every profile sets, so that choosing one undoes another. */
static const preset_pair_t standard[] = {
	{ "interpolation",   "off",  EMU },  /* the game runs at the display's rate */
	{ "interpolation",   "on",   GBP },  /* GBI Standard always interpolates */
	{ "video_timing",    "auto", EMU },
	{ "video_timing",    "gb",   GBP },
	{ "video_buffers",   "1" },
	{ "vfilter",         "auto" },
	{ "blend",           "off" },
	{ "poll",            "1000" },       /* GBI's default --poll=1 */
	{ "socd",            "off" },        /* Standard has no cancelling */
	{ "audio_buffer",    "normal" },
	{ "reset_hold",      "off" },
	{ "input_viewer",    "off" },
	{ "frame_counter",   "off" },
	{ "colour_profile",  "off",  EMU },  /* SameBoy's colour correction */
	{ "colour_profile",  "gbi",  GBP },  /* GBI's default --profile */
	{ "colourspace",     "ycc601" },
	{ "chroma_location", "center" },
	{ "colour_output",   "gx" },
	{ "scaler",          "area" },
	{ "dither",          "threshold" },
	{ "gb_lr",           "off",  GBP },  /* Std masks L/R in GB mode */
	{ NULL }
};

/* 10 §8.2: lowest, most predictable latency, the picture as the Game Boy
 * made it, verifiable captures. */
static const preset_pair_t speedrun[] = {
	{ "interpolation",   "off" },        /* the newest frame, once */
	{ "video_timing",    "gb" },         /* 59.7275 Hz: one frame a retrace */
	{ "video_buffers",   "1" },          /* SR --delay-video default */
	{ "vfilter",         "pass" },       /* SR --vfilter default 1:0:0 */
	{ "blend",           "off" },
	{ "poll",            "1000" },
	{ "socd",            "neutral" },    /* SR's relaxed cancelling */
	{ "audio_buffer",    "low" },        /* SR's 4-buffer ring */
	{ "reset_hold",      "73" },         /* SR --delay-reset default */
	{ "input_viewer",    "bottom" },     /* SR --osd-input */
	{ "frame_counter",   "on" },
	{ "colour_profile",  "srgb" },       /* no colour correction */
	{ "colourspace",     "ycc601" },
	{ "chroma_location", "center" },
	{ "colour_output",   "gx" },
	{ "scaler",          "area" },       /* SR --scaler default */
	{ "dither",          "none" },       /* SR has no dither stage */
	{ "run_ahead",       "off",  EMU },  /* not allowed on most boards */
	{ "frame_blending",  "off",  EMU },
	{ "gb_lr",           "off",  GBP },  /* SR --control-spare=0 */
	{ NULL }
};

/* 10 §8.3: the most accurate signal for the display chain. */
static const preset_pair_t hifi[] = {
	{ "interpolation",   "off" },
	{ "video_timing",    "gb" },         /* HF's custom 59.7276 Hz */
	{ "video_buffers",   "1" },
	{ "vfilter",         "pass" },
	{ "blend",           "off" },
	{ "poll",            "1000" },
	{ "socd",            "neutral" },
	{ "audio_buffer",    "low" },
	{ "reset_hold",      "off" },        /* HF --delay-reset default 0 */
	{ "input_viewer",    "off" },
	{ "frame_counter",   "off" },
	{ "colour_profile",  "srgb" },       /* HF: identity matrix, 2.2 in and out */
	{ "colourspace",     "ycc601" },     /* HF's default */
	{ "chroma_location", "center" },
	{ "colour_output",   "gx",   EMU },  /* the CPU writer costs the emulator time */
	{ "colour_output",   "cpu",  GBP },  /* HF writes the XFB on the CPU */
	{ "scaler",          "nearest" },    /* HF: integer replication */
	{ "dither",          "none" },
	{ "run_ahead",       "off",  EMU },
	{ "frame_blending",  "off",  EMU },
	{ "gb_lr",           "on",   GBP },  /* HF --control-spare=5 */
	{ NULL }
};

const preset_t preset_profiles[PRESET_PROFILE_COUNT] = {
	{ "standard", "Standard", "GBI Standard Edition defaults (gbi-notes/10 §1)", standard },
	{ "speedrun", "Speedrun", "GBI Speedrunning Edition (gbi-notes/10 §2, §8.2)", speedrun },
	{ "high-fidelity", "High-Fidelity", "GBI High-Fidelity Edition (gbi-notes/10 §4, §8.3)", hifi },
};
const char *const preset_profile_tokens[PRESET_PROFILE_COUNT] = { "standard", "speedrun", "high-fidelity" };
const char *const preset_profile_names[PRESET_PROFILE_COUNT]  = { "Standard", "Speedrun", "High-Fidelity" };

/* ---- Display presets (10 §6; 03 §3) ---------------------------------- */

static const preset_pair_t none[] = { { NULL } };

/* gbisr-direct-hdmi: GCVideo-DVI, 480p at 59.7276 Hz, 1:1. */
static const preset_pair_t gcvideo_480p[] = {
	{ "scan_mode", "480p" }, { "video_timing", "gb" }, { "offset_x", "0", EMU }, { NULL }
};
/* gbihf-direct-hdmi: hd60 interlace, clock2x and size2x (4:4:4 on GCVideo). */
static const preset_pair_t gcvideo_hd[] = {
	{ "scan_mode", "480i" }, { "video_timing", "hd60" }, { "clock2x", "on" }, { "size2x", "on" }, { NULL }
};
/* gbihf-direct-vga: hdcustom 240p at 119.5 Hz with strobe, triple
 * buffering, poll 2. */
static const preset_pair_t crt_vga[] = {
	{ "scan_mode", "240p" }, { "video_timing", "hd-gb" }, { "clock2x", "on" }, { "size2x", "off" },
	{ "strobe", "on" }, { "video_buffers", "2" }, { "poll", "500" }, { NULL }
};
/* gbihf-direct-ypbpr: component into an HDTV, 1080i60 with BT.709. */
static const preset_pair_t component_hdtv[] = {
	{ "scan_mode", "960i" }, { "video_timing", "hd60" }, { "colourspace", "ycc709" }, { NULL }
};
/* gbisr-ossc: 240p at 59.7276 Hz for line multiplying. GBI's 2:1 copy
 * filter averages the line pairs of its 480-line EFB; here 240p renders
 * 240 lines, so the copy passes them through. */
static const preset_pair_t ossc[] = {
	{ "scan_mode", "240p" }, { "video_timing", "gb" }, { "vfilter", "pass" }, { "offset_x", "0", EMU },
	{ NULL }
};
/* gbihf-ossc: 360p on HD timing (18-22 kHz). */
static const preset_pair_t ossc_hd[] = {
	{ "scan_mode", "240p" }, { "video_timing", "hd60" }, { NULL }
};
/* gbihf-ossc+carby: 240p without the 54 MHz clock or size2x (Carby needs
 * the 27 MHz encoder path), chroma sited left. */
static const preset_pair_t ossc_carby[] = {
	{ "scan_mode", "240p" }, { "video_timing", "gb" }, { "clock2x", "off" }, { "size2x", "off" },
	{ "chroma_location", "left" }, { NULL }
};
/* gbisr-xrgb / gbihf-xrgb: Framemeister, 240p on custom-m. */
static const preset_pair_t xrgb[] = {
	{ "scan_mode", "240p" }, { "video_timing", "gb-ntsc-line" }, { "vfilter", "pass" }, { NULL }
};
/* gbihf-rt4k-hdmi: RetroTINK-4K, 480p 59.7276 Hz, limited-range RGB,
 * GB black lines cropped. */
static const preset_pair_t rt4k[] = {
	{ "scan_mode", "480p" }, { "video_timing", "gb" }, { "colourspace", "rgb709" },
	{ "colour_output", "cpu" }, { "gb_crop", "lines", GBP }, { NULL }
};
/* gbi-rt5x+carby (Standard): RetroTINK-5X, 480p NTSC, nearest. */
static const preset_pair_t rt5x_carby[] = {
	{ "scan_mode", "480p" }, { "video_timing", "ntsc" }, { "scaler", "nearest" }, { "dither", "bayer2x2" },
	{ NULL }
};
/* gbihf-gem-sdr: PixelFX RetroGEM, 480p NTSC 1:1, black lines cropped. */
static const preset_pair_t gem_sdr[] = {
	{ "scan_mode", "480p" }, { "video_timing", "ntsc" }, { "colourspace", "ycc601" },
	{ "gb_crop", "lines", GBP }, { NULL }
};
/* gbihf-gem-hdr: the same with HLG BT.2020 through the BT.601 matrix
 * (set the GEM to inject HDR = HLG, 10 §4.7). */
static const preset_pair_t gem_hdr[] = {
	{ "scan_mode", "480p" }, { "video_timing", "ntsc" }, { "colourspace", "hlg601" },
	{ "colour_output", "cpu" }, { "gb_crop", "lines", GBP }, { NULL }
};
/* gbisr-vision: Datapath VisionRGB capture, 240p 119.5 Hz raw: nearest,
 * sRGB, poll 2. GBI also rotates the picture 90 degrees; that isn't
 * offered here. */
static const preset_pair_t vision[] = {
	{ "scan_mode", "240p" }, { "video_timing", "gb" }, { "clock2x", "on" }, { "poll", "500" },
	{ "scaler", "nearest" }, { "colour_profile", "srgb" }, { NULL }
};

const preset_t preset_displays[PRESET_DISPLAY_COUNT] = {
	{ "none",           "None",                     "", none },
	{ "gcvideo-480p",   "GCVideo HDMI, 480p",       "gbisr-direct-hdmi (gbi-notes/10 §6.1)", gcvideo_480p },
	{ "gcvideo-hd",     "GCVideo HDMI, HD 4:4:4",   "gbihf-direct-hdmi (gbi-notes/10 §6.2)", gcvideo_hd },
	{ "crt-vga",        "CRT monitor (VGA) strobe", "gbihf-direct-vga (gbi-notes/10 §6.2)", crt_vga },
	{ "component-hdtv", "Component to HDTV",        "gbihf-direct-ypbpr (gbi-notes/10 §6.2)", component_hdtv },
	{ "ossc",           "OSSC 240p",                "gbisr-ossc (gbi-notes/10 §6.1)", ossc },
	{ "ossc-hd",        "OSSC 360p (HD timing)",    "gbihf-ossc (gbi-notes/10 §6.2)", ossc_hd },
	{ "ossc-carby",     "OSSC + Carby",             "gbihf-ossc+carby (gbi-notes/10 §6.2)", ossc_carby },
	{ "xrgb-mini",      "XRGB-mini Framemeister",   "gbisr-xrgb, gbihf-xrgb (gbi-notes/10 §6)", xrgb },
	{ "retrotink-4k",   "RetroTINK-4K",             "gbihf-rt4k-hdmi (gbi-notes/10 §6.2)", rt4k },
	{ "retrotink-5x",   "RetroTINK-5X + Carby",     "gbi-rt5x+carby (gbi-notes/03 §3)", rt5x_carby },
	{ "retrogem-sdr",   "RetroGEM SDR",             "gbihf-gem-sdr (gbi-notes/10 §6.2)", gem_sdr },
	{ "retrogem-hdr",   "RetroGEM HDR (HLG)",       "gbihf-gem-hdr (gbi-notes/10 §4.7, §6.2)", gem_hdr },
	{ "vision",         "Datapath Vision capture",  "gbisr-vision (gbi-notes/10 §6.1)", vision },
};
const char *const preset_display_tokens[PRESET_DISPLAY_COUNT] = {
	"none", "gcvideo-480p", "gcvideo-hd", "crt-vga", "component-hdtv", "ossc", "ossc-hd", "ossc-carby",
	"xrgb-mini", "retrotink-4k", "retrotink-5x", "retrogem-sdr", "retrogem-hdr", "vision"
};
const char *const preset_display_names[PRESET_DISPLAY_COUNT] = {
	"None", "GCVideo HDMI, 480p", "GCVideo HDMI, HD 4:4:4", "CRT monitor (VGA) strobe", "Component to HDTV",
	"OSSC 240p", "OSSC 360p (HD timing)", "OSSC + Carby", "XRGB-mini Framemeister", "RetroTINK-4K",
	"RetroTINK-5X + Carby", "RetroGEM SDR", "RetroGEM HDR (HLG)", "Datapath Vision capture"
};

/* ---- Applying and matching ------------------------------------------- */

static const option_t *table;
static unsigned table_count, host;
static int *profile_value, *display_value;

void PresetsInit(const option_t *opts, unsigned count, unsigned h, int *profile, int *display)
{
	table = opts;
	table_count = count;
	host = h;
	profile_value = profile;
	display_value = display;
}

static bool for_host(const preset_pair_t *p)
{
	return !p->hosts || (p->hosts & host);
}

const char *PresetsValue(const preset_t *p, const char *key)
{
	for (const preset_pair_t *q = p->pairs; q->key; q++)
		if (for_host(q) && !strcmp(q->key, key))
			return q->value;
	return NULL;
}

static const preset_t *chosen_display(void)
{
	int d = display_value ? *display_value : 0;
	return d > 0 && d < PRESET_DISPLAY_COUNT ? &preset_displays[d] : NULL;
}

static const preset_t *chosen_profile(void)
{
	int p = profile_value ? *profile_value : 0;
	return &preset_profiles[p >= 0 && p < PRESET_PROFILE_COUNT ? p : 0];
}

/* The token's index in o, or -1. */
static int token_index(const option_t *o, const char *token)
{
	for (int v = 0; v < o->count; v++)
		if (!strcasecmp(o->tokens[v], token))
			return v;
	return -1;
}

static unsigned apply(const preset_t *p, const preset_t *except)
{
	unsigned n = 0;
	for (const preset_pair_t *q = p->pairs; q->key; q++) {
		if (!for_host(q) || (except && PresetsValue(except, q->key)))
			continue;
		if (OptionsSet(table, table_count, q->key, q->value))
			n++;
	}
	return n;
}

static bool matches(const preset_t *p, const preset_t *except)
{
	for (const preset_pair_t *q = p->pairs; q->key; q++) {
		if (!for_host(q) || (except && PresetsValue(except, q->key)))
			continue;
		const option_t *o = OptionsFind(table, table_count, q->key);
		if (!o)
			continue; /* this program hasn't that setting */
		if (*o->value != token_index(o, q->value))
			return false;
	}
	return true;
}

unsigned PresetsApplyProfile(void)
{
	return table ? apply(chosen_profile(), chosen_display()) : 0;
}

unsigned PresetsApplyDisplay(void)
{
	const preset_t *d = chosen_display();
	return table && d ? apply(d, NULL) : 0;
}

bool PresetsProfileMatches(void)
{
	return !table || matches(chosen_profile(), chosen_display());
}

bool PresetsDisplayMatches(void)
{
	const preset_t *d = chosen_display();
	return !table || !d || matches(d, NULL);
}

void PresetsRefresh(void)
{
	if (!table)
		return;
	/* A chosen display preset that no longer matches stays chosen
	 * ("Custom"), unless another one matches. */
	if (display_value && !PresetsDisplayMatches()) {
		int was = *display_value;
		if (!PresetsMatchDisplay())
			*display_value = was;
	}
	if (profile_value && !PresetsProfileMatches()) {
		for (int p = 0; p < PRESET_PROFILE_COUNT; p++) {
			if (matches(&preset_profiles[p], chosen_display())) {
				*profile_value = p;
				break;
			}
		}
	}
}

static unsigned pair_count(const preset_t *p)
{
	unsigned n = 0;
	for (const preset_pair_t *q = p->pairs; q->key; q++)
		if (for_host(q) && OptionsFind(table, table_count, q->key))
			n++;
	return n;
}

int PresetsMatchDisplay(void)
{
	int best = 0;
	unsigned best_n = 0;
	if (!table)
		return 0;
	for (int d = 1; d < PRESET_DISPLAY_COUNT; d++) {
		unsigned n = pair_count(&preset_displays[d]);
		if (n > best_n && matches(&preset_displays[d], NULL)) {
			best = d;
			best_n = n;
		}
	}
	if (display_value)
		*display_value = best;
	return best;
}

const char *PresetsProfileValueName(void)
{
	return PresetsProfileMatches() ? NULL : "Custom";
}

const char *PresetsDisplayValueName(void)
{
	return PresetsDisplayMatches() ? NULL : "Custom";
}

bool PresetsOptionChanged(const option_t *o)
{
	if (!o)
		return false;
	if (o->value == profile_value) {
		PresetsApplyProfile();
		return true;
	}
	if (o->value == display_value) {
		PresetsApplyDisplay();
		return true;
	}
	return false;
}

bool PresetsSet(const char *key, const char *value)
{
	if (!table || !OptionsSet(table, table_count, key, value))
		return false;
	PresetsOptionChanged(OptionsFind(table, table_count, key));
	return true;
}

/* Presentation only. Leave the console timing, model and bindings alone. */
const char *const quick_names[QUICK_COUNT] = {
	"Original LCD", "Pixel Perfect", "CRT", "Low Latency", "Smooth Motion", "High Fidelity"
};
const char *const quick_help[QUICK_COUNT] = {
	"LCD colour and a light trail on moving objects.",
	"Nearest sampling at 2x. Best on a 480-line display.",
	"Scanlines and softer edges for a CRT look.",
	"Newest picture and short sound buffers. Less protection against audio gaps.",
	"Blend frames across refreshes. Motion can look softer.",
	"Direct CPU output. Skips GX filtering and frame blending."
};

void PresetsQuick(unsigned i)
{
	if (i >= QUICK_COUNT)
		return;
	PresetsSet("auto_lcd", "off");
	PresetsSet("filter", "none");
	PresetsSet("colour_output", i == 5 ? "cpu" : "gx");
	PresetsSet("colourspace", "ycc601");
	PresetsSet("colour_profile", i == 0 ? "gbc" : "off");
	PresetsSet("interpolation", i == 4 ? "on" : "off");
	PresetsSet("blend", i == 0 ? "0.75" : "off");
	PresetsSet("frame_blending", "off");
	PresetsSet("scaled_size", i == 1 ? "2x" : "auto");
	PresetsSet("screen", i == 1 ? "normal" : "default");
	PresetsSet("scaler", i == 1 ? "nearest" : i == 2 ? "bilinear" : "area");
	PresetsSet("vfilter", i == 2 ? "scanlines" : "pass");
	PresetsSet("audio_buffer", i == 3 || i == 5 ? "low" : "normal");
	PresetsSet("video_buffers", "1");
	PresetsRefresh();
}
