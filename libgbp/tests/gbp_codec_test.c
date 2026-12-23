/*
 * Host unit tests for libgbp's codec: majority decoding, video chunk
 * unpacking and tiling, and PWM audio decoding. The test data is synthetic,
 * built from the formats in the behavioural notes (gbi-notes/08 §2.3, §3, §4).
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "gbp/gbp_codec.h"
#include "gbp/gbp_interp.h"
#include "../src/gbp_rate.h"

static int failures, checks;

#define CHECK(cond, ...) do { \
	checks++; \
	if (!(cond)) { \
		failures++; \
		fprintf(stderr, "%s:%d: FAIL %s: ", __FILE__, __LINE__, #cond); \
		fprintf(stderr, __VA_ARGS__); \
		fputc('\n', stderr); \
	} \
} while (0)

static uint32_t rng = 0x12345678;
static uint32_t rnd(void)
{
	rng ^= rng << 13;
	rng ^= rng >> 17;
	rng ^= rng << 5;
	return rng;
}

/* ---- Majority ---------------------------------------------------------- */

/* Scalar reference for the fast unanimous prefix and packed bit counters. */
static uint32_t reference_vote(const uint8_t *line, unsigned lanes, unsigned stride)
{
	uint32_t value = 0;
	for (unsigned k = 0; k < lanes; k++) {
		const uint8_t *p = line + (stride == 1 ? 0 : 2 * k + 1);
		for (unsigned mask = 128; mask; mask >>= 1) {
			unsigned count = 0;
			for (unsigned j = 0; j < GBP_LINE; j += stride)
				count += (p[j] & mask) != 0;
			value = (value << 1) | (count > GBP_LINE / stride / 2);
		}
	}
	return value;
}

static void test_noisy_registers(void)
{
	uint8_t line[GBP_LINE];
	for (unsigned n = 0; n < 2048; n++) {
		for (unsigned i = 0; i < GBP_LINE; i++)
			line[i] = (uint8_t)rnd();
		CHECK(gbp_decode8(line) == reference_vote(line, 1, 1), "byte sample %u", n);
		CHECK(gbp_decode16(line) == reference_vote(line, 2, 4), "halfword sample %u", n);
		CHECK(gbp_decode32(line) == reference_vote(line, 4, 8), "word sample %u", n);
	}
}

static void test_majority8(void)
{
	uint8_t line[GBP_LINE];

	for (unsigned v = 0; v < 256; v++) {
		gbp_encode8(line, (uint8_t)v);
		CHECK(gbp_decode8(line) == v, "clean %02x", v);

		/* Flip each bit in 15 of 32 samples: still decodes. */
		for (unsigned bit = 0; bit < 8; bit++)
			for (unsigned i = 0; i < 15; i++)
				line[(i * 7 + bit * 3) % GBP_LINE] ^= (uint8_t)(1u << bit);
		CHECK(gbp_decode8(line) == v, "15/32 noise %02x -> %02x", v, gbp_decode8(line));
	}

	/* Strict majority: 17 of 32 set wins, 16 loses. */
	memset(line, 0, sizeof line);
	for (unsigned i = 0; i < 17; i++)
		line[i] = 0x01;
	CHECK(gbp_decode8(line) == 0x01, "17/32");
	line[0] = 0;
	CHECK(gbp_decode8(line) == 0x00, "16/32");

	/* A bad byte 0 alone never decides. */
	gbp_encode8(line, 0x00);
	line[0] = 0xFF;
	CHECK(gbp_decode8(line) == 0x00, "byte 0 outvoted");
}

static void test_majority16(void)
{
	uint8_t line[GBP_LINE];

	for (unsigned n = 0; n < 2000; n++) {
		uint16_t v = (uint16_t)rnd();
		gbp_device_line16(line, v);
		CHECK(gbp_decode16(line) == v, "clean %04x", v);
		CHECK(line[0] == line[1] && line[2] == line[3] && line[1] == v >> 8 && line[3] == (v & 0xFF),
		      "byte-doubled %02x %02x %02x %02x", line[0], line[1], line[2], line[3]);

		/* The unreliable copies (bytes 0 and 2 of each word) are ignored. */
		for (unsigned i = 0; i < GBP_LINE; i += 4) {
			line[i] = (uint8_t)rnd();
			line[i + 2] = (uint8_t)rnd();
		}
		CHECK(gbp_decode16(line) == v, "junk copies %04x -> %04x", v, gbp_decode16(line));

		/* Corrupt 3 of the 8 samples of each byte completely. */
		for (unsigned i = 0; i < 3; i++) {
			line[(rnd() % 8) * 4 + 1] ^= 0xFF;
			line[(rnd() % 8) * 4 + 3] ^= 0xFF;
		}
		CHECK(gbp_decode16(line) == v, "3 bad samples %04x -> %04x", v, gbp_decode16(line));
	}

	/* Threshold: 5 of 8 samples wins, 4 loses; high byte from lane 1. */
	memset(line, 0, sizeof line);
	for (unsigned i = 0; i < 5; i++) {
		line[i * 4 + 1] = 0x80;
		line[i * 4 + 3] = 0x01;
	}
	CHECK(gbp_decode16(line) == 0x8001, "5/8: %04x", gbp_decode16(line));
	line[1] = line[3] = 0;
	CHECK(gbp_decode16(line) == 0x0000, "4/8: %04x", gbp_decode16(line));

	/* The write layout is hi lo repeated, big-endian. */
	gbp_encode16(line, 0x8001);
	CHECK(line[0] == 0x80 && line[1] == 0x01 && line[30] == 0x80 && line[31] == 0x01, "write layout");
}

static void test_majority32(void)
{
	uint8_t line[GBP_LINE];

	for (unsigned n = 0; n < 2000; n++) {
		uint32_t v = rnd();
		gbp_device_line32(line, v);
		CHECK(gbp_decode32(line) == v, "clean %08x", v);
		/* Junk in every even byte, and one of the 4 odd samples of a byte
		 * completely wrong. */
		for (unsigned i = 0; i < GBP_LINE; i += 2)
			line[i] = (uint8_t)rnd();
		line[(rnd() % 4) * 8 + (rnd() % 4) * 2 + 1] ^= 0xFF;
		CHECK(gbp_decode32(line) == v, "noisy %08x -> %08x", v, gbp_decode32(line));
	}

	/* 3 of 4 wins, 2 loses. */
	memset(line, 0, sizeof line);
	for (unsigned j = 0; j < 3; j++)
		line[j * 8 + 1] = 0x80; /* byte 0 of the word: bytes 1, 9, 17, 25 */
	CHECK(gbp_decode32(line) == 0x80000000u, "3/4: %08x", gbp_decode32(line));
	line[1] = 0;
	CHECK(gbp_decode32(line) == 0, "2/4");

	gbp_encode32(line, 0x01020304);
	CHECK(line[0] == 1 && line[3] == 4 && line[28] == 1 && line[31] == 4, "write layout");
}

/* ---- Video ------------------------------------------------------------- */

/* A bus word carrying pixel p as on hardware: byte-doubled, the reliable
 * copies in bytes 1 and 3. Bytes 0 and 2 get junk, except that byte 0 has
 * bit 7 set on the start flag, as GBI's mask expects. */
static void put_bus_pixel(uint8_t *w, uint16_t p, bool start)
{
	w[0] = (uint8_t)((rnd() & 0x7F) | (start ? 0x80 : 0));
	w[1] = (uint8_t)((p >> 8 & 0x7F) | (start ? 0x80 : 0));
	w[2] = (uint8_t)rnd();
	w[3] = (uint8_t)p;
}

static uint16_t test_pixel(unsigned x, unsigned y)
{
	/* RGB555: red = x, green = y, blue = x ^ y (5 bits each). */
	return (uint16_t)((x & 31) << 10 | (y & 31) << 5 | ((x ^ y) & 31));
}

static void make_chunk(uint8_t raw[GBP_VIDEO_CHUNK_SIZE], unsigned index, bool marker)
{
	for (unsigned i = 0; i < GBP_CHUNK_PIXELS; i++) {
		unsigned x = i % GBP_WIDTH, y = index * 4 + i / GBP_WIDTH;
		uint16_t p = test_pixel(x, y);
#if GBP_PIXEL_SWAP_RB
		p = (uint16_t)((p & 0x7C00) >> 10 | (p & 0x03E0) | (p & 0x001F) << 10);
#endif
		put_bus_pixel(raw + i * 4, p, marker && i == 0);
	}
}

static uint16_t frame[GBP_HEIGHT * GBP_WIDTH];

static void test_video_unpack(void)
{
	static uint8_t raw[GBP_VIDEO_CHUNK_SIZE];

	CHECK(GBP_CHUNK_PIXELS * 4 == GBP_VIDEO_CHUNK_SIZE, "chunk size");
	CHECK(GBP_CHUNKS_PER_FRAME == 40, "40 chunks");

	memset(frame, 0xFF, sizeof frame);
	for (unsigned c = 0; c < GBP_CHUNKS_PER_FRAME; c++) {
		make_chunk(raw, c, c == 0);
		CHECK(gbp_chunk_is_frame_start(raw) == (c == 0), "marker on chunk %u", c);
		gbp_chunk_unpack(frame, c, raw);
	}

	unsigned bad = 0;
	for (unsigned y = 0; y < GBP_HEIGHT; y++)
		for (unsigned x = 0; x < GBP_WIDTH; x++)
			bad += frame[y * GBP_WIDTH + x] != test_pixel(x, y);
	CHECK(bad == 0, "%u pixels wrong", bad);
	/* The start flag must not leak into the colour. */
	CHECK(!(frame[0] & 0x8000), "flag bit cleared: %04x", frame[0]);

	/* The marker is bit 15 of the pixel (byte 1); a stray bit 7 in the
	 * unreliable byte 0 is not a marker. */
	make_chunk(raw, 5, false);
	raw[0] |= 0x80;
	CHECK(!gbp_chunk_is_frame_start(raw), "byte 0 alone is no marker");
	raw[0] &= 0x7F;
	raw[1] |= 0x80;
	CHECK(gbp_chunk_is_frame_start(raw) == (GBP_FRAME_START_MASK == 0x00800000u),
	      "only byte 1 has a marker");

	/* Checksums: a white chunk, with and without the marker in pixel 0,
	 * as worked through in the notes (Appendix A). */
	for (unsigned i = 0; i < GBP_CHUNK_PIXELS; i++)
		put_bus_pixel(raw + i * 4, 0x7FFF, false);
	CHECK(gbp_chunk_checksum(raw) == 0xFF0FFF0Fu, "white %08x", gbp_chunk_checksum(raw));
	put_bus_pixel(raw, 0x7FFF, true);
	CHECK(gbp_chunk_checksum(raw) == 0x7F0FFF10u, "white + marker %08x", gbp_chunk_checksum(raw));
	/* Only the reliable bytes count. */
	raw[4] ^= 0x55;
	raw[6] ^= 0xAA;
	CHECK(gbp_chunk_checksum(raw) == 0x7F0FFF10u, "junk copies ignored");
}

static void test_video_assembler(void)
{
	static uint8_t raw[GBP_VIDEO_CHUNK_SIZE];
	uint32_t sums[GBP_CHUNKS_PER_FRAME] = {0};
	gbp_assembler_t a;
	gbp_assembler_reset(&a);

	/* Join mid-frame: chunks 30-39 of a frame, then a full frame. The
	 * first ten fill rows 0-39 (the counter does not know better) until
	 * the marker resynchronises. */
	unsigned completed = 0;
	for (unsigned c = 30; c < 40; c++) {
		make_chunk(raw, c, false);
		completed += gbp_assembler_push(&a, frame, raw);
	}
	CHECK(completed == 0 && a.next == 10, "partial: next %u", a.next);

	memset(frame, 0, sizeof frame);
	for (unsigned c = 0; c < 40; c++) {
		make_chunk(raw, c, c == 0);
		bool done = gbp_assembler_push_checked(&a, frame, raw, sums);
		CHECK(done == (c == 39), "done at chunk %u", c);
		CHECK(sums[c] == gbp_chunk_checksum(raw), "checksum after resync at %u", c);
	}
	CHECK(a.resyncs == 1 && a.frames == 1, "resyncs %u frames %u", a.resyncs, a.frames);

	unsigned bad = 0;
	for (unsigned i = 0; i < GBP_HEIGHT * GBP_WIDTH; i++)
		bad += frame[i] != test_pixel(i % GBP_WIDTH, i / GBP_WIDTH);
	CHECK(bad == 0, "%u pixels wrong after resync", bad);

	/* Without markers the count simply wraps every 40 chunks. */
	for (unsigned c = 0; c < 80; c++) {
		make_chunk(raw, c % 40, false);
		gbp_assembler_push_checked(&a, frame, raw, sums);
		CHECK(sums[c % 40] == gbp_chunk_checksum(raw), "wrapped checksum at %u", c);
	}
	CHECK(a.frames == 3 && a.resyncs == 1, "wrap: frames %u", a.frames);
}

static void test_tiling(void)
{
	for (unsigned y = 0; y < GBP_HEIGHT; y++)
		for (unsigned x = 0; x < GBP_WIDTH; x++)
			frame[y * GBP_WIDTH + x] = test_pixel(x, y);

	/* Full frame: 60x40 tiles of 4x4. */
	static uint16_t tex[GBP_WIDTH * GBP_HEIGHT];
	gbp_tile_rgb5a3(tex, frame, 0, 0, GBP_WIDTH, GBP_HEIGHT, false);
	unsigned bad = 0;
	for (unsigned y = 0; y < GBP_HEIGHT; y++) {
		for (unsigned x = 0; x < GBP_WIDTH; x++) {
			unsigned tile = (y / 4) * (GBP_WIDTH / 4) + x / 4;
			unsigned at = tile * 16 + (y % 4) * 4 + x % 4;
			bad += tex[at] != (0x8000 | test_pixel(x, y));
		}
	}
	CHECK(bad == 0, "full tiling: %u wrong", bad);

	/* GB crop: 160x144 at (40, 8). */
	gbp_tile_rgb5a3(tex, frame, GBP_GB_X, GBP_GB_Y, GBP_GB_WIDTH, GBP_GB_HEIGHT, false);
	bad = 0;
	for (unsigned y = 0; y < GBP_GB_HEIGHT; y++) {
		for (unsigned x = 0; x < GBP_GB_WIDTH; x++) {
			unsigned at = ((y / 4) * (GBP_GB_WIDTH / 4) + x / 4) * 16 + (y % 4) * 4 + x % 4;
			bad += tex[at] != (0x8000 | test_pixel(x + GBP_GB_X, y + GBP_GB_Y));
		}
	}
	CHECK(bad == 0, "crop tiling: %u wrong", bad);

	/* Over a full frame each lane must swap independently. */
	gbp_tile_rgb5a3(tex, frame, 0, 0, GBP_WIDTH, GBP_HEIGHT, true);
	bad = 0;
	for (unsigned y = 0; y < GBP_HEIGHT; y++)
		for (unsigned x = 0; x < GBP_WIDTH; x++) {
			unsigned at = ((y / 4) * (GBP_WIDTH / 4) + x / 4) * 16 + (y % 4) * 4 + x % 4;
			unsigned p = test_pixel(x, y);
			bad += tex[at] != (0x8000 | (p >> 10) | (p & 0x3e0) | ((p & 31) << 10));
		}
	CHECK(!bad, "swapped tiling: %u wrong", bad);

	/* Swapped for a BGR pipeline: pure red becomes pure blue. */
	frame[0] = 0x7C00;
	frame[1] = 0x03E0;
	gbp_tile_rgb5a3(tex, frame, 0, 0, 4, 4, true);
	CHECK(tex[0] == (0x8000 | 0x001F) && tex[1] == (0x8000 | 0x03E0), "swap %04x %04x", tex[0], tex[1]);
}

static void test_gb_border(void)
{
	for (unsigned i = 0; i < GBP_WIDTH * GBP_HEIGHT; i++)
		frame[i] = 0x1234;
	for (unsigned y = 0; y < GBP_GB_HEIGHT; y++)
		for (unsigned x = 0; x < GBP_GB_WIDTH; x++)
			frame[(y + GBP_GB_Y) * GBP_WIDTH + x + GBP_GB_X] = test_pixel(x, y);
	CHECK(gbp_gb_border_is_plain(frame), "plain border");

	frame[(GBP_GB_Y + 10) * GBP_WIDTH + GBP_GB_X - 1] = 0;  /* left column */
	CHECK(!gbp_gb_border_is_plain(frame), "left column differs");
	frame[(GBP_GB_Y + 10) * GBP_WIDTH + GBP_GB_X - 1] = 0x1234;
	frame[(GBP_HEIGHT - 1) * GBP_WIDTH + 100] = 0;          /* bottom band */
	CHECK(!gbp_gb_border_is_plain(frame), "bottom band differs");
}

/* ---- Audio ------------------------------------------------------------- */

/* A PWM byte with n of 8 bits set, in a scattered order. */
static uint8_t pwm_byte(unsigned n)
{
	static const uint8_t order[8] = { 0, 4, 2, 6, 1, 5, 3, 7 };
	uint8_t b = 0;
	for (unsigned i = 0; i < n; i++)
		b |= (uint8_t)(1u << order[i]);
	return b;
}

static int clamp(int v)
{
	return v > 32767 ? 32767 : v < -32768 ? -32768 : v;
}

static void fill_streams(uint8_t *block, unsigned left_n, unsigned right_n)
{
	for (unsigned g = 0; g < 512; g++)
		for (unsigned b = 0; b < 8; b++)
			block[g * 8 + b] = b == GBP_AUDIO_LEFT_STREAM ? pwm_byte(left_n)
			                 : b == GBP_AUDIO_RIGHT_STREAM ? pwm_byte(right_n) : (uint8_t)rnd();
}

static void test_audio(void)
{
	static uint8_t block[GBP_AUDIO_BLOCK_SIZE];
	int16_t pcm[GBP_AUDIO_FRAMES * 2];
	gbp_audio_format_t gba, gb, mono_gba, mono_gb, swapped;

	gbp_audio_format_init(&gba, false, 0, 0, 0, false);
	gbp_audio_format_init(&gb, true, 0, 0, 0, false);
	gbp_audio_format_init(&mono_gba, false, 0, 0, 0, true);
	gbp_audio_format_init(&mono_gb, true, 0, 0, 0, true);
	gbp_audio_format_init(&swapped, true, 0, GBP_AUDIO_RIGHT_STREAM, GBP_AUDIO_LEFT_STREAM, false);
	CHECK(gba.window == 512 && gb.window == 256 && gb.left == 3 && gb.right == 7, "GBI defaults");

	/* Check every table index in both windows, including both clip limits. */
	for (unsigned b = 0; b < 256; b++) {
		int value = -4;
		for (unsigned mask = 1; mask < 256; mask <<= 1)
			value += (b & mask) != 0;
		memset(block, b, sizeof block);
		for (unsigned mode = 0; mode < 2; mode++) {
			gbp_audio_decode(pcm, block, mode ? &gba : &gb);
			for (unsigned i = 0; i < GBP_AUDIO_FRAMES * 2; i++)
				CHECK(pcm[i] == clamp(value * 8192), "PWM byte %u, mode %u, sample %u", b, mode, i);
		}
	}

	/* 50% duty everywhere: silence, in both windows. Other bytes are junk
	 * the decoder must ignore. */
	fill_streams(block, 4, 4);
	block[GBP_AUDIO_RIGHT_STREAM] = 0xF0;
	gbp_audio_decode(pcm, block, &gba);
	bool silent = true;
	for (unsigned i = 0; i < GBP_AUDIO_FRAMES * 2; i++)
		silent &= pcm[i] == 0;
	gbp_audio_decode(pcm, block, &gb);
	for (unsigned i = 0; i < GBP_AUDIO_FRAMES * 2; i++)
		silent &= pcm[i] == 0;
	CHECK(silent, "50%% duty is silence");

	/* Three quarters duty left, a quarter right: +-half scale, the same in
	 * both windows (GBA x128 over 512 cycles, GB x256 over 256). */
	fill_streams(block, 6, 2);
	gbp_audio_decode(pcm, block, &gba);
	CHECK(pcm[0] == 16384 && pcm[1] == -16384, "GBA half scale %d %d", pcm[0], pcm[1]);
	gbp_audio_decode(pcm, block, &gb);
	CHECK(pcm[0] == 16384 && pcm[1] == -16384, "GB half scale %d %d", pcm[0], pcm[1]);
	gbp_audio_decode(pcm, block, &swapped);
	CHECK(pcm[0] == -16384 && pcm[1] == 16384, "streams swapped %d %d", pcm[0], pcm[1]);

	/* Full scale clamps instead of wrapping to -32768. */
	fill_streams(block, 8, 0);
	gbp_audio_decode(pcm, block, &gb);
	CHECK(pcm[0] == 32767 && pcm[1] == -32768, "full scale %d %d", pcm[0], pcm[1]);

	/* A staircase on the 256-cycle grid: value v has duty (v % 9) / 8 on
	 * the left and the inverse on the right. */
	for (unsigned v = 0; v < 16; v++) {
		for (unsigned g = 0; g < 32; g++) {
			uint8_t *grp = block + (v * 32 + g) * GBP_AUDIO_GROUP;
			grp[GBP_AUDIO_LEFT_STREAM] = pwm_byte(v % 9);
			grp[GBP_AUDIO_RIGHT_STREAM] = pwm_byte(8 - v % 9);
		}
	}
	gbp_audio_decode(pcm, block, &gb);
	for (unsigned v = 0; v < 16; v++) {
		int want = 32 * ((int)(v % 9) - 4) * 256;
		CHECK(pcm[v * 2] == clamp(want), "GB value %u left %d want %d", v, pcm[v * 2], want);
		CHECK(pcm[v * 2 + 1] == clamp(-want), "GB value %u right %d", v, pcm[v * 2 + 1]);
	}
	/* The 512-cycle window averages pairs and holds each value twice. */
	gbp_audio_decode(pcm, block, &gba);
	for (unsigned v = 0; v < 8; v++) {
		int want = clamp(32 * ((int)((2 * v) % 9) - 4 + (int)((2 * v + 1) % 9) - 4) * 128);
		CHECK(pcm[v * 4] == want && pcm[v * 4 + 2] == want, "GBA value %u: %d %d want %d",
		      v, pcm[v * 4], pcm[v * 4 + 2], want);
	}

	/* Mono: (L + R) at half the stereo scale, the same on both outputs. */
	fill_streams(block, 6, 5);
	gbp_audio_decode(pcm, block, &mono_gb);
	int want = 32 * (2 + 1) * 128;
	CHECK(pcm[0] == want && pcm[1] == want, "GB mono %d %d want %d", pcm[0], pcm[1], want);
	gbp_audio_decode(pcm, block, &mono_gba);
	CHECK(pcm[0] == want && pcm[1] == want, "GBA mono %d %d want %d", pcm[0], pcm[1], want);
}

/* ---- Fast paths against simple references ------------------------------ */

/* Bytes that are random, or nearly all 0 or 1 bits to reach the clamps. */
static void random_bytes(uint8_t *p, unsigned n, unsigned kind)
{
	for (unsigned i = 0; i < n; i++) {
		uint32_t r = rnd();
		p[i] = (uint8_t)(kind == 0 ? r : kind == 1 ? r | r >> 8 | r >> 16 | r >> 24
		                                           : r & r >> 8 & r >> 16 & r >> 24);
	}
}

/* Counts one bit at a time, straight from the format's description. */
static void reference_audio(int16_t *out, const uint8_t *block, const gbp_audio_format_t *fmt)
{
	const unsigned window = fmt->window == 512 ? 512 : 256;
	for (unsigned frame = 0; frame < GBP_AUDIO_FRAMES; frame++) {
		unsigned start = frame * (GBP_AUDIO_BLOCK_SIZE / GBP_AUDIO_FRAMES) / window * window;
		int sum[2] = {0, 0};
		for (unsigned i = 0; i < window; i++)
			for (unsigned bit = 0; bit < 8; bit++) {
				int level = (block[start + i] >> bit & 1) ? 1 : -1; /* half a unit */
				if (i % 8 == fmt->left)
					sum[0] += level;
				if (i % 8 == fmt->right)
					sum[1] += level;
			}
		if (fmt->mono)
			sum[0] = sum[1] = sum[0] + sum[1];
		else
			sum[0] *= 2, sum[1] *= 2;
		for (unsigned side = 0; side < 2; side++)
			*out++ = (int16_t)clamp(sum[side] * (int)(32768 / window) / 2);
	}
}

static void test_audio_reference(void)
{
	static uint8_t block[GBP_AUDIO_BLOCK_SIZE];
	int16_t got[GBP_AUDIO_FRAMES * 2 + 2], want[GBP_AUDIO_FRAMES * 2];
	for (unsigned n = 0; n < 6; n++) {
		random_bytes(block, sizeof block, n % 3);
		for (unsigned mode = 0; mode < 4 * 64; mode++) {
			gbp_audio_format_t fmt = {
				.window = mode & 64 ? 512 : 256, .mono = mode & 128,
				.left = mode & 7, .right = mode >> 3 & 7,
			};
			reference_audio(want, block, &fmt);
			got[GBP_AUDIO_FRAMES * 2] = got[GBP_AUDIO_FRAMES * 2 + 1] = 0x55AA;
			gbp_audio_decode(got, block, &fmt);
			CHECK(!memcmp(got, want, sizeof want), "block %u window %u left %u right %u mono %d",
			      n, fmt.window, fmt.left, fmt.right, fmt.mono);
			CHECK(got[GBP_AUDIO_FRAMES * 2] == 0x55AA && got[GBP_AUDIO_FRAMES * 2 + 1] == 0x55AA, "overrun");
		}
	}
}

/* Random chunks, into frames at every halfword offset within a cache line. */
static void test_video_reference(void)
{
	enum { PIXELS = GBP_WIDTH * GBP_HEIGHT };
	static uint8_t raw[GBP_VIDEO_CHUNK_SIZE];
	static _Alignas(32) uint16_t got[PIXELS + 32], want[PIXELS + 32];
	for (unsigned n = 0; n < 64; n++) {
		uint16_t *to = got + n % 17;
		unsigned index = rnd() % GBP_CHUNKS_PER_FRAME;
		uint64_t sum = 0;
		random_bytes(raw, sizeof raw, n % 3);
		memset(got, 0xA5, sizeof got);
		memset(want, 0xA5, sizeof want);
		for (unsigned i = 0; i < GBP_CHUNK_PIXELS; i++) {
			unsigned p = raw[4 * i + GBP_PIXEL_HI_BYTE] << 8 | raw[4 * i + GBP_PIXEL_LO_BYTE];
			sum += (uint64_t)p << (i % 2 ? 0 : 16);
			p &= GBP_PIXEL_COLOUR_MASK;
#if GBP_PIXEL_SWAP_RB
			p = p >> 10 | (p & 0x3E0) | (p & 31) << 10;
#endif
			want[n % 17 + index * GBP_CHUNK_PIXELS + i] = (uint16_t)p;
		}
		gbp_chunk_unpack(to, index, raw);
		CHECK(!memcmp(got, want, sizeof got), "chunk %u, sample %u", index, n);

		uint32_t check = (uint32_t)sum + (uint32_t)(sum >> 32), sums[GBP_CHUNKS_PER_FRAME];
		gbp_assembler_t a = { .next = index };
		if (gbp_chunk_is_frame_start(raw))
			index = 0;
		gbp_assembler_push_checked(&a, to, raw, sums);
		CHECK(sums[index] == check && gbp_chunk_checksum(raw) == check, "checksum, sample %u", n);
	}
}

static void test_tile_reference(void)
{
	enum { PIXELS = GBP_WIDTH * GBP_HEIGHT };
	static _Alignas(32) uint16_t got[PIXELS + 32], want[PIXELS + 32];
	random_bytes((uint8_t *)frame, sizeof frame, 0); /* bit 15 set in places */
	for (unsigned n = 0; n < 68; n++) {
		bool swap = n & 1;
		unsigned w = n < 34 ? 4 * (1 + rnd() % 60) : GBP_WIDTH, h = n < 34 ? 4 * (1 + rnd() % 40) : GBP_HEIGHT;
		unsigned x0 = rnd() % ((GBP_WIDTH - w) / 4 + 1) * 4, y0 = rnd() % ((GBP_HEIGHT - h) / 4 + 1) * 4;
		unsigned offset = n / 2 % 17;
		memset(got, 0xA5, sizeof got);
		memset(want, 0xA5, sizeof want);
		for (unsigned y = 0; y < h; y++)
			for (unsigned x = 0; x < w; x++) {
				unsigned p = frame[(y0 + y) * GBP_WIDTH + x0 + x];
				if (swap)
					p = (p >> 10 & 31) | (p & 0x3E0) | (p & 31) << 10;
				want[offset + (y / 4 * (w / 4) + x / 4) * 16 + y % 4 * 4 + x % 4] = (uint16_t)(p | 0x8000);
			}
		gbp_tile_rgb5a3(got + offset, frame, x0, y0, w, h, swap);
		CHECK(!memcmp(got, want, sizeof got), "%ux%u at %u,%u offset %u swap %d", w, h, x0, y0, offset, swap);
	}
}

/* Every pixel decides the border test exactly when it is outside the picture. */
static void test_border_reference(void)
{
	memset(frame, 0x5A, sizeof frame);
	for (unsigned y = 0; y < GBP_HEIGHT; y++)
		for (unsigned x = 0; x < GBP_WIDTH; x++) {
			bool inside = x >= GBP_GB_X && x < GBP_GB_X + GBP_GB_WIDTH &&
			              y >= GBP_GB_Y && y < GBP_GB_Y + GBP_GB_HEIGHT;
			frame[y * GBP_WIDTH + x] ^= 1;
			CHECK(gbp_gb_border_is_plain(frame) == inside, "pixel %u,%u", x, y);
			frame[y * GBP_WIDTH + x] ^= 1;
		}
}

/* Mostly clean register lines, around the point where the short cut stops. */
static void test_nearly_clean_registers(void)
{
	uint8_t line[GBP_LINE];
	for (unsigned n = 0; n < 8192; n++) {
		uint32_t v = rnd();
		if (n & 1)
			gbp_encode8(line, (uint8_t)v);
		else
			gbp_device_line16(line, (uint16_t)v);
		for (unsigned k = n >> 1 & 15; k; k--)
			line[rnd() % GBP_LINE] ^= (uint8_t)(1u << rnd() % 8);
		CHECK(gbp_decode8(line) == reference_vote(line, 1, 1), "byte sample %u", n);
		CHECK(gbp_decode16(line) == reference_vote(line, 2, 4), "halfword sample %u", n);
	}
}

/* ---- Registers --------------------------------------------------------- */

static void test_regs(void)
{
	CHECK(GBP_REG_CONTROL == 0x400000 && GBP_REG_CONTROL_SIOCTL == 0x4FFFE0, "CONTROL");
	CHECK(GBP_REG_INDEX(GBP_REG_CONTROL_SIOCTL) == GBP_IDX_CONTROL &&
	      GBP_REG_INDEX(GBP_REG_CONTROL_SIOCTL + GBP_LINE) == GBP_IDX_SIOCTL, "CONTROL+SIOCTL pair");
	CHECK(GBP_REG_KEYPAD == 0xC00000 && GBP_REG_KEYPAD_IRQ == 0xCFFFE0 && GBP_REG_IRQ == 0xD00000, "KEYPAD/IRQ");
	CHECK(GBP_REG_INDEX(GBP_REG_KEYPAD_IRQ + GBP_LINE) == GBP_IDX_IRQ, "KEYPAD+IRQ pair");
	CHECK(GBP_FIFO_AUDIO == 0x800000 && GBP_REG_SIODATA == 0x900000 && GBP_FIFO_VIDEO == 0x100000, "FIFOs");
	CHECK(GBP_POWER_ON(0x90) == 0x8C && GBP_POWER_OFF(0x8E) == 0x92, "power %02x %02x",
	      GBP_POWER_ON(0x90), GBP_POWER_OFF(0x8E));
	CHECK(GBP_KEY_L == 0x100 && GBP_KEY_R == 0x200, "KEYPAD L/R order");
	CHECK(GBP_WAKE_KEYS_1 == (GBP_KEY_L | GBP_KEY_R | GBP_KEY_SELECT) && GBP_WAKE_KEYS_2 == (GBP_KEY_L | GBP_KEY_R), "wake");
	CHECK(GBP_MULTIBOOT_LENGTH_WORD(0x1000u) == 0x1000u / 4 - 100 && GBP_MULTIBOOT_LENGTH_WORD(0x101u) == 0x110u / 4 - 100,
	      "multiboot length");
}

/* ---- Interpolation ----------------------------------------------------- */

static void test_interp(void)
{
	gbp_interp_t in;
	float c[GBP_INTERP_MAX];

	/* No new frame: the base alone, at full weight. */
	gbp_interp_begin(&in, 1000, 1000);
	gbp_interp_coefficients(&in, c);
	CHECK(in.count == 1 && c[0] == 1.f, "base only");

	/* One frame a quarter of the way in: base 1/4, new frame 3/4. */
	gbp_interp_add(&in, 1250);
	CHECK(in.count == 2 && in.weight[1] == 64, "w %u", in.weight[1]);
	gbp_interp_coefficients(&in, c);
	CHECK(fabsf(c[0] - .25f) < 1e-6f && fabsf(c[1] - .75f) < 1e-6f, "box %f %f", c[0], c[1]);

	/* A second at 3/4: it covers 1/4 of the window, the first 1/2, the base
	 * 1/4: a time-weighted box filter. */
	gbp_interp_add(&in, 1750);
	gbp_interp_coefficients(&in, c);
	CHECK(fabsf(c[0] - .25f * .75f) < 1e-6f && fabsf(c[2] - .25f) < 1e-6f, "cascade %f %f %f", c[0], c[1], c[2]);
	CHECK(fabsf(c[0] + c[1] + c[2] - 1.f) < 1e-6f, "sum");

	/* A frame at the very end wraps to weight 0: it alone shows. */
	gbp_interp_add(&in, 2000);
	CHECK(in.weight[3] == 0, "end weight %u", in.weight[3]);
	gbp_interp_coefficients(&in, c);
	CHECK(c[3] == 1.f && c[0] == 0.f, "end frame covers");

	/* Late or early frames restart the list with that frame as base. */
	gbp_interp_add(&in, 2001);
	CHECK(in.reset && in.count == 1, "late resets");
	gbp_interp_begin(&in, 1000, 1000);
	gbp_interp_add(&in, 999);
	CHECK(in.reset && in.count == 1, "early resets");

	/* No window yet (period 0): every frame becomes the base. */
	gbp_interp_begin(&in, 0, 0);
	gbp_interp_add(&in, 5);
	CHECK(in.count == 1, "no window");

	/* Full list refuses more. */
	gbp_interp_begin(&in, 0, 800);
	unsigned added = 0;
	for (unsigned i = 1; i <= 10; i++)
		added += gbp_interp_add(&in, i * 70);
	CHECK(added == GBP_INTERP_MAX - 1 && in.count == GBP_INTERP_MAX, "full at %u", in.count);

	/* 59.7275 Hz frames on a 59.94 Hz display: one interval in ~280 has no
	 * frame, and none ever has more than one. */
	double frame = 1e9 / (16777216.0 / 280896.0), flip = 1e9 / 59.94;
	unsigned empty = 0, doubled = 0, next = 1;
	for (unsigned k = 1; k < 2800; k++) {
		uint64_t t0 = (uint64_t)((k - 1) * flip);
		gbp_interp_begin(&in, t0, (uint64_t)(k * flip) - t0);
		while ((uint64_t)(next * frame) <= (uint64_t)(k * flip)) {
			gbp_interp_add(&in, (uint64_t)(next * frame));
			next++;
		}
		empty += in.count == 1;
		doubled += in.count > 2;
	}
	CHECK(empty >= 8 && empty <= 12 && doubled == 0, "judder: %u empty, %u doubled", empty, doubled);
}

static void test_capture_rates(void)
{
	gbp_rate_t audio = {0}, video = {0};
	const uint64_t second = 4096;
	for (uint64_t i = 0; i <= second; i++) {
		gbp_rate_tick(&audio, 16, i, second);
		if (i % 64 == 0)
			gbp_rate_tick(&video, 1, i, second);
	}
	CHECK(gbp_rate_read(&audio, second, second) == 65536., "PCM frames per second");
	CHECK(gbp_rate_read(&video, second, second) == 64., "video frames per second");
	for (uint64_t i = second + 1; i <= second + second / 4; i++)
		gbp_rate_tick(&audio, 16, i, second);
	CHECK(gbp_rate_read(&video, 5120, second) == 0., "stopped video rate expires");
	CHECK(gbp_rate_read(&audio, 5120, second) == 65536., "audio still running");
	CHECK(gbp_rate_read(&audio, 6400, second) == 0., "stopped audio rate expires");
	for (uint64_t i = 6400; i < 6400 + second; i++)
		gbp_rate_tick(&audio, 16, i, second);
	CHECK(gbp_rate_read(&audio, 6400 + second - 1, second) == 0., "exclude the pause from pitch");
	gbp_rate_tick(&audio, 16, 6400 + second, second);
	CHECK(gbp_rate_read(&audio, 6400 + second, second) == 65536., "clean window after pause");
	gbp_rate_reset(&audio);
	CHECK(gbp_rate_read(&audio, 6400 + second, second) == 0., "reset clears the measurement");
}

int main(void)
{
	test_capture_rates();
	test_interp();
	test_regs();
	test_majority8();
	test_majority16();
	test_majority32();
	test_noisy_registers();
	test_video_unpack();
	test_video_assembler();
	test_tiling();
	test_gb_border();
	test_audio();
	test_audio_reference();
	test_video_reference();
	test_tile_reference();
	test_border_reference();
	test_nearly_clean_registers();

	printf("%d checks, %d failures\n", checks, failures);
	return failures != 0;
}
