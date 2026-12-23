/*
 * libgcfrontend: the display settings' tables, and what scan mode and
 * aspect Auto become. No libogc, so the host tests build it.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include "display_auto.h"

const char *const display_scan_tokens[SCAN_COUNT] = { "480i", "240p", "480p", "480i-field", "480i-quasi", "960i", "auto" };
const char *const display_scan_names[SCAN_COUNT]  = {
	"480i", "240p", "480p", "480i field-rendered", "480i quasi-interlace", "960i", "Auto"
};
const char *const display_scan_short[SCAN_COUNT]  = { "480i", "240p", "480p", "480i field", "480i quasi", "960i", "Auto" };
const char *const display_timing_tokens[TIMING_COUNT] = {
	"auto", "gb", "gb-ntsc-line", "tv", "ntsc", "pal-60", "pal", "pal-m", "ntsc-50", "hd-gb", "hd60", "hd50", "hd48"
};
const char *const display_timing_names[TIMING_COUNT] = {
	"Auto", "Game Boy 59.73 Hz", "GB, NTSC line rate", "Console's own", "NTSC 59.94 Hz", "PAL-60",
	"PAL 50 Hz", "PAL-M", "NTSC-50", "HD Game Boy 59.73 Hz", "HD 60 Hz", "HD 50 Hz", "HD 48 Hz"
};
const char *const display_switch_tokens[SWITCH_COUNT] = { "auto", "off", "on" };
const char *const display_switch_names[SWITCH_COUNT]  = { "Auto", "Off", "On" };
const char *const display_aspect_tokens[ASPECT_COUNT] = { "4:3", "16:9", "auto" };
const char *const display_aspect_names[ASPECT_COUNT]  = { "4:3", "16:9", "Auto" };
const char *const display_screen_tokens[DISPLAY_SCREEN_COUNT] = { "default", "normal", "full", "stretch" };
const char *const display_screen_names[DISPLAY_SCREEN_COUNT]  = { "Default", "Normal", "Full", "Stretch" };
const char *const display_filter_tokens[DISPLAY_FILTER_COUNT] = {
	"none", "blend", "deflicker", "accumulate", "scale2xex", "scale2xplus", "scale2x", "eagle2x", "scan2x",
	"scale3x"
};
const char *const display_filter_names[DISPLAY_FILTER_COUNT] = {
	"None", "Blend", "Deflicker", "Accumulate", "Scale2xEx", "Scale2x+", "Scale2x", "Eagle2x", "Scan2x",
	"Scale3x"
};
const char *const display_scaler_tokens[DISPLAY_SCALER_COUNT] = { "nearest", "bilinear", "area", "box", "sharp" };
const char *const display_scaler_names[DISPLAY_SCALER_COUNT]  = { "Nearest", "Bilinear", "Area", "Box", "Sharp bilinear" };
const char *const display_dither_tokens[DISPLAY_DITHER_COUNT] = {
	"none", "threshold", "bayer8x8", "bayer4x4", "bayer2x2", "cluster8x8", "cluster4x4"
};
const char *const display_dither_names[DISPLAY_DITHER_COUNT] = {
	"None", "Threshold", "Bayer 8x8", "Bayer 4x4", "Bayer 2x2", "Cluster 8x8", "Cluster 4x4"
};

int DisplayAutoScan(int scan, bool progressive_set, bool component)
{
	if (scan != SCAN_AUTO)
		return scan;
	return progressive_set && component ? SCAN_480P : SCAN_480I;
}

bool DisplayBootProgressive(uint16_t vtr, uint16_t clk)
{
	unsigned acv = (vtr >> 4) & 0x3FF;
	return (clk & 1) && acv >= 400;
}

int DisplayAutoAspect(int aspect, int scan, bool hd_timing)
{
	if (aspect != ASPECT_AUTO)
		return aspect;
	/* Only modern displays take 31 kHz or HD; a 15 kHz picture is most
	 * likely on a CRT. As emgba and GBI, which follow the console's
	 * progressive scan setting. */
	return scan == SCAN_480P || scan == SCAN_960I || hd_timing ? ASPECT_16_9 : ASPECT_4_3;
}
