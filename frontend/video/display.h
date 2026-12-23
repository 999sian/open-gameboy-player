/*
 * libgcfrontend: the display settings both programs share (GBI's --format,
 * --scan-mode, clock2x and size2x; emgba's screen size, filter, scaler and
 * dither), their settings.ini tokens and menu names, and setting the VI up
 * from them.
 *
 * Moved from SameBoy GC's main.c and settings.c, and Open GameBoy Player's
 * present.c and settings.c, which had the same code.
 *
 * Copyright (c) 2026 SameBoy GC contributors.
 * Copyright (c) 2026 Open GameBoy Player contributors.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#ifndef GCF_DISPLAY_H
#define GCF_DISPLAY_H

#include <stdbool.h>
#include <stddef.h>

/* AUTO (display_auto.h) resolves to 480p or 480i before the VI sees it. */
enum { SCAN_480I, SCAN_240P, SCAN_480P, SCAN_480I_FIELD, SCAN_480I_QUASI, SCAN_960I, SCAN_AUTO, SCAN_COUNT };
/* VI timing (GBI's --format). AUTO is the Game Boy's 59.73 Hz for 240p and
 * 480p, the console's own standard otherwise. */
enum {
	TIMING_AUTO, TIMING_GB, TIMING_GB_NTSC_LINE, TIMING_TV, TIMING_NTSC, TIMING_PAL60, TIMING_PAL,
	TIMING_PALM, TIMING_NTSC50, TIMING_HD_GB, TIMING_HD60, TIMING_HD50, TIMING_HD48, TIMING_COUNT
};
enum { SWITCH_AUTO, SWITCH_OFF, SWITCH_ON, SWITCH_COUNT }; /* = video.h's video_switch_t */
enum { ASPECT_4_3, ASPECT_16_9, ASPECT_AUTO, ASPECT_COUNT };

#define DISPLAY_SCREEN_COUNT 4  /* state.h SM_* */
#define DISPLAY_FILTER_COUNT 10 /* state.h FILTER_* up to SCALE3X (NORMAL2X has no implementation) */
#define DISPLAY_SCALER_COUNT 5  /* SCALER_* */
#define DISPLAY_DITHER_COUNT 7  /* DITHER_* */

/* settings.ini tokens and menu names, indexed by the enums above. */
extern const char *const display_scan_tokens[SCAN_COUNT], *const display_scan_names[SCAN_COUNT];
extern const char *const display_scan_short[SCAN_COUNT]; /* "480i field" */
extern const char *const display_timing_tokens[TIMING_COUNT], *const display_timing_names[TIMING_COUNT];
extern const char *const display_switch_tokens[SWITCH_COUNT], *const display_switch_names[SWITCH_COUNT];
extern const char *const display_aspect_tokens[ASPECT_COUNT], *const display_aspect_names[ASPECT_COUNT];
extern const char *const display_screen_tokens[], *const display_screen_names[];
extern const char *const display_filter_tokens[], *const display_filter_names[];
extern const char *const display_scaler_tokens[], *const display_scaler_names[];
extern const char *const display_dither_tokens[], *const display_dither_names[];

typedef struct {
	int scan_mode;     /* SCAN_* */
	int timing;        /* TIMING_* */
	int clock2x;       /* SWITCH_* */
	int size2x;        /* SWITCH_* */
	int aspect;        /* ASPECT_* */
} display_config_t;

/*
 * Sets the VI up (VideoSetup) for cfg. Scan mode and aspect Auto are
 * resolved first (display_auto.h): from the console's progressive scan
 * setting and cable, then the aspect from the scan mode and timing. Holding B at power-on gives plain
 * 27 MHz 480i at the console's own timing instead, in case the saved mode
 * doesn't show;
 * 480p and 960i fall back to 480i without a component cable, and a timing
 * with no record for the scan mode to the console's standard. Returns the
 * scan mode in use, and describes the mode in desc ("240p GB 59.73 Hz",
 * "480p NTSC 59.94 Hz 16:9").
 */
int DisplaySetup(const display_config_t *cfg, char *desc, size_t size);

/* Call first thing, before VIDEO_Init: notes whether the program that
 * launched this one (Swiss, the IPL) left the VI showing 480p, so scan
 * mode Auto knows the display takes it. */
void DisplayNoteBootVideo(void);

/* The source scale (state.scale) a filter needs: 2 for the 2x filters. */
unsigned DisplayFilterScale(int filter);

#endif /* GCF_DISPLAY_H */
