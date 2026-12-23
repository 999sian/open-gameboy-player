/*
 * libgcfrontend: GBI .cli import (see cli.h). The option meanings are from
 * gbi-notes/03 (formats, scan modes, presets), 06 §3 (the file format) and
 * 10 (the Speedrunning and High-Fidelity options).
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "cli.h"
#include "presets.h"

typedef struct {
	const option_t *opts;
	unsigned count;
	cli_note_t note;
	void *user;
	cli_result_t r;
	/* --colorspace and --output-matrix combine (HF's c90 / c94). */
	char colorspace[16], output_matrix[16];
	bool have_vfilter, have_gamma;
	char vfilter[48], gamma[24];
} ctx_t;

static void say(ctx_t *c, bool applied, const char *arg, const char *fmt, ...) __attribute__((format(printf, 4, 5)));
#include <stdarg.h>
static void say(ctx_t *c, bool applied, const char *arg, const char *fmt, ...)
{
	char detail[96];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(detail, sizeof detail, fmt, ap);
	va_end(ap);
	if (applied)
		c->r.applied++;
	else
		c->r.ignored++;
	if (c->note)
		c->note(c->user, applied, arg, detail);
}

/* Sets key to token; reports it under arg. */
static bool set(ctx_t *c, const char *arg, const char *key, const char *token)
{
	const option_t *o = OptionsFind(c->opts, c->count, key);
	if (!o) {
		say(c, false, arg, "no %s setting here", key);
		return false;
	}
	if (!OptionsSet(c->opts, c->count, key, token)) {
		say(c, false, arg, "%s has no value %s", key, token);
		return false;
	}
	say(c, true, arg, "%s = %s", o->label, OptionsValueName(o));
	return true;
}

/* Sets quietly (part of an argument already reported). */
static bool set_quiet(ctx_t *c, const char *key, const char *token)
{
	return OptionsSet(c->opts, c->count, key, token);
}

static bool parse_floats(const char *s, float *v, int max, int *n)
{
	*n = 0;
	while (*s && *n < max) {
		char *end;
		float f = strtof(s, &end);
		if (end == s)
			return false;
		v[(*n)++] = f;
		s = end;
		if (*s == ':')
			s++;
		else if (*s)
			return false;
	}
	return !*s;
}

static void opt_format(ctx_t *c, char *value)
{
	static const struct { const char *gbi, *timing; } formats[] = {
		{ "ntsc", "ntsc" }, { "pal", "pal" }, { "pal-m", "pal-m" }, { "ntsc-50", "ntsc-50" },
		{ "pal-60", "pal-60" }, { "custom", "gb" }, { "custom-m", "gb-ntsc-line" },
		{ "hd60", "hd60" }, { "hd50", "hd50" }, { "hd48", "hd48" }, { "hdcustom", "hd-gb" },
	};
	char *save, *tok = strtok_r(value, ",", &save);
	if (!tok)
		return;

	bool known = false;
	for (unsigned i = 0; i < sizeof formats / sizeof formats[0]; i++) {
		if (!strcasecmp(tok, formats[i].gbi)) {
			char a[48];
			snprintf(a, sizeof a, "--format=%s", tok);
			set(c, a, "video_timing", formats[i].timing);
			known = true;
		}
	}
	if (!known) {
		char a[48];
		snprintf(a, sizeof a, "--format=%s", tok);
		say(c, false, a, "unknown format");
	}

	while ((tok = strtok_r(NULL, ",", &save))) {
		char a[64];
		snprintf(a, sizeof a, "--format=...,%s", tok);
		if (!strncasecmp(tok, "offset=", 7)) {
			float v[2] = { 0, 0 };
			int n;
			if (!parse_floats(tok + 7, v, 2, &n) || n < 1) {
				say(c, false, a, "can't read the offset");
				continue;
			}
			/* Ours moves the picture from the console's own position, in
			 * steps of 2 VI pixels across. */
			int x = (int)lrintf(v[0] / 2.f) * 2, y = (int)lrintf(v[1]);
			if (x < -32) x = -32;
			if (x > 32) x = 32;
			if (y < -16) y = -16;
			if (y > 16) y = 16;
			char tx[8], ty[8];
			snprintf(tx, sizeof tx, "%d", x);
			snprintf(ty, sizeof ty, "%d", y);
			if (!OptionsFind(c->opts, c->count, "offset_x")) {
				say(c, false, a, "no picture offset setting here");
				continue;
			}
			const option_t *ox = OptionsFind(c->opts, c->count, "offset_x");
			const option_t *oy = OptionsFind(c->opts, c->count, "offset_y");
			int keep_x = *ox->value, keep_y = oy ? *oy->value : 0;
			if (!set_quiet(c, "offset_x", tx) || (n > 1 && !set_quiet(c, "offset_y", ty))) {
				*ox->value = keep_x;
				if (oy)
					*oy->value = keep_y;
				say(c, false, a, "offset %d:%d is out of range", x, y);
				continue;
			}
			say(c, true, a, "offset %d:%d from the console's own position%s", x, n > 1 ? y : 0,
				x != (int)v[0] ? " (rounded to even)" : "");
		} else if (!strcasecmp(tok, "border")) {
			set(c, a, "picture_border", "on");
		} else if (!strcasecmp(tok, "no-border")) {
			if (OptionsFind(c->opts, c->count, "picture_border"))
				set(c, a, "picture_border", "off");
			else
				say(c, true, a, "no border is the default here");
		} else if (!strncasecmp(tok, "scaled-size=", 12) && !strcmp(tok + 12, "0x0")) {
			say(c, true, a, "1:1 is how the picture is drawn here");
		} else if (!strncasecmp(tok, "scaled-size=", 12) || !strncasecmp(tok, "size=", 5) ||
		           !strncasecmp(tok, "cropped-size=", 13)) {
			say(c, false, a, "sizes in VI pixels aren't supported; use Screen size or Scaled size");
		} else
			say(c, false, a, "unknown format modifier");
	}
}

static void opt_scan_mode(ctx_t *c, char *value)
{
	static const struct { const char *gbi, *key, *token; } tokens[] = {
		{ "interlace", "scan_mode", "480i" }, { "non-interlace", "scan_mode", "240p" },
		{ "progressive", "scan_mode", "480p" }, { "non-progressive", "scan_mode", "960i" },
		{ "quasi-interlace", "scan_mode", "480i-quasi" },
		{ "clock2x", "clock2x", "on" }, { "no-clock2x", "clock2x", "off" },
		{ "size2x", "size2x", "on" }, { "no-size2x", "size2x", "off" },
		{ "strobe", "strobe", "on" }, { "no-strobe", "strobe", "off" },
	};
	char *save, *tok;
	for (tok = strtok_r(value, ",", &save); tok; tok = strtok_r(NULL, ",", &save)) {
		char a[48];
		snprintf(a, sizeof a, "--scan-mode=%s", tok);
		bool known = false;
		for (unsigned i = 0; i < sizeof tokens / sizeof tokens[0] && !known; i++) {
			if (!strcasecmp(tok, tokens[i].gbi)) {
				set(c, a, tokens[i].key, tokens[i].token);
				known = true;
			}
		}
		if (!known)
			say(c, false, a, "unknown scan mode");
	}
}

/* --colorspace and --output-matrix, once both are read (HF §4.1 table). */
static void finish_colour(ctx_t *c)
{
	const char *cs = c->colorspace, *om = c->output_matrix;
	if (!cs[0] && !om[0])
		return;
	char a[64];
	snprintf(a, sizeof a, "--colorspace=%s%s%s", cs[0] ? cs : "ycc601", om[0] ? " --output-matrix=" : "", om);

	const char *space = NULL;
	const char *matrix = om[0] ? om : NULL;
	if (!cs[0] || !strcasecmp(cs, "ycc601"))      space = !matrix || !strcasecmp(matrix, "ycc601") ? "ycc601" :
	                                                     !strcasecmp(matrix, "ycc709") ? "ycc709" : NULL;
	else if (!strcasecmp(cs, "ycc709"))           space = !matrix || !strcasecmp(matrix, "ycc709") ? "ycc709" : NULL;
	else if (!strcasecmp(cs, "rgb601") || !strcasecmp(cs, "rgb709"))
	                                              space = !matrix || !strcasecmp(matrix, "rgb") ? "rgb709" : NULL;
	else if (!strcasecmp(cs, "ycc2020"))          space = !matrix || !strcasecmp(matrix, "ycc2020") ? "ycc2020" : NULL;
	else if (!strcasecmp(cs, "rgb2020"))          space = !matrix || !strcasecmp(matrix, "rgb") ? "rgb2020" : NULL;
	else if (!strcasecmp(cs, "ycc2100"))          space = !matrix || !strcasecmp(matrix, "ycc2020") ? "hlg2020" : NULL;
	else if (!strcasecmp(cs, "rgb2100"))          space = matrix && !strcasecmp(matrix, "ycc601") ? "hlg601" : NULL;

	if (!space) {
		say(c, false, a, "no such combination here");
		return;
	}
	if (set(c, a, "colourspace", space) && strcmp(space, "ycc601") && strcmp(space, "ycc709"))
		set_quiet(c, "colour_output", "cpu");
}

/* --vfilter and --gamma together pick one of the copy filter settings. */
static void finish_vfilter(ctx_t *c)
{
	if (!c->have_vfilter && !c->have_gamma)
		return;
	char a[96];
	snprintf(a, sizeof a, "%s%s%s%s", c->have_vfilter ? "--vfilter=" : "", c->vfilter,
		c->have_gamma ? (c->have_vfilter ? " --gamma=" : "--gamma=") : "", c->gamma);

	float v[6] = { 1, 0, 0, 1, 0, 0 }, g[2] = { 0, 0 };
	int n = 0, ng = 0;
	if (c->have_vfilter && (!parse_floats(c->vfilter, v, 6, &n) || n < 1)) {
		say(c, false, a, "can't read the filter");
		return;
	}
	if (c->have_gamma && (!parse_floats(c->gamma, g, 2, &ng) || ng < 1)) {
		say(c, false, a, "can't read the gamma");
		return;
	}
	/* GBI's rules for missing values (10 §2.4). */
	if (n == 1) { v[1] = v[2] = 0; }
	if (n == 2) { v[2] = 0; }
	if (n <= 3) { v[3] = v[0]; v[4] = v[1]; v[5] = v[2]; }
	if (n == 4) { v[4] = v[5] = 0; }
	if (n == 5) { v[5] = 0; }
	if (!c->have_vfilter)
		v[0] = v[3] = 1, v[1] = v[2] = v[4] = v[5] = 0;
	if (ng == 1)
		g[1] = g[0];

#define EQ(a, b) (fabsf((a) - (b)) < .01f)
#define TRIPLE(i, m, l, u) (EQ(v[i], m) && EQ(v[i + 1], l) && EQ(v[i + 2], u))
	bool same_gamma = !ng || EQ(g[0], g[1]);
	const char *token = NULL;
	if (same_gamma && TRIPLE(0, 1, 0, 0) && TRIPLE(3, 1, 0, 0))            token = "pass";
	else if (same_gamma && TRIPLE(0, .5f, .5f, 0) && TRIPLE(3, .5f, 0, .5f)) token = "2to1";
	else if (same_gamma && TRIPLE(0, .5f, .25f, .25f) && TRIPLE(3, .5f, .25f, .25f)) token = "deflicker";
	else if (same_gamma && TRIPLE(0, .5f, .5f, 0) && TRIPLE(3, 0, 0, 0))    token = "scanlines";
	else if (ng == 2 && EQ(g[0], 2.2f) && EQ(g[1], 1.f))                   token = "hybrid";
#undef TRIPLE
#undef EQ
	if (token)
		set(c, a, "vfilter", token);
	else
		say(c, false, a, "only GBI's documented filter recipes are supported");
}

static void opt_simple(ctx_t *c, const char *arg, const char *key, const char *value,
	const char *const *gbi, const char *const *ours)
{
	for (unsigned i = 0; gbi[i]; i++) {
		if (!strcasecmp(value, gbi[i])) {
			set(c, arg, key, ours[i]);
			return;
		}
	}
	say(c, false, arg, "unknown value");
}

static void option(ctx_t *c, const char *name, char *value)
{
	char arg[96];
	snprintf(arg, sizeof arg, "--%s%s%s", name, value ? "=" : "", value ? value : "");

	if (!strcmp(name, "format") && value) {
		opt_format(c, value);
	} else if (!strcmp(name, "scan-mode") && value) {
		opt_scan_mode(c, value);
	} else if (!strcmp(name, "colorspace") && value) {
		snprintf(c->colorspace, sizeof c->colorspace, "%s", value);
	} else if (!strcmp(name, "output-matrix") && value) {
		snprintf(c->output_matrix, sizeof c->output_matrix, "%s", value);
	} else if (!strcmp(name, "chroma-location") && value) {
		static const char *const gbi[] = { "left", "center", "right", NULL };
		opt_simple(c, arg, "chroma_location", value, gbi, gbi);
	} else if (!strcmp(name, "crop-auto") || !strcmp(name, "no-crop-auto")) {
		if (OptionsFind(c->opts, c->count, "gb_crop"))
			set(c, arg, "gb_crop", name[0] == 'n' ? "auto" : "lines");
		else
			say(c, false, arg, "the emulator knows the Game Boy screen; nothing to crop");
	} else if (!strcmp(name, "delay-video") && value) {
		int n = atoi(value);
		set(c, arg, "video_buffers", n <= 0 ? "0" : n == 1 ? "1" : "2");
	} else if (!strcmp(name, "delay-reset") && value) {
		int n = atoi(value);
		set(c, arg, "reset_hold", n <= 0 ? "off" : n < 68 ? "63" : "73");
	} else if (!strcmp(name, "poll") && value) {
		static const char *const rates[12] = {
			"vsync", "1000", "500", "350", "300", "250", "200", "150", "150", "125", "125", "100"
		};
		int n = atoi(value);
		set(c, arg, "poll", rates[n < 0 ? 0 : n > 11 ? 11 : n]);
	} else if (!strcmp(name, "vfilter") && value) {
		c->have_vfilter = true;
		snprintf(c->vfilter, sizeof c->vfilter, "%s", value);
	} else if (!strcmp(name, "gamma") && value) {
		c->have_gamma = true;
		snprintf(c->gamma, sizeof c->gamma, "%s", value);
	} else if (!strcmp(name, "blend") && value) {
		float a = strtof(value, NULL);
		set(c, arg, "blend", a >= .875f ? "off" : a >= .625f ? "0.75" : a >= .375f ? "0.5" : "0.25");
	} else if (!strcmp(name, "osd-input")) {
		/* Default 0:-64 is under the picture; the wiki's +-96:+-64 corners. */
		const char *where = "bottom";
		if (value) {
			float v[2] = { 0, -64 };
			int n;
			if (parse_floats(value, v, 2, &n) && n == 2 && v[0] != 0)
				where = v[0] < 0 ? (v[1] > 0 ? "top-left" : "bottom-left") : (v[1] > 0 ? "top-right" : "bottom-right");
			else if (n == 2 && v[1] > 0)
				where = "top-left";
		}
		set(c, arg, "input_viewer", where);
	} else if (!strcmp(name, "no-osd-input")) {
		set(c, arg, "input_viewer", "off");
	} else if (!strcmp(name, "profile") && value) {
		static const char *const gbi[] = {
			"srgb", "gambatte", "gba", "gbasp", "gbc", "gbi", "hicolour", "higan", "nds", "palm", "psp", NULL
		};
		opt_simple(c, arg, "colour_profile", value, gbi, gbi);
	} else if (!strcmp(name, "profile-intent") && value) {
		static const char *const gbi[] = { "perceptual", "relative", "saturation", "absolute", NULL };
		const char *v = value;
		for (unsigned i = 0; gbi[i]; i++)
			if (!strncasecmp(value, gbi[i], strlen(gbi[i])))
				v = gbi[i];
		opt_simple(c, arg, "profile_intent", v, gbi, gbi);
	} else if (!strcmp(name, "scaler") && value) {
		static const char *const gbi[] = { "nearest", "bilinear", "area", "box", NULL };
		opt_simple(c, arg, "scaler", value, gbi, gbi);
	} else if (!strcmp(name, "filter") && value) {
		static const char *const gbi[] = {
			"none", "blend", "deflicker", "accumulate", "scale2xex", "scale2xplus", "scale2x", "eagle2x", "scan2x", NULL
		};
		opt_simple(c, arg, "filter", value, gbi, gbi);
	} else if (!strcmp(name, "dither") && value) {
		static const char *const gbi[] = {
			"none", "threshold", "bayer8x8", "bayer4x4", "bayer2x2", "cluster8x8", "cluster4x4", NULL
		};
		opt_simple(c, arg, "dither", value, gbi, gbi);
	} else if (!strcmp(name, "aspect") && value) {
		static const char *const gbi[] = { "4:3", "16:9", NULL };
		opt_simple(c, arg, "aspect", value, gbi, gbi);
	} else if (!strcmp(name, "sound") && value) {
		char *save, *tok;
		for (tok = strtok_r(value, ",", &save); tok; tok = strtok_r(NULL, ",", &save)) {
			char a[48];
			snprintf(a, sizeof a, "--sound=%s", tok);
			if (!strcasecmp(tok, "mono") || !strcasecmp(tok, "stereo"))
				set(c, a, "audio", tok);
			else
				say(c, false, a, "the sound decoder isn't selectable here");
		}
	} else if (!strcmp(name, "control-spare") && value) {
		int n = atoi(value);
		if (n == 0 || n == 5)
			set(c, arg, "gb_lr", n ? "on" : "off");
		else
			say(c, false, arg, "only 0 (drop L/R) and 5 (pass L/R) are supported");
	} else if (!strcmp(name, "zoom") || !strcmp(name, "rotate") || !strcmp(name, "offset") ||
	           !strcmp(name, "zoom-auto") || !strcmp(name, "zoom-step")) {
		say(c, false, arg, "use Screen size and Scaled size instead");
	} else if (!strncmp(name, "overlay", 7) || !strcmp(name, "no-overlay")) {
		say(c, false, arg, "overlays aren't supported");
	} else if (!strcmp(name, "turbo") || !strncmp(name, "control", 7)) {
		say(c, false, arg, "set the controls in the menu");
	} else if (!strncmp(name, "movie", 5)) {
		say(c, false, arg, "play movies from the menu");
	} else if (!strcmp(name, "matrix") || !strncmp(name, "input-", 6) || !strncmp(name, "output-", 7) ||
	           !strcmp(name, "brightness") || !strcmp(name, "contrast") || !strcmp(name, "saturation") ||
	           !strcmp(name, "hue") || !strncmp(name, "lut3d", 5) || !strcmp(name, "palette") ||
	           !strcmp(name, "daltonize") || !strcmp(name, "anomalize") || !strcmp(name, "no-palette") ||
	           !strcmp(name, "no-lut3d")) {
		say(c, false, arg, "pick a colour profile instead");
	} else {
		say(c, false, arg, "not supported");
	}
}

/* Options that take a value (from the next line when there is no '='). */
static bool takes_value(const char *name)
{
	static const char *const with[] = {
		"format", "scan-mode", "colorspace", "output-matrix", "chroma-location", "delay-video",
		"delay-reset", "poll", "vfilter", "gamma", "blend", "profile", "profile-intent", "scaler",
		"filter", "dither", "aspect", "sound", "control-spare", "zoom", "rotate", "offset", "overlay",
		"overlay-id", "overlay-scale", "turbo", "control", "control-turbo", "control-rotate", "movie",
		"movie-record", "matrix", "input-gamma", "input-alpha", "output-gamma", "output-alpha",
		"brightness", "contrast", "saturation", "hue", "volume", "palette", "lut3d", "lut3d-order",
		"daltonize", "anomalize", "background", "zoom-step", NULL
	};
	for (unsigned i = 0; with[i]; i++)
		if (!strcmp(name, with[i]))
			return true;
	return false;
}

cli_result_t CLIImport(const option_t *opts, unsigned count, const char *name, const char *text, size_t len,
	cli_note_t note, void *user)
{
	ctx_t c = { .opts = opts, .count = count, .note = note, .user = user };

	/* The edition's own defaults first. */
	const option_t *profile = OptionsFind(opts, count, "profile");
	if (profile && name) {
		if (strstr(name, "gbisr"))
			PresetsSet("profile", "speedrun");
		else if (strstr(name, "gbihf"))
			PresetsSet("profile", "high-fidelity");
	}
	if (OptionsFind(opts, count, "display"))
		PresetsSet("display", "none");

	/* One argument per line; a copy to cut up. */
	char *buf = malloc(len + 1);
	if (!buf)
		return c.r;
	memcpy(buf, text, len);
	buf[len] = '\0';

	char *lines[256];
	unsigned n = 0;
	for (char *p = buf; *p && n < 256;) {
		char *end = p + strcspn(p, "\r\n");
		char next = *end;
		*end = '\0';
		while (*p == ' ' || *p == '\t')
			p++;
		size_t l = strlen(p);
		while (l && (p[l - 1] == ' ' || p[l - 1] == '\t'))
			p[--l] = '\0';
		if (*p)
			lines[n++] = p;
		if (!next)
			break;
		p = end + 1;
	}

	for (unsigned i = 0; i < n; i++) {
		char *line = lines[i];
		if (!strcmp(line, "--"))
			break; /* positional arguments and ## comments */
		if (line[0] == '#')
			continue;
		if (strncmp(line, "--", 2)) {
			say(&c, false, line, "not an option (a ROM or program to load?)");
			continue;
		}
		char *opt = line + 2, *value = strchr(opt, '=');
		if (value)
			*value++ = '\0';
		else if (takes_value(opt) && i + 1 < n && strncmp(lines[i + 1], "--", 2))
			value = lines[++i];
		option(&c, opt, value);
	}
	finish_colour(&c);
	finish_vfilter(&c);

	free(buf);
	PresetsMatchDisplay();
	PresetsRefresh();
	return c.r;
}
