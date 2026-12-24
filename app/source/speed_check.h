/*
 * Open GameBoy Player: tells whether a slowdown comes from the cartridge or
 * from this program (the "Speed check" setting).
 *
 * The GBA finishes a picture every 280896 cycles whatever the game does.
 * When a game (or the flash cart it runs from) is too slow, the GBA sends
 * the same picture again, so the number of new ones in a second is the
 * game's own speed. This program's faults are counted apart: pictures it
 * failed to receive, refreshes it was late for, jerks, and breaks in the
 * sound.
 *
 * A jerk is a picture passed over although another was shown twice. A TV
 * that is faster than the GBA has to show some twice, and a slower one (50
 * Hz) has to pass some over, but neither has to do both: that means pictures
 * and draws took turns at being first (GBP_FRAME_SETTLE_US in gbp.h).
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#ifndef OGBP_SPEED_CHECK_H
#define OGBP_SPEED_CHECK_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#define SPEED_PICTURE_US 16743 /* 280896 cycles at 16.777216 MHz */
#define SPEED_PICTURES   60    /* about a second */
#define SPEED_SECONDS    10    /* how far back the GameCube's faults show */
#define SPEED_TEXT       40
#define SPEED_GB_US      (SPEED_PICTURE_US / 8) /* the most a Game Boy game's jitter can be */

typedef struct {
	uint64_t at;              /* the last picture's time, 0 to start over */
	uint32_t hash, number;
	unsigned pictures, fresh; /* this second's: all, and the new ones */
	unsigned game;            /* new ones of 60 in the last full second */
	unsigned second;          /* full seconds counted */
	bool counting;            /* the two totals below are valid */
	unsigned missed, gaps;    /* running totals at the last draw */
	unsigned idle;            /* draws since the last picture */
	/* by second */
	uint16_t dropped[SPEED_SECONDS + 1], late[SPEED_SECONDS + 1], silent[SPEED_SECONDS + 1];
	uint16_t again[SPEED_SECONDS + 1];   /* draws with no new picture */
	uint16_t passed[SPEED_SECONDS + 1];  /* pictures no draw was left for */
	/* the most in that second, in microseconds */
	uint16_t uneven[SPEED_SECONDS + 1];  /* how far off the GBA's beat one came */
	uint16_t waited[SPEED_SECONDS + 1];  /* from a retrace to its draw */
} speed_check_t;

static inline void SpeedCheckMost(uint16_t *most, uint64_t us)
{
	if (us > *most)
		*most = us < UINT16_MAX ? us : UINT16_MAX;
}

/* A picture's fingerprint. The rotation keeps two changes in a top bit from
 * cancelling out. count is even; pixels are at least 4-byte aligned. */
static inline uint32_t SpeedCheckHash(const uint16_t *pixels, unsigned count)
{
	typedef uint32_t __attribute__((may_alias)) pair_t;
	const pair_t *pair = (const pair_t *)pixels;
	uint32_t h = 0;
	for (count /= 2; count; count--)
		h = ((h << 5 | h >> 27) ^ *pair++) * 0x9E3779B1u;
	return h;
}

/* Each picture taken from the queue, in order: its hash, its number among
 * all that came, when it came, and whether the GBA is in Game Boy mode. */
static inline void SpeedCheckPicture(speed_check_t *s, uint32_t hash, uint32_t number, uint64_t us, bool gb)
{
	/* How many of the GBA's pictures ago the last one came: 0 if that was
	 * very late and this one isn't. */
	uint64_t made = (us - s->at + SPEED_PICTURE_US / 2) / SPEED_PICTURE_US;
	uint64_t beat = s->at + made * SPEED_PICTURE_US;
	uint64_t off = us > beat ? us - beat : beat - us;
	uint32_t came = number - s->number;
	/* The first one, or the first after a reset or power-off, starts it
	 * over. So does a break in Game Boy mode: the game may have switched its
	 * screen off, and then the pictures may stop, and come at other moments
	 * after that [guess: nobody has looked on hardware]. */
	if (!s->at || made > SPEED_PICTURES / 2 || (gb && (made > came || off > SPEED_GB_US))) {
		*s = (speed_check_t){ .at = us, .hash = hash, .number = number };
		return;
	}
	/* Pictures nobody saw count as new if this one is. */
	if (hash != s->hash)
		s->fresh += made;
	unsigned bin = s->second % (SPEED_SECONDS + 1);
	if (made > came)
		s->dropped[bin] += made - came;
	SpeedCheckMost(&s->uneven[bin], off);
	s->pictures += made;
	s->hash = hash;
	s->number = number;
	s->at = us;
}

/* Once per draw, after its pictures: how many came since the last draw (-1 if
 * draws blend them, so that it doesn't matter), how long after the retrace it
 * began, and the running totals of refreshes that had no new picture to show,
 * and of breaks in the sound. */
static inline void SpeedCheckDrawn(speed_check_t *s, int came, unsigned waited_us, unsigned missed, unsigned gaps)
{
	unsigned bin = s->second % (SPEED_SECONDS + 1);
	if (s->counting) {
		s->late[bin] += missed - s->missed;
		if (gaps > s->gaps) /* it starts again at 0 when the sound stops */
			s->silent[bin] += gaps - s->gaps;
		/* Whether a picture was late or none was made is known when the
		 * next one comes. */
		if (!came) {
			s->idle++;
		} else {
			s->again[bin] += s->idle;
			s->idle = 0;
			if (came > 1)
				s->passed[bin] += came - 1;
		}
		if (missed == s->missed) /* else the last draw is to blame */
			SpeedCheckMost(&s->waited[bin], waited_us);
	}
	s->missed = missed;
	s->gaps = gaps;
	s->counting = true;

	if (s->pictures < SPEED_PICTURES)
		return;
	s->game = (s->fresh * SPEED_PICTURES + s->pictures / 2) / s->pictures;
	s->pictures = s->fresh = 0;
	bin = ++s->second % (SPEED_SECONDS + 1);
	s->dropped[bin] = s->late[bin] = s->silent[bin] = 0;
	s->again[bin] = s->passed[bin] = s->uneven[bin] = s->waited[bin] = 0;
}

static inline void SpeedCheckText(const speed_check_t *s, char cart[SPEED_TEXT], char cube[SPEED_TEXT])
{
	cube[0] = '\0';
	if (!s->second) {
		snprintf(cart, SPEED_TEXT, "Cartridge: measuring");
		return;
	}
	snprintf(cart, SPEED_TEXT, "Cartridge %u/60", s->game);

	/* What makes a refresh late can lose a picture too, and the next draw
	 * then passes one over: one fault. */
	unsigned lost = 0, gaps = 0, again = 0, passed = 0, late = 0;
	for (unsigned i = 0; i <= SPEED_SECONDS; i++) {
		lost += s->late[i] > s->dropped[i] ? s->late[i] : s->dropped[i];
		gaps += s->silent[i];
		again += s->again[i];
		passed += s->passed[i];
		late += s->late[i];
	}
	unsigned jerks = passed > late ? passed - late : 0;
	lost += jerks < again ? jerks : again;
	if (lost || gaps)
		snprintf(cube, SPEED_TEXT, "GameCube lost %u, sound gaps %u", lost, gaps);
	else
		snprintf(cube, SPEED_TEXT, "GameCube OK");
}

/* The last ten seconds' jitter, pictures' and draws'. Together they must stay
 * below limit_us, or there are jerks. */
static inline void SpeedCheckJitter(const speed_check_t *s, unsigned limit_us, char *out, unsigned size)
{
	uint16_t uneven = 0, waited = 0;
	for (unsigned i = 0; i <= SPEED_SECONDS; i++) {
		SpeedCheckMost(&uneven, s->uneven[i]);
		SpeedCheckMost(&waited, s->waited[i]);
	}
	snprintf(out, size, "Jitter %u.%02u + %u.%02u of %u.%02u ms", uneven / 1000, uneven / 10 % 100,
	         waited / 1000, waited / 10 % 100, limit_us / 1000, limit_us / 10 % 100);
}

#endif /* OGBP_SPEED_CHECK_H */
