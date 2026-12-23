/*
 * libgcfrontend: shared settings tokens and names (see tables.h).
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#include "tables.h"

#define N(a) (sizeof(a) / sizeof((a)[0]))

const char *const table_onoff_tokens[2] = { "off", "on" };
const char *const table_onoff_names[2]  = { "Off", "On" };

const char *const table_interp_tokens[] = { "off", "auto", "on" };
const char *const table_interp_names[]  = { "Off", "Auto (not at 59.73 Hz)", "On" };
_Static_assert(N(table_interp_tokens) == TABLE_INTERP_COUNT, "interp");

const char *const table_profile_tokens[] = {
	"off", "srgb", "gambatte", "gba", "gbasp", "gbc", "gbi", "hicolour", "higan", "nds", "palm", "psp"
};
const char *const table_profile_names[] = {
	"Off", "sRGB", "Gambatte", "Game Boy Advance", "GBA SP", "Game Boy Color", "GBI",
	"Hi-colour (VBA)", "higan", "Nintendo DS", "Palm", "PSP"
};
_Static_assert(N(table_profile_tokens) == TABLE_PROFILE_COUNT, "profiles");
_Static_assert(N(table_profile_names) == TABLE_PROFILE_COUNT, "profiles");

const char *const table_buffers_tokens[] = { "0", "1", "2" };
const char *const table_buffers_names[]  = { "0: racing (may tear)", "1: next retrace", "2: one queued" };
_Static_assert(N(table_buffers_tokens) == VBUF_COUNT, "buffers");

const char *const table_vfilter_tokens[] = { "auto", "pass", "2to1", "deflicker", "scanlines", "hybrid" };
const char *const table_vfilter_names[]  = {
	"Auto (deflicker in 480i)", "Pass-through", "2:1 line average", "Deflicker", "Scanlines",
	"Hybrid scanlines"
};
_Static_assert(N(table_vfilter_tokens) == VFILTER_COUNT, "vfilter");

static unsigned char tap(float v)
{
	/* Clamped to [0, 63] and truncated. */
	return v <= 0.f ? 0 : v >= 63.f ? 63 : (unsigned char)v;
}

void TableVFilterTaps(float m, float l, float u, unsigned char t[7])
{
	float c = m * 64.f / 3.f;
	if (l == 0.f && u == 0.f) {
		t[0] = t[1] = t[5] = t[6] = 0;
		t[2] = tap(c - 1.f / 3.f); t[3] = tap(c + 4.f / 3.f); t[4] = tap(c - 1.f / 3.f);
	} else if (u == 0.f) {
		t[0] = t[1] = t[2] = 0;
		t[3] = tap(32.f * m); t[4] = tap(32.f * m + .5f); t[5] = tap(32.f * l + .5f); t[6] = tap(32.f * l);
	} else if (l == 0.f) {
		t[0] = tap(32.f * u); t[1] = tap(32.f * u + .5f); t[2] = tap(32.f * m + .5f); t[3] = tap(32.f * m);
		t[4] = t[5] = t[6] = 0;
	} else {
		t[0] = tap(32.f * u); t[1] = tap(32.f * u + .5f);
		t[2] = tap(c - 1.f / 3.f); t[3] = tap(c + 4.f / 3.f); t[4] = tap(c - 1.f / 3.f);
		t[5] = tap(32.f * l + .5f); t[6] = tap(32.f * l);
	}
}

bool TableVFilter(int vfilter, unsigned char even[7], unsigned char odd[7], bool *odd_dim)
{
	*odd_dim = false;
	switch (vfilter) {
		case VFILTER_PASS:      /* --vfilter=1 */
			TableVFilterTaps(1.f, 0.f, 0.f, even);
			TableVFilterTaps(1.f, 0.f, 0.f, odd);
			return true;
		case VFILTER_2TO1:      /* --vfilter=.5:.5:0:.5:0:.5 (OSSC/XRGB 240p) */
			TableVFilterTaps(.5f, .5f, 0.f, even);
			TableVFilterTaps(.5f, 0.f, .5f, odd);
			return true;
		case VFILTER_DEFLICKER: /* --vfilter=.5:.25:.25, libogc's own */
			TableVFilterTaps(.5f, .25f, .25f, even);
			TableVFilterTaps(.5f, .25f, .25f, odd);
			return true;
		case VFILTER_SCANLINES: /* --vfilter=.5:.5:0:0: odd lines black */
			TableVFilterTaps(.5f, .5f, 0.f, even);
			TableVFilterTaps(0.f, 0.f, 0.f, odd);
			return true;
		case VFILTER_HYBRID:    /* --gamma=2.2:1. */
			TableVFilterTaps(1.f, 0.f, 0.f, even);
			TableVFilterTaps(1.f, 0.f, 0.f, odd);
			*odd_dim = true;
			return true;
		default:
			return false;
	}
}

const char *const table_blend_tokens[] = { "off", "0.75", "0.5", "0.25" };
const char *const table_blend_names[]  = { "Off", "0.75 (light)", "0.5", "0.25 (heavy)" };
_Static_assert(N(table_blend_tokens) == IIR_COUNT, "blend");

unsigned TableBlendWeight(int blend)
{
	switch (blend) {
		case IIR_75: return 64;
		case IIR_50: return 128;
		case IIR_25: return 192;
		default:     return 0;
	}
}

const char *const table_poll_tokens[] = {
	"auto", "vsync", "1000", "500", "350", "300", "250", "200", "150", "125", "100"
};
const char *const table_poll_names[] = {
	"Auto (about 1000 Hz)", "Once a field", "1000 Hz", "500 Hz", "350 Hz", "300 Hz", "250 Hz", "200 Hz",
	"150 Hz", "125 Hz", "100 Hz"
};
_Static_assert(N(table_poll_tokens) == POLL_COUNT, "poll");

unsigned TablePollRate(int poll, double field_hz)
{
	/* GBI's --poll index for each setting (7 and 9 as the wiki's 150 and
	 * 125 Hz; 8 and 10 are the same rows). */
	static const unsigned index[POLL_COUNT] = { 1, 0, 1, 2, 3, 4, 5, 6, 7, 9, 11 };
	if (poll == POLL_AUTO)
		return field_hz > 90. ? 2 : 1; /* as GBI's 120 Hz presets: --poll=2 */
	return poll >= 0 && poll < POLL_COUNT ? index[poll] : 1;
}

const char *const table_viewer_tokens[] = {
	"off", "bottom", "top-left", "top-right", "bottom-left", "bottom-right"
};
const char *const table_viewer_names[] = {
	"Off", "Bottom", "Top left", "Top right", "Bottom left", "Bottom right"
};
_Static_assert(N(table_viewer_tokens) == VIEWER_COUNT, "viewer");

const char *const table_socd_tokens[] = { "off", "neutral" };
const char *const table_socd_names[]  = { "Off (both reach the game)", "Neutral (cancel)" };
_Static_assert(N(table_socd_tokens) == SOCD_COUNT, "socd");

const char *const table_audio_buffer_tokens[] = { "normal", "low" };
const char *const table_audio_buffer_names[]  = { "Normal", "Low (at most 48 ms)" };
_Static_assert(N(table_audio_buffer_tokens) == AUDIOBUF_COUNT, "audio buffer");

const char *const table_reset_hold_tokens[] = { "off", "63", "73" };
const char *const table_reset_hold_names[]  = {
	"Off", "63 frames (Start-up Disc, 50 Hz)", "73 frames (Start-up Disc)"
};
_Static_assert(N(table_reset_hold_tokens) == RHOLD_COUNT, "reset hold");

unsigned TableResetHoldFrames(int hold)
{
	return hold == RHOLD_63 ? 63 : hold == RHOLD_73 ? 73 : 0;
}

const char *const table_colourspace_tokens[] = {
	"ycc601", "ycc709", "rgb709", "ycc2020", "rgb2020", "hlg601", "hlg2020"
};
const char *const table_colourspace_names[] = {
	"YCbCr BT.601", "YCbCr BT.709", "RGB limited (CPU)", "YCbCr BT.2020 (CPU)", "RGB BT.2020 (CPU)",
	"HLG via BT.601 (CPU)", "HLG YCbCr BT.2100 (CPU)"
};
_Static_assert(N(table_colourspace_tokens) == CSPACE_COUNT, "colourspace");

const char *const table_chroma_tokens[] = { "left", "center", "right" };
const char *const table_chroma_names[]  = { "Left", "Centre", "Right" };
_Static_assert(N(table_chroma_tokens) == CHROMA_COUNT, "chroma");

const char *const table_colour_output_tokens[] = { "gx", "cpu" };
const char *const table_colour_output_names[]  = { "GX (filters, interpolation)", "CPU (exact colour)" };
_Static_assert(N(table_colour_output_tokens) == COUT_COUNT, "colour output");
