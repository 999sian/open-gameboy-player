/*
 * libgcfrontend: display settings and the VI set-up (see display.h).
 *
 * Copyright (c) 2026 SameBoy GC contributors.
 * Copyright (c) 2026 Open GameBoy Player contributors.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include <stdio.h>
#include <gccore.h>
#include "display.h"
#include "display_auto.h"
#include "state.h"
#include "video.h"

/* The token and name tables are in display_auto.c (no libogc, host-tested). */

_Static_assert(DISPLAY_FILTER_COUNT == FILTER_NORMAL2X, "filter table");
_Static_assert(DISPLAY_SCALER_COUNT == SCALER_MAX, "scaler table");
_Static_assert(DISPLAY_DITHER_COUNT == DITHER_MAX, "dither table");
_Static_assert(DISPLAY_SCREEN_COUNT == SM_MAX, "screen table");

unsigned DisplayFilterScale(int filter)
{
	switch (filter) {
		case FILTER_SCALE2XEX:
		case FILTER_SCALE2XPLUS:
		case FILTER_SCALE2X:
		case FILTER_EAGLE2X:
		case FILTER_SCAN2X:
			return 2;
		case FILTER_SCALE3X:
			return 3;
		default:
			return 1;
	}
}

static uint32_t tv_standard(void)
{
	switch (VIDEO_GetCurrentTvMode()) {
		case VI_PAL:     return VI_PAL;
		case VI_MPAL:    return VI_MPAL;
		case VI_EURGB60: return VI_EURGB60;
		default:         return VI_NTSC;
	}
}

/* Holding B at power-on forces 480i, in case the saved mode doesn't show. */
static bool safe_mode_requested(void)
{
	PAD_Init();
	for (int i = 0; i < 3; i++) {
		VIDEO_WaitVSync();
		PAD_ScanPads();
	}
	for (int chan = 0; chan < PAD_CHANMAX; chan++)
		if (PAD_ButtonsHeld(chan) & PAD_BUTTON_B)
			return true;
	return false;
}

/* The VI format for a timing setting (GBI's --format). */
static uint32_t timing_format(int timing, int scan)
{
	switch (timing) {
		case TIMING_GB:           return VIR_CUSTOM;
		case TIMING_GB_NTSC_LINE: return VIR_MCUSTOM;
		case TIMING_NTSC:         return VIR_NTSC;
		case TIMING_PAL60:        return VIR_EURGB60;
		case TIMING_PAL:          return VIR_PAL;
		case TIMING_PALM:         return VIR_MPAL;
		case TIMING_NTSC50:       return VIR_DEBUG_PAL;
		case TIMING_HD_GB:        return VIR_HDCUSTOM;
		case TIMING_HD60:         return VIR_HD60;
		case TIMING_HD50:         return VIR_HD50;
		case TIMING_HD48:         return VIR_HD48;
		case TIMING_TV:           return tv_standard();
		default:
			/* The Game Boy's own rate where its timing is exact, unless the
			 * console is set to 50 Hz PAL. */
			if ((scan == SCAN_240P || scan == SCAN_480P) && tv_standard() != VI_PAL)
				return VIR_CUSTOM;
			return tv_standard();
	}
}

static void describe(const video_mode_t *m, int scan, int aspect, char *desc, size_t size)
{
	static const char *const lines[][SCAN_COUNT] = {
		{ "480i", "240p", "480p", "480i field", "480i quasi", "960i" },
		{ "576i", "288p", "576p", "576i field", "576i quasi", "1152i" },
		{ "720i", "360p", "540p", "720i field", "720i quasi", "1080i" },
	};
	const char *name;
	int family = m->fmt >= VIR_HD60 ? 2 : (m->fmt == VIR_PAL || m->fmt == VIR_DEBUG_PAL) ? 1 : 0;

	switch (m->fmt) {
		case VIR_CUSTOM:   name = "GB";    break;
		case VIR_MCUSTOM:  name = "GB-M";  break;
		case VIR_HDCUSTOM: name = "HD GB"; break;
		case VIR_HD60: case VIR_HD50: case VIR_HD48: name = "HD"; break;
		case VIR_PAL:      name = "PAL";   break;
		case VIR_MPAL:     name = "PAL-M"; break;
		case VIR_EURGB60:  name = "PAL-60"; break;
		case VIR_DEBUG_PAL: name = "NTSC-50"; break;
		default:           name = "NTSC";
	}
	snprintf(desc, size, "%s %s%s%s %.2f Hz%s", lines[family][scan], name,
		m->flags & VIR_CLOCK_54MHZ && !(m->flags & VIR_ENHANCED) ? " 54MHz" : "",
		m->flags & VIR_STEREO ? " 2x" : "", VideoRefreshRate(), aspect == ASPECT_16_9 ? " 16:9" : "");
}

static bool boot_progressive;

void DisplayNoteBootVideo(void)
{
	boot_progressive = DisplayBootProgressive(*(volatile uint16_t *)0xCC002000,
	                                          *(volatile uint16_t *)0xCC00206C);
}

int DisplaySetup(const display_config_t *cfg, char *desc, size_t size)
{
	int scan = DisplayAutoScan(cfg->scan_mode, SYS_GetProgressiveScan() || boot_progressive,
	                           VIDEO_HaveComponentCable());
	int timing = cfg->timing;
	int clock2x = cfg->clock2x, size2x = cfg->size2x;

	if (safe_mode_requested()) {
		scan = SCAN_480I;
		timing = TIMING_TV;
		clock2x = size2x = SWITCH_OFF; /* 27 MHz, as Swiss and games send */
	}
	/* 31 kHz modes need a component (or digital) cable. */
	if ((scan == SCAN_480P || scan == SCAN_960I) && !VIDEO_HaveComponentCable())
		scan = SCAN_480I;

	static const video_scan_t scans[SCAN_COUNT] = {
		[SCAN_480I]       = VIDEO_SCAN_INTERLACE,
		[SCAN_240P]       = VIDEO_SCAN_NON_INTERLACE,
		[SCAN_480P]       = VIDEO_SCAN_PROGRESSIVE,
		[SCAN_480I_FIELD] = VIDEO_SCAN_INTERLACE_FIELD,
		[SCAN_480I_QUASI] = VIDEO_SCAN_QUASI_INTERLACE,
		[SCAN_960I]       = VIDEO_SCAN_NON_PROGRESSIVE,
	};
	video_mode_t m = VideoSelectMode(timing_format(timing, scan), scans[scan], clock2x, size2x);
	/* hdcustom has no interlaced timing: use the console's standard. */
	if (!VideoModeSupported(&m))
		m = VideoSelectMode(tv_standard(), scans[scan], clock2x, size2x);

	int aspect = DisplayAutoAspect(cfg->aspect, scan, m.fmt >= VIR_HD60);
	state.aspect.w = aspect == ASPECT_16_9 ? 16. : 4.;
	state.aspect.h = aspect == ASPECT_16_9 ? 9. : 3.;
	state.draw_osd = false; /* the console's Reset button is the program's */
	VideoSetup(&m);
	if (desc && size)
		describe(&m, scan, aspect, desc, size);
	return scan;
}
