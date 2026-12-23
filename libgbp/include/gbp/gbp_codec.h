/*
 * libgbp: pure encoding and decoding of Game Boy Player bus data.
 *
 * Nothing here touches hardware, so it builds and is unit-tested on a host.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#ifndef GBP_CODEC_H
#define GBP_CODEC_H

#include <stdbool.h>
#include <stdint.h>
#include "gbp_regs.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Redundant registers ----------------------------------------------
 * Values are written replicated over a 32-byte line (big-endian) and read
 * back by bitwise majority. The device returns reads byte-doubled, and the
 * decoders only vote the lanes that are reliable (see gbp_regs.h). */
void gbp_encode8(uint8_t line[GBP_LINE], uint8_t value);
void gbp_encode16(uint8_t line[GBP_LINE], uint16_t value);
void gbp_encode32(uint8_t line[GBP_LINE], uint32_t value);
uint8_t  gbp_decode8(const uint8_t line[GBP_LINE]);   /* >= 17 of 32 */
uint16_t gbp_decode16(const uint8_t line[GBP_LINE]);  /* bytes 1 and 3 mod 4, >= 5 of 8 */
uint32_t gbp_decode32(const uint8_t line[GBP_LINE]);  /* bytes 2k+1 mod 8, >= 3 of 4 */

/* The line the device returns when reading a halfword or word register
 * (hh hh ll ll ...). For simulators and tests. A byte register reads back as
 * gbp_encode8(). */
void gbp_device_line16(uint8_t line[GBP_LINE], uint16_t value);
void gbp_device_line32(uint8_t line[GBP_LINE], uint32_t value);

/* ---- Video ------------------------------------------------------------ */

/* True if a raw chunk carries the start-of-frame marker. */
bool gbp_chunk_is_frame_start(const uint8_t raw[GBP_VIDEO_CHUNK_SIZE]);

/* Unpacks one raw chunk (240x4 bus words) into lines 4*index .. 4*index+3 of
 * a 240x160 frame of RGB555 pixels (red in bits 10-14, bit 15 clear). Fastest
 * when frame is cached memory aligned to 32 bytes. */
void gbp_chunk_unpack(uint16_t frame[GBP_HEIGHT * GBP_WIDTH], unsigned index,
                      const uint8_t raw[GBP_VIDEO_CHUNK_SIZE]);

/* The chunk's fingerprint, as GBI computes it: the 480 pixel pairs (first
 * pixel in the high half, marker bit included) summed in 64 bits, then low
 * word + high word. */
uint32_t gbp_chunk_checksum(const uint8_t raw[GBP_VIDEO_CHUNK_SIZE]);

/* Frame assembly: counts chunks 0-39, resynchronising on the start marker. */
typedef struct {
	unsigned next;       /* index the next chunk goes to */
	uint32_t resyncs;    /* start markers seen mid-frame */
	uint32_t frames;     /* frames completed */
} gbp_assembler_t;

void gbp_assembler_reset(gbp_assembler_t *a);
/* Adds a chunk to frame; returns true when it completed the frame (the
 * caller then starts a new frame buffer). */
bool gbp_assembler_push(gbp_assembler_t *a, uint16_t frame[GBP_HEIGHT * GBP_WIDTH],
                        const uint8_t raw[GBP_VIDEO_CHUNK_SIZE]);
/* Also store the chunk checksum at its index after marker resynchronisation.
 * Both the pixels and the checksum are produced in one pass. */
bool gbp_assembler_push_checked(gbp_assembler_t *a, uint16_t frame[GBP_HEIGHT * GBP_WIDTH],
                               const uint8_t raw[GBP_VIDEO_CHUNK_SIZE],
                               uint32_t checksums[GBP_CHUNKS_PER_FRAME]);

/* Copies a w x h area at (x, y) of a 240-wide RGB555 frame into a GX RGB5A3
 * texture (4x4 tiles), setting the opaque bit. x, y, w and h must be
 * multiples of 4. The caller flushes the data cache. Fastest when dst is
 * cached memory aligned to 32 bytes. GBI draws the texture
 * as is (no swap). Set swap_rb for a pipeline that, like emgba's, expects
 * the GBA's BGR order and swaps red and blue back in TEV. */
void gbp_tile_rgb5a3(uint16_t *dst, const uint16_t *frame,
                     unsigned x, unsigned y, unsigned w, unsigned h, bool swap_rb);

/* True if the GB-mode border (everything outside the centred 160x144) is a
 * single colour: the GBA is showing the GB picture unstretched. */
bool gbp_gb_border_is_plain(const uint16_t frame[GBP_HEIGHT * GBP_WIDTH]);

/* ---- Audio ------------------------------------------------------------ */

typedef struct {
	unsigned window;   /* boxcar in GBA cycles: 256 or 512 */
	uint8_t left;      /* PWM stream (byte of each 8-byte group) per side */
	uint8_t right;
	bool mono;         /* mix both sides */
} gbp_audio_format_t;

/* Fills fmt. window 0 = GBI's choice for the mode (512 in GBA mode, 256 in
 * GB mode); left/right 0 = GBI's streams (3 and 7). */
void gbp_audio_format_init(gbp_audio_format_t *fmt, bool gb_mode, unsigned window,
                           unsigned left, unsigned right, bool mono);

/* Decodes one audio block (1-bit PWM) into GBP_AUDIO_FRAMES interleaved
 * stereo s16 frames (left, right) at 65536 Hz: popcount - 4 per byte summed
 * over the window. With a 512-cycle window each value is output twice. */
void gbp_audio_decode(int16_t out[GBP_AUDIO_FRAMES * 2],
                      const uint8_t block[GBP_AUDIO_BLOCK_SIZE], const gbp_audio_format_t *fmt);

#ifdef __cplusplus
}
#endif

#endif /* GBP_CODEC_H */
