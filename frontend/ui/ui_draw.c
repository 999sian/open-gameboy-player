/*
 * SameBoy GC: text and rectangle drawing for the menus.
 *
 * libogc2's 8x16 console font (code page 437) is expanded once into a
 * 128x256 I4 texture, 16x16 glyphs. Glyph 0 is replaced by a solid block so
 * rectangles and text share one GX state: colour = vertex colour * texel.
 * Everything goes into the frontend's overlay display list, which carries
 * its own state, so nothing is drawn (or costs anything) while no menu is
 * open.
 *
 * The texture and blend setup is derived from emgba's gx_font.c:
 * Copyright (c) 2015-2025, Extrems' Corner.org
 *
 * Copyright (c) 2026 SameBoy GC contributors.
 *
 * Moved from SameBoy GC into Open GameBoy Player's shared frontend
 * (libgcfrontend), used by both programs. Later: when the frame is written
 * by the CPU (colour.h), rectangles and text go straight into the XFB; the
 * icons and an anti-aliased corner tile (icons.c) share the texture, for
 * the panel menus. The texture gives coverage only; colour is the
 * vertex's.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include <math.h>
#include <stdbool.h>
#include <string.h>
#include <malloc.h>
#include <gccore.h>
#include "ui_draw.h"
#include "frontend.h"
#include "state.h"
#include "video.h"
#include "colour.h"
#include "icons.h"
#include "menu.h"

extern uint8_t console_font_8x16[];

#include "atlas.h"

_Static_assert(ICON_Y + ((ICON_COUNT - 2) / 8 + 1) * ICON_SIZE <= CORNER_Y && CORNER_Y + CORNER_SIZE <= ATLAS_H,
               "the icons and corner tile must fit the atlas");

/* GX_Begin per quad costs 51 bytes; the overlay list is GX_FIFO_MINSIZE. */
#define MAX_QUADS 1200

static uint8_t atlas[ATLAS_W * ATLAS_H / 2] ATTRIBUTE_ALIGN(32);
static GXTexObj texobj;
static GXTexRegion texregion;
static unsigned quads;
static int scale_y;
static uint8_t to_linear[256];

/* The frontend's display copy re-encodes with the output gamma (emgba
 * blends in linear light), so menu colours are linearised to match. */
static uint32_t linear(uint32_t rgba)
{
	return (uint32_t)to_linear[rgba >> 24] << 24 | (uint32_t)to_linear[(rgba >> 16) & 0xFF] << 16 |
		(uint32_t)to_linear[(rgba >> 8) & 0xFF] << 8 | (rgba & 0xFF);
}

static void atlas_set(unsigned x, unsigned y)
{
	/* I4: 8x8 texel tiles of 32 bytes, tiles row-major, two texels per
	 * byte with the left one in the high nibble. */
	unsigned tile = (y / 8) * (ATLAS_W / 8) + x / 8;
	unsigned offset = tile * 32 + (y % 8) * 4 + (x % 8) / 2;
	atlas[offset] |= (x & 1) ? 0x0F : 0xF0;
}

/* One texel at an intensity level 0-15. */
static void atlas_put(unsigned x, unsigned y, unsigned level)
{
	unsigned tile = (y / 8) * (ATLAS_W / 8) + x / 8;
	unsigned offset = tile * 32 + (y % 8) * 4 + (x % 8) / 2;
	atlas[offset] = (x & 1) ? (atlas[offset] & 0xF0) | level : (atlas[offset] & 0x0F) | level << 4;
}

static unsigned corner_level(char c)
{
	return c == '#' ? 15 : c == ':' ? 10 : c == '.' ? 5 : 0;
}

void UIDrawInit(void)
{
	for (int i = 0; i < 256; i++)
		to_linear[i] = lrintf(powf(i / 255.f, state.output_gamma) * 255.f);

	memset(atlas, 0, sizeof atlas);

	for (unsigned c = 0; c < 256; c++) {
		unsigned gx = (c % 16) * GLYPH_W;
		unsigned gy = (c / 16) * GLYPH_H;

		for (unsigned y = 0; y < GLYPH_H; y++) {
			uint8_t bits = c ? console_font_8x16[c * GLYPH_H + y] : 0xFF;
			for (unsigned x = 0; x < GLYPH_W; x++)
				if (bits & (0x80 >> x))
					atlas_set(gx + x, gy + y);
		}
	}

	for (int i = 1; i < ICON_COUNT; i++) {
		int ix, iy;
		AtlasIcon(i, &ix, &iy);
		for (unsigned y = 0; y < ICON_SIZE; y++)
			for (unsigned x = 0; x < ICON_SIZE; x++)
				if (ui_icons[i][y][x] == '#')
					atlas_set(ix + x, iy + y);
	}
	for (unsigned y = 0; y < CORNER_SIZE; y++)
		for (unsigned x = 0; x < CORNER_SIZE; x++)
			atlas_put(x, CORNER_Y + y, corner_level(ui_corner[y][x]));

	DCStoreRange(atlas, sizeof atlas);

	GX_InitTexObj(&texobj, atlas, ATLAS_W, ATLAS_H, GX_TF_I4, GX_CLAMP, GX_CLAMP, GX_FALSE);
	GX_InitTexObjLOD(&texobj, GX_NEAR, GX_NEAR, 0., 0., 0., GX_FALSE, GX_FALSE, GX_ANISO_1);
	/* As emgba's font: a texture-cache region in the upper TMEM. */
	GX_InitTexCacheRegion(&texregion, GX_FALSE, 0xC0000, GX_TEXCACHE_128K, 0x00000, GX_TEXCACHE_NONE);
}

int UIScreenWidth(void)  { return viewport.w; }
int UIScreenHeight(void) { return viewport.h; }
/* As wide as the 2x font is on a 4:3 picture: 16 pixels, narrower when
 * the picture is 16:9 (the TV widens every pixel). */
int UICharWidth(void)
{
	return MenuCellWidth(viewport.w, viewport.h, screen.w, screen.h, UICharHeight());
}
int UICharHeight(void)   { return GLYPH_H * (viewport.h >= 400 ? 2 : 1); }

/* CPU-written frames: the XFB (YCbCr 4:2:2 words) and its size. */
static uint32_t *cpu_xfb;
static int cpu_words, cpu_lines;

static void cpu_rect(int x, int y, int w, int h, uint32_t rgba)
{
	unsigned a = rgba & 0xFF;
	if (!a)
		return;
	uint32_t c = ColourEncode(rgba >> 24, (rgba >> 16) & 0xFF, (rgba >> 8) & 0xFF);
	/* Whole pixel pairs. */
	int x0 = x / 2, x1 = (x + w + 1) / 2;
	if (x0 < 0) x0 = 0;
	if (x1 > cpu_words) x1 = cpu_words;
	if (y < 0) { h += y; y = 0; }
	if (y + h > cpu_lines) h = cpu_lines - y;
	for (int j = 0; j < h; j++) {
		uint32_t *line = cpu_xfb + (y + j) * cpu_words;
		if (a == 255) {
			for (int i = x0; i < x1; i++)
				line[i] = c;
			continue;
		}
		for (int i = x0; i < x1; i++) {
			uint32_t o = line[i], n = 0;
			if (o == c)
				continue; /* black bars under the menu shade */
			for (int sh = 0; sh < 32; sh += 8) {
				int ob = (o >> sh) & 0xFF, cb = (c >> sh) & 0xFF;
				n |= (uint32_t)(ob + (cb - ob) * (int)a / 255) << sh;
			}
			line[i] = n;
		}
	}
}

static void cpu_pixel(uint8_t *line, int px, uint8_t yv, uint8_t cb, uint8_t cr)
{
	uint8_t *word = line + (px / 2) * 4;
	word[(px & 1) * 2] = yv;
	word[1] = cb;
	word[3] = cr;
}

static void cpu_icon(int x, int y, int w, int h, uint32_t rgba, int icon)
{
	uint32_t c = ColourEncode(rgba >> 24, (rgba >> 16) & 0xFF, (rgba >> 8) & 0xFF);
	for (int py = 0; py < h; py++) {
		int ly = y + py;
		if (ly < 0 || ly >= cpu_lines)
			continue;
		const char *row = ui_icons[icon][py * ICON_SIZE / h];
		uint8_t *line = (uint8_t *)(cpu_xfb + ly * cpu_words);
		for (int px = 0; px < w; px++)
			if (row[px * ICON_SIZE / w] == '#' && x + px >= 0 && x + px < cpu_words * 2)
				cpu_pixel(line, x + px, c >> 24, (c >> 16) & 0xFF, c & 0xFF);
	}
}

/* Each set bit paints a run of pixels. The string shares a colour and
 * column boundaries, so no divisions are needed in the pixel loop. */
static void cpu_glyph(int x, int y, uint32_t c, uint8_t ch, const int *edge, int sy)
{
	uint8_t yv = c >> 24, cb = (c >> 16) & 0xFF, cr = c & 0xFF;
	for (int gy = 0; gy < GLYPH_H * sy; gy++) {
		int ly = y + gy;
		if (ly < 0 || ly >= cpu_lines)
			continue;
		uint8_t bits = console_font_8x16[ch * GLYPH_H + gy / sy];
		if (!bits)
			continue;
		uint8_t *line = (uint8_t *)(cpu_xfb + ly * cpu_words);
		for (int gx = 0; gx < GLYPH_W; gx++) {
			if (!(bits & (0x80 >> gx)))
				continue;
			int first = x + edge[gx], end = x + edge[gx + 1];
			if (first < 0) first = 0;
			if (end > cpu_words * 2) end = cpu_words * 2;
			for (int px = first; px < end; px++)
				cpu_pixel(line, px, yv, cb, cr);
		}
	}
}

void UIDrawBegin(void)
{
	Mtx44 projection;
	Mtx identity;

	scale_y = viewport.h >= 400 ? 2 : 1;
	quads = 0;

	if (FrontendCPUFrameActive()) {
		cpu_xfb = FrontendCPUFrame();
		cpu_words = rmode.fbWidth / 2;
		cpu_lines = rmode.xfbHeight;
		return;
	}
	cpu_xfb = NULL;

	FrontendOverlayBegin();

	guOrtho(projection, 0, viewport.h, 0, viewport.w, 0., 1.);
	guMtxIdentity(identity);

	/* Only state that emgba's own lists also set, so theirs still hold after this. */
	GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
	GX_SetAlphaCompare(GX_GREATER, 0, GX_AOP_AND, GX_GREATER, 0);
	GX_SetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
	/* GX_SetZCompLoc writes the whole PE control register from libogc's
	 * shadow, pixel format included, and while this list is recorded the
	 * shadow still holds the Y8 format of the prescale passes that ran just
	 * before (FrontendDrawEnd sets RGB8 only later, outside the lists). So
	 * the list would switch the EFB to Y8 under the whole frame, and its
	 * display copy came out green and magenta on hardware (Dolphin ignores
	 * it). Set the format first so the register written is RGB8's. */
	GX_SetPixelFmt(GX_PF_RGB8_Z24, GX_ZC_LINEAR);
	GX_SetZCompLoc(GX_FALSE);

	GX_SetNumChans(1);
	GX_SetNumTexGens(1);
	GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
	GX_SetNumIndStages(0);
	GX_SetNumTevStages(1);

	GX_SetTevSwapModeTable(GX_TEV_SWAP0, GX_CH_RED, GX_CH_GREEN, GX_CH_BLUE, GX_CH_ALPHA);

	GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
	/* Colour from the vertex; the texture is coverage (alpha) only, so
	 * anti-aliased corner edges aren't darkened twice. */
	GX_SetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_RASC);
	GX_SetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_TEXA, GX_CA_RASA, GX_CA_ZERO);
	GX_SetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevDirect(GX_TEVSTAGE0);

	GX_ClearVtxDesc();
	GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
	GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
	GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XY, GX_S16, 0);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_S16, 0);

	GX_LoadProjectionMtx(projection, GX_ORTHOGRAPHIC);
	GX_LoadPosMtxImm(identity, GX_PNMTX2);
	GX_SetCurrentMtx(GX_PNMTX2);

	GX_LoadTexObjPreloaded(&texobj, &texregion, GX_TEXMAP0);
}

void UIDrawEnd(void)
{
	if (cpu_xfb) {
		cpu_xfb = NULL;
		return;
	}
	FrontendOverlayEnd();
}

/* A quad textured from atlas texels (s0,t0)-(s1,t1); s1 < s0 mirrors. */
static void quad_tex(int x, int y, int w, int h, uint32_t rgba, int s0, int t0, int s1, int t1)
{
	if (quads >= MAX_QUADS)
		return;
	quads++;
	rgba = linear(rgba);

	GX_Begin(GX_QUADS, GX_VTXFMT0, 4);

	GX_Position2s16(x, y);
	GX_Color1u32(rgba);
	GX_TexCoord2s16(s0, t0);

	GX_Position2s16(x + w, y);
	GX_Color1u32(rgba);
	GX_TexCoord2s16(s1, t0);

	GX_Position2s16(x + w, y + h);
	GX_Color1u32(rgba);
	GX_TexCoord2s16(s1, t1);

	GX_Position2s16(x, y + h);
	GX_Color1u32(rgba);
	GX_TexCoord2s16(s0, t1);
}

void UIDrawCover(int x, int y, int w, int h, void *pixels)
{
	if (cpu_xfb || !pixels)
		return;
	GXTexObj cover;
	GX_InitTexObj(&cover, pixels, 128, 128, GX_TF_RGB565, GX_CLAMP, GX_CLAMP, GX_FALSE);
	GX_InitTexObjLOD(&cover, GX_LINEAR, GX_LINEAR, 0, 0, 0, GX_FALSE, GX_FALSE, GX_ANISO_1);
	GX_LoadTexObj(&cover, GX_TEXMAP0);
	GX_SetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_TEXC);
	quad_tex(x, y, w, h, 0xFFFFFFFF, 0, 0, 128, 128);
	GX_SetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_RASC);
	GX_LoadTexObjPreloaded(&texobj, &texregion, GX_TEXMAP0);
}

static void quad(int x, int y, int w, int h, uint32_t rgba, unsigned glyph, int tw, int th)
{
	int s = (glyph % 16) * GLYPH_W, t = (glyph / 16) * GLYPH_H;
	quad_tex(x, y, w, h, rgba, s, t, s + tw, t + th);
}

void UIDrawRect(int x, int y, int w, int h, uint32_t rgba)
{
	/* Glyph 0 is solid; sample its centre so no edge texel bleeds in. */
	if (w > 0 && h > 0) {
		if (cpu_xfb)
			cpu_rect(x, y, w, h, rgba);
		else
			quad(x, y, w, h, rgba, 0, 0, 0);
	}
}

/* Glyphs gw pixels wide, sy lines per font row. */
static int draw_text(int x, int y, uint32_t rgba, const char *text, int max_chars, int gw, int sy)
{
	int x0 = x;
	int cw = gw, ch = GLYPH_H * sy;
	uint32_t colour = 0;
	int edge[GLYPH_W + 1];
	if (cpu_xfb) {
		colour = ColourEncode(rgba >> 24, (rgba >> 16) & 0xFF, (rgba >> 8) & 0xFF);
		/* Invert floor(pixel * GLYPH_W / gw), including partial cells. */
		for (int i = 0; i <= GLYPH_W; i++)
			edge[i] = (i * gw + GLYPH_W - 1) / GLYPH_W;
	}

	for (int n = 0; *text && (max_chars <= 0 || n < max_chars); text++, n++) {
		uint8_t c = *text;
		if (c != ' ' && c != 0) {
			if (cpu_xfb)
				cpu_glyph(x, y, colour, c, edge, sy);
			else
				quad(x, y, cw, ch, rgba, c, GLYPH_W, GLYPH_H);
		}
		x += cw;
	}

	return x - x0;
}

int UIDrawText(int x, int y, uint32_t rgba, const char *text, int max_chars)
{
	return draw_text(x, y, rgba, text, max_chars, UICharWidth(), scale_y);
}

int UIDrawTextScaled(int x, int y, uint32_t rgba, const char *text, int max_chars, int sx, int sy)
{
	return draw_text(x, y, rgba, text, max_chars, sx * UICharWidth() / 2, sy);
}

int UIDrawTextSmall(int x, int y, uint32_t rgba, const char *text, int max_chars)
{
	return draw_text(x, y, rgba, text, max_chars, UISmallCharWidth(), scale_y);
}

int UISmallCharWidth(void) { return UICharWidth() / 2; }

void UIDrawShade(uint32_t rgba)
{
	UIDrawRect(0, 0, UIScreenWidth(), UIScreenHeight(), rgba);
}

void UIDrawBackdrop(int x, int y, int w, int h, uint32_t rgba)
{
	/* Only GX has translucent corners. The CPU panel completely covers
	 * its rectangle, so blend just the four exposed strips of the XFB. */
	if (!cpu_xfb || w <= 0 || h <= 0) {
		UIDrawShade(rgba);
		return;
	}
	int width = UIScreenWidth(), height = UIScreenHeight();
	UIDrawRect(0, 0, width, y, rgba);
	UIDrawRect(0, y, x, h, rgba);
	UIDrawRect(x + w, y, width - x - w, h, rgba);
	UIDrawRect(0, y + h, width, height - y - h, rgba);
}

void UIDrawIcon(int x, int y, int icon, uint32_t rgba)
{
	if (icon <= ICON_NONE || icon >= ICON_COUNT)
		return;
	int w = UICharWidth(), h = UICharHeight();
	if (cpu_xfb) {
		cpu_icon(x, y, w, h, rgba, icon);
		return;
	}
	int s, t;
	AtlasIcon(icon, &s, &t);
	quad_tex(x, y, w, h, rgba, s, t, s + ICON_SIZE, t + ICON_SIZE);
}

/* One corner rx wide, r tall at (x, y); flip_x/flip_y mirror the
 * top-left one. */
static void corner(int x, int y, int rx, int r, uint32_t rgba, bool flip_x, bool flip_y)
{
	if (cpu_xfb) {
		cpu_rect(x, y, rx, r, rgba);
		return;
	}
	int s0 = 0, s1 = CORNER_SIZE, t0 = CORNER_Y, t1 = CORNER_Y + CORNER_SIZE;
	if (flip_x) { int tmp = s0; s0 = s1; s1 = tmp; }
	if (flip_y) { int tmp = t0; t0 = t1; t1 = tmp; }
	quad_tex(x, y, rx, r, rgba, s0, t0, s1, t1);
}

static void rounded(int x, int y, int w, int h, int r, uint32_t rgba)
{
	if (r * 2 > h) r = h / 2;
	/* Round on screen: as much narrower as the cells are. */
	int rx = r * UICharWidth() / 16;
	if (rx * 2 > w) rx = w / 2;
	if (r <= 0 || rx <= 0) {
		UIDrawRect(x, y, w, h, rgba);
		return;
	}
	corner(x, y, rx, r, rgba, false, false);
	corner(x + w - rx, y, rx, r, rgba, true, false);
	corner(x, y + h - r, rx, r, rgba, false, true);
	corner(x + w - rx, y + h - r, rx, r, rgba, true, true);
	UIDrawRect(x + rx, y, w - 2 * rx, r, rgba);
	UIDrawRect(x, y + r, w, h - 2 * r, rgba);
	UIDrawRect(x + rx, y + h - r, w - 2 * rx, r, rgba);
}

void UIDrawPanel(int x, int y, int w, int h, int radius, uint32_t fill, uint32_t edge)
{
	if (w <= 0 || h <= 0)
		return;
	if (edge & 0xFF) {
		rounded(x, y, w, h, radius, edge);
		x += 2; y += 2; w -= 4; h -= 4;
		radius = radius > 2 ? radius - 2 : 0;
	}
	rounded(x, y, w, h, radius, fill);
}

unsigned UIDrawQuadsUsed(void)
{
	return quads;
}
