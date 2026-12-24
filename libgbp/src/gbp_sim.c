/*
 * libgbp: a simulated Game Boy Player (see gbp_sim.h).
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#ifdef GBP_SIMULATE

#include <string.h>
#include <gccore.h>
#include <ogc/timesupp.h>
#include "gbp/gbp_codec.h"
#include "gbp/gbp_rumble.h"
#include "gbp_sim.h"

static struct {
	uint64_t start;
	uint32_t chunks, blocks;  /* delivered so far */
	uint8_t test, control, sioctl;
	uint16_t keys, last_keys;
	uint64_t b_since;         /* B held since (sleep trigger) */
	bool asleep, sleep_pending;
	uint64_t select_since;    /* Select held since */
	uint64_t cart_back;       /* the cartridge is out until then */
	uint16_t wake_seen;       /* last KEYPAD line of a wake write */
	bool stretch;
	int sx, sy;               /* the square */
	uint32_t phase;           /* audio */
	uint8_t seen;             /* GBP_SIMULATE == 3: the newest frames' keys, a bit each */
	bool unlocked, word_ready;
	uint8_t sio_step;
	uint32_t sent, word;      /* the driver's word, and the reply */
} sim = { .sx = 70, .sy = 60, .control = 0x90 };

gbp_sim_hooks_t gbp_sim_hooks;
bool gbp_sim_irq;

#ifndef GBP_SIM_PPM
#define GBP_SIM_PPM 0
#endif

static uint64_t elapsed_us(void)
{
	if (!sim.start)
		sim.start = gettime();
	uint64_t us = ticks_to_microsecs(diff_ticks(sim.start, gettime()));
	/* A clock that disagrees with the GameCube's, for the display lock. */
	return us + (int64_t)us * GBP_SIM_PPM / 1000000;
}

static bool powered(void)
{
	return (sim.control & GBP_CTRL_POWER_MASK) == GBP_CTRL_POWER_MASK;
}

static uint16_t pixel(unsigned x, unsigned y, unsigned frame)
{
	unsigned px = x, py = y;
#if GBP_SIMULATE == 3
	/* For three seconds, blocks as bright as the Game Boy Player logo's. */
	if (frame < 180) {
		unsigned g = gbp_player_logo_block(x / 16, y / 16);
		g = g / 16 + (x % 16 < g % 16);
		return (uint16_t)(g << 10 | g << 5 | g);
	}
#endif
#if GBP_SIMULATE == 2
	if (!sim.stretch) {
		if (x < GBP_GB_X || x >= GBP_GB_X + GBP_GB_WIDTH || y < GBP_GB_Y || y >= GBP_GB_Y + GBP_GB_HEIGHT)
			return 0x0000; /* the border */
		px = x - GBP_GB_X;
		py = y - GBP_GB_Y;
	} else {
		px = x * GBP_GB_WIDTH / GBP_WIDTH;
		py = y * GBP_GB_HEIGHT / GBP_HEIGHT;
	}
#endif
	if (px >= (unsigned)sim.sx && px < (unsigned)sim.sx + 16 && py >= (unsigned)sim.sy && py < (unsigned)sim.sy + 16)
		return 0x7FFF;
	/* RGB555, red high: red across, green down, blue scrolling. */
	unsigned r = px * 31 / 239, g = py * 31 / 159, b = (px + py + frame) / 4 & 31;
	return (uint16_t)(r << 10 | g << 5 | b);
}

static void video_chunk(uint8_t *buf)
{
	unsigned index = sim.chunks % GBP_CHUNKS_PER_FRAME, frame = sim.chunks / GBP_CHUNKS_PER_FRAME;

	if (index == 0) {
		/* Once per frame: move the square, and L/R toggle the stretch (a
		 * GBA in GB mode does that; libgbp masks L/R there by default). */
		if (sim.keys & GBP_KEY_LEFT)  sim.sx -= 2;
		if (sim.keys & GBP_KEY_RIGHT) sim.sx += 2;
		if (sim.keys & GBP_KEY_UP)    sim.sy -= 2;
		if (sim.keys & GBP_KEY_DOWN)  sim.sy += 2;
		if (sim.sx < 0) sim.sx = 0;
		if (sim.sy < 0) sim.sy = 0;
		if (sim.sx > 200) sim.sx = 200;
		if (sim.sy > 128) sim.sy = 128;
		uint16_t pressed = sim.keys & ~sim.last_keys;
		if (pressed & (GBP_KEY_L | GBP_KEY_R))
			sim.stretch = !sim.stretch;
		sim.last_keys = sim.keys;
#if GBP_SIMULATE == 3
		/* All four directions in one frame of three, twice over. */
		sim.seen = (uint8_t)(sim.seen << 1 | ((sim.keys & 0xF0) == 0xF0));
		uint8_t s = sim.seen & 0x3F;
		if (frame < 180 && (s == 0x09 || s == 0x12 || s == 0x24))
			sim.unlocked = true;
#endif
	}

	for (unsigned i = 0; i < GBP_CHUNK_PIXELS; i++) {
		uint16_t p = pixel(i % GBP_WIDTH, index * 4 + i / GBP_WIDTH, frame);
		if (index == 0 && i == 0)
			p |= 0x8000; /* frame start */
		uint8_t *w = buf + i * 4;
		w[0] = w[1] = (uint8_t)(p >> 8);
		w[2] = w[3] = (uint8_t)p;
	}
	sim.chunks++;
}

static void audio_block(uint8_t *buf)
{
	memset(buf, 0, GBP_AUDIO_BLOCK_SIZE);
	for (unsigned g = 0; g < GBP_AUDIO_BLOCK_SIZE / GBP_AUDIO_GROUP; g++) {
		/* A square wave of 440 Hz at half of full scale. */
		bool high = (sim.phase / 32 * 440 * 2 / 65536) & 1;
		sim.phase++;
		uint8_t level = !(sim.keys & GBP_KEY_A) ? 0x0F : high ? 0x3F : 0x03;
		buf[g * GBP_AUDIO_GROUP + GBP_AUDIO_LEFT_STREAM] = level;
		buf[g * GBP_AUDIO_GROUP + GBP_AUDIO_RIGHT_STREAM] = level;
	}
	sim.blocks++;
}

#if GBP_SIMULATE == 3
/* The game's half of the rumble conversation, from GBATEK's table. The motor
 * runs every other second. */
static void sio_word(uint32_t word)
{
	static const uint32_t expect[] = {
		0x0000494E, 0x0000494E, 0xB6B1494E, 0xB6B1544E, 0xABB1544E, 0xABB14E45,
		0xB1BA4E45, 0xB1BA4F44, 0xB0BB4F44, 0xB0BB8002, 0x10000010, 0x20000013,
	}, reply[] = {
		0x494EB6B1, 0x494EB6B1, 0x544EB6B1, 0x544EABB1, 0x4E45ABB1, 0x4E45B1BA,
		0x4F44B1BA, 0x4F44B0BB, 0x8000B0BB, 0x10000010, 0x20000013, 0x40000004,
	};
	if (!sim.unlocked)
		return;
	if (sim.sio_step == 12 && word == 0x30000003) {
		sim.word = gbp_sim_hooks.motor_reply ? gbp_sim_hooks.motor_reply :
			elapsed_us() / 1000000 & 1 ? 0x40000026 : 0x40000004;
	} else if (sim.sio_step < 12 && word == expect[sim.sio_step]) {
		sim.word = reply[sim.sio_step++];
	} else {
		sim.sio_step = word == expect[0];
		sim.word = reply[0];
	}
	sim.word_ready = true;
}
#endif

static uint16_t irq_status(void)
{
	uint16_t status = 0;
	if (!powered())
		return 0;
	if (sim.sleep_pending)
		status |= GBP_IRQ_SLEEP;
	if (gbp_sim_hooks.cart_irq)
		status |= GBP_IRQ_GAMEPAK;
	if (sim.asleep)
		return status;
	if (sim.word_ready)
		status |= GBP_IRQ_LINK_RX;

	uint64_t us = elapsed_us();
	uint64_t chunks = us * 2389 / 1000000, blocks = us * 4096 / 1000000;
	if (chunks > sim.chunks && !gbp_sim_hooks.no_video) status |= GBP_IRQ_VIDEO;
	if (blocks > sim.blocks) status |= GBP_IRQ_AUDIO;
	/* Far behind (the simulation was starved): skip ahead. */
	if (chunks > sim.chunks + 400) sim.chunks = (uint32_t)chunks / 40 * 40;
	if (blocks > sim.blocks + 400) sim.blocks = (uint32_t)blocks;
	return status;
}

static uint8_t control_read(void)
{
	sim.control ^= gbp_sim_hooks.upset;
	gbp_sim_hooks.upset = 0;
	uint8_t c = sim.control | gbp_sim_hooks.always_set;
	if (!gbp_sim_hooks.no_cart && gettime() >= sim.cart_back)
		c |= GBP_CTRL_CART;
	if (gbp_sim_hooks.link_port)
		c |= GBP_CTRL_LINK_PORT;
#if GBP_SIMULATE == 2
	if (powered())
		c |= GBP_CTRL_GB_MODE;
#endif
	if (powered()) {
		c ^= gbp_sim_hooks.misread;
		gbp_sim_hooks.misread = 0;
	}
	return c;
}

void gbp_sim_read(uint32_t offset, uint8_t *buf, uint32_t len)
{
	for (uint32_t at = 0; at < len; at += GBP_LINE) {
		uint8_t *line = buf + at;
		switch (GBP_REG_INDEX(offset + at)) {
			case GBP_IDX_TEST:    gbp_encode8(line, (uint8_t)~sim.test); break;
			case GBP_IDX_CONTROL: gbp_encode8(line, control_read()); break;
			case GBP_IDX_SIOCTL:  gbp_encode8(line, sim.sioctl); break;
			case GBP_IDX_IRQ:     gbp_device_line16(line, irq_status()); break;
			case GBP_IDX_SIODATA:
				for (unsigned i = 0; i < GBP_LINE; i++)
					line[i] = (uint8_t)(sim.word >> (24 - i / 2 % 4 * 8));
				sim.word_ready = false;
				break;
			case GBP_IDX_VIDEO:   video_chunk(buf); return;
			case GBP_IDX_AUDIO:   audio_block(buf); return;
			default:              memset(line, 0, GBP_LINE);
		}
	}
}

/* Writes are not voted by the device model; the line's second copy will do. */
static uint16_t line16(const uint8_t *line)
{
	return (uint16_t)(line[2] << 8 | line[3]);
}

static void keys_written(uint16_t k)
{
	sim.keys = k;

	/* Holding B for two seconds puts the simulated GBA to sleep, to test
	 * the wake path. */
	if (!(k & GBP_KEY_B) || sim.asleep) {
		sim.b_since = 0;
	} else if (!sim.b_since) {
		sim.b_since = gettime();
	} else if (ticks_to_millisecs(diff_ticks(sim.b_since, gettime())) > 2000) {
		sim.asleep = sim.sleep_pending = true;
		sim.b_since = 0;
	}

	/* Holding Select for two seconds takes the cartridge out for three. */
	if (!(k & GBP_KEY_SELECT)) {
		sim.select_since = 0;
	} else if (!sim.select_since) {
		sim.select_since = gettime();
	} else if (ticks_to_millisecs(diff_ticks(sim.select_since, gettime())) > 2000) {
		sim.cart_back = gettime() + secs_to_ticks(3);
		sim.select_since = 0;
	}
}

void gbp_sim_write(uint32_t offset, const uint8_t *buf, uint32_t len)
{
	for (uint32_t at = 0; at < len; at += GBP_LINE) {
		const uint8_t *line = buf + at;
		switch (GBP_REG_INDEX(offset + at)) {
			case GBP_IDX_TEST:
				sim.test = gbp_decode8(line);
				break;
			case GBP_IDX_CONTROL: {
				/* What the device reports isn't for the driver to set. */
				uint8_t v = (uint8_t)(gbp_decode8(line) &
					~(GBP_CTRL_GB_MODE | GBP_CTRL_CART | GBP_CTRL_LINK_PORT));
				if (!powered() && (v & GBP_CTRL_POWER_MASK) == GBP_CTRL_POWER_MASK) {
					sim.start = 0; /* power on: start from frame 0 */
					sim.chunks = sim.blocks = 0;
					sim.asleep = sim.sleep_pending = false;
					sim.unlocked = sim.word_ready = false;
					sim.sio_step = 0;
				}
				sim.control = v;
				break;
			}
			case GBP_IDX_SIOCTL:
				sim.sioctl = (uint8_t)(gbp_decode8(line) & 0x7F);
#if GBP_SIMULATE == 3
				if (gbp_decode8(line) & GBP_SIOCTL_START)
					sio_word(sim.sent);
#endif
				break;
			case GBP_IDX_SIODATA:
				sim.sent = (uint32_t)line[0] << 24 | line[1] << 16 | line[2] << 8 | line[3];
				break;
			case GBP_IDX_KEYPAD: {
				uint16_t k = line16(line);
				/* The wake combination: L+R+Select, then L+R. */
				if (sim.asleep && sim.wake_seen == GBP_WAKE_KEYS_1 && k == GBP_WAKE_KEYS_2) {
					sim.asleep = false;
					sim.start = 0;
					sim.chunks = sim.blocks = 0;
				}
				sim.wake_seen = k;
				if (len == GBP_LINE || at == 0) /* the keys line of KEYPAD+IRQ */
					keys_written(k);
				break;
			}
			case GBP_IDX_IRQ:
				/* Write 1 to clear. */
				if (line16(line) & GBP_IRQ_SLEEP)
					sim.sleep_pending = false;
				if (line16(line) & GBP_IRQ_GAMEPAK)
					gbp_sim_hooks.cart_irq = false;
				break;
		}
	}
}

#endif /* GBP_SIMULATE */
