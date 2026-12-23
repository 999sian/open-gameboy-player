/*
 * libgbp: pure encoding and decoding of Game Boy Player bus data.
 *
 * Written from the behavioural notes (gbi-notes/08-gbp-implementation.md §2.3,
 * §3 and §4). Constants are in gbp_regs.h.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#include <string.h>
#include "gbp/gbp_codec.h"

/* ---- Redundant registers ---------------------------------------------- */

static void put16(uint8_t *p, uint16_t v)
{
	p[0] = (uint8_t)(v >> 8);
	p[1] = (uint8_t)v;
}

static void put32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v >> 24);
	p[1] = (uint8_t)(v >> 16);
	p[2] = (uint8_t)(v >> 8);
	p[3] = (uint8_t)v;
}

static uint32_t get32(const uint8_t *p)
{
	return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

void gbp_encode8(uint8_t line[GBP_LINE], uint8_t value)
{
	memset(line, value, GBP_LINE);
}

void gbp_encode16(uint8_t line[GBP_LINE], uint16_t value)
{
	for (unsigned i = 0; i < GBP_LINE; i += 2)
		put16(line + i, value);
}

void gbp_encode32(uint8_t line[GBP_LINE], uint32_t value)
{
	for (unsigned i = 0; i < GBP_LINE; i += 4)
		put32(line + i, value);
}

/* What the device returns for a read: every byte doubled. */
void gbp_device_line16(uint8_t line[GBP_LINE], uint16_t value)
{
	for (unsigned i = 0; i < GBP_LINE; i += 4) {
		line[i] = line[i + 1] = (uint8_t)(value >> 8);
		line[i + 2] = line[i + 3] = (uint8_t)value;
	}
}

void gbp_device_line32(uint8_t line[GBP_LINE], uint32_t value)
{
	for (unsigned i = 0; i < GBP_LINE; i += 8)
		for (unsigned k = 0; k < 4; k++)
			line[i + 2 * k] = line[i + 2 * k + 1] = (uint8_t)(value >> (24 - 8 * k));
}

/* Bitwise vote over n samples, stride apart. */
static uint8_t vote(const uint8_t *p, unsigned n, unsigned stride, unsigned threshold)
{
	/* A strict majority of identical samples settles all eight bits at
	 * once. Skip sample zero here (the first bus byte can be noisy).
	 * On any disagreement use the full per-bit vote, including sample zero. */
	unsigned matched = 1;
	while (matched < threshold && p[(matched + 1) * stride] == p[stride])
		matched++;
	if (matched == threshold)
		return p[stride];

	/* Count four bits per register. Multiplying a nibble by
	 * 1 + 2^7 + 2^14 + 2^21 puts its bits at the bottom of separate
	 * bytes. At most 32 samples contribute, so counters cannot carry. */
	uint32_t lo = 0, hi = 0;
	for (unsigned i = 0; i < n; i++) {
		uint8_t v = p[i * stride];
		lo += ((v & 15u) * 0x204081u) & 0x01010101u;
		hi += ((v >> 4) * 0x204081u) & 0x01010101u;
	}

	uint8_t out = 0;
	for (unsigned i = 0; i < 4; i++, lo >>= 8, hi >>= 8) {
		if ((lo & 255) >= threshold)
			out |= 1u << i;
		if ((hi & 255) >= threshold)
			out |= 16u << i;
	}
	return out;
}

uint8_t gbp_decode8(const uint8_t line[GBP_LINE])
{
	return vote(line, GBP_VOTE8_SAMPLES, 1, GBP_VOTE8_THRESHOLD);
}

uint16_t gbp_decode16(const uint8_t line[GBP_LINE])
{
	const unsigned n = GBP_LINE / GBP_VOTE16_STRIDE;
	uint8_t hi = vote(line + GBP_VOTE16_HI_LANE, n, GBP_VOTE16_STRIDE, GBP_VOTE16_THRESHOLD);
	uint8_t lo = vote(line + GBP_VOTE16_LO_LANE, n, GBP_VOTE16_STRIDE, GBP_VOTE16_THRESHOLD);
	return (uint16_t)(hi << 8 | lo);
}

uint32_t gbp_decode32(const uint8_t line[GBP_LINE])
{
	const unsigned n = GBP_LINE / GBP_VOTE32_STRIDE;
	uint32_t out = 0;
	for (unsigned k = 0; k < 4; k++)
		out = out << 8 | vote(line + 2 * k + 1, n, GBP_VOTE32_STRIDE, GBP_VOTE32_THRESHOLD);
	return out;
}

/* ---- Video ------------------------------------------------------------ */

bool gbp_chunk_is_frame_start(const uint8_t raw[GBP_VIDEO_CHUNK_SIZE])
{
	return (get32(raw) & GBP_FRAME_START_MASK) == GBP_FRAME_START_MASK;
}

static inline uint16_t bus_pixel(const uint8_t *word)
{
	return (uint16_t)(word[GBP_PIXEL_HI_BYTE] << 8 | word[GBP_PIXEL_LO_BYTE]);
}

static inline uint16_t colour(uint16_t p)
{
	p &= GBP_PIXEL_COLOUR_MASK;
#if GBP_PIXEL_SWAP_RB
	p = (uint16_t)((p & 0x7C00) >> 10 | (p & 0x03E0) | (p & 0x001F) << 10);
#endif
	return p;
}

static inline uint32_t decode_chunk(uint16_t *band, const uint8_t *raw, bool store)
{
	/* Sum the bus pixels including the marker, before converting for display. */
	uint64_t sum = 0;
	for (unsigned i = 0; i < GBP_CHUNK_PIXELS; i += 2, raw += 8) {
		uint16_t p = bus_pixel(raw), q = bus_pixel(raw + 4);
		sum += (uint32_t)p << 16 | q;
		if (store) {
			band[i] = colour(p);
			band[i + 1] = colour(q);
		}
	}
	return (uint32_t)sum + (uint32_t)(sum >> 32);
}

uint32_t gbp_chunk_checksum(const uint8_t raw[GBP_VIDEO_CHUNK_SIZE])
{
	return decode_chunk(NULL, raw, false);
}

void gbp_chunk_unpack(uint16_t frame[GBP_HEIGHT * GBP_WIDTH], unsigned index,
                      const uint8_t raw[GBP_VIDEO_CHUNK_SIZE])
{
	decode_chunk(frame + index * GBP_CHUNK_PIXELS, raw, true);
}

void gbp_assembler_reset(gbp_assembler_t *a)
{
	a->next = 0;
	a->resyncs = 0;
	a->frames = 0;
}

bool gbp_assembler_push(gbp_assembler_t *a, uint16_t frame[GBP_HEIGHT * GBP_WIDTH],
                        const uint8_t raw[GBP_VIDEO_CHUNK_SIZE])
{
	return gbp_assembler_push_checked(a, frame, raw, NULL);
}

bool gbp_assembler_push_checked(gbp_assembler_t *a, uint16_t frame[GBP_HEIGHT * GBP_WIDTH],
                               const uint8_t raw[GBP_VIDEO_CHUNK_SIZE],
                               uint32_t checksums[GBP_CHUNKS_PER_FRAME])
{
	/* The marker forces chunk 0; without one the count simply wraps, so a
	 * wrong guess about the marker still gives a picture. */
	if (gbp_chunk_is_frame_start(raw) && a->next != 0) {
		a->resyncs++;
		a->next = 0;
	}

	uint32_t sum = decode_chunk(frame + a->next * GBP_CHUNK_PIXELS, raw, true);
	if (checksums)
		checksums[a->next] = sum;

	if (++a->next < GBP_CHUNKS_PER_FRAME)
		return false;

	a->next = 0;
	a->frames++;
	return true;
}

/* Convert two native-endian pixels at once. memcpy allows halfword-aligned
 * callers and avoids aliasing the uint16_t arrays through uint32_t pointers. */
static inline void tile_pair(uint16_t *dst, const uint16_t *src, bool swap)
{
	uint32_t p;
	memcpy(&p, src, sizeof p);
	if (swap)
		p = ((p & 0x7C007C00u) >> 10) | (p & 0x03E003E0u) | ((p & 0x001F001Fu) << 10);
	p |= 0x80008000u;
	memcpy(dst, &p, sizeof p);
}

void gbp_tile_rgb5a3(uint16_t *dst, const uint16_t *frame,
                     unsigned x0, unsigned y0, unsigned w, unsigned h, bool swap)
{
	for (unsigned ty = 0; ty < h; ty += 4) {
		for (unsigned tx = 0; tx < w; tx += 4) {
			for (unsigned y = 0; y < 4; y++) {
				const uint16_t *row = frame + (y0 + ty + y) * GBP_WIDTH + x0 + tx;
				tile_pair(dst, row, swap);
				tile_pair(dst + 2, row + 2, swap);
				dst += 4;
			}
		}
	}
}

bool gbp_gb_border_is_plain(const uint16_t frame[GBP_HEIGHT * GBP_WIDTH])
{
	const uint16_t c = frame[0];

	for (unsigned y = 0; y < GBP_HEIGHT; y++) {
		const uint16_t *row = frame + y * GBP_WIDTH;
		bool band = y < GBP_GB_Y || y >= GBP_GB_Y + GBP_GB_HEIGHT;
		/* Whole line above and below the picture; side columns beside it. */
		for (unsigned x = 0; x < GBP_WIDTH; x++) {
			if (!band && x == GBP_GB_X)
				x = GBP_GB_X + GBP_GB_WIDTH;
			if (row[x] != c)
				return false;
		}
	}
	return true;
}

/* ---- Audio ------------------------------------------------------------ */

static inline int pwm_level(uint8_t b)
{
	/* Gekko has no popcount instruction. Count the bits at compile time
	 * so interrupt-time decoding needs only an indexed byte load.
	 * Each pair of new bits adds 0, 1, 1 or 2 to the previous count. */
#define LEVELS4(n)   (n), (n)+1, (n)+1, (n)+2
#define LEVELS16(n)  LEVELS4(n), LEVELS4((n)+1), LEVELS4((n)+1), LEVELS4((n)+2)
#define LEVELS64(n)  LEVELS16(n), LEVELS16((n)+1), LEVELS16((n)+1), LEVELS16((n)+2)
	static const int8_t level[256] = {
		LEVELS64(-4), LEVELS64(-3), LEVELS64(-3), LEVELS64(-2)
	};
#undef LEVELS64
#undef LEVELS16
#undef LEVELS4
	return level[b];
}

static inline int16_t clamp16(int v)
{
	return v > 32767 ? 32767 : v < -32768 ? -32768 : (int16_t)v;
}

void gbp_audio_decode(int16_t out[GBP_AUDIO_FRAMES * 2],
                      const uint8_t block[GBP_AUDIO_BLOCK_SIZE], const gbp_audio_format_t *fmt)
{
	const unsigned window = fmt->window == 512 ? 512 : 256;
	const unsigned groups = window / GBP_AUDIO_GROUP;       /* 64 or 32 */
	const unsigned values = GBP_AUDIO_BLOCK_SIZE / window;  /* 8 or 16 */
	const unsigned hold = GBP_AUDIO_FRAMES / values;        /* 2 or 1 */
	/* A window sums to +-window/2; full scale is 32768 (clamped, where GBI
	 * wraps to -32768). */
	const int stereo_scale = (int)(65536 / window), mono_scale = (int)(32768 / window);
	const unsigned ls = fmt->left & 7, rs = fmt->right & 7;

	for (unsigned v = 0; v < values; v++) {
		const uint8_t *g = block + v * window;
		int l = 0, r = 0;

		for (unsigned i = 0; i < groups; i++, g += GBP_AUDIO_GROUP) {
			l += pwm_level(g[ls]);
			r += pwm_level(g[rs]);
		}

		int16_t ol, or_;
		if (fmt->mono) {
			ol = or_ = clamp16((l + r) * mono_scale);
		} else {
			ol = clamp16(l * stereo_scale);
			or_ = clamp16(r * stereo_scale);
		}
		for (unsigned h = 0; h < hold; h++) {
			*out++ = ol;
			*out++ = or_;
		}
	}
}

void gbp_audio_format_init(gbp_audio_format_t *fmt, bool gb_mode, unsigned window,
                           unsigned left, unsigned right, bool mono)
{
	fmt->window = window ? window : gb_mode ? GBP_AUDIO_WINDOW_GB : GBP_AUDIO_WINDOW_GBA;
	fmt->left = (uint8_t)(left ? left : GBP_AUDIO_LEFT_STREAM);
	fmt->right = (uint8_t)(right ? right : GBP_AUDIO_RIGHT_STREAM);
	fmt->mono = mono;
}
