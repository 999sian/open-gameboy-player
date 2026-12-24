/*
 * Open GameBoy Player: a running Game Boy Player session.
 *
 * libgbp's service thread hands over each completed frame with the time its
 * last chunk arrived; this file queues them for the main loop, which blends
 * the frames of each display interval as GBI's Standard Edition does
 * (gbi-notes/02 §3, 07 §2.1; libgbp gbp_interp.h), and crops the Game Boy
 * picture out of the GBA frame in GB mode.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#include <stdio.h>
#include <gccore.h>
#include <gbp/gbp.h>
#include "audio.h"
#include "colour.h"
#include "frame_queue.h"
#include "frontend.h"
#include "keys.h"
#include "present.h"
#include "session.h"
#include "settings.h"
#include "speed_check.h"
#include "gcaudio.h"
#include "ui.h"
#include "osd.h"
#include "video.h"
#include "state.h"
#include "tables.h"
#include <ogc/machine/processor.h>
#include <ogc/timesupp.h>

#define CROP_STABLE 30 /* frames the GB border must agree before Auto crop switches */

static frame_queue_t queue;

static bool running, powered, held_reset;
static uint32_t skipped, next_number;
static uint64_t last_frame;
static bool cropped;           /* showing 160x144 */
static unsigned crop_votes;
static bool resize;            /* settings changed: re-decide the crop now */
static int crop_mode;          /* CROP_* in use: 160x144, or the black lines only */
static unsigned frames;        /* GBP frames since power-on (the frame counter) */
static uint16_t sent_keys;     /* the keys the GBA got (the input viewer) */
static bool gba_mode;
static speed_check_t speed;
static bool speed_restart;     /* the speed check starts over after the next draw */

static void on_frame(const gbp_frame_t *f, void *user)
{
	(void)user;
	FrameQueuePush(&queue, f);
	FrontendFrameArrived(f->timestamp);
}

/* The newest frame that had come by the cutoff, or the next one in order. */
static const gbp_frame_t *take_frame(uint64_t cutoff, bool newest)
{
	/* The higher-priority service thread can evict the oldest entry.
	 * Protect only the queue operation, never a texture upload. */
	uint32_t level;
	_CPU_ISR_Disable(level);
	const gbp_frame_t *f = newest ? FrameQueueNewest(&queue, cutoff) : FrameQueueTake(&queue, cutoff);
	_CPU_ISR_Restore(level);
	return f;
}

static void reset_frame_counter(void)
{
	/* A picture queued before the reset belongs to the old timer. */
	const gbp_frame_t *pending = take_frame(UINT64_MAX, true);
	if (pending)
		next_number = pending->number + 1;
	frames = 0;
}

static void on_audio(const int16_t *lr, unsigned frames, void *user)
{
	(void)user;
	AudioPush(lr, frames);
}

bool SessionStart(void)
{
	if (running)
		return true;
	if (!gbp_probe())
		return false;

	queue = (frame_queue_t){0};
	frames = skipped = next_number = 0;
	held_reset = gba_mode = false;
	last_frame = gettime();
	gbp_config_t cfg = { .on_frame = on_frame, .on_audio = on_audio };
	if (!gbp_start(&cfg))
		return false;
	SessionSettingsChanged();

	running = powered = true;
	cropped = false;
	crop_votes = 0;
	PresentSetSource(GBP_WIDTH, GBP_HEIGHT, false);
	return true;
}

bool SessionStartTimed(void)
{
	uint64_t t = gettime();
	bool ok = SessionStart();
	unsigned us = ticks_to_microsecs(diff_ticks(t, gettime()));
	snprintf(ui_probe_note, sizeof ui_probe_note, "(checked in %u us: %s)", us,
		gbp_probe_result_name(gbp_probe_result()));
	return ok;
}

void SessionStop(void)
{
	if (!running)
		return;
	gbp_stop();
	KeysRumble((gbp_motors_t){0});
	AudioStop();
	running = false;
}

bool SessionRunning(void)
{
	return running;
}

/* GBI HF's --crop-auto (gbi-notes/10 §4.4): GB mode, and lines 0-7 and
 * 152-159 (the GBP's border above and below the Game Boy picture) black. */
static bool lines_black(const gbp_frame_t *f)
{
	for (unsigned y = 0; y < GBP_HEIGHT; y++) {
		if (y == GBP_GB_Y)
			y = GBP_GB_Y + GBP_GB_HEIGHT;
		const uint16_t *row = f->pixels + y * GBP_WIDTH;
		for (unsigned x = 0; x < GBP_WIDTH; x++)
			if (row[x] & 0x7FFF)
				return false;
	}
	return true;
}

/* Whether this frame should show only the Game Boy area. */
static bool want_crop(const gbp_frame_t *f)
{
	if (!f->gb_mode || settings.gb_crop == CROP_OFF)
		return false;
	if (settings.gb_crop == CROP_ON)
		return true;
	if (settings.gb_crop == CROP_LINES)
		return lines_black(f);
	/* Auto: crop unless the GBA is stretching the picture (L/R in GB
	 * mode), which shows as a border that isn't one plain colour. */
	return gbp_gb_border_is_plain(f->pixels);
}

static void upload(const gbp_frame_t *f)
{
	bool crop = want_crop(f);
	if (crop != cropped && (++crop_votes >= CROP_STABLE || settings.gb_crop != CROP_AUTO))
		resize = true;
	else if (crop == cropped)
		crop_votes = 0;

	if (resize) {
		resize = false;
		cropped = crop;
		crop_votes = 0;
		crop_mode = settings.gb_crop;
		if (cropped && crop_mode == CROP_LINES)
			PresentSetSource(GBP_WIDTH, GBP_GB_HEIGHT, false);
		else if (cropped)
			PresentSetSource(GBP_GB_WIDTH, GBP_GB_HEIGHT, false);
		else
			PresentSetSource(GBP_WIDTH, GBP_HEIGHT, false);
	}

	if (cropped && crop_mode == CROP_LINES)
		PresentUpload(f->pixels, 0, GBP_GB_Y);
	else if (cropped)
		PresentUpload(f->pixels, GBP_GB_X, GBP_GB_Y);
	else
		PresentUpload(f->pixels, 0, 0);
	PresentPush();
	gba_mode = !f->gb_mode;
}

/* The speed check's readout, after a draw's pictures have been counted (came
 * and waited_us: speed_check.h). no_pictures: the GBA is off, say, and the
 * check starts over. */
static void report_speed(int came, unsigned waited_us, bool no_pictures)
{
	static bool shown;
	if (!settings.speed_check) {
		if (shown)
			OSDSetReport(NULL, NULL);
		shown = false;
		return;
	}
	if (!shown || no_pictures || speed_restart)
		speed = (speed_check_t){0};
	speed_restart = false;
	shown = true;
	SpeedCheckDrawn(&speed, came, waited_us, VideoMissedRefreshes(), GCAudioUnderruns());
	char cart[SPEED_TEXT], cube[SPEED_TEXT];
	SpeedCheckText(&speed, cart, cube);
	OSDSetReport(cart, cube);
}

void SessionSpeedRestart(void)
{
	/* Not at once: the next draw finds the pictures that came meanwhile,
	 * and only then are the missed refreshes counted. */
	speed_restart = true;
}

static bool no_video(void)
{
	uint64_t now = gettime();
	return now > last_frame && now - last_frame > millisecs_to_ticks(1500);
}

/* Why there is no picture, or NULL. */
static const char *no_picture(void)
{
	switch (gbp_get_state()) {
		case GBP_STATE_NO_CART:    return "Cartridge out. Put one in to start.";
		case GBP_STATE_RESTARTING: return "Restarting";
		case GBP_STATE_ON:         return no_video() ? "No video - waiting for signal" : NULL;
		default:                   return NULL; /* the player switched it off */
	}
}

void SessionDraw(bool faded)
{
	if (!running)
		return;

	/* Whatever cut the power: when it comes back, the counter starts from
	 * zero, and so does the wait for a picture. It is off for so long that
	 * at least one draw sees it. */
	bool on = gbp_power();
	if (!on) {
		last_frame = gettime();
		reset_frame_counter();
	}

	/* The window is the display interval that just ended. */
	uint64_t flip, period;
	PresentFlipTime(&flip, &period);
	gbp_interp_t in;
	gbp_interp_begin(&in, flip - period, period);
	/* Locked, every refresh has exactly one frame: nothing to blend. The
	 * CPU writer shows only the newest one. */
	bool locked = FrontendLocked();
	bool interp = SettingsInterpolate() && !settings.blend && !locked && !ColourCPU();

	/* Bound catch-up work to one ring. Stateful effects need the frames in
	 * order, and the speed check each of them, but otherwise an unfiltered
	 * draw only needs the newest one. */
	bool latest = !interp && !settings.blend && settings.filter == FILTER_NONE && !settings.speed_check;
	/* A second frame that has only just come waits for the next draw.
	 * Locked, frames start their own draws. */
	uint64_t begun = gettime();
	uint64_t settled = begun - (locked ? 0 : microsecs_to_ticks(GBP_FRAME_SETTLE_US));
	uint64_t cutoff = interp && period ? flip : 0;
	int limit = latest ? 1 : GBP_FRAME_RING - 1;
	int came = 0, taken = 0;
	for (; taken < limit; taken++) {
		const gbp_frame_t *f = take_frame(latest ? settled : cutoff, latest);
		if (!f)
			break;
		uint32_t elapsed = FrameAdvance(&next_number, f->number);
		came += elapsed;
		frames += elapsed;
		OSDFramesRun(elapsed);
		last_frame = f->timestamp;
		if (interp)
			gbp_interp_add(&in, last_frame);
		if (settings.speed_check)
			SpeedCheckPicture(&speed, SpeedCheckHash(f->pixels, GBP_WIDTH * GBP_HEIGHT),
				f->number, ticks_to_microsecs(f->timestamp), f->gb_mode);
		upload(f);
		if (!interp)
			cutoff = settled;
	}

	/* A draw shows one picture, unless it blends them. */
	skipped += came - (interp ? taken : !!taken);

	OSDSetStatus(no_picture());
	report_speed(interp ? -1 : came, locked ? 0 : ticks_to_microsecs(diff_ticks(flip, begun)), !on || no_video());
	OSDSetFrameCount(frames);
	OSDSetInput(sent_keys, gba_mode);

	if (settings.blend) {
		/* GBI SR's --blend: a one-pole IIR over the newest frames (the
		 * oldest stands in for those before it). */
		uint8_t w[PRESENT_HISTORY] = {0};
		for (unsigned i = 1; i < PRESENT_HISTORY; i++)
			w[i] = TableBlendWeight(settings.blend);
		PresentDraw(w, PRESENT_HISTORY, faded);
		OSDDraw();
		return;
	}
	if (!interp) {
		PresentDraw(NULL, 1, faded);
		OSDDraw();
		return;
	}

	/* Only the newest PRESENT_HISTORY entries are kept; the oldest kept one
	 * becomes the base. */
	unsigned count = in.count, first = 0;
	if (count > PRESENT_HISTORY) {
		first = count - PRESENT_HISTORY;
		count = PRESENT_HISTORY;
	}
	uint8_t w[PRESENT_HISTORY];
	for (unsigned i = 0; i < count; i++)
		w[i] = i ? in.weight[first + i] : 0;
	PresentDraw(w, count, faded);
	OSDDraw();
}

void SessionUpdate(uint16_t keys)
{
	if (!running)
		return;
	static bool previous_gb;
	gbp_control_t control = gbp_get_control();
	if (control.valid && control.gb_mode != previous_gb) {
		previous_gb = control.gb_mode;
		if (settings.auto_lcd) {
			PresentApplySettings();
			resize = true;
		}
	}
	gbp_set_keys(keys);
	sent_keys = keys;

	gbp_stats_t st;
	gbp_get_stats(&st);
	AudioFlush(st.audio_hz);
}

void SessionSettingsChanged(void)
{
	static const uint16_t windows[] = { 0, 256, 512 };
	gbp_set_mono(settings.mono);
	if (settings.audio_swap)
		gbp_set_audio(windows[settings.audio_window], GBP_AUDIO_RIGHT_STREAM, GBP_AUDIO_LEFT_STREAM);
	else
		gbp_set_audio(windows[settings.audio_window], 0, 0);
	gbp_set_gb_lr(settings.gb_lr);
	gbp_set_enhance(settings.rumble);
	gbp_set_cart_watch(settings.cart_watch);
	AudioSetLowLatency(settings.audio_buffer == AUDIOBUF_LOW);
	resize = true;
}

void SessionReset(void)
{
	if (running) {
		gbp_reset();
		powered = true;
	}
}

void SessionPowerSwitch(bool held)
{
	if (!running || held == held_reset)
		return;
	held_reset = held;
	/* Off while held; on release the GBA cold-boots. Switched off in the
	 * menu before, it comes on as well; switched off meanwhile, it doesn't. */
	if (held)
		powered = true;
	gbp_set_power(held ? false : powered);
}

void SessionTogglePower(void)
{
	if (!running)
		return;
	powered = !powered;
	gbp_set_power(powered);
	if (!powered)
		AudioStop();
}

bool SessionPowered(void)
{
	return powered;
}

bool SessionPlayingGBA(void)
{
	/* Until the GBA has said that a Game Boy cartridge is in, and while
	 * Reset is held, a GBA game may be waiting for the keys. */
	gbp_control_t c = gbp_get_control();
	return running && powered && !(c.valid && c.gb_mode);
}

gbp_motors_t SessionMotors(void)
{
	return running && powered && !held_reset ? gbp_get_motors() : (gbp_motors_t){0};
}

void SessionDescribe(char *out, unsigned size)
{
	if (!running) {
		snprintf(out, size, "No Game Boy Player");
		return;
	}
	gbp_control_t c = gbp_get_control();
	if (gbp_get_state() == GBP_STATE_OFF) {
		snprintf(out, size, "%s", c.powered ? "Powering off - wait"
			: powered ? "Held in reset until the menu closes"
			: "Power off. Change cartridge, then power on.");
		return;
	}
	const char *text = no_picture();
	if (text) {
		snprintf(out, size, "%s", text);
		return;
	}
	const char *what = !c.valid ? "Waiting for the Game Boy Player"
		: c.gb_mode ? (c.cart ? "Game Boy Game Pak" : "Game Boy")
		: (c.cart ? "Game Boy Advance Game Pak" : "Game Boy Advance");
	bool rumble = gbp_get_motors().connected;
	snprintf(out, size, "%s, %s", what, rumble ? "rumble ready" : "power on");
}

const char *SessionSubtitle(void)
{
	return !powered ? "Power off requested" : gbp_power() ? "Game still running" : "Game not running";
}

void SessionDiagnostics(char *out, unsigned size)
{
	static gbp_stats_t last;
	static uint64_t last_t;
	static double irq_rate, pass_rate;

	if (!running) {
		snprintf(out, size, "%s", "");
		return;
	}
	gbp_stats_t st;
	gbp_get_stats(&st);
	uint64_t now = gettime();
	if (last_t) {
		double s = ticks_to_millisecs(diff_ticks(last_t, now)) / 1000.;
		if (s > 0.25) {
			irq_rate = (st.irqs - last.irqs) / s;
			pass_rate = (st.cycles - last.cycles) / s;
		}
	}
	if (!last_t || ticks_to_millisecs(diff_ticks(last_t, now)) > 250) {
		last = st;
		last_t = now;
	}
	gbp_control_t c = gbp_get_control();
	int n = snprintf(out, size, "%.2ffps %.0fHz %.0f%s %02X>%02X", st.frame_hz, st.audio_hz,
	                 st.irqs ? irq_rate : pass_rate, st.irqs ? "irq" : "poll", st.control_before_power, c.raw);
	if (st.sleeps && n > 0 && (unsigned)n < size)
		snprintf(out + n, size - n, " sleep %u", (unsigned)st.sleeps);
}

bool SessionCartridge(char *out, unsigned size)
{
	if (!running)
		return false;
	gbp_stats_t st;
	gbp_get_stats(&st);
	char time[16];
	if (st.cart_drop_us < 1000000)
		snprintf(time, sizeof time, "%ums", (unsigned)(st.cart_drop_us + 999) / 1000);
	else
		snprintf(time, sizeof time, "%.1fs", st.cart_drop_us / 1e6);
	snprintf(out, size, "Cart out %ux, up to %s, irq %u", (unsigned)st.cart_drops, time, (unsigned)st.cart_irqs);
	return st.cart_drops || st.cart_irqs;
}

bool SessionCartUnsteady(void)
{
	if (!running)
		return false;
	gbp_stats_t st;
	gbp_get_stats(&st);
	return st.cart_unsteady;
}

void SessionCounters(char *out, unsigned size)
{
	gbp_stats_t st;
	gbp_get_stats(&st);
	char audio[48];
	AudioStatus(audio, sizeof audio);
	snprintf(out, size, "Skip %u T%u R%u %s", (unsigned)skipped,
	         (unsigned)st.timeouts, (unsigned)st.resyncs, audio);
}

void SessionJitter(char *out, unsigned size)
{
	SpeedCheckJitter(&speed, GBP_FRAME_SETTLE_US, out, size);
}
