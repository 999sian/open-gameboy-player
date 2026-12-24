/*
 * Open GameBoy Player host tests: what the program shows and counts while
 * the GBA goes off and on. The session and the driver are the real ones, with
 * a simulated Game Boy Player (libgbp/tests/host). Run with: make -C app test
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#include <stdio.h>
#include <string.h>
#include <gccore.h>
#include "audio.h"
#include "colour.h"
#include "console.h"
#include "frontend.h"
#include "gbp_sim.h"
#include "gcaudio.h"
#include "keys.h"
#include "osd.h"
#include "present.h"
#include "session.h"
#include "settings.h"
#include "ui.h"
#include "video.h"

#define REFRESH_US 16683
#define NO_VIDEO "No video - waiting for signal"
#define NO_CART  "Cartridge out. Put one in to start."
#define HELD     "Held in reset until the menu closes"
#define OFF      "Power off. Change cartridge, then power on."

static unsigned checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static void same(int line, const char *what, const char *got, const char *want)
{
	checks++;
	if (strcmp(got, want)) {
		failures++;
		printf("FAIL %s:%d: %s: \"%s\", not \"%s\"\n", __FILE__, line, what, got, want);
	}
}

/* ---- What the session tells the rest of the program ------------------- */

static char status[80], report[2][40];
static unsigned counter;

void OSDSetStatus(const char *text) { snprintf(status, sizeof status, "%s", text ? text : ""); }
void OSDSetFrameCount(unsigned frames) { counter = frames; }
void OSDSetReport(const char *first, const char *second)
{
	snprintf(report[0], sizeof report[0], "%s", first ? first : "");
	snprintf(report[1], sizeof report[1], "%s", second ? second : "");
}
void OSDFramesRun(unsigned n) {}
void OSDSetInput(unsigned gba_keys, bool shoulders) {}
void OSDDraw(void) {}

settings_t settings;
char ui_probe_note[96];
bool SettingsInterpolate(void) { return false; }

void PresentSetSource(unsigned w, unsigned h, bool force) {}
void PresentApplySettings(void) {}
void PresentUpload(const uint16_t *frame, unsigned x, unsigned y) {}
void PresentPush(void) {}
void PresentDraw(const uint8_t *weights, unsigned count, bool faded) {}
void PresentFlipTime(uint64_t *time, uint64_t *delta) { *time = gettime(); *delta = microsecs_to_ticks(REFRESH_US); }
void FrontendFrameArrived(uint64_t time) {}
bool FrontendLocked(void) { return false; }
bool ColourCPU(void) { return false; }
uint32_t VideoMissedRefreshes(void) { return 0; }

void AudioPush(const int16_t *lr, unsigned frames) {}
void AudioFlush(double input_hz) {}
void AudioStop(void) {}
void AudioStatus(char *out, unsigned size) { *out = '\0'; }
void AudioSetLowLatency(bool on) {}
unsigned GCAudioUnderruns(void) { return 0; }
void KeysRumble(gbp_motors_t game) {}

/* ---- The program's main loop ------------------------------------------ */

/* The status text goes on the screen, and the menu says the same. */
static void shows(int line, const char *text)
{
	char menu[96];
	same(line, "the status", status, text);
	SessionDescribe(menu, sizeof menu);
	same(line, "the menu", menu, *text ? text : "Game Boy Advance Game Pak, power on");
	same(line, "the subtitle", SessionSubtitle(), *text && strcmp(text, NO_VIDEO) ? "Game not running" : "Game still running");
}
#define SHOWS(text) shows(__LINE__, text)

static void draw(void)
{
	SessionUpdate(0);
	SessionDraw(false);
}

/* A draw for each refresh of the TV. */
static void run(uint32_t ms)
{
	for (uint32_t us = 0; us < ms * 1000; us += REFRESH_US) {
		console_run_us(REFRESH_US);
		draw();
	}
}

/* The same until the status changes. Returns how long that took in ms, or
 * -1 if it is still the same after the limit. */
static int changes(uint32_t limit)
{
	char was[sizeof status];
	strcpy(was, status);
	for (uint32_t us = 0; us < limit * 1000; ) {
		console_run_us(REFRESH_US);
		us += REFRESH_US;
		draw();
		if (strcmp(status, was))
			return (int)(us / 1000);
	}
	return -1;
}

static void start(void)
{
	settings = (settings_t){0};
	gbp_sim_hooks = (gbp_sim_hooks_t){0};
	console_run_ms(2000);
	CHECK(SessionStart());
	draw();
	CHECK(changes(1000) < 0);
	SHOWS("");
	CHECK(counter > 55 && counter < 62);
}

/* The power has just come on: nothing is left from before. */
static void starts_over(int line)
{
	checks++;
	if (counter > 1 || *status) {
		failures++;
		printf("FAIL %s:%d: frame counter %u, status \"%s\"\n", __FILE__, line, counter, status);
	}
	CHECK(changes(2000) < 0);
	CHECK(counter >= 118 && counter <= 120);
}
#define STARTS_OVER() starts_over(__LINE__)

static void test_reset_in_the_menu(void)
{
	start();
	SessionReset();
	draw();
	SHOWS("Restarting");
	CHECK(!counter);
	int ms = changes(2000);
	CHECK(ms >= 1000 && ms < 1030);
	STARTS_OVER();
	SessionStop();
}

static void test_the_reset_button(void)
{
	char menu[96];
	start();
	SessionPowerSwitch(true);
	run(5000);
	same(__LINE__, "the status", status, ""); /* the player knows */
	/* The menu opened meanwhile: it offers "Power off". */
	SessionDescribe(menu, sizeof menu);
	same(__LINE__, "the menu", menu, HELD);
	same(__LINE__, "the subtitle", SessionSubtitle(), "Game not running");
	CHECK(SessionPowered());
	CHECK(!counter);
	SessionPowerSwitch(false);
	draw();
	STARTS_OVER();

	/* A tap. */
	SessionPowerSwitch(true);
	run(16);
	SessionPowerSwitch(false);
	draw();
	SHOWS("Restarting");
	CHECK(changes(2000) > 960);
	STARTS_OVER();
	SessionStop();
}

static void test_the_power_switch_in_the_menu(void)
{
	char menu[96];
	start();
	SessionTogglePower();
	run(5000);
	same(__LINE__, "the status", status, "");
	SessionDescribe(menu, sizeof menu);
	same(__LINE__, "the menu", menu, OFF);
	same(__LINE__, "the subtitle", SessionSubtitle(), "Power off requested");
	CHECK(!counter);
	SessionTogglePower();
	draw();
	STARTS_OVER();

	/* Reset starts it, too. */
	SessionTogglePower();
	run(5000);
	SessionPowerSwitch(true);
	run(100);
	SessionDescribe(menu, sizeof menu);
	same(__LINE__, "the menu", menu, HELD);
	SessionPowerSwitch(false);
	draw();
	SHOWS("");
	STARTS_OVER();

	/* Switched off in the menu while Reset is held. */
	SessionPowerSwitch(true);
	run(2000);
	SessionTogglePower();
	run(100);
	SessionDescribe(menu, sizeof menu);
	same(__LINE__, "the menu", menu, OFF);
	SessionPowerSwitch(false); /* let go, or the menu closed */
	run(3000);
	SessionDescribe(menu, sizeof menu);
	same(__LINE__, "the menu", menu, OFF);
	CHECK(!SessionPowered());
	SessionStop();
}

static void watch(bool on)
{
	settings.cart_watch = on;
	SessionSettingsChanged();
}

/* The cartridge's line in the menu: how often it was out, and up to how many
 * ms. */
static void was_out(int line, unsigned times, unsigned least, unsigned most)
{
	char text[96];
	unsigned n = 0;
	float t = 0;
	char unit = 0;
	checks++;
	/* A row of the menu has 36 characters at 4:3. */
	if (!SessionCartridge(text, sizeof text) || sscanf(text, "Cart out %ux, up to %f%c", &n, &t, &unit) != 3 ||
	    n != times || t * (unit == 's' ? 1000 : 1) < least || t * (unit == 's' ? 1000 : 1) > most ||
	    (unit == 's') != (least >= 1000) || strlen(text) > 36) {
		failures++;
		printf("FAIL %s:%d: \"%s\", not out %ux for %u to %u ms\n", __FILE__, line, text, times, least, most);
	}
}

/* The watch is off unless the player asks for it: some cartridge's signal may
 * not be steady, and the game would start again each time. It is counted. */
static void test_the_signal_goes_away(void)
{
	char text[96];
	start();
	CHECK(!SessionCartridge(text, sizeof text));
	gbp_sim_hooks.no_cart = true; /* for two or three service passes */
	console_run_us(600);
	gbp_sim_hooks.no_cart = false;
	run(100);
	was_out(__LINE__, 1, 1, 1);
	SessionStop();

	start();
	gbp_sim_hooks.no_cart = true;
	run(25);
	gbp_sim_hooks.no_cart = false;
	CHECK(changes(3000) < 0);
	SHOWS("");
	was_out(__LINE__, 1, 16, 50);
	gbp_sim_hooks.no_cart = true;
	CHECK(changes(3000) < 0);
	same(__LINE__, "the status", status, "");
	was_out(__LINE__, 2, 2990, 3030);
	CHECK(changes(10000) < 0);
	was_out(__LINE__, 2, 12900, 13100);
	gbp_sim_hooks.no_cart = false;
	CHECK(changes(1000) < 0);
	CHECK(counter > 1000); /* never started again */
	SessionStop();

	/* The next start counts from the beginning. */
	start();
	CHECK(!SessionCartridge(text, sizeof text));
	SessionStop();
}

static void test_the_cartridge_is_taken_out(void)
{
	start();
	watch(true);
	run(3000);
	gbp_sim_hooks.no_cart = true;
	CHECK(changes(1000) > 0);
	SHOWS(NO_CART);
	CHECK(!counter);
	CHECK(changes(5000) < 0);
	was_out(__LINE__, 1, 5000, 6000);

	gbp_sim_hooks.no_cart = false;
	CHECK(changes(1000) < 30);
	SHOWS("Restarting");
	int ms = changes(1000);
	CHECK(ms > 280 && ms < 340);
	STARTS_OVER();

	/* Switched off while the slot is empty: on again without a cartridge. */
	run(3000);
	gbp_sim_hooks.no_cart = true;
	CHECK(changes(1000) > 0);
	SHOWS(NO_CART);
	run(3000);
	watch(false);
	run(1000);
	same(__LINE__, "the status", status, "");
	gbp_sim_hooks.no_cart = false;
	CHECK(changes(3000) < 0);
	SessionStop();
}

static void test_no_video(void)
{
	start();
	gbp_sim_hooks.no_video = true;
	int ms = changes(3000);
	CHECK(ms > 1480 && ms < 1540);
	SHOWS(NO_VIDEO);

	/* Time spent off doesn't count. */
	SessionReset();
	draw();
	SHOWS("Restarting");
	CHECK(changes(2000) >= 1000);
	same(__LINE__, "the status", status, "");
	ms = changes(3000);
	CHECK(ms > 1480 && ms < 1540);
	SHOWS(NO_VIDEO);

	gbp_sim_hooks.no_video = false;
	CHECK(changes(1000) < 50);
	SHOWS("");
	SessionStop();
}

/* The speed check doesn't blame anyone while the GBA is off. */
static void test_the_speed_check(void)
{
	start();
	settings.speed_check = true;
	run(2000);
	CHECK(!strncmp(report[0], "Cartridge ", 10) && strstr(report[0], "/60"));
	watch(true);
	run(3000);
	gbp_sim_hooks.no_cart = true;
	run(1000);
	same(__LINE__, "the speed check", report[0], "Cartridge: measuring");
	run(5000);
	same(__LINE__, "the speed check", report[0], "Cartridge: measuring");
	same(__LINE__, "the speed check", report[1], "");
	SessionStop();
}

int main(void)
{
	test_reset_in_the_menu();
	test_the_reset_button();
	test_the_power_switch_in_the_menu();
	test_the_signal_goes_away();
	test_the_cartridge_is_taken_out();
	test_no_video();
	test_the_speed_check();
	printf("session, power: %u checks, %u failures\n", checks, failures);
	return failures != 0;
}
