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
#include "gbp_sim.h"

static struct {
	uint64_t start;
	uint32_t chunks, blocks;  /* delivered so far */
	uint8_t test, control, sioctl;
	uint16_t keys, last_keys;
	uint64_t b_since;         /* B held since (sleep trigger) */
	bool asleep, sleep_pending;
	uint16_t wake_seen;       /* last KEYPAD line of a wake write */
	bool stretch;
	int sx, sy;               /* the square */
	uint32_t phase;           /* audio */
} sim = { .sx = 70, .sy = 60, .control = 0x90 };

static uint64_t elapsed_us(void)
{
	if (!sim.start)
		sim.start = gettime();
	return ticks_to_microsecs(diff_ticks(sim.start, gettime()));
}

static bool powered(void)
{
	return (sim.control & GBP_CTRL_POWER_MASK) == GBP_CTRL_POWER_MASK;
}

static uint16_t pixel(unsigned x, unsigned y, unsigned frame)
{
	unsigned px = x, py = y;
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

static uint16_t irq_status(void)
{
	uint16_t status = 0;
	if (!powered())
		return 0;
	if (sim.sleep_pending)
		status |= GBP_IRQ_SLEEP;
	if (sim.asleep)
		return status;

	uint64_t us = elapsed_us();
	uint64_t chunks = us * 2389 / 1000000, blocks = us * 4096 / 1000000;
	if (chunks > sim.chunks) status |= GBP_IRQ_VIDEO;
	if (blocks > sim.blocks) status |= GBP_IRQ_AUDIO;
	/* Far behind (the simulation was starved): skip ahead. */
	if (chunks > sim.chunks + 400) sim.chunks = (uint32_t)chunks / 40 * 40;
	if (blocks > sim.blocks + 400) sim.blocks = (uint32_t)blocks;
	return status;
}

static uint8_t control_read(void)
{
	uint8_t c = (uint8_t)(sim.control | GBP_CTRL_CART);
#if GBP_SIMULATE == 2
	if (powered())
		c |= GBP_CTRL_GB_MODE;
#endif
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
				uint8_t v = (uint8_t)(gbp_decode8(line) & 0xFC);
				if (!powered() && (v & GBP_CTRL_POWER_MASK) == GBP_CTRL_POWER_MASK) {
					sim.start = 0; /* power on: start from frame 0 */
					sim.chunks = sim.blocks = 0;
					sim.asleep = sim.sleep_pending = false;
				}
				sim.control = v;
				break;
			}
			case GBP_IDX_SIOCTL:
				sim.sioctl = (uint8_t)(gbp_decode8(line) & 0x7F);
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
				if (line16(line) & GBP_IRQ_SLEEP)
					sim.sleep_pending = false; /* write 1 to clear */
				break;
		}
	}
}

#endif /* GBP_SIMULATE */
