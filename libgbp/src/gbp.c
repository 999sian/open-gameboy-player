/*
 * libgbp: Game Boy Player detection and service loop (libogc2).
 *
 * Written from the behavioural notes (gbi-notes/08-gbp-
 * implementation.md §1, §2 and §7). The Game Boy Player is reached through
 * the ARAM DMA engine at addresses above internal ARAM; every register is a
 * redundant 32-byte line (see gbp_codec.c). One service pass runs per
 * Hi-Speed Port interrupt.
 *
 * All transfers go to the ARQ high-priority queue, which runs requests at
 * full length and in order, so the data reads posted asynchronously at the
 * start of a pass have landed once the synchronous write after them
 * returns. libogc2's arqueue.c, irq.c and the LWP priority rules match
 * libogc-rice's, which GBI was built on.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <gccore.h>
#include <ogc/aram.h>
#include <ogc/arqueue.h>
#include <ogc/irq.h>
#include <ogc/machine/processor.h>
#include <ogc/timesupp.h>

#include "gbp/gbp.h"
#include "gbp_power.h"
#include "gbp_rate.h"
#include "gbp_sim.h"

#define ARQ_OWNER        0x47425000u /* "GBP" */
#define PROBE_TIMEOUT_US 20000u      /* per DMA; a working bus takes microseconds */
#ifdef GBP_SIMULATE
#define IRQ_TIMEOUT_NS   150000      /* the simulation has no interrupt: poll */
#else
#define IRQ_TIMEOUT_NS   2000000     /* run a pass anyway after 2 ms */
#endif
#define OFF_TIMEOUT_NS   10000000    /* powered off: just watch for requests and cartridges */
#define LINK_QUEUE       8

static volatile uint16_t *const dsp_reg __attribute__((unused)) = (volatile uint16_t *)0xCC005000;
static volatile uint32_t *const pi_reg  __attribute__((unused)) = (volatile uint32_t *)0xCC003000;

static bool present;
static gbp_probe_result_t probe_result;

static lwp_t thread = LWP_THREAD_NULL;
static sem_t irq_sem = LWP_SEM_NULL;
static volatile bool quit, power_off_on_exit;
static gbp_config_t config;

static volatile uint16_t keys;
/* Both threads use this, and the service thread can cut in anywhere, so it is
 * only used with interrupts off. (.supply belongs to the service thread.) */
static gbp_power_t power;
static volatile bool link_enabled;

static volatile uint32_t link_tx[LINK_QUEUE];
static volatile unsigned link_head, link_tail;

static gbp_rumble_t rumble;  /* the service thread's */
static uint32_t logo_frames; /* in a row, up to the newest frame */

static gbp_control_t control;
static uint8_t last_control; /* CONTROL as the pass before read it, or power_on() wrote it */
static gbp_stats_t stats;

static gbp_frame_t *frames;  /* GBP_FRAME_RING */
static unsigned frame_slot;
static gbp_assembler_t assembler;

/* DMA buffers, whole cache lines. The three read asynchronously are only
 * used for that. */
static uint8_t line_buf[2 * GBP_LINE] ATTRIBUTE_ALIGN(32);
static uint8_t video_buf[GBP_VIDEO_CHUNK_SIZE] ATTRIBUTE_ALIGN(32);
static uint8_t audio_buf[GBP_AUDIO_BLOCK_SIZE] ATTRIBUTE_ALIGN(32);
static uint8_t link_buf[GBP_LINE] ATTRIBUTE_ALIGN(32);

/* Audio is decoded in the DMA completion callback, as GBI does. */
static gbp_audio_format_t audio_fmt;
static int16_t audio_pcm[GBP_AUDIO_FRAMES * 2];

/* ---- Bus access ------------------------------------------------------- */

static ARQRequest req_sync __attribute__((unused));
static ARQRequest req_video, req_audio, req_link;
static volatile bool probe_done;

static inline uint32_t bus_base(void)
{
	return AR_GetInternalSize(); /* re-read every time, as GBI does */
}

static __attribute__((unused)) void prepare(uint32_t dir, void *buf, uint32_t len)
{
	if (dir == ARQ_MRAMTOARAM)
		DCFlushRange(buf, len);
	else
		DCInvalidateRange(buf, len);
}

static void bus_sync(uint32_t dir, uint32_t offset, void *buf, uint32_t len)
{
#ifdef GBP_SIMULATE
	if (dir == ARQ_MRAMTOARAM)
		gbp_sim_write(offset, buf, len);
	else
		gbp_sim_read(offset, buf, len);
#else
	prepare(dir, buf, len);
	ARQ_PostRequest(&req_sync, ARQ_OWNER, dir, ARQ_PRIO_HI, bus_base() + offset, (uint32_t)buf, len);
#endif
}

static void bus_read_async(ARQRequest *req, uint32_t offset, void *buf, uint32_t len, ARQCallback cb)
{
#ifdef GBP_SIMULATE
	gbp_sim_read(offset, buf, len);
	if (cb)
		cb(req);
#else
	prepare(ARQ_ARAMTOMRAM, buf, len);
	ARQ_PostRequestAsync(req, ARQ_OWNER, ARQ_ARAMTOMRAM, ARQ_PRIO_HI, bus_base() + offset, (uint32_t)buf, len, cb);
#endif
}

static void bus_read(uint32_t offset, void *buf, uint32_t len)
{
	bus_sync(ARQ_ARAMTOMRAM, offset, buf, len);
}

static void bus_write(uint32_t offset, void *buf, uint32_t len)
{
	bus_sync(ARQ_MRAMTOARAM, offset, buf, len);
}

static uint8_t reg_read8(uint32_t offset)
{
	bus_read(offset, line_buf, GBP_LINE);
	return gbp_decode8(line_buf);
}

static void reg_write8(uint32_t offset, uint8_t v)
{
	gbp_encode8(line_buf, v);
	bus_write(offset, line_buf, GBP_LINE);
}

static void reg_write16(uint32_t offset, uint16_t v)
{
	gbp_encode16(line_buf, v);
	bus_write(offset, line_buf, GBP_LINE);
}

/* Two halfword lines in one transfer (GBP_REG_KEYPAD_IRQ, or the wake). */
static void reg_write16x2(uint32_t offset, uint16_t a, uint16_t b)
{
	gbp_encode16(line_buf, a);
	gbp_encode16(line_buf + GBP_LINE, b);
	bus_write(offset, line_buf, 2 * GBP_LINE);
}

/* ---- Detection -------------------------------------------------------- */

static __attribute__((unused)) void probe_cb(ARQRequest *req)
{
	(void)req;
	probe_done = true;
}

/* A transfer that gives up instead of sleeping forever on a bus that never
 * answers. Only the probe uses it. */
static bool probe_xfer(uint32_t dir, uint32_t offset, void *buf, uint32_t len)
{
#ifdef GBP_SIMULATE
	bus_sync(dir, offset, buf, len);
	return true;
#else
	prepare(dir, buf, len);
	probe_done = false;
	ARQ_PostRequestAsync(&req_sync, ARQ_OWNER, dir, ARQ_PRIO_HI, bus_base() + offset, (uint32_t)buf, len, probe_cb);

	uint64_t start = gettime();
	while (!probe_done) {
		if (ticks_to_microsecs(diff_ticks(start, gettime())) > PROBE_TIMEOUT_US) {
			ARQ_RemoveRequest(&req_sync);
			return false;
		}
	}
	return true;
#endif
}

/* Write v and expect its complement back. [confirmed] */
static bool echo(uint8_t v, bool *bus_ok)
{
	gbp_encode8(line_buf, v);
	if (!probe_xfer(ARQ_MRAMTOARAM, GBP_REG_TEST, line_buf, GBP_LINE) ||
	    !probe_xfer(ARQ_ARAMTOMRAM, GBP_REG_TEST, line_buf, GBP_LINE)) {
		*bus_ok = false;
		return false;
	}
	return gbp_decode8(line_buf) == (uint8_t)~v;
}

/* No ARAM expansion: the Game Boy Player answers at the addresses an
 * expansion would use, and libogc's own size check then finds none. */
static bool no_expansion(void)
{
#ifdef GBP_SIMULATE
	return true;
#else
	return AR_GetSize() <= AR_GetInternalSize();
#endif
}

bool gbp_probe(void)
{
	if (thread != LWP_THREAD_NULL)
		return present;

	present = false;

	if (!AR_CheckInit())
		AR_Init(NULL, 0);
	if (!ARQ_CheckInit())
		ARQ_Init();
	ARQ_SetChunkSize(GBP_ARQ_CHUNK);

	if (!no_expansion()) {
		probe_result = GBP_PROBE_EXPANSION;
		return false;
	}

	/* Whatever answers here without a Game Boy Player (open bus, or a mirror
	 * of internal ARAM in emulators) gets its line back afterwards. */
	static uint8_t saved[GBP_LINE] ATTRIBUTE_ALIGN(32);
	bool bus_ok = true;
	if (!probe_xfer(ARQ_ARAMTOMRAM, GBP_REG_TEST, saved, GBP_LINE)) {
		probe_result = GBP_PROBE_BUS_TIMEOUT;
		return false;
	}

	/* 0xC3 and back, re-check for an expansion, then 0xFF and back. */
	bool found = echo(GBP_PROBE_VALUE_1, &bus_ok) && echo((uint8_t)~GBP_PROBE_VALUE_1, &bus_ok) &&
	             no_expansion() &&
	             echo(GBP_PROBE_VALUE_2, &bus_ok) && echo((uint8_t)~GBP_PROBE_VALUE_2, &bus_ok);

	if (!found) {
		if (bus_ok)
			probe_xfer(ARQ_MRAMTOARAM, GBP_REG_TEST, saved, GBP_LINE);
		probe_result = bus_ok ? GBP_PROBE_NO_ECHO : GBP_PROBE_BUS_TIMEOUT;
		return false;
	}

#ifndef GBP_SIMULATE
	/* ARAM expansion size code 3: route DMA above internal ARAM to the
	 * Hi-Speed Port. Needed: register reads differ without it. */
	uint32_t level;
	_CPU_ISR_Disable(level);
	dsp_reg[GBP_DSP_ARSIZE_INDEX] = (dsp_reg[GBP_DSP_ARSIZE_INDEX] & GBP_DSP_ARSIZE_MASK) | GBP_DSP_ARSIZE_SET;
	_CPU_ISR_Restore(level);
#endif

	present = true;
	probe_result = GBP_PROBE_FOUND;
	return true;
}

bool gbp_present(void)
{
	return present;
}

gbp_probe_result_t gbp_probe_result(void)
{
	return probe_result;
}

const char *gbp_probe_result_name(gbp_probe_result_t r)
{
	switch (r) {
		case GBP_PROBE_FOUND:       return "found";
		case GBP_PROBE_NO_ECHO:     return "no echo";
		case GBP_PROBE_EXPANSION:   return "ARAM expansion fitted";
		case GBP_PROBE_BUS_TIMEOUT: return "bus timeout";
		default:                    return "not run";
	}
}

/* ---- Service loop ----------------------------------------------------- */

/* PI interrupt 26: acknowledge it and wake the thread. The semaphore's
 * maximum is 1, so interrupts during a pass coalesce into one more pass; the
 * device keeps unacknowledged sources pending. */
static __attribute__((unused)) void hsp_handler(uint32_t irq, frame_context *ctx)
{
	(void)irq;
	(void)ctx;
	pi_reg[0] = GBP_PI_HSP_ACK;
	stats.irqs++;
	LWP_SemPost(irq_sem);
}

static void irq_enable(bool on)
{
#ifndef GBP_SIMULATE
	if (on)
		__UnmaskIrq(IRQMASK(IRQ_PI_HSP));
	else
		__MaskIrq(IRQMASK(IRQ_PI_HSP));
#else
	gbp_sim_irq = on;
#endif
}

static gbp_rate_t frame_rate, audio_rate;

static void reset_rates(void)
{
	gbp_rate_reset(&frame_rate);
	gbp_rate_reset(&audio_rate);
}

static void audio_cb(ARQRequest *req)
{
	(void)req;
	gbp_audio_decode(audio_pcm, audio_buf, &audio_fmt);
}

static uint64_t now_us(void)
{
	return ticks_to_microsecs(gettime());
}

static void switched(bool on)
{
	uint32_t level;
	_CPU_ISR_Disable(level);
	gbp_power_switched(&power, now_us(), on);
	_CPU_ISR_Restore(level);
}

/* Session start (§1.3): KEYPAD := 0, then the power-on write, then the
 * first pass without waiting, whose re-arm makes the device interrupt. */
static void power_on(void)
{
	reg_write16(GBP_REG_KEYPAD, 0);
	uint8_t v = reg_read8(GBP_REG_CONTROL);
	stats.control_before_power = v;
	last_control = (uint8_t)GBP_POWER_ON(v);
	reg_write8(GBP_REG_CONTROL, last_control);
	switched(true);
	stats.power_ons++;
	memset(&control, 0, sizeof control);
	gbp_assembler_reset(&assembler);
	gbp_rumble_reset(&rumble);
	logo_frames = 0;
	reset_rates();
	irq_enable(true);
	LWP_SemPost(irq_sem);
}

/* Teardown (§7.1): mask the interrupt before touching the device. */
static void power_off(void)
{
	irq_enable(false);
	uint8_t v = reg_read8(GBP_REG_CONTROL);
	reg_write8(GBP_REG_CONTROL, (uint8_t)GBP_POWER_OFF(v));
	switched(false);
	control.powered = false;
	gbp_rumble_reset(&rumble);
	logo_frames = 0;
	reset_rates();
}

static void service_pass(void)
{
	stats.cycles++;

	/* Keys. GBI masks L and R in GB mode. */
	uint16_t k = keys & GBP_KEY_MASK;
	if (control.gb_mode && !config.gb_lr)
		k &= (uint16_t)~(GBP_KEY_L | GBP_KEY_R);
	/* The logo is showing: the answer the game waits for. Holding a
	 * direction prevents it (some video cartridges refuse to run on a
	 * Game Boy Player). */
	if (logo_frames && !(k & (GBP_KEY_RIGHT | GBP_KEY_LEFT | GBP_KEY_UP | GBP_KEY_DOWN)))
		k = gbp_player_logo_keys(logo_frames - 1);

	/* Status. */
	bus_read(GBP_REG_IRQ, line_buf, GBP_LINE);
	uint16_t status = gbp_decode16(line_buf);
	stats.last_status = status;
	if (status & GBP_IRQ_GAMEPAK)
		stats.cart_irqs++;

	/* Queue the data it announces; they complete before the next
	 * synchronous transfer returns. */
	if (status & GBP_IRQ_AUDIO) {
		gbp_audio_format_init(&audio_fmt, control.gb_mode, config.audio_window,
		                      config.audio_left, config.audio_right, config.mono);
		bus_read_async(&req_audio, GBP_FIFO_AUDIO, audio_buf, GBP_AUDIO_BLOCK_SIZE, audio_cb);
	}
	if (status & GBP_IRQ_VIDEO)
		bus_read_async(&req_video, GBP_FIFO_VIDEO, video_buf, GBP_VIDEO_CHUNK_SIZE, NULL);
	if (status & GBP_IRQ_LINK_RX)
		bus_read_async(&req_link, GBP_REG_SIODATA, link_buf, GBP_LINE, NULL);

	/* The GBA went to sleep: send the wake combination. Both streams pause,
	 * so the rate clocks restart. */
	if (status & GBP_IRQ_SLEEP) {
		reg_write16x2(GBP_REG_KEYPAD, GBP_WAKE_KEYS_1, GBP_WAKE_KEYS_2);
		reset_rates();
		stats.sleeps++;
	}

	/* Keys, then acknowledge the sources read. */
	reg_write16x2(GBP_REG_KEYPAD_IRQ, k, (uint16_t)(status | GBP_IRQ_ACK));

	/* CONTROL and SIOCTL; send a queued link word if the tunnel is open. */
	bus_read(GBP_REG_CONTROL_SIOCTL, line_buf, 2 * GBP_LINE);
	uint8_t ctl = gbp_decode8(line_buf), sioctl = gbp_decode8(line_buf + GBP_LINE);

	gbp_control_t c = {
		.valid     = true,
		.gb_mode   = ctl & GBP_CTRL_GB_MODE,
		.cart      = ctl & GBP_CTRL_CART,
		.powered   = ctl & GBP_CTRL_POWER_MASK,
		.link_port = ctl & GBP_CTRL_LINK_PORT,
		.raw       = ctl,
		.sioctl    = sioctl,
	};
	control = c;

	/* Written back wrong, the supply bits or the interrupt mask would switch
	 * the GBA off or silence it. So if they read differently from the pass
	 * before, CONTROL and SIOCTL aren't written in this pass, and no link
	 * word goes out. If the next pass reads the same, it is written back as
	 * read. Only a change counts, not what the bits say: nobody has seen yet
	 * what they show in normal play. */
	bool changed = (ctl ^ last_control) & (GBP_CTRL_POWER_MASK | GBP_CTRL_IRQ_MASK);
	last_control = ctl;

	bool blocked = changed || c.gb_mode || c.link_port || !(link_enabled || rumble.active);
	uint32_t word;
	bool send = false;
	if (!blocked && link_head != link_tail) {
		word = link_tx[link_tail];
		link_tail = (link_tail + 1) % LINK_QUEUE;
		send = true;
	} else if (!blocked) {
		send = gbp_rumble_next(&rumble, now_us(), &word);
	} else if (rumble.active) {
		gbp_rumble_blocked(&rumble, now_us());
	}
	if (send) {
		gbp_encode32(line_buf, word);
		bus_write(GBP_REG_SIODATA, line_buf, GBP_LINE);
		sioctl |= GBP_SIOCTL_START;
	}
	if (!changed) {
		ctl = (uint8_t)((ctl & ~GBP_CTRL_LINK_BLOCKED) | (blocked ? GBP_CTRL_LINK_BLOCKED : 0));
		gbp_encode8(line_buf, ctl);
		gbp_encode8(line_buf + GBP_LINE, sioctl);
		bus_write(GBP_REG_CONTROL_SIOCTL, line_buf, 2 * GBP_LINE);
	}

	/* Frame assembly. */
	uint64_t now = gettime();
	gbp_frame_t *done = NULL;
	if (status & GBP_IRQ_VIDEO) {
		gbp_frame_t *f = &frames[frame_slot];
		if (gbp_assembler_push_checked(&assembler, f->pixels, video_buf, f->checksums)) {
			f->timestamp = now;
			f->number = stats.frames++;
			f->gb_mode = c.gb_mode;
			frame_slot = (frame_slot + 1) % GBP_FRAME_RING;
			gbp_rate_tick(&frame_rate, 1, now, secs_to_ticks(1));
			done = f;
			if (config.enhance && !c.gb_mode && gbp_is_player_logo(f->pixels)) {
				/* The conversation starts with the logo, not with
				 * each of its frames. */
				if (!logo_frames++)
					gbp_rumble_logo(&rumble, now_us());
				stats.logos++;
			} else {
				logo_frames = 0;
			}
		}
		stats.resyncs = assembler.resyncs;
	}

	/* Re-arm. */
	reg_write16(GBP_REG_IRQ, 0);

	/* Hand the data on. */
	if (done && config.on_frame)
		config.on_frame(done, config.user);

	if (status & GBP_IRQ_AUDIO) {
		stats.audio_blocks++;
		gbp_rate_tick(&audio_rate, GBP_AUDIO_FRAMES, now, secs_to_ticks(1));
		if (config.on_audio)
			config.on_audio(audio_pcm, GBP_AUDIO_FRAMES, config.user);
	}

	if (status & GBP_IRQ_LINK_RX) {
		uint32_t reply = gbp_decode32(link_buf);
		stats.link_words++;
		gbp_rumble_reply(&rumble, now_us(), reply);
		if (config.on_link)
			config.on_link(reply, config.user);
	}
}

static void *service_thread(void *arg)
{
	(void)arg;
	const struct timespec on_timeout = { 0, IRQ_TIMEOUT_NS }, off_timeout = { 0, OFF_TIMEOUT_NS };

	while (!quit) {
		/* A service pass keeps these up to date while the power is on. */
		if (!power.supply) {
			control.raw = reg_read8(GBP_REG_CONTROL);
			control.cart = control.raw & GBP_CTRL_CART;
		}

		uint32_t level;
		_CPU_ISR_Disable(level);
		bool want = gbp_power_step(&power, now_us(), control.cart);
		_CPU_ISR_Restore(level);
		if (want != power.supply) {
			if (want)
				power_on();
			else
				power_off();
		}

		if (!power.supply) {
			LWP_SemTimedWait(irq_sem, &off_timeout);
			continue;
		}

		if (LWP_SemTimedWait(irq_sem, &on_timeout) != 0)
			stats.timeouts++;
		if (quit)
			break;
		service_pass();
	}

	irq_enable(false);
	if (power_off_on_exit && power.supply)
		power_off();
	return NULL;
}

bool gbp_start(const gbp_config_t *cfg)
{
	if (!present || thread != LWP_THREAD_NULL)
		return false;

	frames = memalign(32, GBP_FRAME_RING * sizeof *frames);
	if (!frames)
		return false;
	memset(frames, 0, GBP_FRAME_RING * sizeof *frames);
	frame_slot = 0;

	config = *cfg;
	memset(&stats, 0, sizeof stats);
	memset(&control, 0, sizeof control);
	reset_rates();
	gbp_assembler_reset(&assembler);
	link_head = link_tail = 0;
	link_enabled = false;
	gbp_rumble_reset(&rumble);
	logo_frames = 0;
	keys = 0;
	gbp_power_start(&power, now_us());
	gbp_set_cart_watch(cfg->cart_watch);
	quit = false;
	power_off_on_exit = true;

	LWP_SemInit(&irq_sem, 0, 1);
#ifndef GBP_SIMULATE
	IRQ_Request(IRQ_PI_HSP, hsp_handler);
#endif

	if (LWP_CreateThread(&thread, service_thread, NULL, NULL, 0,
	                     cfg->priority ? cfg->priority : LWP_PRIO_TIME_CRITICAL) < 0) {
		thread = LWP_THREAD_NULL;
		gbp_stop();
		return false;
	}
	return true;
}

static void stop(bool off)
{
	if (irq_sem == LWP_SEM_NULL)
		return; /* not started */

	if (off)
		gbp_set_power(false);
	if (thread != LWP_THREAD_NULL) {
		power_off_on_exit = off;
		quit = true;
		LWP_SemPost(irq_sem);
		LWP_JoinThread(thread, NULL);
		thread = LWP_THREAD_NULL;
	}

#ifndef GBP_SIMULATE
	__MaskIrq(IRQMASK(IRQ_PI_HSP));
	IRQ_Free(IRQ_PI_HSP);
#endif

	LWP_SemDestroy(irq_sem);
	irq_sem = LWP_SEM_NULL;
	free(frames);
	frames = NULL;
}

void gbp_stop(void)
{
	stop(true);
}

void gbp_detach(void)
{
	stop(false);
}

bool gbp_running(void)
{
	return thread != LWP_THREAD_NULL;
}

void gbp_set_keys(uint16_t k)
{
	keys = k;
}

void gbp_set_mono(bool mono)
{
	config.mono = mono;
}

void gbp_set_audio(uint16_t window, uint8_t left, uint8_t right)
{
	config.audio_window = window;
	config.audio_left = left;
	config.audio_right = right;
}

void gbp_set_gb_lr(bool pass)
{
	config.gb_lr = pass;
}

void gbp_set_enhance(bool on)
{
	uint32_t level;
	_CPU_ISR_Disable(level);
	config.enhance = on;
	if (!on)
		gbp_rumble_reset(&rumble);
	_CPU_ISR_Restore(level);
}

void gbp_set_cart_watch(bool on)
{
	uint32_t level;
	_CPU_ISR_Disable(level);
	gbp_power_watch(&power, now_us(), on);
	_CPU_ISR_Restore(level);
}

gbp_motors_t gbp_get_motors(void)
{
	uint32_t level;
	_CPU_ISR_Disable(level);
	gbp_motors_t snapshot = rumble.motors;
	_CPU_ISR_Restore(level);
	return snapshot;
}

void gbp_set_power(bool on)
{
	uint32_t level;
	if (irq_sem == LWP_SEM_NULL)
		return; /* not started */
	_CPU_ISR_Disable(level);
	gbp_power_request(&power, now_us(), on);
	_CPU_ISR_Restore(level);
	LWP_SemPost(irq_sem);
}

bool gbp_power(void)
{
	return gbp_get_state() == GBP_STATE_ON;
}

gbp_state_t gbp_get_state(void)
{
	uint32_t level;
	_CPU_ISR_Disable(level);
	gbp_state_t state = gbp_power_state(&power);
	_CPU_ISR_Restore(level);
	return state;
}

void gbp_reset(void)
{
	gbp_set_power(false);
	gbp_set_power(true);
}

gbp_control_t gbp_get_control(void)
{
	uint32_t level;
	_CPU_ISR_Disable(level);
	gbp_control_t snapshot = control;
	_CPU_ISR_Restore(level);
	return snapshot;
}

void gbp_get_stats(gbp_stats_t *out)
{
	/* Read each rate and its timestamp from the same service pass. */
	uint32_t level;
	_CPU_ISR_Disable(level);
	*out = stats;
	out->cart_cuts = power.cart_cuts;
	out->cart_drops = power.cart_drops;
	out->cart_drop_us = power.cart_drop_us;
	out->cart_unsteady = power.cart_unsteady;
	uint64_t now = gettime();
	out->frame_hz = gbp_rate_read(&frame_rate, now, secs_to_ticks(1));
	out->audio_hz = gbp_rate_read(&audio_rate, now, secs_to_ticks(1));
	_CPU_ISR_Restore(level);
}

void gbp_link_enable(bool on)
{
	link_enabled = on;
}

bool gbp_link_send(uint32_t word)
{
	uint32_t level;
	bool ok = false;

	_CPU_ISR_Disable(level);
	unsigned next = (link_head + 1) % LINK_QUEUE;
	if (next != link_tail) {
		link_tx[link_head] = word;
		link_head = next;
		ok = true;
	}
	_CPU_ISR_Restore(level);
	return ok;
}
