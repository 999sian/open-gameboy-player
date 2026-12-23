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

/* ---- Gekko ------------------------------------------------------------
 * Cache control, and the few loops where PowerPC instructions beat what gcc
 * finds. All of it has a plain C equivalent, which the host tests build.
 * Only for GameCube builds: other PowerPCs have longer cache lines, and dcbz
 * would then clear too much. */
#if defined(GEKKO) && defined(__PPC__)
#define GBP_PPC 1
#else
#define GBP_PPC 0
#endif

#define CACHE_LINE 32u

/* Starts loading the cache line that holds p. DMA leaves its buffers uncached,
 * so without this each line stalls the CPU for a whole memory access. Never
 * pass an address outside the buffer being read: the line after it may belong
 * to a transfer still in progress, and would then stay cached stale.
 * (__builtin_prefetch will not do: gcc schedules it to the end of the loop.) */
static inline void prefetch(const void *p, unsigned offset)
{
#if GBP_PPC
	__asm__ volatile("dcbt %0,%1" : : "b"(p), "r"(offset));
#else
	(void)p;
	(void)offset;
#endif
}

/* True if whole lines at p may be claimed with claim_line(): p starts a line
 * and is not an uncached (0xC.../0xD...) or locked cache (0xE...) address,
 * where dcbz raises an exception. */
static inline bool can_claim(const void *p)
{
#if GBP_PPC
	return ((uintptr_t)p & (0x40000000u | (CACHE_LINE - 1))) == 0;
#else
	(void)p;
	return false;
#endif
}

/* Zeroes a line in the cache without reading it from memory first, for a line
 * that is about to be overwritten completely. */
static inline void claim_line(void *p)
{
#if GBP_PPC
	__asm__ volatile("dcbz 0,%1" : "=m"(*(uint8_t (*)[CACHE_LINE])p) : "r"(p));
#else
	(void)p;
#endif
}

/* Swaps red and blue in two RGB555 pixels; bits 15 and 31 are kept. */
static inline uint32_t swap_rb2(uint32_t p)
{
	return (p & 0x83E083E0u) | (p >> 10 & 0x001F001Fu) | (p & 0x001F001Fu) << 10;
}

/* Native-endian words at any alignment, without breaking aliasing rules. */
static inline uint32_t load32(const void *p)
{
	uint32_t v;
	memcpy(&v, p, sizeof v);
	return v;
}

static inline void store32(void *p, uint32_t v)
{
	memcpy(p, &v, sizeof v);
}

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

/* The bits that differ between words 1 to 5 of a line. Zero in a lane means
 * enough equal samples for a majority there; word 0 is left out because the
 * first bus byte can be noisy. */
static inline uint32_t word_differences(const uint8_t line[GBP_LINE])
{
	uint32_t w = load32(line + 4);
	return (w ^ load32(line + 8)) | (w ^ load32(line + 12)) |
	       (w ^ load32(line + 16)) | (w ^ load32(line + 20));
}

uint8_t gbp_decode8(const uint8_t line[GBP_LINE])
{
	/* Clean lines, nearly all of them: 20 equal samples. */
	uint32_t w = load32(line + 4);
	if ((word_differences(line) | (w ^ (w << 8 | w >> 24))) == 0)
		return line[4];
	return vote(line, GBP_VOTE8_SAMPLES, 1, GBP_VOTE8_THRESHOLD);
}

uint16_t gbp_decode16(const uint8_t line[GBP_LINE])
{
	static const uint8_t lanes[4] = { [GBP_VOTE16_HI_LANE] = 0xFF, [GBP_VOTE16_LO_LANE] = 0xFF };
	if ((word_differences(line) & load32(lanes)) == 0)
		return (uint16_t)(line[4 + GBP_VOTE16_HI_LANE] << 8 | line[4 + GBP_VOTE16_LO_LANE]);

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

/* Two bus words as two pixels, the first in the high half, marker included. */
static inline uint32_t bus_pair(const uint8_t *raw)
{
	return (uint32_t)raw[GBP_PIXEL_HI_BYTE] << 24 | (uint32_t)raw[GBP_PIXEL_LO_BYTE] << 16 |
	       (uint32_t)raw[4 + GBP_PIXEL_HI_BYTE] << 8 | raw[4 + GBP_PIXEL_LO_BYTE];
}

/* Stores a pair as displayed: marker off, first pixel at the lower address. */
static inline void store_pair(uint16_t *dst, uint32_t p)
{
	p &= GBP_PIXEL_COLOUR_MASK * 0x10001u;
#if GBP_PIXEL_SWAP_RB
	p = swap_rb2(p);
#endif
#if GBP_PPC
	store32(dst, p);
#else
	dst[0] = (uint16_t)(p >> 16);
	dst[1] = (uint16_t)p;
#endif
}

/* Adds four pixels to the checksum's two sums, and stores them if asked. */
static inline void decode4(uint16_t *band, const uint8_t *raw, uint32_t *sum, uint32_t *first, bool store)
{
#if GBP_PPC && GBP_PIXEL_HI_BYTE == 1 && GBP_PIXEL_LO_BYTE == 3 && !GBP_PIXEL_SWAP_RB
	if (store) {
		/* rlwimi moves one byte into place in one instruction, where gcc
		 * uses two. Ordered for two instructions a cycle, one of them a
		 * load or store: 11 cycles. */
		uint32_t a0, b0, a1, b1, s = *sum, f = *first;
		__asm__(
			"lwz    %[b0],4(%[raw])\n\t"
			"lwz    %[a0],0(%[raw])\n\t"
			"lwz    %[b1],12(%[raw])\n\t"
			"rlwimi %[b0],%[b0],24,16,23\n\t"  /* second pixel, high byte; low is in place */
			"lwz    %[a1],8(%[raw])\n\t"
			"rlwimi %[b0],%[a0],8,0,7\n\t"     /* first pixel, high byte */
			"rlwimi %[b1],%[b1],24,16,23\n\t"
			"rlwimi %[b0],%[a0],16,8,15\n\t"   /* first pixel, low byte */
			"rlwimi %[b1],%[a1],8,0,7\n\t"
			"add    %[s],%[s],%[b0]\n\t"
			"rlwimi %[b1],%[a1],16,8,15\n\t"
			"srwi   %[a0],%[b0],16\n\t"
			"add    %[s],%[s],%[b1]\n\t"
			"srwi   %[a1],%[b1],16\n\t"
			"add    %[f],%[f],%[a0]\n\t"
			"and    %[b0],%[b0],%[mask]\n\t"
			"and    %[b1],%[b1],%[mask]\n\t"
			"stw    %[b0],0(%[band])\n\t"
			"add    %[f],%[f],%[a1]\n\t"
			"stw    %[b1],4(%[band])"
			: [a0] "=&r"(a0), [b0] "=&r"(b0), [a1] "=&r"(a1), [b1] "=&r"(b1),
			  [s] "+&r"(s), [f] "+&r"(f), "=m"(*(uint16_t (*)[4])band)
			: [raw] "b"(raw), [band] "b"(band), [mask] "r"(GBP_PIXEL_COLOUR_MASK * 0x10001u),
			  "m"(*(const uint8_t (*)[16])raw));
		*sum = s;
		*first = f;
		return;
	}
#endif
	uint32_t p = bus_pair(raw), q = bus_pair(raw + 8);
	*sum += p + q;
	*first += (p >> 16) + (q >> 16);
	if (store) {
		store_pair(band, p);
		store_pair(band + 2, q);
	}
}

static inline uint32_t decode_chunk(uint16_t *band, const uint8_t *raw, bool store)
{
	/* The checksum is the 64-bit sum of the pairs, high word + low word. The
	 * high word comes from a separate sum of the first pixels, which cannot
	 * overflow: carry chains (adde) hold up Gekko's pipeline. */
	uint32_t sum = 0, first = 0;
	const bool claim = store && can_claim(band);

	/* 16 pixels at a time: two cache lines of raw, one of band. */
	for (unsigned left = GBP_CHUNK_PIXELS / 16; left; left--) {
		if (claim)
			claim_line(band);
		decode4(band, raw, &sum, &first, store);
		prefetch(raw, CACHE_LINE);
		decode4(band + 4, raw + 16, &sum, &first, store);
		decode4(band + 8, raw + 32, &sum, &first, store);
		if (left > 1)
			prefetch(raw, 2 * CACHE_LINE);
		decode4(band + 12, raw + 48, &sum, &first, store);
		raw += 2 * CACHE_LINE;
		if (store)
			band += 16;
	}
	/* Rebuild the 64-bit sum: sum - (first << 16) is the plain sum of the
	 * second pixels, which fits 32 bits. */
	uint64_t total = ((uint64_t)first << 16) + (uint32_t)(sum - (first << 16));
	return (uint32_t)total + (uint32_t)(total >> 32);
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

/* Two rows of a tile, opaque. */
static inline void tile_rows(uint16_t *dst, const uint16_t *src, bool swap)
{
	const uint32_t opaque = 0x80008000u;
#if GBP_PPC
	if (swap) {
		/* One rlwimi per colour field, 4 a pair, where masks and shifts
		 * take 7. The four pairs are interleaved so that no instruction
		 * waits for the one before it: 16 cycles. */
		uint32_t p0, p1, p2, p3, q0, q1, q2, q3;
#define FIELD(rot, mb, me) \
			"rlwimi %[q0],%[p0]," #rot "," #mb "," #me "\n\t" \
			"rlwimi %[q1],%[p1]," #rot "," #mb "," #me "\n\t" \
			"rlwimi %[q2],%[p2]," #rot "," #mb "," #me "\n\t" \
			"rlwimi %[q3],%[p3]," #rot "," #mb "," #me "\n\t"
		__asm__(
			"lwz    %[p0],0(%[src])\n\t"
			"lwz    %[p1],4(%[src])\n\t"
			"or     %[q0],%[p0],%[opaque]\n\t"
			"lwz    %[p2],%[row]+0(%[src])\n\t"
			"or     %[q1],%[p1],%[opaque]\n\t"
			"lwz    %[p3],%[row]+4(%[src])\n\t"
			"or     %[q2],%[p2],%[opaque]\n\t"
			"or     %[q3],%[p3],%[opaque]\n\t"
			FIELD(22, 11, 15)
			FIELD(10, 1, 5)
			FIELD(22, 27, 31)
			"rlwimi %[q0],%[p0],10,17,21\n\t"
			"rlwimi %[q1],%[p1],10,17,21\n\t"
			"stw    %[q0],0(%[dst])\n\t"
			"rlwimi %[q2],%[p2],10,17,21\n\t"
			"stw    %[q1],4(%[dst])\n\t"
			"rlwimi %[q3],%[p3],10,17,21\n\t"
			"stw    %[q2],8(%[dst])\n\t"
			"stw    %[q3],12(%[dst])"
			: [p0] "=&r"(p0), [p1] "=&r"(p1), [p2] "=&r"(p2), [p3] "=&r"(p3),
			  [q0] "=&r"(q0), [q1] "=&r"(q1), [q2] "=&r"(q2), [q3] "=&r"(q3),
			  "=m"(*(uint16_t (*)[8])dst)
			: [src] "b"(src), [dst] "b"(dst), [opaque] "r"(opaque), [row] "n"(2 * GBP_WIDTH),
			  "m"(*(const uint16_t (*)[4])src), "m"(*(const uint16_t (*)[4])(src + GBP_WIDTH)));
#undef FIELD
		return;
	}
#endif
	/* All loads first, or gcc makes each pair wait for the last. */
	uint32_t a = load32(src) | opaque, b = load32(src + 2) | opaque;
	uint32_t c = load32(src + GBP_WIDTH) | opaque, d = load32(src + GBP_WIDTH + 2) | opaque;
	store32(dst, swap ? swap_rb2(a) : a);
	store32(dst + 2, swap ? swap_rb2(b) : b);
	store32(dst + 4, swap ? swap_rb2(c) : c);
	store32(dst + 6, swap ? swap_rb2(d) : d);
}

/* One 4x4 tile is one cache line of texture. Rows are GBP_WIDTH apart. */
static inline void tile_area(uint16_t *dst, const uint16_t *src, unsigned w, unsigned h, bool swap)
{
	const bool claim = can_claim(dst);
	for (; h; h -= 4, src += 4 * GBP_WIDTH - w)
		for (unsigned tx = w; tx; tx -= 4, src += 4, dst += 16) {
			if (claim)
				claim_line(dst);
			tile_rows(dst, src, swap);
			tile_rows(dst + 8, src + 2 * GBP_WIDTH, swap);
		}
}

void gbp_tile_rgb5a3(uint16_t *dst, const uint16_t *frame,
                     unsigned x0, unsigned y0, unsigned w, unsigned h, bool swap)
{
	const uint16_t *src = frame + y0 * GBP_WIDTH + x0;
	if (swap)
		tile_area(dst, src, w, h, true);
	else
		tile_area(dst, src, w, h, false);
}

/* True if n pixels (a multiple of 8) all equal the pixel doubled in c. */
static inline bool run_is(const uint16_t *p, unsigned n, uint32_t c)
{
	uint32_t diff = 0;
	for (; n; n -= 8, p += 8)
		diff |= (load32(p) ^ c) | (load32(p + 2) ^ c) | (load32(p + 4) ^ c) | (load32(p + 6) ^ c);
	return diff == 0;
}

bool gbp_gb_border_is_plain(const uint16_t frame[GBP_HEIGHT * GBP_WIDTH])
{
	const uint32_t c = frame[0] * 0x10001u;
	const unsigned right = GBP_GB_X + GBP_GB_WIDTH;
	for (unsigned y = 0; y < GBP_HEIGHT; y++, frame += GBP_WIDTH) {
		if (y < GBP_GB_Y || y >= GBP_GB_Y + GBP_GB_HEIGHT) {
			if (!run_is(frame, GBP_WIDTH, c)) /* above or below the picture */
				return false;
		} else if (!run_is(frame, GBP_GB_X, c) || !run_is(frame + right, GBP_WIDTH - right, c)) {
			return false;
		}
	}
	return true;
}

/* ---- Audio ------------------------------------------------------------ */

/* Set bits per byte, as Gekko has no popcount. Unsigned, because Gekko loads
 * signed bytes in two instructions. Each pair of new bits adds 0, 1, 1 or 2. */
#define ONES4(n)  (n), (n)+1, (n)+1, (n)+2
#define ONES16(n) ONES4(n), ONES4((n)+1), ONES4((n)+1), ONES4((n)+2)
#define ONES64(n) ONES16(n), ONES16((n)+1), ONES16((n)+1), ONES16((n)+2)
static const uint8_t ones[256] = { ONES64(0), ONES64(1), ONES64(1), ONES64(2) };

static inline int16_t clamp16(int v)
{
	return v > 32767 ? 32767 : v < -32768 ? -32768 : (int16_t)v;
}

void gbp_audio_decode(int16_t out[GBP_AUDIO_FRAMES * 2],
                      const uint8_t block[GBP_AUDIO_BLOCK_SIZE], const gbp_audio_format_t *fmt)
{
	const unsigned window = fmt->window == 512 ? 512 : 256;
	const unsigned values = GBP_AUDIO_BLOCK_SIZE / window;   /* 8 or 16 */
	const unsigned hold = GBP_AUDIO_FRAMES / values;         /* 2 or 1 */
	const bool mono = fmt->mono;
	/* A window of n bytes has n set bits per side at half duty, counting each
	 * byte's bits twice; full scale is 32768 (clamped, where GBI wraps to
	 * -32768). Mono adds the sides instead of doubling one. */
	const int half = (int)window, scale = (int)(32768 / window);
	const uint8_t *l = block + (fmt->left & 7), *r = block + (fmt->right & 7);
	const uint8_t *const last = l + GBP_AUDIO_BLOCK_SIZE - CACHE_LINE;

	for (unsigned v = 0; v < values; v++) {
		unsigned lsum = 0, rsum = 0;
		/* A cache line, four groups, at a time. */
		for (unsigned i = window / CACHE_LINE; i; i--) {
			lsum += ones[l[0]];
			if (l != last)
				prefetch(l, CACHE_LINE);
			rsum += ones[r[0]];
			lsum += ones[l[8]];
			rsum += ones[r[8]];
			lsum += ones[l[16]];
			rsum += ones[r[16]];
			lsum += ones[l[24]];
			rsum += ones[r[24]];
			l += CACHE_LINE;
			r += CACHE_LINE;
		}
		if (mono)
			lsum = rsum = lsum + rsum;
		else
			lsum *= 2, rsum *= 2;
		int16_t ol = clamp16(((int)lsum - half) * scale);
		int16_t or_ = clamp16(((int)rsum - half) * scale);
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
