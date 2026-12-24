/*
 * Copyright (c) 2015-2025, Extrems' Corner.org
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Modified for SameBoy GC: VideoSetup takes libogc-rice's mode word, set up
 * through vi_rice.c where libogc2 lacks the mode; VideoSelectMode, the
 * refresh rate, frame pacing and retrace helpers.
 */

#ifndef GBI_VIDEO_H
#define GBI_VIDEO_H

#include <stdbool.h>
#include <stdint.h>
#include <ogc/gx_struct.h>
#include <ogc/video.h>
#include "clock.h"
#include "vi_rice.h"

typedef struct {
	int16_t x, y;
	uint16_t w, h;
} rect_t;

extern GXRModeObj rmode;
extern rect_t viewport, screen;
extern timing_t viclock;

/* Scan modes, as GBI's --scan-mode tokens. */
typedef enum {
	VIDEO_SCAN_INTERLACE,        /* 480i (576i, 720i), deflickered double-field XFB */
	VIDEO_SCAN_NON_INTERLACE,    /* 240p (288p, 360p) */
	VIDEO_SCAN_PROGRESSIVE,      /* 480p (576p, 540p); 31 kHz */
	VIDEO_SCAN_INTERLACE_FIELD,  /* 480i, rendered per field */
	VIDEO_SCAN_QUASI_INTERLACE,  /* 480i showing whole frames (PSF), 30 Hz */
	VIDEO_SCAN_NON_PROGRESSIVE,  /* 960i (1080i); 31 kHz interlace, rendered per field */
	VIDEO_SCAN_COUNT
} video_scan_t;

/* Clock2x and size2x choices. AUTO is the mode's standard: 27 MHz and 720
 * samples a line at 15 kHz, 54 MHz at 31 kHz. (GBI's AUTO uses 54 MHz and
 * 1440 samples at 15 kHz too when a component cable is reported; that
 * needs GCVideo-DVI 3.0 or later, so here it is ON/ON.) */
typedef enum { VIDEO_AUTO, VIDEO_OFF, VIDEO_ON } video_switch_t;

typedef struct {
	uint32_t fmt;     /* VIR_NTSC ... VIR_HDCUSTOM */
	uint32_t flags;   /* VIR_CLOCK_54MHZ | VIR_ENHANCED | VIR_NON_INTERLACE | VIR_STEREO */
	uint32_t xfbMode; /* VI_XFBMODE_SF, _DF or _PSF */
} video_mode_t;

/* Builds the mode GBI's --format/--scan-mode/clock2x/size2x options give.
 * fmt is a VIR_* format. */
video_mode_t VideoSelectMode(uint32_t fmt, video_scan_t scan, video_switch_t clock2x, video_switch_t size2x);

/* True if VideoSetup can set mode up (a timing record exists). */
bool VideoModeSupported(const video_mode_t *mode);

/* Nominal field rate of mode, in Hz (retraces per second). */
double VideoModeRate(const video_mode_t *mode);

/* Sets the VI up for mode and allocates the XFBs. Call once, after
 * VIDEO_Init. Returns false if there is no timing record for it. */
bool VideoSetup(const video_mode_t *mode);

/* The mode in use and its nominal rate. */
const video_mode_t *VideoGetMode(void);
double VideoRefreshRate(void);

/* Retraces per second since VideoSetup, timed by the OS clock over all of
 * them (seconds gets the time span). */
double VideoMeasuredRate(double *seconds);

/* Frame pacing: the frontend draws once every VideoRetracesPerDraw()
 * retraces (2 for 120 Hz modes, otherwise 1). */
unsigned VideoRetracesPerDraw(void);

/* VIDEO_GetNextField for the mode in use. */
uint32_t VideoGetNextField(void);

/* VIDEO_SetPostRetraceCallback; the VI overlay needs the real one. */
void VideoSetPostRetraceCallback(VIRetraceCallback callback);

/* For the display lock (vi_lock.h): asked at each retrace, in the interrupt,
 * how many lines (-1 to 1) longer to make the field that has just begun.
 * NULL stops. False if the mode's timing can't change. */
bool VideoSetTrimCallback(int (*callback)(void));
/* The length of a line in time base ticks, 0 if the timing can't change. */
uint32_t VideoLineTicks(void);

void VideoBlackOut(void);

/* Moves the whole picture on the TV, in VI pixels and lines, relative to
 * the console's own display offset (GBI's --format=offset=H:V). */
void VideoSetPictureOffset(int x, int y);
/* The XFB the next picture goes in (the one on screen with buffering 0). */
void *VideoGetFramebuffer(uint32_t *index);
/* The same XFB through the cache (for CPU writes, then DCFlushRange). */
void *VideoFramebufferCached(uint32_t index);
/* Shows it from the next retrace. */
void VideoSetFramebuffer(uint32_t index);
/* A finished picture: shown as the buffering depth says. */
void VideoPresentFramebuffer(uint32_t index);
/* Refreshes so far that came round before the next picture was finished. */
uint32_t VideoMissedRefreshes(void);

/* GBI's --delay-video (gbi-notes/10 §2.5): 0 draws into the XFB on screen
 * (lowest latency, may tear), 1 shows a finished picture from the next
 * retrace (the default), 2 holds one finished picture back (absorbs
 * jitter, as GBI's strobe preset uses). */
void VideoSetBuffering(unsigned n);
unsigned VideoBuffering(void);

#endif /* GBI_VIDEO_H */
