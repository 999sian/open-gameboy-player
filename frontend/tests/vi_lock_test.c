/*
 * Runs the display lock (vi_lock.h) against a simulated display and Game Boy
 * Player with clocks that disagree, late frames and restarts.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */
#include <stdio.h>
#include <stdlib.h>
#include "vi_lock.h"

#define TICKS 40500000. /* a second */
#define MS    40500

static unsigned checks, failures;
#define CHECK(c, ...) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

static uint32_t seed = 1;
static double rnd(void) { seed = seed * 1664525 + 1013904223; return (seed >> 8) / 16777216.; }

/* One mode: its field length in seconds, lines, and the clock error in ppm. */
static void run(const char *name, double field, double line, double ppm, double start, double jitter_us, double draw_ms)
{
	double source = 70224. / 4194304. * TICKS * (1. + ppm / 1e6);
	double now = 1e9, next = now + start * source, arrival = 0;
	vi_lock_t l;
	ViLockInit(&l, (int32_t)(70224. / 4194304. * TICKS), (int32_t)(line * TICKS), MS);
	int locked_at = -1, lost = 0, missed = 0, run = 0, max_run = 0;
	double worst = 0;
	const int N = 60 * 120;

	for (int i = 0; i < N; i++) {
		int frames = 0;
		while (next <= now) {
			arrival = next + rnd() * jitter_us * TICKS / 1e6;
			next += source;
			frames++;
		}
		double seen = arrival <= now ? arrival : arrival - source;
		int trim = ViLockRetrace(&l, (uint64_t)now, seen > 0 ? (uint64_t)seen : 0);
		CHECK(trim >= -1 && trim <= 1, "%s trim %d", name, trim);
		if (l.locked && locked_at < 0)
			locked_at = i;
		if (l.locked) {
			ViLockDrawn(&l, (int64_t)(draw_ms * MS * (.8 + .2 * rnd())));
			run = trim ? run + 1 : 0;
			if (run > max_run) max_run = run;
			if (i > locked_at + 600) {
				double e = (now - seen - l.lead) / MS;
				if (e < 0) e = -e;
				if (e > worst) worst = e;
				missed += frames != 1;
			}
		} else if (locked_at >= 0)
			lost++;
		now += (field + trim * line) * TICKS;
	}
	CHECK(locked_at >= 0 && locked_at < 60 * 8, "%s ppm %.0f: locked at %d", name, ppm, locked_at);
	CHECK(!lost, "%s ppm %.0f: lost %d", name, ppm, lost);
	CHECK(!missed, "%s ppm %.0f: %d retraces without exactly one frame", name, ppm, missed);
	CHECK(worst < .15 + jitter_us / 1000., "%s ppm %.0f: worst %.3f ms", name, ppm, worst);
	CHECK(l.lead >= draw_ms * MS || l.lead == 12 * MS, "%s lead %.1f for %.1f ms", name, (double)l.lead / MS, draw_ms);
	CHECK(l.lead <= (draw_ms + 3.1) * MS || l.lead == 3 * MS || l.lead == 8 * MS, "%s lead %.1f for %.1f ms", name, (double)l.lead / MS, draw_ms);
	if (start == .5 && jitter_us == 100)
		printf("%-10s %+4.0f ppm: locked after %.1f s, within %.0f us, a line every %.0f fields, frames ready %.1f ms early\n",
			name, ppm, locked_at / 59.7, worst * 1000, l.trims ? (double)(N - locked_at) / l.trims : 0., (double)l.lead / MS);
}

int main(void)
{
	static const struct { const char *name; double clock, hlw, nh; } modes[] = {
		{ "480p", 27e6, 0x1B1, 0x414 }, { "480p-m", 27e6, 0x1AC, 0x420 }, { "480i", 13.5e6, 0x1AD, 0x20F },
		{ "240p", 13.5e6, 0x1B1, 0x20A }, { "540p", 27e6, 0x190, 0x46A }, { "720i", 13.5e6, 0x12F, 0x2EA },
	};
	static const double ppms[] = { -150, -40, 0, 40, 150 }, starts[] = { .01, .3, .5, .7, .99 };
	for (unsigned m = 0; m < sizeof modes / sizeof modes[0]; m++)
		for (unsigned p = 0; p < 5; p++)
			for (unsigned s = 0; s < 5; s++)
				for (int j = 0; j < 3; j++)
					run(modes[m].name, modes[m].hlw * modes[m].nh / modes[m].clock, modes[m].hlw * 2 / modes[m].clock,
						ppms[p], starts[s], j * 100., j * 4. + 1.);

	/* A reset: the frames stop for a second and come back at another phase. */
	vi_lock_t l;
	double source = 70224. / 4194304. * TICKS, field = 0x1B1 * 0x414 / 27e6, line = 0x1B1 * 2 / 27e6;
	double now = 1e9, next = now + 1000, arrival = 0;
	ViLockInit(&l, (int32_t)source, (int32_t)(line * TICKS), MS);
	int relocked = 0;
	for (int i = 0; i < 3000; i++) {
		if (i == 1000) next += 61.4 * source;
		while (next <= now) { arrival = next; next += source; }
		int trim = ViLockRetrace(&l, (uint64_t)now, (uint64_t)arrival);
		if (i == 999) CHECK(l.locked, "locked before the reset");
		if (i == 1030) CHECK(!l.locked && !trim, "free-running while the source is off");
		if (i > 1100 && l.locked && !relocked) relocked = i;
		now += (field + trim * line) * TICKS;
	}
	CHECK(relocked && relocked < 1000 + 62 + 480, "relocked at %d", relocked);

	/* One frame 5 ms late doesn't shake it. */
	bool was = l.locked;
	int32_t before = l.error;
	int trim = ViLockRetrace(&l, (uint64_t)now, (uint64_t)(now - l.lead + 5 * MS));
	CHECK(was && l.locked && abs(l.error - before - trim * l.line) < 10, "one late frame moved it");
	/* Drawing that gets slower asks for earlier frames; one slow picture doesn't. */
	int32_t lead = l.lead;
	for (int i = 0; i < 64; i++) ViLockDrawn(&l, i == 9 ? 15 * MS : 1 * MS);
	CHECK(l.target < lead || l.target == 3 * MS, "lead %d after one slow picture", l.target);
	for (int i = 0; i < 64; i++) ViLockDrawn(&l, 6 * MS);
	CHECK(l.target == 7.5 * MS, "lead %d for 6 ms", l.target);

	printf("display lock: %u checks, %u failures\n", checks, failures);
	return failures != 0;
}
