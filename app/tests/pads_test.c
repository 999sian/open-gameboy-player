/*
 * Copyright (c) 2026 Open GameBoy Player contributors.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

/* Host test: controllers plugged in and pulled out while playing, from the
 * serial bus to the GBA's keys, through the frontend's own gba.c and input.c.
 * An N64 pad or a wheel that was pulled out with something held used to hold
 * it for ever: libogc2 writes their buttons only when it gets an answer. */
#include <stdio.h>
#include <string.h>
#include <gccore.h>
#include <gbp/gbp_regs.h>
#include "keys.h"
#include "link.h"
#include "settings.h"
#include "state.h"

static int failures;

settings_t settings;
static uint64_t now_us = 1000000;
uint64_t gettime(void) { return now_us; }

/* ---- What is on the four ports ---- */

typedef enum { NOTHING, PAD, WHEEL, N64, LINKED_GBA, KINDS } kind_t;
static const char *const names[] = { "nothing", "a pad", "a wheel", "an N64 pad", "a GBA" };
static kind_t port[SI_MAX_CHAN];
static bool pressed;   /* A and right, on all of them */
static uint32_t unsure; /* what libogc2 says for a moment instead, if not 0 */

uint32_t SI_Probe(int32_t chan)
{
	static const uint32_t types[] = { SI_ERROR_NO_RESPONSE, SI_GC_CONTROLLER, SI_GC_STEERING, SI_N64_CONTROLLER, SI_GBA };
	return unsure ? unsure : types[port[chan]];
}

/* libogc2 clears a pad's status when there is none, but not the others'. */
uint32_t PAD_Read(PADStatus *status)
{
	for (int chan = 0; chan < SI_MAX_CHAN; chan++) {
		memset(&status[chan], 0, sizeof status[chan]);
		if (port[chan] != PAD)
			status[chan].err = PAD_ERR_NO_CONTROLLER;
		else if (pressed)
			status[chan].button = PAD_BUTTON_A | PAD_BUTTON_RIGHT;
	}
	return 0;
}

int32_t SI_ReadSteering(int32_t chan, SISteeringStatus *status)
{
	if (port[chan] == WHEEL) {
		status->button = pressed ? PAD_BUTTON_A : 0;
		status->steering = pressed ? 100 : 0;
	}
	return status->err = port[chan] == WHEEL ? SI_STEERING_ERR_READY : SI_STEERING_ERR_NO_CONTROLLER;
}

int32_t N64_ReadAsync(int32_t chan, N64Status *status, void (*done)(int32_t, int32_t))
{
	(void)done;
	if (port[chan] == N64) {
		status->button = pressed ? N64_BUTTON_A : 0;
		status->stickX = pressed ? 80 : 0;
	}
	status->err = port[chan] == N64 ? N64_ERR_READY : N64_ERR_NO_CONTROLLER;
	return N64_ERR_READY;
}

/* A GBA that runs our controller program (link.h). */
bool SI_Transfer(int32_t chan, void *out, uint32_t out_len, void *in, uint32_t in_len,
	void (*done)(int32_t chan, uint32_t type), uint32_t delay)
{
	(void)out_len; (void)delay;
	uint32_t word = SBGC_LINK_MAGIC << 16 | (pressed ? SBGC_LINK_KEY_A | SBGC_LINK_KEY_RIGHT : 0);
	uint8_t *reply = in;
	if (port[chan] == LINKED_GBA) {
		if (*(uint8_t *)out == 0x14)
			for (int i = 0; i < 4; i++)
				reply[i] = word >> 8 * i;
		reply[in_len - 1] = SBGC_LINK_JOYSTAT_READY;
	}
	done(chan, port[chan] == LINKED_GBA ? 0 : SI_ERROR_NO_RESPONSE);
	return true;
}

/* ---- The rest of the console ---- */

static void *(*finder)(void *);
static void (*sampler)();

int32_t LWP_CreateThread(lwp_t *thread, void *(*body)(void *), void *arg, void *stack, uint32_t size, uint8_t priority)
{
	(void)arg; (void)stack; (void)size; (void)priority;
	*thread = 1;
	finder = body;
	return 0;
}
int32_t LWP_DetachThread(lwp_t t) { (void)t; return 0; }
int32_t LWP_InitQueue(lwpq_t *q) { *q = 1; return 0; }
int32_t LWP_ThreadSleep(lwpq_t q) { (void)q; return 0; }
void LWP_ThreadSignal(lwpq_t q) { (void)q; }
void SI_RegisterPollingHandler(void (*handler)()) { sampler = handler; }
void SI_SetSamplingRate(uint32_t ms) { (void)ms; }
void SI_InitSteering(void) {}
int32_t SI_ResetSteering(int32_t chan) { return port[chan] == WHEEL ? SI_STEERING_ERR_READY : SI_STEERING_ERR_NO_CONTROLLER; }
uint32_t PAD_Init(void) { return 0; }
uint32_t PAD_Reset(uint32_t mask) { (void)mask; return 0; }
uint32_t PAD_Recalibrate(uint32_t mask) { (void)mask; return 0; }
bool PAD_IsBarrel(int32_t chan) { (void)chan; return false; }
void PAD_ControlMotor(int32_t chan, uint32_t cmd) { (void)chan; (void)cmd; }
void SYS_SetResetCallback(void (*f)(void)) { (void)f; }
void VIDEO_WaitVSync(void) {}

/* ---- Playing ---- */

/* One refresh: the thread that looks for controllers goes round once, the
 * pads are sampled, and the main loop takes the keys. */
static uint16_t frame(void)
{
	now_us += 16743;
	state.quit = 1;
	finder(NULL);
	state.quit = 0;
	sampler();
	return KeysPoll(false, true).keys;
}

/* The keys after some frames, which must be the same from then on. */
static void expect(uint16_t want, unsigned settle, const char *when, kind_t kind, int chan)
{
	for (unsigned i = 0; i < settle; i++)
		frame();
	for (unsigned i = 0; i < 120; i++) {
		uint16_t keys = frame();
		if (keys == want)
			continue;
		printf("FAIL %s on port %d, %s: keys %03X instead of %03X\n", names[kind], chan + 1, when, keys, want);
		failures++;
		return;
	}
}

int main(void)
{
	KeysInit();
	expect(0, 0, "at the start", NOTHING, 0);

	for (kind_t kind = PAD; kind < KINDS; kind++)
		for (int chan = 0; chan < SI_MAX_CHAN; chan++) {
			port[chan] = kind;
			pressed = false;
			expect(0, 2, "just plugged in", kind, chan);
			pressed = true;
			expect(GBP_KEY_A | GBP_KEY_RIGHT, 2, "A and right held", kind, chan);
			/* It stays held while libogc2 has another look, and
			 * after an answer that got garbled. */
			static const uint32_t moments[] = { SI_ERROR_BUSY, SI_ERROR_UNKNOWN };
			for (int i = 0; i < 2 * 4; i++) {
				unsure = i % 4 ? moments[i / 4] : 0;
				if (kind == LINKED_GBA && unsure == SI_ERROR_UNKNOWN)
					unsure = 0; /* those it has never kept */
				if (frame() != (GBP_KEY_A | GBP_KEY_RIGHT)) {
					printf("FAIL %s on port %d let go when libogc2 said %02X\n", names[kind], chan + 1, (unsigned)unsure);
					failures++;
				}
			}
			unsure = 0;
			port[chan] = NOTHING;
			expect(0, 2, "pulled out with both held", kind, chan);
			port[chan] = kind;
			expect(GBP_KEY_A | GBP_KEY_RIGHT, 2, "plugged in again", kind, chan);
			/* Another kind in its place, with nothing held. */
			port[chan] = NOTHING;
			frame();
			port[chan] = kind == PAD ? N64 : PAD;
			pressed = false;
			expect(0, 2, "changed for another kind", kind, chan);
			port[chan] = NOTHING;
			frame();
		}

	if (failures) {
		printf("pads: %d failures\n", failures);
		return 1;
	}
	puts("pads: all passed");
	return 0;
}
