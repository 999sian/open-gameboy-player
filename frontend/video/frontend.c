/*
 * Copyright (c) 2015-2025, Extrems' Corner.org
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Modified for SameBoy GC: the frame-drawing parts of emgba's main.c
 * (state defaults, _drawStart, _drawEnd, the surface setup from
 * _gameLoaded, _drawFrame and _updateScreenMode), split out of mGBA's GUI
 * runner and made independent of the emulated system's screen size; an
 * overlay display list for the menus (FrontendOverlayBegin/End),
 * FrontendFreeSource so the source can be reallocated, and frame pacing and
 * field queries through video.c for the libogc-rice modes. Later: a ring of
 * filtered frames for frame interpolation (FrontendFilterFrame and
 * FrontendComposite, after GBI notes 07 section 2), picture scaling,
 * cropping and border (GBI's --format modifiers), and strobe.
 *
 * Moved from SameBoy GC into Open GameBoy Player's shared frontend
 * (libgcfrontend): the source frame rate (FrontendSetSourceRate) and the
 * flip clock (FrontendFlipTime) from Open GameBoy Player's copy. Later, for
 * the Speedrun and High-Fidelity profiles (gbi-notes/10): the copy filter
 * per line parity with GBI SR's two-pass copy, the buffering depth, the
 * poll rate, and CPU-written frames (colour.c).
 */

#include <math.h>
#include <malloc.h>
#include <gccore.h>
#include <ogc/machine/processor.h>
#include <ogc/lwp_watchdog.h>
#include "frontend.h"
#include "display.h"
#include "gx.h"
#include "state.h"
#include "util.h"
#include "video.h"
#include "vi_lock.h"
#include "vi_rice.h"
#include "tables.h"
#include <string.h>
#include <ogc/si.h>

state_t default_state, state = {
	.draw_osd       = true,
	.draw_wait      = true,
	.aspect         = { 4., 3. },
	.zoom           = { 2., 2. },
	.zoom_auto      = true,
	.zoom_ratio     = .75,
	.scale          = 1,
	.poll           = 1,
	.filter         = FILTER_NONE,
	.filter_weight  = { 141./255., 141./255., 141./255. },
	.dither         = DITHER_THRESHOLD,
	.scaler         = SCALER_AREA,
	.profile_intent = INTENT_PERCEPTUAL,
	.profile        = PROFILE_GBI,
	.input_matrix   = MATRIX_IDENTITY,
	.input_trc      = TRC_GAMMA22,
	.input_gamma    = { 2.2, 2.2, 2.2 },
	.output_gamma   = 2.2,
	.contrast       = { 1., 1., 1. },
};

static void *displist[2];
static uint32_t dispsize[2];

static gx_surface_t convert_surface, packed_surface;
static gx_surface_t prescale_surface;

/* Filtered frames. Without interpolation only slot 0 is used; with it, each
 * emulated frame is filtered into its own slot (with its own source
 * texture), and the prescale pass blends the slots of one display interval. */
static gx_surface_t planar_ring[FRONTEND_RING_MAX];
static void *convert_buf[FRONTEND_RING_MAX];
static unsigned ring_size = 1, ring_want = 1, ring_asked = 1; /* in use, wanted, wanted at the last alloc */
static bool stale; /* the surfaces predate a colour or dither change */

static unsigned src_width, src_height;
static volatile bool strobe;

/* The source's own frame rate: the Game Boy's 59.7275 Hz until told. */
static double source_rate = 4194304. / 70224.;

/* Flip clock: the time base when the VI started showing a new picture
 * (sampled at the retrace that also releases the next draw). */
static volatile uint64_t flip_time, flip_delta;

static sem_t semaphore[2] = { LWP_SEM_NULL, LWP_SEM_NULL };

/*
 * The display lock: vi_lock.c keeps each source frame arriving a few
 * milliseconds before a retrace. While it holds, drawing starts when the
 * frame arrives instead of at the retrace after, and the picture is ready for
 * that same retrace: nearly a whole refresh sooner.
 */
static vi_lock_t vi_lock;
static bool lock_on;
static volatile uint64_t frame_arrival; /* the newest frame's */
static volatile uint32_t frame_retrace; /* the retrace count when it came */
static uint64_t draw_arrival;           /* the one being drawn, 0 if not locked */

static int lock_trim(void)
{
	return ViLockRetrace(&vi_lock, gettime(), frame_arrival);
}

bool FrontendLockAvailable(void)
{
	double ratio = VideoRefreshRate() / source_rate;
	return VideoLineTicks() && ratio > .998 && ratio < 1.002;
}

bool FrontendSetLock(bool on)
{
	on = on && FrontendLockAvailable();
	if (on == lock_on)
		return on;
	uint32_t level;
	_CPU_ISR_Disable(level);
	if (on)
		ViLockInit(&vi_lock, (int32_t)(secs_to_ticks(1) / source_rate), VideoLineTicks(), millisecs_to_ticks(1));
	lock_on = VideoSetTrimCallback(on ? lock_trim : NULL);
	vi_lock.locked = false;
	_CPU_ISR_Restore(level);
	return lock_on;
}

bool FrontendLocked(void)
{
	return lock_on && vi_lock.locked;
}

void FrontendLockStatus(char *out, unsigned size)
{
	if (!lock_on)
		snprintf(out, size, "Lock off");
	else if (!vi_lock.locked)
		snprintf(out, size, "Lock waiting");
	else
		snprintf(out, size, "Lock %+dus lead %u.%ums %u",
			(int)((int64_t)vi_lock.error * 1000 / vi_lock.ms),
			(unsigned)(vi_lock.lead / vi_lock.ms), (unsigned)(vi_lock.lead * 10LL / vi_lock.ms % 10),
			(unsigned)vi_lock.trims);
}

void FrontendFrameArrived(uint64_t time)
{
	uint32_t level;
	_CPU_ISR_Disable(level);
	frame_arrival = time;
	frame_retrace = VIDEO_GetRetraceCount();
	bool release = lock_on && vi_lock.locked;
	_CPU_ISR_Restore(level);
	if (release)
		LWP_SemPost(semaphore[0]);
}

static void vsync_cb(uint32_t retrace)
{
	/* 120 Hz modes draw every other retrace. */
	if (retrace % VideoRetracesPerDraw() == 0) {
		uint64_t now = gettime();
		if (flip_time)
			flip_delta = diff_ticks(flip_time, now);
		flip_time = now;
		/* Locked, the frame's arrival starts the draw, unless none came. */
		if (!FrontendLocked() || retrace - frame_retrace > 2)
			LWP_SemPost(semaphore[0]);
	}

	/* Strobe (GBI notes 07 section 6): black out every other field. The
	 * registers change at the next retrace, one field ahead. */
	if (strobe) {
		VIRiceSetBlack(retrace & 1);
		VIDEO_Flush();
	}
}

void FrontendSetStrobe(bool on)
{
	if (strobe == on)
		return;
	strobe = on;
	if (!on) {
		VIRiceSetBlack(false);
		VIDEO_Flush();
	}
}

void FrontendFlipTime(uint64_t *time, uint64_t *delta)
{
	uint32_t level;
	_CPU_ISR_Disable(level);
	*time = flip_time;
	*delta = flip_delta;
	_CPU_ISR_Restore(level);
}

void FrontendSetSourceRate(double hz)
{
	if (hz > 0)
		source_rate = hz;
}

double FrontendSourceRate(void)
{
	return source_rate;
}

static void drawsync_cb(uint16_t token)
{
	VideoPresentFramebuffer(token);
	if (draw_arrival)
		ViLockDrawn(&vi_lock, (int64_t)(gettime() - draw_arrival));
	LWP_SemPost(semaphore[1]);
}

/* The copy filter (GBI's --vfilter / --gamma, gbi-notes/10 §2.4): the
 * mode's own (vf_set false), or taps per line parity. */
static bool vf_set, vf_two_pass, vf_odd_dim;
static uint8_t vf_even[7], vf_odd[7];

void FrontendSetVFilter(int vfilter)
{
	vf_set = TableVFilter(vfilter, vf_even, vf_odd, &vf_odd_dim);
	vf_two_pass = vf_set && (vf_odd_dim || memcmp(vf_even, vf_odd, sizeof vf_even));
	if (vf_odd_dim && lrintf(state.output_gamma * 10.) <= 10) {
		/* Output gamma 1.0 has no darker gamma: dim the odd lines' taps. */
		TableVFilterTaps(.75f, 0.f, 0.f, vf_odd);
		vf_odd_dim = false;
	}
}

static uint8_t copy_gamma(bool dim)
{
	switch (lrintf(state.output_gamma * 10.)) {
		case 10: return GX_GM_1_0;
		case 17: return dim ? GX_GM_1_0 : GX_GM_1_7;
		default: return dim ? GX_GM_1_0 : GX_GM_2_2;
	}
}

/* Two copies (even and odd lines) only where the XFB holds a whole frame
 * of 480 or more lines; 15 kHz single-field modes render each display line
 * once, so the even taps apply to them. */
static bool intlc_copy_ok;

static bool two_pass(void)
{
	return vf_two_pass && intlc_copy_ok && !rmode.field_rendering && rmode.xfbHeight >= 400 && !(rmode.efbHeight & 1);
}

void FrontendSetPoll(int poll)
{
	double field = VideoRefreshRate();
	state.poll = TablePollRate(poll, field > 0 ? field : 60.);
	SI_SetSamplingRate(state.poll);
}

/* CPU-written pictures (colour.c): the XFB claimed for this frame. */
static bool cpu_frame;
static uint32_t cpu_index;

void *FrontendCPUFrame(void)
{
	if (!cpu_frame) {
		VideoGetFramebuffer(&cpu_index);
		cpu_frame = true;
	}
	return VideoFramebufferCached(cpu_index);
}

bool FrontendCPUFrameActive(void)
{
	return cpu_frame;
}

/* The two-pass copy needs a display copy that honours the frame-to-field
 * bits, writing only the even (or odd) lines. Dolphin ignores them and its
 * copies then run past the buffer, corrupting the GX FIFO. Copy a small
 * block into a scratch buffer once: two passes only if the copy reached
 * memory and stopped after half the lines. */
static void probe_intlc_copy(void)
{
	enum { W = 16, H = 8, STRIDE = W * 2 * 2 };
	static uint8_t buf[H * STRIDE] ATTRIBUTE_ALIGN(32);
	bool first = false, beyond = false;

	memset(buf, 0xa5, sizeof buf);
	DCFlushRange(buf, sizeof buf);

	GX_SetDispCopySrc(0, 0, W, H);
	GX_SetDispCopyDst(W * 2, H / 2);
	GX_SetDispCopyYScale(1.0);
	GX_SetDispCopyFrame2Field(GX_COPY_INTLC_EVEN);
	GX_CopyDisp(buf, GX_FALSE);
	GX_DrawDone();
	GX_SetDispCopyFrame2Field(GX_COPY_PROGRESSIVE);

	DCInvalidateRange(buf, sizeof buf);
	for (unsigned i = 0; i < W * 2; i++)
		first |= buf[i] != 0xa5;
	for (unsigned i = H / 2 * STRIDE; i < sizeof buf; i++)
		beyond |= buf[i] != 0xa5;

	intlc_copy_ok = first && !beyond;
}

bool FrontendTwoPassCopyAvailable(void)
{
	return intlc_copy_ok;
}

void FrontendInit(void)
{
	default_state = state;

	GXInit();
	GXPlanarAllocState();
	GXPrescaleAllocState();
	GXPreviewAllocState();
	probe_intlc_copy();

	displist[0] = GXAllocBuffer(GX_FIFO_MINSIZE);
	displist[1] = GXAllocBuffer(GX_FIFO_MINSIZE);

	LWP_SemInit(&semaphore[0], 1, 1);
	LWP_SemInit(&semaphore[1], 1, 1);
	VideoSetPostRetraceCallback(vsync_cb);
}

void FrontendSetScreenMode(unsigned mode)
{
	/* A border reserves 1/16 of the height above and below (GBI's
	 * --format=border makes the picture area 8/9 as tall). */
	float area_h = state.border ? screen.h * 8. / 9. : screen.h;
	/* Fit what the source crop leaves. */
	unsigned fit_w = state.crop_src.w && state.crop_src.w < src_width ? state.crop_src.w : src_width;
	unsigned fit_h = state.crop_src.h && state.crop_src.h < src_height ? state.crop_src.h : src_height;

	if (state.scaled) {
		/* Whole lines per Game Boy pixel: viewport.h lines show screen.h units. */
		state.zoom.x =
		state.zoom.y = (float)state.scaled * screen.h / viewport.h;
		return;
	}

	switch (mode) {
		case SM_NORMAL:
		{
			float dst = hypotf(screen.w, area_h) * .74;
			float src = hypotf(fit_w, fit_h);
			state.zoom.x =
			state.zoom.y = rintf((dst / src) * 8.) / 8.;
			break;
		}
		case SM_FULL:
		{
			float dst = hypotf(screen.w, area_h) * .84;
			float src = hypotf(fit_w, fit_h);
			state.zoom.x =
			state.zoom.y = rintf((dst / src) * 8.) / 8.;
			break;
		}
		case SM_STRETCH:
		{
			float dst[2] = {screen.w * .94, area_h * .94};
			float src[2] = {fit_w, fit_h};
			state.zoom.x = rintf((dst[0] / src[0]) * 8.) / 8.;
			state.zoom.y = rintf((dst[1] / src[1]) * 8.) / 8.;
			break;
		}
		default:
		{
			float dst[2] = {screen.w * state.zoom_ratio, area_h * state.zoom_ratio};
			float src[2] = {fit_w, fit_h};

			if (state.zoom_auto) {
				if (dst[0] / dst[1] < src[0] / src[1]) {
					state.zoom.x =
					state.zoom.y = dst[0] / src[0];
				} else {
					state.zoom.x =
					state.zoom.y = dst[1] / src[1];
				}
			} else
				state.zoom = default_state.zoom;
		}
	}
}

/* Memory an extra interpolation slot must leave free for everything else
 * (in SameBoy GC: rewind, save states, run-ahead's copy). */
#define RING_HEADROOM (1024 * 1024)

/* Free main RAM: the arena the heap grows into, and freed blocks. */
static size_t free_memory(void)
{
	return (size_t)((uint8_t *)SYS_GetArena1Hi() - (uint8_t *)SYS_GetArena1Lo()) + mallinfo().fordblks;
}

#define PRELOAD_MAX 0x38000 /* 512x448: the Super Game Boy's border at 2x */

/* Leave room for gameplay allocations even when an extra slot would fit. */
static bool alloc_planar(gx_surface_t *planar, unsigned w, unsigned h, bool extra)
{
	if (extra) {
		/* Its planes and LUTs, its source buffer, a caller's frame buffer
		 * for it (up to 256x224 RGBA8, as SameBoy GC's) and the headroom. */
		size_t need = 3 * (GX_GetTexBufferSize(w, h, GX_TF_CI8, GX_FALSE, 0) + 512 + 256) +
			convert_surface.size + 256 * 224 * 4 + RING_HEADROOM;
		if (free_memory() < need)
			return false;
	}
	if (!GXAllocSurface(planar, w, h, GX_TF_CI8, 3))
		return false;
	/* A larger plane would run into the source's place and the texture caches
	 * the dithering uses: gx_prescale.c reads it through a cache instead. */
	if (planar->size <= PRELOAD_MAX) {
		if (planar->size * 3 > 0x40000)
			GXPreloadSurfacev(planar, (uint32_t[]){0x00000, 0x00000, 0x00000}, NULL, 3);
		else GXPreloadSurface(planar, 0x00000, 0x00000, 3);
		if (!planar->region) {
			GXFreeSurface(planar);
			return false;
		}
	}
	GXSetSurfaceFilt(planar, GX_NEAR);
	return true;
}

/* The filter to use for a source. Three times a picture larger than the
 * GBA's (the Super Game Boy's border) is taller than the EFB: Scale2x then. */
static int source_filter(unsigned width, unsigned height)
{
	if (state.filter == FILTER_SCALE3X && (width > 240 || height > 160))
		return FILTER_SCALE2X;
	return state.filter;
}

void *FrontendAllocSource(unsigned width, unsigned height)
{
	src_width  = width;
	src_height = height;
	state.scale = DisplayFilterScale(source_filter(width, height));

	ring_size = 1;
	GXAllocSurface(&convert_surface, width, height, GX_TF_RGB5A3, 1);
	if (!convert_surface.buf)
		goto fail;
	GXPreloadSurfacev(&convert_surface, (uint32_t[]){0x40000, 0x60000, 0xE0000}, NULL, 3);
	if (!convert_surface.region)
		goto fail;
	GXSetSurfaceFilt(&convert_surface, GX_NEAR);

	if (state.filter == FILTER_ACCUMULATE ||
		state.filter == FILTER_SCALE2XEX) {
		GXAllocSurface(&packed_surface, width, height, GX_TF_RGBA8, 1);
		if (!packed_surface.buf)
			goto fail;
		GXPreloadSurface(&packed_surface, 0x60000, 0xE0000, 1);
		if (!packed_surface.region)
			goto fail;
		GXSetSurfaceFilt(&packed_surface, GX_NEAR);
	}

	stale = false;
	ring_asked = ring_want;
	convert_buf[0] = *convert_surface.buf;
	if (!alloc_planar(&planar_ring[0], width * state.scale, height * state.scale, false))
		goto fail;

	/* Sharp bilinear: enlarged by whole pixels first, so that the linear
	 * filter only softens the last fraction. */
	state.filter_prescale = state.scaler == SCALER_SHARP;
	unsigned enlarge = state.filter_prescale ? GXPrescaleMax(width * state.scale, height * state.scale) : 1;
	GXAllocSurface(&prescale_surface, width * state.scale * enlarge, height * state.scale * enlarge, GX_TF_I8, 3);
	if (!prescale_surface.buf)
		goto fail;
	GXSetSurfaceFilt(&prescale_surface, state.scaler == SCALER_NEAREST ? GX_NEAR : GX_LINEAR);

	/* Frame interpolation's further slots come last; if they don't fit, it
	 * gets fewer (down to none: then it shows the newest frame). */
	for (unsigned i = 1; i < ring_asked; i++) {
		if (!alloc_planar(&planar_ring[i], width * state.scale, height * state.scale, true))
			break;
		convert_buf[i] = GXAllocBuffer(convert_surface.size);
		if (!convert_buf[i]) {
			GXFreeSurface(&planar_ring[i]);
			break;
		}
		ring_size = i + 1;
	}

	FrontendSetScreenMode(SM_DEFAULT);

	return *convert_surface.buf;
fail:
	FrontendFreeSource();
	stale = true;
	return NULL;
}

void FrontendDrawStart(void)
{
	if (state.draw_wait)
		LWP_SemWait(semaphore[0]);
	LWP_SemWait(semaphore[1]);

	uint32_t level;
	_CPU_ISR_Disable(level);
	draw_arrival = FrontendLocked() ? frame_arrival : 0;
	_CPU_ISR_Restore(level);

	state.retrace = VIDEO_GetRetraceCount();
	state.field   = rmode.field_rendering ? VideoGetNextField() : VI_FRAME;

	state.current = STATE_INIT;

	dispsize[0] =
	dispsize[1] = 0;

	GX_SetMisc(GX_MT_DL_SAVE_CTX, GX_DISABLE);

	GX_InvalidateTexAll();
}

static void set_rects(void)
{
	/* The program sets the scale of the filter it asked for. */
	state.scale = DisplayFilterScale(source_filter(src_width, src_height));

	rect_t planar_src   = {0, 0, src_width, src_height};
	rect_t prescale_src = {0, 0, planar_src.w * state.scale, planar_src.h * state.scale};
	rect_t prescale_dst = GXPrescaleGetRect(prescale_src.w, prescale_src.h);

	prescale_surface.rect = state.filter_prescale ? prescale_dst : prescale_src;
	packed_surface.rect = prescale_src;
	for (unsigned i = 0; i < ring_size; i++)
		planar_ring[i].rect = prescale_src;
	convert_surface.rect = planar_src;
}

void FrontendSetFrameRing(unsigned slots)
{
	ring_want = slots < 1 ? 1 : slots > FRONTEND_RING_MAX ? FRONTEND_RING_MAX : slots;
}

void FrontendTrimRing(unsigned slots)
{
	while (slots && ring_size > slots) {
		unsigned i = --ring_size;
		GXFreeSurface(&planar_ring[i]);
		free(convert_buf[i]);
		convert_buf[i] = NULL;
	}
}

unsigned FrontendFrameRing(void)
{
	return ring_size;
}

void FrontendInvalidateSource(void)
{
	stale = true;
}

bool FrontendSourceStale(void)
{
	return stale || ring_want != ring_asked;
}

void *FrontendSourceBuffer(unsigned slot)
{
	return convert_buf[slot % ring_size];
}

void FrontendFilterFrame(unsigned slot)
{
	gx_surface_t *planar = &planar_ring[slot % ring_size];

	set_rects();

	/* The caller has already written and flushed this slot's source texture. */
	if (ring_size > 1)
		GX_InitTexObjData(&convert_surface.obj[0], convert_buf[slot % ring_size]);
	convert_surface.dirty = true;

	switch (source_filter(src_width, src_height)) {
		case FILTER_BLEND:
			GXPlanarApplyBlend(planar, &convert_surface);
			break;
		case FILTER_DEFLICKER:
			GXPlanarApplyDeflicker(planar, &convert_surface);
			break;
		case FILTER_ACCUMULATE:
			GXPackedApplyMix(&packed_surface, &convert_surface);
			GXPlanarApply(planar, &packed_surface);
			break;
		case FILTER_SCALE2XEX:
			GXPackedApplyYUV(&packed_surface, &convert_surface);
			GXPlanarApplyScale2xEx(planar, &convert_surface, &packed_surface);
			break;
		case FILTER_SCALE2XPLUS:
			GXPlanarApplyScale2x(planar, &convert_surface, true);
			break;
		case FILTER_SCALE2X:
			GXPlanarApplyScale2x(planar, &convert_surface, false);
			break;
		case FILTER_EAGLE2X:
			GXPlanarApplyEagle2x(planar, &convert_surface);
			break;
		case FILTER_SCAN2X:
			GXPlanarApplyScan2x(planar, &convert_surface, false);
			break;
		case FILTER_SCALE3X:
			GXPlanarApplyScale3x(planar, &convert_surface);
			break;
		default:
			GXPlanarApply(planar, &convert_surface);
	}
}

/* Cuts dst (source pixels) and src (texels, texels per pixel) to keep, from
 * the middle. */
static void cut(int16_t *dst_pos, uint16_t *dst_len, int16_t *src_pos, uint16_t *src_len, int keep)
{
	int len = *dst_len, texels = *src_len / len;
	int edge = (len - keep + 1) / 2;

	if (keep <= 0 || edge <= 0 || edge * 2 >= len)
		return;
	*dst_len -= edge * 2;
	*src_pos += edge * texels;
	*src_len -= edge * 2 * texels;
	(void)dst_pos;
}

/* The picture quad, cut to the crop window (GBI's --format=cropped-size).
 * Both are centred, so the cut is symmetric and the quad stays centred. */
static void draw_picture(void)
{
	rect_t dst = convert_surface.rect, src = prescale_surface.rect;

	if (state.crop_src.w && dst.w > state.crop_src.w)
		cut(&dst.x, &dst.w, &src.x, &src.w, state.crop_src.w);
	if (state.crop_src.h && dst.h > state.crop_src.h)
		cut(&dst.y, &dst.h, &src.y, &src.h, state.crop_src.h);
	if (state.crop.w > 0 && dst.w * state.zoom.x > state.crop.w)
		cut(&dst.x, &dst.w, &src.x, &src.w, (int)(state.crop.w / state.zoom.x));
	if (state.crop.h > 0 && dst.h * state.zoom.y > state.crop.h)
		cut(&dst.y, &dst.h, &src.y, &src.h, (int)(state.crop.h / state.zoom.y));

	GXPreviewDrawRect(prescale_surface.obj, dst, src);
}

void FrontendComposite(const uint8_t *slots, const uint8_t *weights, unsigned count, bool faded)
{
	gx_surface_t *planar_surfaces[GX_MAX_TEXMAP];
	uint8_t planar_alpha[GX_MAX_TEXMAP];

	if (count < 1)
		return;
	if (count > FRONTEND_RING_MAX)
		count = FRONTEND_RING_MAX;

	set_rects();

	for (unsigned i = 0; i < count; i++) {
		planar_surfaces[i] = &planar_ring[slots[i] % ring_size];
		planar_alpha[i] = i ? weights[i] : 0;
	}

	if (faded) {
		planar_surfaces[0] = planar_surfaces[count - 1];
		planar_alpha[0] = 0xC0;
		count = 1;
	}

	/* Each blended frame needs its own TLUTs (the dithered blends pre-scale
	 * them per frame); one frame alone uses TLUT0-2, as without a ring. */
	if (ring_size > 1)
		for (unsigned i = 0; i < count; i++)
			for (int ch = GX_CH_RED; ch <= GX_CH_BLUE; ch++)
				GX_InitTexObjTlut(&planar_surfaces[i]->obj[ch], GX_TLUT0 + i * 3 + ch);

	if (faded || count > 1) {
		/* The blends read the frames through the texture cache (the single
		 * frame paths preload), and EFB copies rewrite them between draws:
		 * without this the cache serves stale lines (black in Dolphin). */
		GX_InvalidateTexAll();

		switch (state.dither) {
			case DITHER_NONE:
				GXPrescaleApplyBlend(&prescale_surface, planar_surfaces, planar_alpha, count);
				break;
			case DITHER_THRESHOLD:
			case DITHER_BAYER2x2:
				GXPrescaleApplyBlendDitherFast(&prescale_surface, planar_surfaces, planar_alpha, count);
				break;
			default:
				GXPrescaleApplyBlendDither(&prescale_surface, planar_surfaces, planar_alpha, count);
		}
	} else {
		gx_surface_t *planar = planar_surfaces[0];

		/* The slots share their preload area in TMEM. */
		if (ring_size > 1)
			planar->dirty = true;

		switch (state.dither) {
			case DITHER_NONE:
				GXPrescaleApply(&prescale_surface, planar);
				break;
			case DITHER_THRESHOLD:
			case DITHER_BAYER2x2:
				GXPrescaleApplyDitherFast(&prescale_surface, planar);
				break;
			default:
				GXPrescaleApplyDither(&prescale_surface, planar);
		}
	}

	GX_BeginDispList(displist[0], GX_FIFO_MINSIZE);

	GX_SetViewportJitter(viewport.x + state.offset.x, viewport.y + state.offset.y + (viewport.h % 2) / 2., viewport.w, viewport.h, 0., 1., state.field);

	draw_picture();

	dispsize[0] = GX_EndDispList();
}

void FrontendDrawFrame(bool faded)
{
	static const uint8_t slot0[1], weight0[1];

	FrontendFilterFrame(0);
	FrontendComposite(slot0, weight0, 1, faded);
}

void FrontendFreeSource(void)
{
	/* The last frame's commands may still be reading these. */
	GX_DrawDone();

	/* Slot 0's source buffer is convert_surface's own. */
	if (ring_size > 1)
		GX_InitTexObjData(&convert_surface.obj[0], convert_buf[0]);
	for (unsigned i = 1; i < ring_size; i++)
		free(convert_buf[i]);
	GXFreeSurface(&convert_surface);
	if (packed_surface.buf)
		GXFreeSurface(&packed_surface);
	for (unsigned i = 0; i < ring_size; i++) {
		GXFreeSurface(&planar_ring[i]);
		planar_ring[i] = (gx_surface_t){0};
		convert_buf[i] = NULL;
	}
	GXFreeSurface(&prescale_surface);

	convert_surface  = (gx_surface_t){0};
	packed_surface   = (gx_surface_t){0};
	prescale_surface = (gx_surface_t){0};
}

void FrontendOverlayBegin(void)
{
	GX_BeginDispList(displist[1], GX_FIFO_MINSIZE);
	GX_SetViewportJitter(viewport.x + state.offset.x, viewport.y + state.offset.y + (viewport.h % 2) / 2., viewport.w, viewport.h, 0., 1., state.field);
}

void FrontendOverlayEnd(void)
{
	dispsize[1] = GX_EndDispList();
}

void FrontendDrawEnd(void)
{
	if (cpu_frame) {
		/* The CPU wrote the XFB through the cache (colour.c): write it back
		 * and show it; nothing went through GX. */
		cpu_frame = false;
		DCFlushRange(VideoFramebufferCached(cpu_index), rmode.fbWidth * rmode.xfbHeight * 2);
		VideoPresentFramebuffer(cpu_index);
		if (draw_arrival)
			ViLockDrawn(&vi_lock, (int64_t)(gettime() - draw_arrival));
		LWP_SemPost(semaphore[1]);
		return;
	}

	uint32_t xfb_index;
	uint16_t (*xfb)[rmode.fbWidth] = VideoGetFramebuffer(&xfb_index);

	GX_SetFieldMask(GX_TRUE, GX_TRUE);
	GX_SetFieldMode(rmode.field_rendering, rmode.xfbHeight * 2 == rmode.viHeight);

	GX_SetPixelFmt(GX_PF_RGB8_Z24, GX_ZC_LINEAR);
	bool split = two_pass();
	GX_SetCopyFilter(rmode.aa, rmode.sample_pattern, GX_TRUE, vf_set ? vf_even : rmode.vfilter);
	/* GX_Init leaves the Y scale from the console's preferred mode; the copies
	 * below are 1:1, and any other scale overruns the XFB. */
	GX_SetDispCopyYScale(1.0);

	for (int y = 0; y < rmode.xfbHeight; y += rmode.efbHeight) {
		uint8_t clamp = GX_CLAMP_NONE;

		if (y == 0)
			clamp |= GX_CLAMP_TOP;
		if (y + rmode.efbHeight == rmode.xfbHeight)
			clamp |= GX_CLAMP_BOTTOM;

		GX_SetCopyClamp(clamp);

		for (int x = 0; x < rmode.fbWidth; x += 640) {
			uint16_t efbWidth = MIN(rmode.fbWidth - x, 640);

			GX_SetScissor(viewport.x + x, viewport.y + y - 2, efbWidth, rmode.efbHeight + 4);
			GX_SetScissorBoxOffset(viewport.x + x, viewport.y + y - 2);
			GX_ClearBoundingBox();

			if (dispsize[0]) {
				GXPreviewSetState(state.reset);
				GX_CallDispList(displist[0], dispsize[0]);
			}

			/* The overlay list carries its own GX state. */
			if (dispsize[1]) {
				GX_CallDispList(displist[1], dispsize[1]);
				state.current = STATE_INIT;
			}

			if (split) {
				/* GBI SR's two-pass copy: the even lines with their taps and
				 * gamma, then the odd ones a line lower, at twice the stride. */
				GX_SetDispCopySrc(0, 2, efbWidth, rmode.efbHeight);
				GX_SetDispCopyDst(rmode.fbWidth * 2, rmode.efbHeight / 2);

				GX_SetDispCopyFrame2Field(GX_COPY_INTLC_EVEN);
				GX_SetCopyFilter(rmode.aa, rmode.sample_pattern, GX_TRUE, vf_even);
				GX_SetDispCopyGamma(copy_gamma(false));
				GX_CopyDisp(&xfb[y][x], GX_FALSE);

				GX_SetDispCopyFrame2Field(GX_COPY_INTLC_ODD);
				GX_SetCopyFilter(rmode.aa, rmode.sample_pattern, GX_TRUE, vf_odd);
				GX_SetDispCopyGamma(copy_gamma(vf_odd_dim));
				GX_CopyDisp(&xfb[y + 1][x], GX_TRUE);

				GX_SetDispCopyGamma(copy_gamma(false));
				GX_SetCopyFilter(rmode.aa, rmode.sample_pattern, GX_TRUE, vf_even);
			} else {
				GX_SetDispCopyFrame2Field(GX_COPY_PROGRESSIVE);
				GX_SetDispCopySrc(0, 2, efbWidth, rmode.efbHeight);
				GX_SetDispCopyDst(rmode.fbWidth, rmode.efbHeight);

				GX_CopyDisp(&xfb[y][x], GX_TRUE);
			}

			GX_SetDispCopyFrame2Field(GX_COPY_NONE);
			GX_SetDispCopySrc(0, 0, efbWidth, 2);
			GX_SetDispCopyDst(0, 0);

			GX_CopyDisp(&xfb[y][x], GX_TRUE);

			GX_SetDispCopyFrame2Field(GX_COPY_NONE);
			GX_SetDispCopySrc(0, 2 + rmode.efbHeight, efbWidth, 2);
			GX_SetDispCopyDst(0, 0);

			GX_CopyDisp(&xfb[y][x], GX_TRUE);
		}
	}

	GX_SetDrawSyncCallback(drawsync_cb);
	GX_SetDrawSync(xfb_index);
}
