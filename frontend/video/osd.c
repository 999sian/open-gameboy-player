/*
 * SameBoy GC: on-screen display.
 *
 * Drawn with the menus' font (ui_draw.c) into the frontend's overlay display
 * list. The osd setting covers the frame rate readout and informational
 * messages; feedback for the player's own hotkeys (features.c: screenshot,
 * recording, the rewind / fast-forward / slow-motion status and REC) shows
 * whatever it is. With nothing to show, OSDDraw returns at once and nothing
 * is measured, so it costs a few branches per frame.
 *
 * Copyright (c) 2026 SameBoy GC contributors.
 *
 * Moved from SameBoy GC into Open GameBoy Player's shared frontend (see
 * osd.h).
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include <stdarg.h>
#include <stdio.h>
#include <ogc/lwp_watchdog.h>

#include "frontend.h"
#include "osd.h"
#include "tables.h"
#include "ui_draw.h"

#define MESSAGE_FRAMES 120

static int mode = OSD_OFF;
static char message[80];
static unsigned message_frames;
static char status[80], corner[24], info[24], report[2][40];

static int viewer = VIEWER_OFF;
static unsigned viewer_keys;
static bool viewer_lr;
static bool counter_on;
static unsigned counter_frames;

static unsigned frames_run, frames_drawn;
static uint64_t window_start;
static char readout[48];

void OSDSetMode(int m)
{
	if (m == mode)
		return;
	mode = m;
	message_frames = 0;
	frames_run = frames_drawn = 0;
	window_start = 0;
	readout[0] = '\0';
}

static void set_message(const char *fmt, va_list ap)
{
	vsnprintf(message, sizeof message, fmt, ap);
	message_frames = MESSAGE_FRAMES;
}

void OSDMessage(const char *fmt, ...)
{
	if (mode == OSD_OFF)
		return;

	va_list ap;
	va_start(ap, fmt);
	set_message(fmt, ap);
	va_end(ap);
}

void OSDNotify(const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	set_message(fmt, ap);
	va_end(ap);
}

void OSDSetStatus(const char *text)
{
	snprintf(status, sizeof status, "%s", text ? text : "");
}

void OSDSetCorner(const char *text)
{
	snprintf(corner, sizeof corner, "%s", text ? text : "");
}

void OSDSetInfo(const char *text)
{
	snprintf(info, sizeof info, "%s", text ? text : "");
}

void OSDSetReport(const char *first, const char *second)
{
	snprintf(report[0], sizeof report[0], "%s", first ? first : "");
	snprintf(report[1], sizeof report[1], "%s", second ? second : "");
}

void OSDSetInputViewer(int position)
{
	viewer = position;
}

void OSDSetInput(unsigned gba_keys, bool shoulders)
{
	viewer_keys = gba_keys;
	viewer_lr = shoulders;
}

void OSDSetFrameCounter(bool on)
{
	counter_on = on;
}

void OSDSetFrameCount(unsigned frames)
{
	counter_frames = frames;
}

void OSDFrameRun(void)
{
	OSDFramesRun(1);
}

void OSDFramesRun(unsigned n)
{
	frames_run += n;
}

static void update_readout(void)
{
	uint64_t now = gettime();

	frames_drawn++;
	if (!window_start) {
		window_start = now;
		frames_run = frames_drawn = 0;
		return;
	}

	uint32_t us = ticks_to_microsecs(diff_ticks(window_start, now));
	if (us < 1000000)
		return;

	double secs = us / 1e6;
	double fps = frames_run / secs;
	snprintf(readout, sizeof readout, "%4.1f fps %3.0f%% %4.1f Hz %.1f ms", fps, fps / FrontendSourceRate() * 100.,
		frames_drawn / secs, secs * 1000. / frames_drawn);
	window_start = now;
	frames_run = frames_drawn = 0;
}

static void draw_line(int x, int y, uint32_t color, const char *text)
{
	int len = 0;
	while (text[len])
		len++;
	int pad = UICharWidth() / 4;
	UIDrawRect(x - pad, y, len * UICharWidth() + pad * 2, UICharHeight(), UI_RGBA(0, 0, 0, 160));
	UIDrawText(x, y, color, text, 0);
}

static int text_width(const char *text)
{
	int len = 0;
	while (text[len])
		len++;
	return len * UICharWidth();
}

/* GBP KEYPAD puts L before R, unlike the GBA's KEYINPUT register. */
enum { K_A = 1, K_B = 2, K_SELECT = 4, K_START = 8, K_RIGHT = 16, K_LEFT = 32, K_UP = 64, K_DOWN = 128,
       K_L = 256, K_R = 512 };

/* The viewer: a pad in a grid of 16 x 5 cells (about square on screen). */
#define VIEWER_COLS 18
#define VIEWER_ROWS 6

static void draw_viewer(void)
{
	int cw = UICharWidth() / 2, ch = UICharHeight() / 4;
	if (cw < 1) cw = 1;
	if (ch < 1) ch = 1;
	int w = VIEWER_COLS * cw, h = VIEWER_ROWS * ch;
	int mx = UIScreenWidth() / 16, my = UIScreenHeight() / 16;
	int x, y;

	switch (viewer) {
		case VIEWER_TOP_LEFT:     x = mx; y = my; break;
		case VIEWER_TOP_RIGHT:    x = UIScreenWidth() - mx - w; y = my; break;
		case VIEWER_BOTTOM_LEFT:  x = mx; y = UIScreenHeight() - my - h; break;
		case VIEWER_BOTTOM_RIGHT: x = UIScreenWidth() - mx - w; y = UIScreenHeight() - my - h; break;
		default:                  x = (UIScreenWidth() - w) / 2; y = UIScreenHeight() - my - h;
	}

	const uint32_t on = UI_RGBA(255, 255, 255, 255), off = UI_RGBA(64, 64, 64, 255);
	static const struct { uint16_t key; uint8_t col, row, w, h; } keys[] = {
		{ K_L, 1, 0, 3, 1 }, { K_R, 14, 0, 3, 1 },
		{ K_UP, 3, 1, 1, 1 }, { K_LEFT, 2, 2, 1, 1 }, { K_RIGHT, 4, 2, 1, 1 }, { K_DOWN, 3, 3, 1, 1 },
		{ K_SELECT, 6, 4, 2, 1 }, { K_START, 9, 4, 2, 1 },
		{ K_B, 12, 2, 2, 2 }, { K_A, 15, 1, 2, 2 },
	};

	UIDrawRect(x, y, w, h, UI_RGBA(0, 0, 0, 160));
	UIDrawRect(x + 3 * cw, y + 2 * ch + ch / 4, cw, ch / 2, off); /* the D-pad's middle */
	for (unsigned i = 0; i < sizeof keys / sizeof keys[0]; i++) {
		if ((keys[i].key & (K_L | K_R)) && !viewer_lr)
			continue;
		UIDrawRect(x + keys[i].col * cw, y + keys[i].row * ch + (keys[i].row ? 0 : ch / 4),
			keys[i].w * cw - 1, keys[i].h * ch - (keys[i].row ? 1 : ch / 2),
			(viewer_keys & keys[i].key) ? on : off);
	}
}

void OSDDraw(void)
{
	if (mode == OSD_FPS)
		update_readout();

	bool show_fps = mode == OSD_FPS && readout[0];
	const char *movie = show_fps ? info : "";
	bool show_viewer = viewer != VIEWER_OFF;
	if (!show_fps && !message_frames && !status[0] && !corner[0] && !show_viewer && !counter_on && !report[0][0])
		return;

	/* Inside the title-safe area (about 5% in from each edge): the readout
	 * top left, REC top right, the status and messages at the bottom. */
	int x = UIScreenWidth() / 16, h = UICharHeight();
	int top = UIScreenHeight() / 16, bottom = UIScreenHeight() - UIScreenHeight() / 16 - h;
	const uint32_t white = UI_RGBA(255, 255, 255, 255);

	UIDrawBegin();
	if (show_fps)
		draw_line(x, top, white, readout);
	int line = show_fps ? top + h : top;
	if (movie[0]) {
		draw_line(x, line, white, movie);
		line += h;
	}
	if (counter_on) {
		/* Frames since reset, and the time at the source's own rate. */
		char text[32];
		double rate = FrontendSourceRate();
		unsigned cs = rate > 0 ? (unsigned)(counter_frames * 100. / rate) : 0;
		snprintf(text, sizeof text, "%u  %u:%02u.%02u", counter_frames, cs / 6000, cs / 100 % 60, cs % 100);
		draw_line(x, line, white, text);
		line += h;
	}
	for (int i = 0; i < 2 && report[i][0]; i++, line += h)
		draw_line(x, line, white, report[i]);
	if (show_viewer)
		draw_viewer();
	if (corner[0])
		draw_line(UIScreenWidth() - x - text_width(corner), top, UI_RGBA(255, 80, 80, 255), corner);
	if (status[0])
		draw_line(x, bottom, UI_RGBA(255, 255, 0, 255), status);
	if (message_frames) {
		message_frames--;
		draw_line(x, status[0] ? bottom - h * 3 / 2 : bottom, white, message);
	}
	UIDrawEnd();
}
