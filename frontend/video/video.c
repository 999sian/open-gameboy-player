/* 
 * Copyright (c) 2015-2025, Extrems' Corner.org
 * 
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Modified for SameBoy GC: VideoSetup sets modes libogc2 lacks through the
 * vi_rice.c register overlay, and keeps libogc2's own heights for the modes
 * it has; VideoSelectMode is emgba main.c's --scan-mode handling; refresh
 * rate, frame pacing, field and retrace helpers and the picture offset
 * added. Moved into libgcfrontend; later the buffering
 * depth (VideoSetBuffering) and cached XFB access for the CPU writer.
 */

#include <math.h>
#include <gccore.h>
#include <ogc/lwp_watchdog.h>
#include <ogc/machine/processor.h>
#include "state.h"
#include "util.h"
#include "video.h"

static void *xfb[3];
static uint32_t xfb_index;

GXRModeObj rmode;
rect_t viewport, screen;
timing_t viclock = { .reset = true, .hz = NAN };

static video_mode_t current;
static double refresh_hz;
static unsigned retraces_per_draw = 1;
static VIRetraceCallback post_retrace_cb;
static int (*trim_cb)(void);

/* Retraces since the first one after VideoSetup, timed by the OS clock. */
static uint64_t measure_start, measure_last;
static uint32_t measure_count;

static void vblank_cb(uint32_t retrace)
{
	ClockTick(&viclock, 1);

	uint64_t now = gettime();
	if (!measure_start)
		measure_start = now;
	else
		measure_count++;
	measure_last = now;
}

static void post_retrace(uint32_t retrace)
{
	/* libogc2 has just flushed its registers: lay the overlay's over them. */
	if (trim_cb)
		VIRiceSetTrim(trim_cb());
	VIRiceRetrace();
	if (post_retrace_cb)
		post_retrace_cb(retrace);
}

video_mode_t VideoSelectMode(uint32_t fmt, video_scan_t scan, video_switch_t clock2x, video_switch_t size2x)
{
	video_mode_t m = { .fmt = fmt };

	/* 15 kHz modes default to the 27 MHz clock and 720 samples a line,
	 * what every game and Swiss send. GBI's default, 54 MHz and 1440
	 * samples with a component (or digital) cable, gives no picture on
	 * GCVideo before 3.0, GCVideo Lite and some TVs; it is an option. */
	switch (scan) {
		case VIDEO_SCAN_INTERLACE:
		case VIDEO_SCAN_INTERLACE_FIELD:
		case VIDEO_SCAN_QUASI_INTERLACE:
			m.flags = 0;
			break;
		case VIDEO_SCAN_NON_INTERLACE:
			m.flags = VIR_NON_INTERLACE;
			break;
		case VIDEO_SCAN_NON_PROGRESSIVE:
			m.flags = VIR_ENHANCED | VIR_CLOCK_54MHZ;
			break;
		default:
			m.flags = VIR_NON_INTERLACE | VIR_ENHANCED | VIR_CLOCK_54MHZ;
	}

	switch (scan) {
		case VIDEO_SCAN_INTERLACE:       m.xfbMode = VI_XFBMODE_DF;  break;
		case VIDEO_SCAN_QUASI_INTERLACE: m.xfbMode = VI_XFBMODE_PSF; break;
		default:                         m.xfbMode = VI_XFBMODE_SF;
	}

	if (clock2x == VIDEO_ON)  m.flags |= VIR_CLOCK_54MHZ;
	if (clock2x == VIDEO_OFF) m.flags &= ~VIR_CLOCK_54MHZ;
	if (size2x == VIDEO_ON)   m.flags |= VIR_STEREO;
	if (size2x == VIDEO_OFF)  m.flags &= ~VIR_STEREO;

	return m;
}

bool VideoModeSupported(const video_mode_t *mode)
{
	return VIRiceSupported(mode->fmt, mode->flags);
}

double VideoModeRate(const video_mode_t *mode)
{
	return VIRiceRetraceRate(mode->fmt, mode->flags, mode->xfbMode);
}

bool VideoSetup(const video_mode_t *mode)
{
	uint32_t fmt = mode->fmt, flags = mode->flags, xfbMode = mode->xfbMode;
	bool native = VIRiceNative(fmt, flags);

	if (!VIRiceSupported(fmt, flags))
		return false;

	rmode.viXOrigin = 0;
	rmode.viYOrigin = 0;

	switch (fmt) {
		case VIR_HDCUSTOM:
		case VIR_HD48:
		case VIR_HD50:
		case VIR_HD60:
			if (flags & VIR_ENHANCED) {
				rmode.viWidth  = 720;
				rmode.viHeight = 540;
			} else {
				rmode.viWidth  = 480;
				rmode.viHeight = 720;
			}
			break;
		case VIR_DEBUG_PAL:
		case VIR_PAL:
			rmode.viWidth  = VI_MAX_WIDTH_PAL;
			rmode.viHeight = VI_MAX_HEIGHT_PAL;
			break;
		default:
			/* libogc2's NTSC records have 480 active lines, libogc-rice's 486. */
			rmode.viWidth  = VI_MAX_WIDTH_NTSC;
			rmode.viHeight = native ? VI_MAX_HEIGHT_NTSC : 486;
	}

	rmode.fbWidth   = rmode.viWidth;
	rmode.efbHeight =
	rmode.xfbHeight = rmode.viHeight;

	if (flags & VIR_STEREO) {
		rmode.viXOrigin *= 2;
		rmode.viWidth   *= 2;

		if (rmode.fbWidth <= 682)
			rmode.fbWidth *= 2;
	}

	if (xfbMode > VI_XFBMODE_SF) {
		rmode.efbHeight *= 2;
		rmode.xfbHeight *= 2;
	}

	if (!(flags & VIR_ENHANCED)) {
		rmode.efbHeight /= 2;
		rmode.xfbHeight /= 2;
	}

	viewport.x = (684 - rmode.fbWidth)   / 4 * 2;
	viewport.y = (684 - rmode.efbHeight) / 4 * 2;

	viewport.w = rmode.fbWidth;
	viewport.h = rmode.efbHeight;

	rmode.efbHeight = rmode.efbHeight / (1 + rmode.efbHeight / 525);

	rmode.xfbMode = xfbMode;
	rmode.field_rendering = !(flags & VIR_NON_INTERLACE) && xfbMode == VI_XFBMODE_SF;
	rmode.aa = GX_FALSE;
	rmode.copy_interlaced = GX_COPY_PROGRESSIVE;

	for (int i = 0; i < 12; i++)
		rmode.sample_pattern[i][0] = rmode.sample_pattern[i][1] = 6;

	if (fmt < VIR_HD60 && !(flags & VIR_NON_INTERLACE) && xfbMode == VI_XFBMODE_DF) {
		rmode.vfilter[0] = 8;
		rmode.vfilter[1] = 8;
		rmode.vfilter[2] = 10;
		rmode.vfilter[3] = 12;
		rmode.vfilter[4] = 10;
		rmode.vfilter[5] = 8;
		rmode.vfilter[6] = 8;
	} else {
		rmode.vfilter[0] = 0;
		rmode.vfilter[1] = 0;
		rmode.vfilter[2] = 21;
		rmode.vfilter[3] = 22;
		rmode.vfilter[4] = 21;
		rmode.vfilter[5] = 0;
		rmode.vfilter[6] = 0;
	}

	VIDEO_SetAdjustingValues(0, 0);
	if (native) {
		uint32_t scan = flags & VIR_ENHANCED ? VI_PROGRESSIVE :
			flags & VIR_NON_INTERLACE ? VI_NON_INTERLACE : VI_INTERLACE;
		VIRiceDisable();
		rmode.viTVMode = VI_TVMODE(fmt, scan);
		VIDEO_Configure(&rmode);
	} else {
		/* viTVMode keeps libogc-rice's mode word, for reference only. */
		rmode.viTVMode = VIR_TVMODE(fmt, flags);
		VIRiceConfigure(&rmode, fmt, flags);
	}
	rmode.fbWidth = VIDEO_PadFramebufferWidth(rmode.fbWidth);

	for (int i = 0; i < ARRAY_ELEMS(xfb); i++) {
		xfb[i] = MEM_K0_TO_K1(SYS_AllocateFramebuffer(&rmode));
		VIDEO_ClearFrameBuffer(&rmode, xfb[i], COLOR_BLACK);
	}
	VIDEO_SetNextFramebuffer(xfb[xfb_index]);

	VIDEO_SetPostRetraceCallback(post_retrace);
	VIRiceSetBlack(false);
	VIDEO_Flush();
	VIDEO_WaitForFlush();

	switch (fmt) {
		case VIR_HDCUSTOM:
		case VIR_HD48:
		case VIR_HD50:
		case VIR_HD60:
			screen.x = 0;
			screen.y = 0;

			if (state.aspect.h > state.aspect.w) {
				screen.w = 540;
				screen.h = 540 * state.aspect.h / state.aspect.w;
			} else {
				screen.w = 540 * state.aspect.w / state.aspect.h;
				screen.h = 540;
			}
			break;
		case VIR_DEBUG_PAL:
		case VIR_PAL:
			screen.x = 0;
			screen.y = 0;

			if (state.aspect.h > state.aspect.w) {
				screen.w = 576;
				screen.h = 576 * state.aspect.h / state.aspect.w;
			} else {
				screen.w = 576 * state.aspect.w / state.aspect.h;
				screen.h = 576;
			}
			break;
		default:
			/* 480 lines of picture, centred in 486 if the mode has them. */
			screen.x = 0;
			screen.y = native ? 0 : 3;

			if (state.aspect.h > state.aspect.w) {
				screen.w = 480;
				screen.h = 480 * state.aspect.h / state.aspect.w;
			} else {
				screen.w = 480 * state.aspect.w / state.aspect.h;
				screen.h = 480;
			}
	}

	screen.w = (screen.w + 1) & ~1;
	screen.h = (screen.h + 1) & ~1;

	current = *mode;
	refresh_hz = VideoModeRate(mode);
	retraces_per_draw = refresh_hz > 90. ? 2 : 1;

	viclock.reset = true;
	viclock.hz = refresh_hz;
	measure_start = 0;
	measure_count = 0;
	VIDEO_SetPreRetraceCallback(vblank_cb);
	return true;
}

const video_mode_t *VideoGetMode(void)
{
	return &current;
}

double VideoRefreshRate(void)
{
	return refresh_hz;
}

double VideoMeasuredRate(double *seconds)
{
	uint32_t level;
	_CPU_ISR_Disable(level);
	uint64_t span = measure_start ? diff_ticks(measure_start, measure_last) : 0;
	uint32_t count = measure_count;
	_CPU_ISR_Restore(level);

	double secs = ticks_to_microsecs(span) / 1e6;
	if (seconds)
		*seconds = secs;
	return secs > 0 ? count / secs : NAN;
}

unsigned VideoRetracesPerDraw(void)
{
	return retraces_per_draw;
}

uint32_t VideoGetNextField(void)
{
	return VIRiceGetNextField();
}

void VideoSetPostRetraceCallback(VIRetraceCallback callback)
{
	post_retrace_cb = callback;
}

bool VideoSetTrimCallback(int (*callback)(void))
{
	bool ok = VIRiceSetTrimming(callback != NULL);
	trim_cb = ok ? callback : NULL;
	return ok;
}

uint32_t VideoLineTicks(void)
{
	return VIRiceLineTicks(secs_to_ticks(1));
}

void VideoSetPictureOffset(int x, int y)
{
	static bool have_base;
	static int16_t base_x, base_y;
	static int cur_x, cur_y;

	if (!have_base) {
		VIDEO_GetAdjustingValues(&base_x, &base_y);
		have_base = true;
	}
	if (x == cur_x && y == cur_y)
		return;
	cur_x = x;
	cur_y = y;

	/* GBI doubles the horizontal offset with twice the samples per line. */
	if (current.flags & VIR_STEREO)
		x *= 2;

	VIDEO_SetAdjustingValues(base_x + x, base_y + y);
	VIRiceUpdate();
	VIDEO_Flush();
}

void VideoBlackOut(void)
{
	VIRiceSetBlack(true);
	VIDEO_Flush();
	VIDEO_WaitForFlush();
}

/* GBI's --delay-video (gbi-notes/10 §2.5): 0 draws into the buffer on
 * screen, 1 shows each finished picture from the next retrace, 2 holds one
 * finished picture back. */
static volatile unsigned buffering = 1;
static volatile int queued = -1;

void VideoSetBuffering(unsigned n)
{
	uint32_t level;
	_CPU_ISR_Disable(level);
	buffering = n > 2 ? 2 : n;
	queued = -1;
	_CPU_ISR_Restore(level);
}

unsigned VideoBuffering(void)
{
	return buffering;
}

void *VideoGetFramebuffer(uint32_t *index)
{
	void *front = VIDEO_GetCurrentFramebuffer();

	if (buffering == 0) {
		for (uint32_t i = 0; i < ARRAY_ELEMS(xfb); i++)
			if (xfb[i] == front)
				xfb_index = i;
	} else {
		/* Neither the one on screen nor the one waiting its turn. */
		for (unsigned tries = 0; tries < ARRAY_ELEMS(xfb) * 2; tries++) {
			xfb_index = (xfb_index + 1) % ARRAY_ELEMS(xfb);
			if (xfb[xfb_index] != front && (tries >= ARRAY_ELEMS(xfb) || (int)xfb_index != queued))
				break;
		}
	}

	if (index)
		*index = xfb_index;
	return xfb[xfb_index];
}

void *VideoFramebufferCached(uint32_t index)
{
	return MEM_K1_TO_K0(xfb[index % ARRAY_ELEMS(xfb)]);
}

void VideoSetFramebuffer(uint32_t index)
{
	VIDEO_SetNextFramebuffer(xfb[index % ARRAY_ELEMS(xfb)]);
	VIDEO_Flush();
}

static volatile uint32_t presented_slot, missed;

uint32_t VideoMissedRefreshes(void)
{
	return missed;
}

void VideoPresentFramebuffer(uint32_t index)
{
	uint32_t slot = VIDEO_GetRetraceCount() / retraces_per_draw;
	if (slot - presented_slot > 1)
		missed += slot - presented_slot - 1;
	presented_slot = slot;

	if (buffering == 2) {
		int show = queued;
		queued = (int)(index % ARRAY_ELEMS(xfb));
		if (show >= 0)
			VideoSetFramebuffer(show);
	} else
		VideoSetFramebuffer(index);
}
