/*
 * Open GameBoy Player: user settings and settings.ini.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#ifndef OGBP_SETTINGS_H
#define OGBP_SETTINGS_H

#include <stdbool.h>
#include "display.h"   /* libgcfrontend: SCAN_*, TIMING_*, SWITCH_*, ASPECT_* */
#include "options.h"   /* libgcfrontend: option_t */
#include "tables.h"    /* libgcfrontend: the shared settings' values */
/* LINES is GBI HF's --crop-auto: only the GBP's black lines above and
 * below the Game Boy picture go (240x144), when they are black. */
enum { CROP_AUTO, CROP_OFF, CROP_ON, CROP_LINES, CROP_COUNT };
enum { AUDIO_WINDOW_AUTO, AUDIO_WINDOW_256, AUDIO_WINDOW_512, AUDIO_WINDOW_COUNT };

typedef struct {
	int profile;       /* presets.h PRESET_* (Standard, Speedrun, High-Fidelity) */
	int display;       /* presets.h display preset, 0 none */
	int scan_mode, video_timing, clock2x, size2x, aspect;
	int scaled_size, auto_lcd;
	int screen_mode;   /* SM_* */
	int filter, scaler, dither;
	int interpolation; /* INTERP_* (tables.h) */
	int colour_profile;/* profile.h COLOUR_PROFILE_* */
	int gb_crop;       /* CROP_* */
	int strobe;        /* 0/1, 120 Hz modes only */
	int video_buffers; /* VBUF_* */
	int vfilter;       /* VFILTER_* */
	int blend;         /* IIR_* */
	int colourspace;   /* CSPACE_* */
	int chroma;        /* CHROMA_* */
	int colour_output; /* COUT_* */
	int input_viewer;  /* VIEWER_* */
	int frame_counter; /* 0/1 */
	int osd;           /* 0/1: the frame-rate readout */
	int poll;          /* POLL_* */
	int socd;          /* SOCD_* */
	int reset_hold;    /* RHOLD_* */
	int audio_buffer;  /* AUDIOBUF_* */
	int mono;          /* 0/1 */
	int audio_window;  /* AUDIO_WINDOW_* */
	int audio_swap;    /* 0/1: swap the left and right streams */
	int gb_lr;         /* 0/1: pass L and R to the GBA in GB mode */
} settings_t;

extern settings_t settings;

enum {
	APPLY_LIVE,     /* at once */
	APPLY_SOURCE,   /* at once; the GX surfaces are rebuilt */
	APPLY_COLOUR,   /* at once; surfaces and colour state are rebuilt */
	APPLY_RESTART,  /* on the next launch */
};

extern const option_t settings_options[];
extern const unsigned settings_option_count;
extern char settings_active_video[48];

/* Interpolation as the setting asks, for the VI mode in use (Auto: unless
 * the display runs at the GBA's own 59.73 Hz). */
bool SettingsInterpolate(void);

/* Where the app keeps its files, next to the .dol in Swiss's apps/ folder. */
#define OGBP_DATA_DIR "apps/open-gameboy-player"

/* Mounts the boot device (the GC Loader when Swiss passed a "dvd:" path in
 * argv[0]), else the first SD card found, and reads
 * apps/open-gameboy-player/settings.ini. boot_path may be NULL. */
void SettingsLoad(const char *boot_path);
/* Writes it if anything changed. False if it couldn't. */
bool SettingsSave(void);
/* "dvd", "carda" etc., or NULL without storage. */
const char *SettingsDevice(void);

#endif /* OGBP_SETTINGS_H */
