/*
 * libgcfrontend: settings.ini tokens and menu names for the settings both
 * programs share beyond the display ones (display.h): interpolation, the
 * colour profile, and the Speedrun / High-Fidelity options after GBI's
 * Speedrunning and High-Fidelity editions (gbi-notes/10). Keeping them here
 * gives both programs the same keys and values, which the profiles
 * (presets.h) and the GBI .cli importer (cli.h) rely on.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#ifndef GCF_TABLES_H
#define GCF_TABLES_H

#include <stdbool.h>

/* "off" / "on". */
extern const char *const table_onoff_tokens[2], *const table_onoff_names[2];

/* interpolation: off, auto (on unless the display runs at the source's
 * own rate), on. */
enum { INTERP_OFF, INTERP_AUTO, INTERP_ON, INTERP_COUNT };
#define TABLE_INTERP_COUNT INTERP_COUNT
extern const char *const table_interp_tokens[], *const table_interp_names[];

/* colour_profile: profile.h's COLOUR_PROFILE_* (GBI's --profile; "off"
 * keeps the frontend's plain 2.2 gamma). */
#define TABLE_PROFILE_COUNT 12
extern const char *const table_profile_tokens[], *const table_profile_names[];

/* video_buffers: GBI's --delay-video (10 §2.5). 0 copies into the buffer
 * on screen (lowest latency, may tear), 1 shows each picture from the next
 * retrace, 2 queues one more. */
enum { VBUF_RACE, VBUF_DOUBLE, VBUF_QUEUE, VBUF_COUNT };
extern const char *const table_buffers_tokens[], *const table_buffers_names[];

/* vfilter: the EFB copy's vertical filter, GBI's --vfilter and --gamma per
 * line parity (10 §2.4). AUTO is libogc's: deflicker for interlaced
 * double-field modes, pass-through otherwise. */
enum {
	VFILTER_AUTO, VFILTER_PASS, VFILTER_2TO1, VFILTER_DEFLICKER, VFILTER_SCANLINES, VFILTER_HYBRID,
	VFILTER_COUNT
};
extern const char *const table_vfilter_tokens[], *const table_vfilter_names[];

/* The copy filter's 7 taps (unity 64) for GBI's --vfilter=m:l:u, as GBI
 * builds them (gbi-notes/10 §2.4). */
void TableVFilterTaps(float m, float l, float u, unsigned char taps[7]);
/* The taps for each line parity of a VFILTER_* setting; false for AUTO
 * (the mode's own). *odd_dim: odd lines a gamma step darker (hybrid). */
bool TableVFilter(int vfilter, unsigned char even[7], unsigned char odd[7], bool *odd_dim);

/* blend: GBI SR's --blend, a one-pole IIR: each new picture is drawn over
 * the last with this alpha (10 §2.4). */
enum { IIR_OFF, IIR_75, IIR_50, IIR_25, IIR_COUNT };
extern const char *const table_blend_tokens[], *const table_blend_names[];
/* The weight the previous picture keeps, in 256ths (0 for off). */
unsigned TableBlendWeight(int blend);

/* poll: the controller sampling rate, GBI's --poll (10 §3.D.1). The rates
 * are field-locked: they follow the VI's field rate (twice as many polls a
 * second in 120 Hz modes). AUTO is about 1000 Hz at any field rate. */
enum {
	POLL_AUTO, POLL_VSYNC, POLL_1000, POLL_500, POLL_350, POLL_300, POLL_250, POLL_200, POLL_150,
	POLL_125, POLL_100, POLL_COUNT
};
extern const char *const table_poll_tokens[], *const table_poll_names[];
/* The libogc SI sampling-rate index (0-11) for the setting, at a field
 * rate of field_hz. */
unsigned TablePollRate(int poll, double field_hz);

/* input_viewer: GBI SR's --osd-input, where it is drawn (10 §2.6). */
enum {
	VIEWER_OFF, VIEWER_BOTTOM, VIEWER_TOP_LEFT, VIEWER_TOP_RIGHT, VIEWER_BOTTOM_LEFT, VIEWER_BOTTOM_RIGHT,
	VIEWER_COUNT
};
extern const char *const table_viewer_tokens[], *const table_viewer_names[];

/* frame_counter: off / on (GBI has none, 10 §3.I). */

/* socd: what opposite directions from different sources do (10 §3.D.2). */
enum { SOCD_OFF, SOCD_NEUTRAL, SOCD_COUNT };
extern const char *const table_socd_tokens[], *const table_socd_names[];

/* audio_buffer: how much sound is held ready. The program sets the amounts. */
enum { AUDIOBUF_NORMAL, AUDIOBUF_LOW, AUDIOBUF_COUNT };
extern const char *const table_audio_buffer_tokens[], *const table_audio_buffer_names[];

/* reset_hold: GBI's --delay-reset, display frames the system stays off
 * after a reset (10 §3.E). */
enum { RHOLD_OFF, RHOLD_63, RHOLD_73, RHOLD_COUNT };
extern const char *const table_reset_hold_tokens[], *const table_reset_hold_names[];
unsigned TableResetHoldFrames(int hold);

/* colourspace: GBI HF's --colorspace with --output-matrix (10 §4.1).
 * YCC601 is the GX copy engine's own encoding; YCC709 is made on the GX
 * path too, by pre-compensating the picture (colour.h). The others need the
 * CPU writer (colour_output = cpu). HLG601 is the RetroGEM HDR preset's
 * (rgb2100 through the BT.601 matrix, 10 §4.7). */
enum {
	CSPACE_YCC601, CSPACE_YCC709, CSPACE_RGB709, CSPACE_YCC2020, CSPACE_RGB2020, CSPACE_HLG601, CSPACE_HLG2020,
	CSPACE_COUNT
};
extern const char *const table_colourspace_tokens[], *const table_colourspace_names[];
/* Whether GX can produce it. */
#define TABLE_CSPACE_GX(c) ((c) == CSPACE_YCC601 || (c) == CSPACE_YCC709)

/* chroma_location: HF's --chroma-location (10 §4.2; CPU writer only). */
enum { CHROMA_LEFT, CHROMA_CENTER, CHROMA_RIGHT, CHROMA_COUNT };
extern const char *const table_chroma_tokens[], *const table_chroma_names[];

/* colour_output: who writes the picture into the XFB. GX (the emgba
 * pipeline, with every filter and interpolation) or the CPU through a
 * colour lookup table, as GBI HF does (10 §4.0). */
enum { COUT_GX, COUT_CPU, COUT_COUNT };
extern const char *const table_colour_output_tokens[], *const table_colour_output_names[];

#endif /* GCF_TABLES_H */
