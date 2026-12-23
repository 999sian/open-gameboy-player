/*
 * libgbp: Game Boy Player driver for the Nintendo GameCube (libogc2).
 *
 * Usage:
 *   if (gbp_probe()) {               // once, or again on demand
 *       gbp_config_t cfg = { .on_frame = f, .on_audio = a, .user = u };
 *       gbp_start(&cfg);             // powers on, starts the service thread
 *       ... each frame: gbp_set_keys(GBA key mask); read gbp_get_control()
 *       gbp_reset();                 // power-cycles the GBA
 *       gbp_stop();                  // powers off, releases the interrupt
 *   }
 *
 * The callbacks run on the service thread (top priority, no time slicing).
 * Keep them short and never do file I/O in them: copy the data or post it
 * to a queue. The device raises about 6500 interrupts a second, and a pass
 * delayed by about 50 us can lose an audio block.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#ifndef GBP_H
#define GBP_H

#include <stdbool.h>
#include <stdint.h>
#include "gbp_regs.h"
#include "gbp_codec.h"
#include "gbp_interp.h"
#include "gbp_rumble.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A completed GBA frame. */
typedef struct {
	uint16_t pixels[GBP_HEIGHT * GBP_WIDTH]; /* RGB555 (red high), 240 per line, bit 15 clear */
	uint32_t checksums[GBP_CHUNKS_PER_FRAME]; /* gbp_chunk_checksum() of each chunk */
	uint64_t timestamp;   /* gettime() when its last chunk arrived */
	uint32_t number;      /* counts up from 0 after gbp_start */
	bool gb_mode;         /* control bit at the time: GB/GBC cartridge */
} gbp_frame_t;

/* Called for each completed frame. The frame stays valid until
 * GBP_FRAME_RING - 1 more frames have completed (about 50 ms). */
#define GBP_FRAME_RING 4
typedef void (*gbp_frame_cb)(const gbp_frame_t *frame, void *user);

/* Called for each audio block: GBP_AUDIO_FRAMES interleaved stereo s16
 * frames at nominally 65536 Hz (see gbp_stats_t.audio_hz for the real rate). */
typedef void (*gbp_audio_cb)(const int16_t *lr, unsigned frames, void *user);

/* Called for each word received over the link tunnel. */
typedef void (*gbp_link_cb)(uint32_t word, void *user);

typedef struct {
	gbp_frame_cb on_frame;
	gbp_audio_cb on_audio;
	gbp_link_cb  on_link;
	void *user;
	/* Thread priority. 0 = LWP_PRIO_TIME_CRITICAL (128: above every
	 * normal thread, no time slicing), as GBI runs it. */
	uint8_t priority;
	/* Mix both channels to mono. */
	bool mono;
	/* Audio boxcar window in GBA cycles: 0 = GBI's choice (512 in GBA mode,
	 * 256 in GB mode), or 256 or 512. */
	uint16_t audio_window;
	/* PWM streams (0-7) used for left and right: 0 = GBI's (3 and 7). */
	uint8_t audio_left, audio_right;
	/* Pass L and R to the GBA in GB mode. GBI masks them there, so the
	 * GBA's own stretch toggle never runs. */
	bool gb_lr;
	/* Answer games that look for a Game Boy Player: press the keys they
	 * wait for while their logo shows, then ask what the motor should do
	 * (gbp_get_motor). The link tunnel is in use from then on. */
	bool enhance;
} gbp_config_t;

/* The CONTROL register, decoded. */
typedef struct {
	bool valid;        /* at least one service pass has run since power-on */
	bool gb_mode;      /* GB or GBC cartridge (the GBA is in GB mode) */
	bool cart;         /* a Game Pak is inserted */
	bool powered;
	bool link_port;    /* something on the link port; the tunnel is blocked */
	uint8_t raw;       /* CONTROL as read */
	uint8_t sioctl;    /* SIOCTL as read */
} gbp_control_t;

typedef struct {
	uint32_t cycles;      /* service passes run */
	uint32_t irqs;        /* HSP interrupts taken */
	uint32_t timeouts;    /* passes run after 2 ms without an interrupt */
	uint32_t frames;      /* video frames completed */
	uint32_t resyncs;     /* frame-start markers seen mid-frame */
	uint32_t audio_blocks;
	uint32_t link_words;  /* words received */
	uint32_t sleeps;      /* GBA stop-mode notifications answered */
	uint32_t power_ons;
	uint32_t logos;       /* Game Boy Player logo frames seen */
	uint16_t last_status; /* IRQ register, last pass */
	uint8_t control_before_power; /* CONTROL read just before the last power-on (0x90/0x92 expected) */
	/* Each rate is zero during warmup or after 250 ms without that stream. */
	double frame_hz;      /* measured, refreshed about once a second */
	double audio_hz;      /* measured PCM rate (frames per second) */
} gbp_stats_t;

/* Detects a Game Boy Player (the echo/complement test). Cheap, and safe when
 * none is attached: it restores the ARAM line it touched, and does nothing if
 * an ARAM expansion is present. Initialises AR/ARQ if needed. Can be called
 * again (not while started). */
bool gbp_probe(void);
bool gbp_present(void);

/* Why the last probe answered as it did. */
typedef enum {
	GBP_PROBE_NOT_RUN = 0,
	GBP_PROBE_FOUND,
	GBP_PROBE_NO_ECHO,       /* something answered, but not with the complement */
	GBP_PROBE_EXPANSION,     /* an ARAM expansion is fitted: not probed */
	GBP_PROBE_BUS_TIMEOUT,   /* a DMA never completed */
} gbp_probe_result_t;
gbp_probe_result_t gbp_probe_result(void);
const char *gbp_probe_result_name(gbp_probe_result_t r);

/* Starts the service thread and the HSP interrupt, and powers the GBA on.
 * Returns false if no Game Boy Player was detected or it is already started. */
bool gbp_start(const gbp_config_t *config);
/* Powers the GBA off and stops the thread. */
void gbp_stop(void);
/* Stops the thread but leaves the GBA running, as GBI does when it hands
 * over to another program. Whether the next gbp_start() resumes the game or
 * reboots it is not known yet (hardware test T14). */
void gbp_detach(void);
bool gbp_running(void);

/* GBA key mask (GBP_KEY_*: L is bit 8, R bit 9), sent every pass. */
void gbp_set_keys(uint16_t keys);
/* Live changes to the gbp_config_t fields of the same names. */
void gbp_set_mono(bool mono);
void gbp_set_audio(uint16_t window, uint8_t left, uint8_t right);
void gbp_set_gb_lr(bool pass);
void gbp_set_enhance(bool on);
/* Power switch. Off masks the device interrupt and removes power; on
 * repeats the power-on sequence, so the GBA cold-boots. GBI keeps the power
 * off for as long as the Reset button (or B+X+Start) is held. */
void gbp_set_power(bool on);
bool gbp_power(void);
/* Power-cycles the GBA (off for GBP_RESET_OFF_MS). Returns at once. */
void gbp_reset(void);

gbp_control_t gbp_get_control(void);
void gbp_get_stats(gbp_stats_t *out);
/* What the game wants its motor to do (GBP_MOTOR_STOP unless config.enhance
 * is on and the game uses it). connected may be NULL. */
gbp_motor_t gbp_get_motor(bool *connected);

/* Link tunnel. While disabled (the default) CONTROL reports the tunnel as
 * blocked, as GBI does with no link session. Words go out one per pass, only
 * in GBA mode and with nothing on the link port. gbp_link_send() returns
 * false if the queue (8 words) is full. */
void gbp_link_enable(bool on);
bool gbp_link_send(uint32_t word);

#ifdef __cplusplus
}
#endif

#endif /* GBP_H */
