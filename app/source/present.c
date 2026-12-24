/*
 * Open GameBoy Player: the presentation-layer interface (see present.h).
 *
 * The presentation layer is libgcfrontend (../../frontend), shared with
 * SameBoy GC: the VI set-up (display.c), the emgba pipeline and its frame
 * ring for interpolation, and the menu font.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#include <stdio.h>
#include <gbp/gbp.h>
#include <gccore.h>
#include <gbp/gbp_codec.h>
#include "present.h"
#include "settings.h"
#include "display.h"
#include "frontend.h"
#include "profile.h"
#include "state.h"
#include "video.h"
#include "ui_draw.h"
#include "colour.h"
#include "osd.h"
#include "tables.h"

static uint16_t *texture; /* the slot PresentUpload writes */
static unsigned src_w, src_h;
static unsigned head;      /* the ring slot the next frame goes in */
static unsigned pushed;    /* frames in the ring, up to its size */
static unsigned pushed_retrace = ~0u, pushed_now; /* pushes since that retrace's draw began */
/* The newest frame as it came, for the CPU writer (colour.h). */
static const uint16_t *cpu_frame;
static unsigned cpu_x, cpu_y;
static bool deferred;

static void setup_video(void)
{
	display_config_t cfg = {
		.scan_mode = settings.scan_mode, .timing = settings.video_timing,
		.clock2x = settings.clock2x, .size2x = settings.size2x, .aspect = settings.aspect,
	};
	DisplaySetup(&cfg, settings_active_video, sizeof settings_active_video);
}

static void apply_state(void)
{
	state.scaled = settings.scaled_size;
	state.filter = settings.filter;
	state.scale  = DisplayFilterScale(settings.filter);
	state.scaler = settings.scaler;
	state.dither = settings.dither;
	int profile = settings.auto_lcd ? (gbp_get_control().gb_mode ? COLOUR_PROFILE_GBC : COLOUR_PROFILE_GBA) :
	              settings.colour_profile;
	ProfileSet(profile, INTENT_PERCEPTUAL, settings.colourspace);
	/* The GBP's pixels have red in the high bits. */
	ColourSetup(settings.colourspace, settings.chroma, settings.colour_output == COUT_CPU, true);
}

/* The settings that take effect at once, without new surfaces. */
static void apply_live(void)
{
	FrontendSetVFilter(settings.vfilter);
	FrontendSetStrobe(settings.strobe && VideoRefreshRate() > 90.);
	/* Locked pictures are finished just before a retrace: nothing to race. */
	VideoSetBuffering(FrontendSetLock(settings.clock_lock) ? 1 : settings.video_buffers);
	FrontendSetPoll(settings.poll);
	OSDSetMode(settings.osd ? OSD_FPS : OSD_OFF);
	OSDSetInputViewer(settings.input_viewer);
	OSDSetFrameCounter(settings.frame_counter);
}

void PresentInit(void)
{
	setup_video();
	apply_state();
	FrontendInit();
	FrontendSetFrameRing(PRESENT_HISTORY);
	ProfileCommit(); /* the colour profile's preview state and gamma */
	apply_live(); /* the hybrid copy filter follows the output gamma */
	UIDrawInit();
}

void PresentApplyLive(void)
{
	apply_live();
}

void PresentSetSource(unsigned w, unsigned h, bool force)
{
	if (texture && !force && w == src_w && h == src_h)
		return;
	if (texture)
		FrontendFreeSource();
	src_w = w;
	src_h = h;
	cpu_frame = NULL;
	deferred = false;
	texture = FrontendAllocSource(w, h);
	head = pushed = 0;
	FrontendSetScreenMode(settings.screen_mode);
}

void PresentApplySettings(void)
{
	apply_state();
	if (texture)
		PresentSetSource(src_w, src_h, true);
	GX_DrawDone();
	ProfileCommit();
	UIDrawInit(); /* the menu colours follow the output gamma */
	apply_live();
}

void PresentBegin(void)
{
	FrontendDrawStart();
}

static void upload_texture(const uint16_t *frame, unsigned x, unsigned y)
{
	/* Each ring slot has its own source texture. Once a draw has pushed a
	 * frame into every slot, the next one overwrites a texture GX may still
	 * be filtering from: let it finish first. */
	if (pushed_retrace != state.retrace)
		pushed_now = 0;
	if (pushed_now >= FrontendFrameRing()) {
		GX_DrawDone();
		pushed_now = 0;
	}
	/* The frontend (emgba's planar pass) takes the GBA's BGR order and
	 * swaps red and blue back in TEV; the Game Boy Player sends RGB. */
	gbp_tile_rgb5a3(texture, frame, x, y, src_w, src_h, true);
	DCStoreRange(texture, src_w * src_h * sizeof *texture);
}

void PresentUpload(const uint16_t *frame, unsigned x, unsigned y)
{
	deferred = ColourCPU();
	if (deferred)
		pushed = 0;
	if (!deferred && texture)
		upload_texture(frame, x, y);
	cpu_frame = frame;
	cpu_x = x;
	cpu_y = y;
}

void PresentPush(void)
{
	if (deferred || !texture)
		return;
	unsigned ring = FrontendFrameRing();

	FrontendFilterFrame(head);
	pushed_retrace = state.retrace;
	pushed_now++;
	head = (head + 1) % ring;
	if (pushed < ring)
		pushed++;
	texture = FrontendSourceBuffer(head);
}

void PresentDraw(const uint8_t *weights, unsigned count, bool faded)
{
	unsigned ring = FrontendFrameRing();
	uint8_t slots[PRESENT_HISTORY], w[PRESENT_HISTORY];

	if (ColourCPU() && cpu_frame && !faded) {
		/* GBI HF's path: the newest frame through the colour table,
		 * straight into the XFB (no filter or interpolation). */
		ColourWrite(cpu_frame + cpu_y * GBP_WIDTH + cpu_x, 2, src_w, src_h, GBP_WIDTH);
		return;
	}
	if (deferred && texture) {
		deferred = false;
		pushed = 0;
		upload_texture(cpu_frame, cpu_x, cpu_y);
		PresentPush();
	}
	if (!pushed)
		return;
	if (count < 1)
		count = 1;
	if (count > pushed) {
		/* After a resize or a short allocation, the missing slots are
		 * the oldest. Keep the weights paired with the remaining frames. */
		if (weights)
			weights += count - pushed;
		count = pushed;
	}
	/* Oldest first: the newest `count` slots. */
	for (unsigned i = 0; i < count; i++) {
		slots[i] = (head + ring * 2 - count + i) % ring;
		w[i] = weights ? weights[i] : 0;
	}
	FrontendComposite(slots, w, count, faded);
}

void PresentEnd(void)
{
	FrontendDrawEnd();
}

void PresentFlipTime(uint64_t *time, uint64_t *delta)
{
	FrontendFlipTime(time, delta);
}

unsigned PresentRetracesPerDraw(void)
{
	return VideoRetracesPerDraw();
}
