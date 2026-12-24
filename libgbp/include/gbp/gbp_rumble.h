/*
 * libgbp: the Game Boy Player features a GBA game can switch on, which is to
 * say rumble. The game shows the Game Boy Player logo and watches its keys;
 * the player answers by pressing all four directions for one frame in three.
 * The game then takes part in a conversation over the serial port, in which
 * the player asks it once a frame what the controllers' motors should do. The
 * protocol is documented in GBATEK ("GBA Gameboy Player"), but for port 1
 * only. The other ports are done as on the Start-up Disc.
 *
 * No hardware access here: libgbp's service pass drives it, and the host
 * tests do.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#ifndef GBP_RUMBLE_H
#define GBP_RUMBLE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* In PAD_ControlMotor's order. */
typedef enum { GBP_MOTOR_STOP, GBP_MOTOR_RUMBLE, GBP_MOTOR_STOP_HARD } gbp_motor_t;

/* What the game wants the motors to do. */
#define GBP_MOTOR_PORTS 4
typedef struct {
	gbp_motor_t port[GBP_MOTOR_PORTS]; /* controller ports 1 to 4 */
	bool connected; /* the last question got a proper answer. If not, all are stopped */
} gbp_motors_t;

/* Whether a 240x160 RGB555 (or BGR555) picture is the Game Boy Player logo.
 * Compares the mean green of 16x16 blocks, so neither the red/blue order nor
 * a small colour error matters. Other pictures are rejected within a few
 * blocks. */
bool gbp_is_player_logo(const uint16_t *pixels);
/* The mean green (times 16, 0-496) of one of those 15x10 blocks. */
unsigned gbp_player_logo_block(unsigned bx, unsigned by);

/* The keys to press on the nth frame after the logo appeared. */
uint16_t gbp_player_logo_keys(uint32_t n);

typedef struct {
	bool active;         /* a logo was seen since power-on */
	bool waiting;        /* a question is unanswered */
	uint8_t step;        /* the next word */
	uint8_t missed;      /* unanswered questions in a row */
	uint16_t failures;   /* attempts in a row that ended without a connection */
	uint64_t next;       /* when the next word may go, in microseconds */
	gbp_motors_t motors;
} gbp_rumble_t;

/* Power-on, power-off: no conversation, motors stopped. */
void gbp_rumble_reset(gbp_rumble_t *r);
/* A logo frame: (re)start the conversation. */
void gbp_rumble_logo(gbp_rumble_t *r, uint64_t now_us);
/* The link is blocked, so no word can go now. A short block only delays the
 * next word. Once that is 30 ms late, this stops the motors, as nothing else
 * would time out, and the game is greeted again as soon as the link opens.
 * That takes no new logo, and the wait isn't a failed attempt. */
void gbp_rumble_blocked(gbp_rumble_t *r, uint64_t now_us);
/* The word to send now, if one is due. */
bool gbp_rumble_next(gbp_rumble_t *r, uint64_t now_us, uint32_t *word);
/* A word came back. */
void gbp_rumble_reply(gbp_rumble_t *r, uint64_t now_us, uint32_t word);

#ifdef __cplusplus
}
#endif

#endif /* GBP_RUMBLE_H */
