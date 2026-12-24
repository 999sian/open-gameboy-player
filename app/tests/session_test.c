/*
 * Copyright (c) 2026 Open GameBoy Player contributors.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

/* Host test: session.c with a Game Boy Player and a display that each run on
 * their own clock. Which picture every draw shows, what the speed check says
 * about it, and whose L and R are. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <gccore.h>
#include <gbp/gbp.h>
#include <gbp/gbp_regs.h>
#include "audio.h"
#include "colour.h"
#include "frontend.h"
#include "gcaudio.h"
#include "keys.h"
#include "osd.h"
#include "present.h"
#include "session.h"
#include "settings.h"
#include "state.h"
#include "ui.h"
#include "video.h"

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

settings_t settings;
char ui_probe_note[96], ui_test_note[96];

static double now = 1e6;
uint64_t gettime(void) { return (uint64_t)now; }

static double spread(double us)
{
	static uint32_t seed = 1;
	seed = seed * 1103515245u + 12345u;
	return us * ((seed >> 16) % 1000) / 1000.;
}

/* ---- The Game Boy Player ---- */

#define GBA_US 16742.706 /* 280896 cycles at 16.777216 MHz */

static gbp_config_t cfg;
static bool gb_cart, cart_out, power_want, power_is, seen;
static double off_until;             /* once off, the power stays off until then */
static double beat, due;             /* the next picture, on time and as it comes */
static double arrival_spread;
static double late_once, screen_off; /* the next one comes later; so do all after it */
static unsigned game_fps = 60;       /* new pictures a second, of 60 */
static uint32_t made;
static gbp_frame_t ring[GBP_FRAME_RING];

static void power(bool on)
{
	if (on && !power_is) {
		seen = false;
		beat = now + 40000.;
		due = beat;
	}
	/* One more picture can come: the driver was in the middle of it. */
	if (!on && power_is) {
		due = now + 900.;
		off_until = now + GBP_RESET_OFF_MS * 1000.;
	}
	power_is = on;
}

static void insert_cart(bool in)
{
	cart_out = !in;
	if (!in)
		power(false);
}

static void picture(void)
{
	uint32_t n = made++;
	gbp_frame_t *f = &ring[n % GBP_FRAME_RING];
	uint32_t new = (uint64_t)n * game_fps / 60;
	f->pixels[0] = new & 0x7FFF;
	f->pixels[1] = new >> 15 & 0x7FFF;
	f->number = n;
	f->timestamp = (uint64_t)due;
	f->gb_mode = gb_cart;
	cfg.on_frame(f, cfg.user);
	if (!power_is) {
		due = 1e18;
		return;
	}
	seen = true;
	beat += GBA_US + screen_off;
	due = beat + spread(arrival_spread) + late_once;
	screen_off = late_once = 0;
}

/* Up to that moment. */
static void gba_until(double t)
{
	double back = now;
	if (power_want && !cart_out && !power_is && off_until <= t) {
		now = off_until > now ? off_until : now;
		power(true);
	}
	while (due <= t) {
		now = due;
		picture();
	}
	now = back > t ? back : t;
}

bool gbp_probe(void) { return true; }
gbp_probe_result_t gbp_probe_result(void) { return GBP_PROBE_FOUND; }
const char *gbp_probe_result_name(gbp_probe_result_t r) { (void)r; return "found"; }
bool gbp_start(const gbp_config_t *config) { cfg = *config; power_want = true; due = 1e18; power(true); return true; }
void gbp_stop(void) { power(false); due = 1e18; }
void gbp_set_power(bool on) { power_want = on; if (!on) power(false); }
void gbp_reset(void) { gbp_set_power(false); gbp_set_power(true); }
gbp_state_t gbp_get_state(void)
{
	return !power_want ? GBP_STATE_OFF : power_is ? GBP_STATE_ON : cart_out ? GBP_STATE_NO_CART : GBP_STATE_RESTARTING;
}
bool gbp_power(void) { return gbp_get_state() == GBP_STATE_ON; }
/* As gbp.c has it: cleared at power-on, not at power-off. */
gbp_control_t gbp_get_control(void) { return (gbp_control_t){ .valid = seen, .gb_mode = seen && gb_cart, .powered = power_is }; }
void gbp_get_stats(gbp_stats_t *out) { memset(out, 0, sizeof *out); }
gbp_motors_t gbp_get_motors(void) { return (gbp_motors_t){0}; }
void gbp_set_keys(uint16_t k) { (void)k; }
void gbp_set_mono(bool on) { (void)on; }
void gbp_set_audio(uint16_t w, uint8_t l, uint8_t r) { (void)w; (void)l; (void)r; }
void gbp_set_gb_lr(bool on) { (void)on; }
void gbp_set_enhance(bool on) { (void)on; }
void gbp_set_cart_watch(bool on) { (void)on; }

/* ---- The display ---- */

static double refresh_us, power_on, draw_spread, draw_us = 4000.;
static unsigned retrace;             /* the one that started this draw */
static bool locked, cpu_writer;
static unsigned missed, silent, presented;
static uint32_t uploaded, shown;     /* the pictures' numbers, plus one */
static unsigned uploads, repeats, passed;
static char cart[40], cube[40];

bool FrontendLocked(void) { return locked; }
bool ColourCPU(void) { return cpu_writer; }
void FrontendFrameArrived(uint64_t t) { (void)t; }
uint32_t VideoMissedRefreshes(void) { return missed; }
static double retrace_at(unsigned n) { return power_on + n * refresh_us; }
void PresentFlipTime(uint64_t *t, uint64_t *d) { *t = (uint64_t)retrace_at(retrace); *d = (uint64_t)refresh_us; }
void PresentSetSource(unsigned w, unsigned h, bool force) { (void)w; (void)h; (void)force; }
void PresentApplySettings(void) {}
void PresentUpload(const uint16_t *f, unsigned x, unsigned y) { (void)x; (void)y; uploaded = ((const gbp_frame_t *)f)->number + 1; uploads++; }
void PresentPush(void) {}
void PresentDraw(const uint8_t *w, unsigned count, bool faded)
{
	(void)w; (void)count; (void)faded;
	if (uploaded == shown)
		repeats++;
	else
		passed += uploaded - shown - 1;
	shown = uploaded;
}
void OSDSetReport(const char *a, const char *b) { snprintf(cart, sizeof cart, "%s", a ? a : ""); snprintf(cube, sizeof cube, "%s", b ? b : ""); }
void OSDSetStatus(const char *t) { (void)t; }
void OSDFramesRun(unsigned n) { (void)n; }
void OSDSetFrameCount(unsigned n) { (void)n; }
void OSDSetInput(unsigned k, bool s) { (void)k; (void)s; }
void OSDDraw(void) {}

/* ---- The rest ---- */

void KeysRumble(gbp_motors_t m) { (void)m; }
void AudioPush(const int16_t *lr, unsigned n) { (void)lr; (void)n; }
void AudioFlush(double hz) { (void)hz; }
void AudioStop(void) {}
void AudioStatus(char *out, unsigned size) { snprintf(out, size, "%s", ""); }
void AudioSetLowLatency(bool on) { (void)on; }
unsigned GCAudioUnderruns(void) { return silent; }
bool SettingsInterpolate(void) { return settings.interpolation; }

/* ---- Playing ---- */

static unsigned blamed; /* draws at which the GameCube was given a fault */

static unsigned retraces(void)
{
	return (unsigned)((now - power_on) / refresh_us);
}

/* main.c's loop, once. A draw starts at the first retrace after the one that
 * started the last draw, or at once if that has gone by (frontend.c), and the
 * refreshes that went by are counted when it is finished (video.c). */
static void draw(void)
{
	SessionUpdate(0);
	if (retraces() > retrace)
		retrace = retraces();
	else
		gba_until(retrace_at(++retrace) + spread(draw_spread));
	SessionDraw(false);
	gba_until(now + draw_us);
	if (retraces() > presented + 1)
		missed += retraces() - presented - 1;
	presented = retraces();
	if (!strncmp(cube, "GameCube lost", 13))
		blamed++;
}

static void play(double seconds)
{
	for (double end = now + seconds * 1e6; now < end;)
		draw();
}

/* From power-on, phase_us into a refresh. */
static void start(double hz, double phase_us)
{
	SessionStop();
	now += 1e6;
	refresh_us = 1e6 / hz;
	power_on = now + 40000. + phase_us - 4 * refresh_us;
	retrace = presented = 0;
	CHECK(SessionStart());
	play(.5);
	repeats = passed = uploads = blamed = 0;
}

/* The pictures passed over, as the menu's counters have it. */
static unsigned skips(void)
{
	char line[96];
	unsigned n = 0;
	SessionCounters(line, sizeof line);
	if (sscanf(line, "Skip %u", &n) != 1) {
		printf("FAIL counters \"%s\"\n", line);
		failures++;
	}
	return n;
}

static void pacing(void)
{
	/* The display and the GBA pass each other once in 1 / (difference)
	 * seconds: that takes one picture shown twice, or one passed over. */
	static const double rates[] = { 59.826, 59.94, 60., 59.7276, 59.7245, 50. };
	static const struct { const char *name; int filter, blend, interp; bool cpu; } modes[] = {
		{ "no filter", FILTER_NONE, 0, 0, false },
		{ "a filter", FILTER_ACCUMULATE, 0, 0, false },
		{ "blending", FILTER_NONE, IIR_50, 0, false },
		{ "interpolation", FILTER_NONE, 0, 1, false },
		/* It shows one picture and blends nothing, whatever is set. */
		{ "the CPU writer", FILTER_NONE, 0, 1, true },
	};
	arrival_spread = draw_spread = 1300.;
	for (unsigned m = 0; m < sizeof modes / sizeof modes[0]; m++)
		for (unsigned r = 0; r < sizeof rates / sizeof rates[0]; r++)
			for (unsigned phase = 0; phase < 17; phase += 2) {
				settings.filter = modes[m].filter;
				settings.blend = modes[m].blend;
				settings.interpolation = modes[m].interp;
				cpu_writer = modes[m].cpu;
				bool blended = modes[m].interp && !modes[m].cpu;
				settings.speed_check = !phase; /* it takes most of the time */
				start(rates[r], phase * 1000.);
				uint32_t first = made;
				unsigned skip = skips();
				play(30.);
				skip = skips() - skip;
				double beats = 30. * (rates[r] - 1e6 / GBA_US);
				unsigned most_repeats = beats > 0 ? beats + 2 : 1, most_passed = beats < 0 ? 2 - beats : 1;
				bool ok = phase || (!strcmp(cart, "Cartridge 60/60") && !strcmp(cube, "GameCube OK") && !blamed);
				if (blended || modes[m].filter || modes[m].blend) /* every picture counts */
					ok = ok && made - first - uploads + 2 <= 4;
				ok = ok && skip == (blended ? 0 : passed);
				if (!blended)
					ok = ok && repeats <= most_repeats && passed <= most_passed;
				if (!ok) {
					printf("FAIL %s, %.4f Hz, phase %u ms: %u repeats (at most %u), %u passed over (at most %u), "
						"%u of %u used, Skip %u, \"%s\", \"%s\"\n", modes[m].name, rates[r], phase, repeats, most_repeats,
						passed, most_passed, uploads, (unsigned)(made - first), skip, cart, cube);
					failures++;
					break;
				}
			}
	settings.filter = FILTER_NONE;
	settings.blend = settings.interpolation = 0;
	cpu_writer = false;
}

static void speed(void)
{
	settings.speed_check = 1;
	arrival_spread = draw_spread = 300.;

	/* The GBA off for a moment or for a while, by each of the ways to do
	 * it: nobody lost anything. */
	for (int way = 0; way < 4; way++)
		for (unsigned ms = 50; ms <= 1600; ms *= 2) {
			start(59.94, 5000.);
			play(3.);
			CHECK(!strcmp(cart, "Cartridge 60/60") && !strcmp(cube, "GameCube OK"));
			if (way == 0) {
				SessionReset();
			} else if (way == 1) {
				SessionPowerSwitch(true);
				play(ms / 1000.);
				SessionPowerSwitch(false);
			} else if (way == 2) {
				SessionTogglePower();
				play(ms / 1000.);
				SessionTogglePower();
			} else {
				insert_cart(false);
				play(ms / 1000.);
				insert_cart(true);
			}
			play(3.);
			if (blamed || strcmp(cart, "Cartridge 60/60") || strcmp(cube, "GameCube OK")) {
				printf("FAIL off for %u ms, way %d: blamed at %u draws, \"%s\", \"%s\"\n", ms, way, blamed, cart, cube);
				failures++;
			}
		}

	/* A draw that takes too long is a fault, and is said: once for each
	 * refresh it missed. That it had to pass a picture over then, and that
	 * the TV shows one twice every 4.7 seconds, doesn't add to it. */
	for (int late = 1; late <= 2; late++) {
		start(59.94, 5000.);
		play(5.);
		draw_us = late * 20000.;
		draw();
		draw_us = 4000.;
		play(5.);
		CHECK(repeats >= 1 && passed == (late > 1));
		CHECK(!strcmp(cube, late > 1 ? "GameCube lost 2, sound gaps 0" : "GameCube lost 1, sound gaps 0"));
	}

	/* So is more jitter than the settle time allows for, here with pictures
	 * due just before the draws. */
	arrival_spread = 6000.;
	start(59.7276, 4000.);
	play(9.);
	unsigned lost = 0;
	sscanf(cube, "GameCube lost %u", &lost);
	CHECK(repeats > 5 && passed > 5 && lost >= repeats && lost <= repeats + 10);
	arrival_spread = 300.;

	/* A picture that comes very late doesn't make it forget what it had
	 * counted before. */
	for (int ms = 7; ms <= 15; ms++)
		for (int phase = 0; phase < 17; phase += 4) {
			start(59.94, phase * 1000.);
			play(3.);
			draw_us = 40000.;
			draw();
			draw_us = 4000.;
			play(1.);
			CHECK(!strcmp(cube, "GameCube lost 2, sound gaps 0"));
			late_once = ms * 1000.;
			play(2.);
			if (sscanf(cube, "GameCube lost %u", &lost) != 1 || lost < 2 || lost > 4) {
				printf("FAIL a picture %d ms late, phase %d: \"%s\"\n", ms, phase, cube);
				failures++;
			}
		}

	/* The game's own speed, on a TV that passes pictures over too. */
	static const double rates[] = { 59.94, 60., 50. };
	static const unsigned speeds[] = { 60, 50, 45, 30, 20 };
	for (unsigned r = 0; r < sizeof rates / sizeof rates[0]; r++)
		for (unsigned i = 0; i < sizeof speeds / sizeof speeds[0]; i++) {
			unsigned says = 0;
			game_fps = speeds[i];
			start(rates[r], 5000.);
			play(5.);
			if (sscanf(cart, "Cartridge %u/60", &says) != 1 || says + 1 < speeds[i] || says > speeds[i] + 1 ||
			    strcmp(cube, "GameCube OK")) {
				printf("FAIL a game of %u/60 at %.2f Hz: \"%s\", \"%s\"\n", speeds[i], rates[r], cart, cube);
				failures++;
			}
		}
	game_fps = 60;

	/* A Game Boy game can switch its screen off. If the pictures stop then
	 * and start again at another moment, nobody lost any, and it isn't
	 * jitter either. */
	gb_cart = true;
	for (unsigned tenths = 1; tenths <= 45; tenths++)
		for (unsigned r = 1; r < sizeof rates / sizeof rates[0]; r++) {
			char line[40];
			double uneven = 9;
			start(rates[r], 5000.);
			play(3.);
			screen_off = tenths * GBA_US / 10;
			play(3.);
			SessionJitter(line, sizeof line);
			sscanf(line, "Jitter %lf", &uneven);
			if (blamed || strcmp(cart, "Cartridge 60/60") || strcmp(cube, "GameCube OK") || uneven > 2.5) {
				printf("FAIL screen off for %.1f pictures at %.0f Hz: blamed at %u draws, \"%s\", \"%s\", \"%s\"\n",
					tenths / 10., rates[r], blamed, cart, cube, line);
				failures++;
			}
		}
	gb_cart = false;

	/* The two kinds of jitter: the pictures', then the draws'. */
	for (int more = 0; more < 3; more++) {
		char line[40];
		double pictures = -1, draws = -1;
		arrival_spread = more == 1 ? 2000. : 500.;
		draw_spread = more == 2 ? 2000. : 500.;
		start(59.826, 8000.);
		play(12.);
		SessionJitter(line, sizeof line);
		if (sscanf(line, "Jitter %lf + %lf of 3.00 ms", &pictures, &draws) != 2 ||
		    fabs(pictures - arrival_spread / 1000) > .15 || fabs(draws - draw_spread / 1000) > .05) {
			printf("FAIL jitter of %.1f and %.1f ms: \"%s\"\n", arrival_spread / 1000, draw_spread / 1000, line);
			failures++;
		}
	}
	arrival_spread = draw_spread = 300.;

	/* The menu holding everything up isn't, if main.c says so. */
	for (unsigned ms = 5; ms <= 640; ms *= 2)
		for (int told = 0; told < 2; told++) {
			start(59.94, 5000.);
			play(3.);
			gba_until(now + ms * 1000.);
			if (told)
				SessionSpeedRestart();
			play(3.);
			if (told ? blamed || strcmp(cube, "GameCube OK") : ms > 20 && !blamed) {
				printf("FAIL held up for %u ms, %s: \"%s\"\n", ms, told ? "told" : "not told", cube);
				failures++;
			}
		}

	/* Off, it says nothing. */
	settings.speed_check = 0;
	play(.1);
	CHECK(!*cart && !*cube);
}

static void whose_shoulders(void)
{
	/* A GBA game's L and R are its own from the moment it is switched on,
	 * and while Reset is held: flash carts look at them as they start. */
	gb_cart = false;
	SessionStop();
	CHECK(!SessionPlayingGBA());
	CHECK(SessionStart());
	CHECK(SessionPlayingGBA());
	play(1.);
	CHECK(SessionPlayingGBA());
	SessionPowerSwitch(true);
	CHECK(SessionPlayingGBA());
	play(.3);
	CHECK(SessionPlayingGBA());
	SessionPowerSwitch(false);
	CHECK(SessionPlayingGBA());
	play(1.);
	CHECK(SessionPlayingGBA());
	/* Switched off in the menu, there is no game. */
	SessionTogglePower();
	CHECK(!SessionPlayingGBA());
	play(.1);
	CHECK(!SessionPlayingGBA());
	SessionTogglePower();

	/* A Game Boy game hasn't got any. */
	gb_cart = true;
	start(59.94, 5000.);
	CHECK(!SessionPlayingGBA());
	SessionPowerSwitch(true);
	play(.3);
	CHECK(!SessionPlayingGBA());
	gb_cart = false;
}

int main(void)
{
	whose_shoulders();
	speed();
	pacing();
	if (failures) {
		printf("session: %d failures\n", failures);
		return 1;
	}
	puts("session: all passed");
	return 0;
}
