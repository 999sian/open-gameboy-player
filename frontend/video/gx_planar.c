/* 
 * Copyright (c) 2015-2025, Extrems' Corner.org
 * 
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Modified for Open GameBoy Player: pictures wider than the EFB, and Scale3x.
 */

#include <malloc.h>
#include <gccore.h>
#include "gx.h"
#include "state.h"
#include "util.h"

static uint16_t indtexdata[][4 * 4] ATTRIBUTE_ALIGN(32) = {
	{
		0x7E7E, 0x817E, 0x7E7E, 0x817E,
		0x7E81, 0x8181, 0x7E81, 0x8181,
		0x7E7E, 0x817E, 0x7E7E, 0x817E,
		0x7E81, 0x8181, 0x7E81, 0x8181,
	}, {
		0x7E80, 0x807E, 0x7E80, 0x807E,
		0x8081, 0x8180, 0x8081, 0x8180,
		0x7E80, 0x807E, 0x7E80, 0x807E,
		0x8081, 0x8180, 0x8081, 0x8180,
	}, {
		0x807E, 0x8180, 0x807E, 0x8180,
		0x7E80, 0x8081, 0x7E80, 0x8081,
		0x807E, 0x8180, 0x807E, 0x8180,
		0x7E80, 0x8081, 0x7E80, 0x8081,
	}
};

static float indtexmtx[][2][3] = {
	{
		{ +.5, +.0, +.0 },
		{ +.0, +.5, +.0 }
	}, {
		{ +.0, +.0, +.0 },
		{ +.0, +.5, +.0 }
	}, {
		{ +.5, +.0, +.0 },
		{ +.0, +.0, +.0 }
	}
};

static GXTexObj indtexobj[3];

/*
 * Scale3x: for each of the nine output pixels in a source pixel, the source
 * pixels to look at, as offsets of 2 around 0x80 (S high, T low; the matrix
 * halves them). Four entries a side, because GX_REPEAT needs a power of two:
 * the middle output pixel samples between the second and third, which are equal.
 */
#define OFFSET(s, t) ((0x80 + 2 * (s)) << 8 | (0x80 + 2 * (t)))
static uint16_t scale3xdata[3][4 * 4] ATTRIBUTE_ALIGN(32) = {
	{ /* The neighbour that may replace the pixel. */
		OFFSET( 0, -1), OFFSET(0, -1), OFFSET(0, -1), OFFSET( 0, -1),
		OFFSET(-1,  0), OFFSET(0,  0), OFFSET(0,  0), OFFSET(+1,  0),
		OFFSET(-1,  0), OFFSET(0,  0), OFFSET(0,  0), OFFSET(+1,  0),
		OFFSET( 0, +1), OFFSET(0, +1), OFFSET(0, +1), OFFSET( 0, +1),
	}, { /* The neighbour it has to match. */
		OFFSET(-1,  0), OFFSET(-1,  0), OFFSET(-1,  0), OFFSET(+1,  0),
		OFFSET( 0, -1), OFFSET( 0,  0), OFFSET( 0,  0), OFFSET( 0, -1),
		OFFSET( 0, -1), OFFSET( 0,  0), OFFSET( 0,  0), OFFSET( 0, -1),
		OFFSET(-1,  0), OFFSET(-1,  0), OFFSET(-1,  0), OFFSET(+1,  0),
	}, { /* Or this one, for the pixels in the middle of a side. */
		OFFSET( 0,  0), OFFSET(+1,  0), OFFSET(+1,  0), OFFSET( 0,  0),
		OFFSET( 0, +1), OFFSET( 0,  0), OFFSET( 0,  0), OFFSET( 0, +1),
		OFFSET( 0, +1), OFFSET( 0,  0), OFFSET( 0,  0), OFFSET( 0, +1),
		OFFSET( 0,  0), OFFSET(+1,  0), OFFSET(+1,  0), OFFSET( 0,  0),
	}
};
static GXTexObj scale3xobj[3];

static void GXPlanarCopyChannel(GXTexObj texobj, rect_t dst_rect, rect_t src_rect, uint8_t channel, int strip)
{
	void *ptr;
	uint16_t width, height;
	uint8_t format, wrap_s, wrap_t, mipmap;

	GX_GetTexObjAll(&texobj, &ptr, &width, &height, &format, &wrap_s, &wrap_t, &mipmap);
	uint16_t copy_w = MIN((width << mipmap) - strip, GX_STRIP_WIDTH);

	if (channel == GX_CH_RED) {
		GX_SetScissor(strip, 0, copy_w, height << mipmap);
		GX_SetScissorBoxOffset(strip, 0);
		GX_ClearBoundingBox();

		GX_Begin(GX_QUADS, GX_VTXFMT0, 4);

		GX_Position2s16(dst_rect.x, dst_rect.y);
		GX_TexCoord2s16(src_rect.x, src_rect.y);

		GX_Position2s16(dst_rect.x + dst_rect.w, dst_rect.y);
		GX_TexCoord2s16(src_rect.x + src_rect.w, src_rect.y);

		GX_Position2s16(dst_rect.x + dst_rect.w, dst_rect.y + dst_rect.h);
		GX_TexCoord2s16(src_rect.x + src_rect.w, src_rect.y + src_rect.h);

		GX_Position2s16(dst_rect.x, dst_rect.y + dst_rect.h);
		GX_TexCoord2s16(src_rect.x, src_rect.y + src_rect.h);
	}

	GX_SetTexCopySrc(0, 0, copy_w, height << mipmap);
	/* The full width sets the stride; an 8-bit texture has 32-byte tiles of
	 * 8x4, so a strip starts strip / 8 tiles in. */
	GX_SetTexCopyDst(width, height, GX_CTF_R8 + channel, mipmap);

	GX_CopyTex((uint8_t *)ptr + strip / 8 * 32, channel == GX_CH_BLUE ? GX_TRUE : GX_FALSE);
}

/* Draws the picture and copies its three planes, a strip at a time. */
static void GXPlanarCopy(gx_surface_t *dst, gx_surface_t *src)
{
	for (int strip = 0; strip == 0 || strip < dst->rect.w; strip += GX_STRIP_WIDTH)
		for (int ch = GX_CH_RED; ch <= GX_CH_BLUE; ch++)
			GXPlanarCopyChannel(dst->obj[ch], dst->rect, src->rect, ch, strip);
}

void GXPlanarApply(gx_surface_t *dst, gx_surface_t *src)
{
	Mtx44 projection;
	guOrtho(projection, 0., 1024., 0., 1024., 0., 1.);

	GX_SetBlendMode(GX_BM_NONE, GX_BL_ZERO, GX_BL_ZERO, GX_LO_CLEAR);
	GX_SetAlphaCompare(GX_GREATER, 0, GX_AOP_AND, GX_GREATER, 0);
	GX_SetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
	GX_SetZCompLoc(GX_FALSE);

	GX_SetNumChans(0);
	GX_SetNumTexGens(1);
	GX_SetNumIndStages(0);
	GX_SetNumTevStages(1);

	GX_SetTevSwapModeTable(GX_TEV_SWAP0, GX_CH_BLUE, GX_CH_GREEN, GX_CH_RED, GX_CH_ALPHA);

	GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
	GX_SetTevColorIn(GX_TEVSTAGE0, GX_CC_TEXC, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO);
	GX_SetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevKAlphaSel(GX_TEVSTAGE0, GX_TEV_KASEL_1);
	GX_SetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_KONST, GX_CA_ZERO);
	GX_SetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_COMP_BGR24_GT, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevDirect(GX_TEVSTAGE0);

	GX_ClearVtxDesc();
	GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
	GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XY, GX_S16, 0);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_S16, 0);

	GX_LoadProjectionMtx(projection, GX_ORTHOGRAPHIC);
	GX_SetCurrentMtx(GX_PNMTX0);
	GX_SetViewport(0., 0., 1024., 1024., 0., 1.);

	GX_SetFieldMask(GX_TRUE, GX_TRUE);
	GX_SetFieldMode(GX_FALSE, GX_FALSE);

	GX_SetPixelFmt(GX_PF_RGB8_Z24, GX_ZC_LINEAR);
	GX_SetCopyFilter(GX_FALSE, NULL, GX_FALSE, NULL);

	if (src->dirty) GX_PreloadEntireTexture(&src->obj[0], &src->region[0]);
	GX_LoadTexObjPreloaded(&src->obj[0], &src->region[0], GX_TEXMAP0);

	GXPlanarCopy(dst, src);

	dst->dirty = true; src->dirty = false;
}

void GXPlanarApplyBlend(gx_surface_t *dst, gx_surface_t *src)
{
	uint8_t alpha[3] = {
		state.filter_weight[0] * 255. + .5,
		state.filter_weight[1] * 255. + .5,
		state.filter_weight[2] * 255. + .5
	};

	Mtx44 projection;
	guOrtho(projection, 0., 1024., 0., 1024., 0., 1.);

	GX_SetBlendMode(GX_BM_NONE, GX_BL_ZERO, GX_BL_ZERO, GX_LO_CLEAR);
	GX_SetAlphaCompare(GX_GREATER, 0, GX_AOP_AND, GX_GREATER, 0);
	GX_SetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
	GX_SetZCompLoc(GX_FALSE);

	GX_SetNumChans(0);
	GX_SetNumTexGens(1);
	GX_SetNumIndStages(0);
	GX_SetNumTevStages(2);

	GX_SetTevSwapModeTable(GX_TEV_SWAP0, GX_CH_BLUE, GX_CH_GREEN, GX_CH_RED, GX_CH_ALPHA);

	GX_SetTevKColor(GX_KCOLOR0, (GXColor){alpha[0], alpha[1], alpha[2]});

	GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
	GX_SetTevColorIn(GX_TEVSTAGE0, GX_CC_TEXC, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO);
	GX_SetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevKAlphaSel(GX_TEVSTAGE0, GX_TEV_KASEL_1);
	GX_SetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_KONST, GX_CA_ZERO);
	GX_SetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_COMP_BGR24_GT, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevDirect(GX_TEVSTAGE0);

	GX_SetTevOrder(GX_TEVSTAGE1, GX_TEXCOORD0, GX_TEXMAP1, GX_COLOR_NULL);
	GX_SetTevKColorSel(GX_TEVSTAGE1, GX_TEV_KCSEL_K0);
	GX_SetTevColorIn(GX_TEVSTAGE1, GX_CC_TEXC, GX_CC_CPREV, GX_CC_KONST, GX_CC_ZERO);
	GX_SetTevColorOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevKAlphaSel(GX_TEVSTAGE1, GX_TEV_KASEL_1);
	GX_SetTevAlphaIn(GX_TEVSTAGE1, GX_CA_ZERO, GX_CA_ZERO, GX_CA_KONST, GX_CA_APREV);
	GX_SetTevAlphaOp(GX_TEVSTAGE1, GX_TEV_COMP_BGR24_GT, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevDirect(GX_TEVSTAGE1);

	GX_ClearVtxDesc();
	GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
	GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XY, GX_S16, 0);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_S16, 0);

	GX_LoadProjectionMtx(projection, GX_ORTHOGRAPHIC);
	GX_SetCurrentMtx(GX_PNMTX0);
	GX_SetViewport(0., 0., 1024., 1024., 0., 1.);

	GX_SetFieldMask(GX_TRUE, GX_TRUE);
	GX_SetFieldMode(GX_FALSE, GX_FALSE);

	GX_SetPixelFmt(GX_PF_RGB8_Z24, GX_ZC_LINEAR);
	GX_SetCopyFilter(GX_FALSE, NULL, GX_FALSE, NULL);

	if (src->dirty) {
		src->shadow = (src->shadow - 1 + src->shadows) % src->shadows;
		GX_PreloadEntireTexture(&src->obj[0], &src->region[src->shadow]);
	}
	GX_LoadTexObjPreloaded(&src->obj[0], &src->region[(src->shadow + 0) % src->shadows], GX_TEXMAP0);
	GX_LoadTexObjPreloaded(&src->obj[0], &src->region[(src->shadow + 1) % src->shadows], GX_TEXMAP1);

	GXPlanarCopy(dst, src);

	dst->dirty = true; src->dirty = false;
}

void GXPlanarApplyDeflicker(gx_surface_t *dst, gx_surface_t *src)
{
	uint8_t alpha[3] = {
		state.filter_weight[0] * 255. + .5,
		state.filter_weight[1] * 255. + .5,
		state.filter_weight[2] * 255. + .5
	};

	Mtx44 projection;
	guOrtho(projection, 0., 1024., 0., 1024., 0., 1.);

	GX_SetBlendMode(GX_BM_NONE, GX_BL_ZERO, GX_BL_ZERO, GX_LO_CLEAR);
	GX_SetAlphaCompare(GX_GREATER, 0, GX_AOP_AND, GX_GREATER, 0);
	GX_SetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
	GX_SetZCompLoc(GX_FALSE);

	GX_SetNumChans(0);
	GX_SetNumTexGens(1);
	GX_SetNumIndStages(0);
	GX_SetNumTevStages(3);

	GX_SetTevSwapModeTable(GX_TEV_SWAP0, GX_CH_BLUE, GX_CH_GREEN, GX_CH_RED, GX_CH_ALPHA);

	GX_SetTevKColor(GX_KCOLOR0, (GXColor){alpha[0] + 1, alpha[1] + 1, alpha[2] + 1});

	GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
	GX_SetTevColorIn(GX_TEVSTAGE0, GX_CC_TEXC, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO);
	GX_SetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevKAlphaSel(GX_TEVSTAGE0, GX_TEV_KASEL_1);
	GX_SetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_KONST, GX_CA_ZERO);
	GX_SetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_COMP_BGR24_GT, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevDirect(GX_TEVSTAGE0);

	GX_SetTevOrder(GX_TEVSTAGE1, GX_TEXCOORD0, GX_TEXMAP2, GX_COLOR_NULL);
	GX_SetTevKColorSel(GX_TEVSTAGE1, GX_TEV_KCSEL_K0);
	GX_SetTevColorIn(GX_TEVSTAGE1, GX_CC_TEXC, GX_CC_CPREV, GX_CC_KONST, GX_CC_ONE);
	GX_SetTevColorOp(GX_TEVSTAGE1, GX_TEV_COMP_BGR24_EQ, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVREG0);
	GX_SetTevAlphaIn(GX_TEVSTAGE1, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_APREV);
	GX_SetTevAlphaOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevDirect(GX_TEVSTAGE1);

	GX_SetTevOrder(GX_TEVSTAGE2, GX_TEXCOORD0, GX_TEXMAP1, GX_COLOR_NULL);
	GX_SetTevColorIn(GX_TEVSTAGE2, GX_CC_TEXC, GX_CC_CPREV, GX_CC_C0, GX_CC_ZERO);
	GX_SetTevColorOp(GX_TEVSTAGE2, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevKAlphaSel(GX_TEVSTAGE2, GX_TEV_KASEL_1);
	GX_SetTevAlphaIn(GX_TEVSTAGE2, GX_CA_ZERO, GX_CA_ZERO, GX_CA_KONST, GX_CA_APREV);
	GX_SetTevAlphaOp(GX_TEVSTAGE2, GX_TEV_COMP_BGR24_GT, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevDirect(GX_TEVSTAGE2);

	GX_ClearVtxDesc();
	GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
	GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XY, GX_S16, 0);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_S16, 0);

	GX_LoadProjectionMtx(projection, GX_ORTHOGRAPHIC);
	GX_SetCurrentMtx(GX_PNMTX0);
	GX_SetViewport(0., 0., 1024., 1024., 0., 1.);

	GX_SetFieldMask(GX_TRUE, GX_TRUE);
	GX_SetFieldMode(GX_FALSE, GX_FALSE);

	GX_SetPixelFmt(GX_PF_RGB8_Z24, GX_ZC_LINEAR);
	GX_SetCopyFilter(GX_FALSE, NULL, GX_FALSE, NULL);

	if (src->dirty) {
		src->shadow = (src->shadow - 1 + src->shadows) % src->shadows;
		GX_PreloadEntireTexture(&src->obj[0], &src->region[src->shadow]);
	}
	GX_LoadTexObjPreloaded(&src->obj[0], &src->region[(src->shadow + 0) % src->shadows], GX_TEXMAP0);
	GX_LoadTexObjPreloaded(&src->obj[0], &src->region[(src->shadow + 1) % src->shadows], GX_TEXMAP1);
	GX_LoadTexObjPreloaded(&src->obj[0], &src->region[(src->shadow + 2) % src->shadows], GX_TEXMAP2);

	GXPlanarCopy(dst, src);

	dst->dirty = true; src->dirty = false;
}

void GXPlanarApplyScale2xEx(gx_surface_t *dst, gx_surface_t *src, gx_surface_t *yuv)
{
	Mtx44 projection;
	guOrtho(projection, 0., 1024., 0., 1024., 0., 1.);

	GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
	GX_SetAlphaCompare(GX_GREATER, 0, GX_AOP_AND, GX_GREATER, 0);
	GX_SetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
	GX_SetZCompLoc(GX_FALSE);

	GX_SetNumChans(0);
	GX_SetNumTexGens(6);
	GX_SetNumIndStages(1);
	GX_SetNumTevStages(12);

	GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
	GX_SetTexCoordGen2(GX_TEXCOORD1, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY, GX_FALSE, GX_DTTMTX2);
	GX_SetTexCoordGen2(GX_TEXCOORD2, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY, GX_FALSE, GX_DTTMTX8);
	GX_SetTexCoordGen2(GX_TEXCOORD3, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY, GX_FALSE, GX_DTTMTX4);
	GX_SetTexCoordGen2(GX_TEXCOORD4, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY, GX_FALSE, GX_DTTMTX6);
	GX_SetTexCoordGen(GX_TEXCOORD5, GX_TG_MTX2x4, GX_TG_TEX0, GX_TEXMTX0);

	GX_SetIndTexOrder(GX_INDTEXSTAGE0, GX_TEXCOORD5, GX_TEXMAP5);
	GX_SetIndTexMatrix(GX_ITM_1, indtexmtx[1], 0);
	GX_SetIndTexMatrix(GX_ITM_2, indtexmtx[2], 0);

	GX_SetTevSwapModeTable(GX_TEV_SWAP0, GX_CH_BLUE, GX_CH_GREEN, GX_CH_RED, GX_CH_ALPHA);

	GX_SetTevKColor(GX_KCOLOR0, (GXColor){13, 13, 23});
	GX_SetTevKColor(GX_KCOLOR1, (GXColor){26, 26, 46});

	GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD1, GX_TEXMAP1, GX_COLOR_NULL);
	GX_SetTevKColorSel(GX_TEVSTAGE0, GX_TEV_KCSEL_K0);
	GX_SetTevColorIn(GX_TEVSTAGE0, GX_CC_TEXC, GX_CC_ZERO, GX_CC_ZERO, GX_CC_KONST);
	GX_SetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);
	GX_SetTevDirect(GX_TEVSTAGE0);

	GX_SetTevOrder(GX_TEVSTAGE1, GX_TEXCOORD2, GX_TEXMAP1, GX_COLOR_NULL);
	GX_SetTevColorIn(GX_TEVSTAGE1, GX_CC_TEXC, GX_CC_ZERO, GX_CC_ZERO, GX_CC_CPREV);
	GX_SetTevColorOp(GX_TEVSTAGE1, GX_TEV_SUB, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);
	GX_SetTevDirect(GX_TEVSTAGE1);

	GX_SetTevOrder(GX_TEVSTAGE2, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR_NULL);
	GX_SetTevKColorSel(GX_TEVSTAGE2, GX_TEV_KCSEL_K1);
	GX_SetTevColorIn(GX_TEVSTAGE2, GX_CC_CPREV, GX_CC_KONST, GX_CC_ONE, GX_CC_ZERO);
	GX_SetTevColorOp(GX_TEVSTAGE2, GX_TEV_COMP_RGB8_GT, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVREG0);
	GX_SetTevDirect(GX_TEVSTAGE2);

	GX_SetTevOrder(GX_TEVSTAGE3, GX_TEXCOORD3, GX_TEXMAP1, GX_COLOR_NULL);
	GX_SetTevKColorSel(GX_TEVSTAGE3, GX_TEV_KCSEL_K0);
	GX_SetTevColorIn(GX_TEVSTAGE3, GX_CC_TEXC, GX_CC_ZERO, GX_CC_ZERO, GX_CC_KONST);
	GX_SetTevColorOp(GX_TEVSTAGE3, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);
	GX_SetTevDirect(GX_TEVSTAGE3);

	GX_SetTevOrder(GX_TEVSTAGE4, GX_TEXCOORD4, GX_TEXMAP1, GX_COLOR_NULL);
	GX_SetTevColorIn(GX_TEVSTAGE4, GX_CC_TEXC, GX_CC_ZERO, GX_CC_ZERO, GX_CC_CPREV);
	GX_SetTevColorOp(GX_TEVSTAGE4, GX_TEV_SUB, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);
	GX_SetTevDirect(GX_TEVSTAGE4);

	GX_SetTevOrder(GX_TEVSTAGE5, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR_NULL);
	GX_SetTevKColorSel(GX_TEVSTAGE5, GX_TEV_KCSEL_K1);
	GX_SetTevColorIn(GX_TEVSTAGE5, GX_CC_CPREV, GX_CC_KONST, GX_CC_C0, GX_CC_ZERO);
	GX_SetTevColorOp(GX_TEVSTAGE5, GX_TEV_COMP_RGB8_GT, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVREG0);
	GX_SetTevDirect(GX_TEVSTAGE5);

	GX_SetTevOrder(GX_TEVSTAGE6, GX_TEXCOORD0, GX_TEXMAP1, GX_COLOR_NULL);
	GX_SetTevKColorSel(GX_TEVSTAGE6, GX_TEV_KCSEL_K0);
	GX_SetTevColorIn(GX_TEVSTAGE6, GX_CC_TEXC, GX_CC_ZERO, GX_CC_ZERO, GX_CC_KONST);
	GX_SetTevColorOp(GX_TEVSTAGE6, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);
	GX_SetTevIndWarp(GX_TEVSTAGE6, GX_INDTEXSTAGE0, GX_TRUE, GX_FALSE, GX_ITM_1);

	GX_SetTevOrder(GX_TEVSTAGE7, GX_TEXCOORD0, GX_TEXMAP1, GX_COLOR_NULL);
	GX_SetTevColorIn(GX_TEVSTAGE7, GX_CC_TEXC, GX_CC_ZERO, GX_CC_ZERO, GX_CC_CPREV);
	GX_SetTevColorOp(GX_TEVSTAGE7, GX_TEV_SUB, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);
	GX_SetTevIndWarp(GX_TEVSTAGE7, GX_INDTEXSTAGE0, GX_TRUE, GX_FALSE, GX_ITM_2);

	GX_SetTevOrder(GX_TEVSTAGE8, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR_NULL);
	GX_SetTevKColorSel(GX_TEVSTAGE8, GX_TEV_KCSEL_K1);
	GX_SetTevColorIn(GX_TEVSTAGE8, GX_CC_CPREV, GX_CC_KONST, GX_CC_ONE, GX_CC_ZERO);
	GX_SetTevColorOp(GX_TEVSTAGE8, GX_TEV_COMP_RGB8_GT, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevDirect(GX_TEVSTAGE8);

	GX_SetTevOrder(GX_TEVSTAGE9, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR_NULL);
	GX_SetTevColorIn(GX_TEVSTAGE9, GX_CC_CPREV, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO);
	GX_SetTevColorOp(GX_TEVSTAGE9, GX_TEV_COMP_BGR24_EQ, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevKAlphaSel(GX_TEVSTAGE9, GX_TEV_KASEL_1);
	GX_SetTevAlphaIn(GX_TEVSTAGE9, GX_CA_ZERO, GX_CA_ZERO, GX_CA_KONST, GX_CA_ZERO);
	GX_SetTevAlphaOp(GX_TEVSTAGE9, GX_TEV_COMP_BGR24_EQ, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevDirect(GX_TEVSTAGE9);

	GX_SetTevOrder(GX_TEVSTAGE10, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
	GX_SetTevColorIn(GX_TEVSTAGE10, GX_CC_C0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_TEXC);
	GX_SetTevColorOp(GX_TEVSTAGE10, GX_TEV_COMP_BGR24_GT, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevAlphaIn(GX_TEVSTAGE10, GX_CA_ZERO, GX_CA_ZERO, GX_CA_APREV, GX_CA_ZERO);
	GX_SetTevAlphaOp(GX_TEVSTAGE10, GX_TEV_COMP_BGR24_GT, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevIndWarp(GX_TEVSTAGE10, GX_INDTEXSTAGE0, GX_TRUE, GX_FALSE, GX_ITM_1);

	GX_SetTevOrder(GX_TEVSTAGE11, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
	GX_SetTevColorIn(GX_TEVSTAGE11, GX_CC_TEXC, GX_CC_ZERO, GX_CC_ZERO, GX_CC_CPREV);
	GX_SetTevColorOp(GX_TEVSTAGE11, GX_TEV_ADD, GX_TB_ZERO, GX_CS_DIVIDE_2, GX_TRUE, GX_TEVPREV);
	GX_SetTevAlphaIn(GX_TEVSTAGE11, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_APREV);
	GX_SetTevAlphaOp(GX_TEVSTAGE11, GX_TEV_ADD, GX_TB_ZERO, GX_CS_DIVIDE_2, GX_TRUE, GX_TEVPREV);
	GX_SetTevIndWarp(GX_TEVSTAGE11, GX_INDTEXSTAGE0, GX_TRUE, GX_FALSE, GX_ITM_2);

	GX_ClearVtxDesc();
	GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
	GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XY, GX_S16, 0);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_S16, 0);

	GX_LoadProjectionMtx(projection, GX_ORTHOGRAPHIC);
	GX_SetCurrentMtx(GX_PNMTX0);
	GX_SetViewport(0., 0., 1024., 1024., 0., 1.);

	GX_SetFieldMask(GX_TRUE, GX_TRUE);
	GX_SetFieldMode(GX_FALSE, GX_FALSE);

	GX_SetPixelFmt(GX_PF_RGB8_Z24, GX_ZC_LINEAR);
	GX_SetCopyFilter(GX_FALSE, NULL, GX_FALSE, NULL);

	if (src->dirty) GX_PreloadEntireTexture(&src->obj[0], &src->region[0]);
	if (yuv->dirty) GX_PreloadEntireTexture(&yuv->obj[0], &yuv->region[0]);
	GX_LoadTexObjPreloaded(&src->obj[0], &src->region[0], GX_TEXMAP0);
	GX_LoadTexObjPreloaded(&yuv->obj[0], &yuv->region[0], GX_TEXMAP1);

	GX_LoadTexObj(&indtexobj[0], GX_TEXMAP5);

	GXPlanarCopy(dst, src);

	dst->dirty = true; src->dirty = false; yuv->dirty = false;
}

void GXPlanarApplyScale2x(gx_surface_t *dst, gx_surface_t *src, bool blend)
{
	Mtx44 projection;
	guOrtho(projection, 0., 1024., 0., 1024., 0., 1.);

	GX_SetBlendMode(GX_BM_NONE, GX_BL_ZERO, GX_BL_ZERO, GX_LO_CLEAR);
	GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
	GX_SetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
	GX_SetZCompLoc(GX_FALSE);

	GX_SetNumChans(0);
	GX_SetNumTexGens(6);
	GX_SetNumIndStages(1);
	GX_SetNumTevStages(7);

	GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
	GX_SetTexCoordGen2(GX_TEXCOORD1, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY, GX_FALSE, GX_DTTMTX2);
	GX_SetTexCoordGen2(GX_TEXCOORD2, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY, GX_FALSE, GX_DTTMTX8);
	GX_SetTexCoordGen2(GX_TEXCOORD3, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY, GX_FALSE, GX_DTTMTX4);
	GX_SetTexCoordGen2(GX_TEXCOORD4, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY, GX_FALSE, GX_DTTMTX6);
	GX_SetTexCoordGen(GX_TEXCOORD5, GX_TG_MTX2x4, GX_TG_TEX0, GX_TEXMTX0);

	GX_SetIndTexOrder(GX_INDTEXSTAGE0, GX_TEXCOORD5, GX_TEXMAP5);
	GX_SetIndTexMatrix(GX_ITM_1, indtexmtx[1], 0);
	GX_SetIndTexMatrix(GX_ITM_2, indtexmtx[2], 0);

	GX_SetTevSwapModeTable(GX_TEV_SWAP0, GX_CH_BLUE, GX_CH_GREEN, GX_CH_RED, GX_CH_ALPHA);

	GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD1, GX_TEXMAP0, GX_COLOR_NULL);
	GX_SetTevColorIn(GX_TEVSTAGE0, GX_CC_TEXC, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO);
	GX_SetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevDirect(GX_TEVSTAGE0);

	GX_SetTevOrder(GX_TEVSTAGE1, GX_TEXCOORD2, GX_TEXMAP0, GX_COLOR_NULL);
	GX_SetTevColorIn(GX_TEVSTAGE1, GX_CC_CPREV, GX_CC_TEXC, GX_CC_ZERO, GX_CC_ZERO);
	GX_SetTevColorOp(GX_TEVSTAGE1, GX_TEV_COMP_BGR24_EQ, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevKAlphaSel(GX_TEVSTAGE1, GX_TEV_KASEL_1);
	GX_SetTevAlphaIn(GX_TEVSTAGE1, GX_CA_ZERO, GX_CA_ZERO, GX_CA_KONST, GX_CA_ZERO);
	GX_SetTevAlphaOp(GX_TEVSTAGE1, GX_TEV_COMP_BGR24_EQ, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevDirect(GX_TEVSTAGE1);

	GX_SetTevOrder(GX_TEVSTAGE2, GX_TEXCOORD3, GX_TEXMAP0, GX_COLOR_NULL);
	GX_SetTevColorIn(GX_TEVSTAGE2, GX_CC_TEXC, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO);
	GX_SetTevColorOp(GX_TEVSTAGE2, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevDirect(GX_TEVSTAGE2);

	GX_SetTevOrder(GX_TEVSTAGE3, GX_TEXCOORD4, GX_TEXMAP0, GX_COLOR_NULL);
	GX_SetTevColorIn(GX_TEVSTAGE3, GX_CC_CPREV, GX_CC_TEXC, GX_CC_ZERO, GX_CC_ZERO);
	GX_SetTevColorOp(GX_TEVSTAGE3, GX_TEV_COMP_BGR24_EQ, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevKAlphaSel(GX_TEVSTAGE3, GX_TEV_KASEL_1);
	GX_SetTevAlphaIn(GX_TEVSTAGE3, GX_CA_ZERO, GX_CA_ZERO, GX_CA_KONST, GX_CA_APREV);
	GX_SetTevAlphaOp(GX_TEVSTAGE3, GX_TEV_COMP_BGR24_EQ, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevDirect(GX_TEVSTAGE3);

	GX_SetTevOrder(GX_TEVSTAGE4, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
	GX_SetTevColorIn(GX_TEVSTAGE4, GX_CC_TEXC, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO);
	GX_SetTevColorOp(GX_TEVSTAGE4, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevAlphaIn(GX_TEVSTAGE4, GX_CA_APREV, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO);
	GX_SetTevAlphaOp(GX_TEVSTAGE4, GX_TEV_SUB, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);
	GX_SetTevIndWarp(GX_TEVSTAGE4, GX_INDTEXSTAGE0, GX_TRUE, GX_FALSE, GX_ITM_1);

	GX_SetTevOrder(GX_TEVSTAGE5, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
	GX_SetTevColorIn(GX_TEVSTAGE5, GX_CC_CPREV, GX_CC_TEXC, GX_CC_CPREV, GX_CC_ZERO);
	GX_SetTevColorOp(GX_TEVSTAGE5, GX_TEV_COMP_BGR24_EQ, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevKAlphaSel(GX_TEVSTAGE5, GX_TEV_KASEL_1);
	GX_SetTevAlphaIn(GX_TEVSTAGE5, GX_CA_ZERO, GX_CA_ZERO, GX_CA_KONST, GX_CA_APREV);
	GX_SetTevAlphaOp(GX_TEVSTAGE5, GX_TEV_COMP_BGR24_EQ, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevIndWarp(GX_TEVSTAGE5, GX_INDTEXSTAGE0, GX_TRUE, GX_FALSE, GX_ITM_2);

	if (blend) {
		GX_SetTevOrder(GX_TEVSTAGE6, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
		GX_SetTevColorIn(GX_TEVSTAGE6, GX_CC_TEXC, GX_CC_CPREV, GX_CC_APREV, GX_CC_TEXC);
		GX_SetTevColorOp(GX_TEVSTAGE6, GX_TEV_ADD, GX_TB_ZERO, GX_CS_DIVIDE_2, GX_TRUE, GX_TEVPREV);
		GX_SetTevDirect(GX_TEVSTAGE6);
	} else {
		GX_SetTevOrder(GX_TEVSTAGE6, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
		GX_SetTevColorIn(GX_TEVSTAGE6, GX_CC_TEXC, GX_CC_CPREV, GX_CC_APREV, GX_CC_ZERO);
		GX_SetTevColorOp(GX_TEVSTAGE6, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
		GX_SetTevDirect(GX_TEVSTAGE6);
	}

	GX_ClearVtxDesc();
	GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
	GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XY, GX_S16, 0);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_S16, 0);

	GX_LoadProjectionMtx(projection, GX_ORTHOGRAPHIC);
	GX_SetCurrentMtx(GX_PNMTX0);
	GX_SetViewport(0., 0., 1024., 1024., 0., 1.);

	GX_SetFieldMask(GX_TRUE, GX_TRUE);
	GX_SetFieldMode(GX_FALSE, GX_FALSE);

	GX_SetPixelFmt(GX_PF_RGB8_Z24, GX_ZC_LINEAR);
	GX_SetCopyFilter(GX_FALSE, NULL, GX_FALSE, NULL);

	if (src->dirty) GX_PreloadEntireTexture(&src->obj[0], &src->region[0]);
	GX_LoadTexObjPreloaded(&src->obj[0], &src->region[0], GX_TEXMAP0);

	GX_LoadTexObj(&indtexobj[0], GX_TEXMAP5);

	GXPlanarCopy(dst, src);

	dst->dirty = true; src->dirty = false;
}

void GXPlanarApplyEagle2x(gx_surface_t *dst, gx_surface_t *src)
{
	Mtx44 projection;
	guOrtho(projection, 0., 1024., 0., 1024., 0., 1.);

	GX_SetBlendMode(GX_BM_NONE, GX_BL_ZERO, GX_BL_ZERO, GX_LO_CLEAR);
	GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
	GX_SetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
	GX_SetZCompLoc(GX_FALSE);

	GX_SetNumChans(0);
	GX_SetNumTexGens(2);
	GX_SetNumIndStages(3);
	GX_SetNumTevStages(4);

	GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
	GX_SetTexCoordGen(GX_TEXCOORD1, GX_TG_MTX2x4, GX_TG_TEX0, GX_TEXMTX0);

	GX_SetIndTexOrder(GX_INDTEXSTAGE0, GX_TEXCOORD1, GX_TEXMAP5);
	GX_SetIndTexOrder(GX_INDTEXSTAGE1, GX_TEXCOORD1, GX_TEXMAP6);
	GX_SetIndTexOrder(GX_INDTEXSTAGE2, GX_TEXCOORD1, GX_TEXMAP7);
	GX_SetIndTexMatrix(GX_ITM_0, indtexmtx[0], 0);

	GX_SetTevSwapModeTable(GX_TEV_SWAP0, GX_CH_BLUE, GX_CH_GREEN, GX_CH_RED, GX_CH_ALPHA);

	GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
	GX_SetTevColorIn(GX_TEVSTAGE0, GX_CC_TEXC, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO);
	GX_SetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevIndWarp(GX_TEVSTAGE0, GX_INDTEXSTAGE1, GX_TRUE, GX_FALSE, GX_ITM_0);

	GX_SetTevOrder(GX_TEVSTAGE1, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
	GX_SetTevColorIn(GX_TEVSTAGE1, GX_CC_CPREV, GX_CC_TEXC, GX_CC_CPREV, GX_CC_ZERO);
	GX_SetTevColorOp(GX_TEVSTAGE1, GX_TEV_COMP_BGR24_EQ, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevKAlphaSel(GX_TEVSTAGE1, GX_TEV_KASEL_1);
	GX_SetTevAlphaIn(GX_TEVSTAGE1, GX_CA_ZERO, GX_CA_ZERO, GX_CA_KONST, GX_CA_ZERO);
	GX_SetTevAlphaOp(GX_TEVSTAGE1, GX_TEV_COMP_BGR24_EQ, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevIndWarp(GX_TEVSTAGE1, GX_INDTEXSTAGE2, GX_TRUE, GX_FALSE, GX_ITM_0);

	GX_SetTevOrder(GX_TEVSTAGE2, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
	GX_SetTevColorIn(GX_TEVSTAGE2, GX_CC_CPREV, GX_CC_TEXC, GX_CC_CPREV, GX_CC_ZERO);
	GX_SetTevColorOp(GX_TEVSTAGE2, GX_TEV_COMP_BGR24_EQ, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevAlphaIn(GX_TEVSTAGE2, GX_CA_ZERO, GX_CA_ZERO, GX_CA_APREV, GX_CA_ZERO);
	GX_SetTevAlphaOp(GX_TEVSTAGE2, GX_TEV_COMP_BGR24_EQ, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevIndWarp(GX_TEVSTAGE2, GX_INDTEXSTAGE0, GX_TRUE, GX_FALSE, GX_ITM_0);

	GX_SetTevOrder(GX_TEVSTAGE3, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
	GX_SetTevColorIn(GX_TEVSTAGE3, GX_CC_TEXC, GX_CC_CPREV, GX_CC_APREV, GX_CC_ZERO);
	GX_SetTevColorOp(GX_TEVSTAGE3, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevDirect(GX_TEVSTAGE3);

	GX_ClearVtxDesc();
	GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
	GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XY, GX_S16, 0);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_S16, 0);

	GX_LoadProjectionMtx(projection, GX_ORTHOGRAPHIC);
	GX_SetCurrentMtx(GX_PNMTX0);
	GX_SetViewport(0., 0., 1024., 1024., 0., 1.);

	GX_SetFieldMask(GX_TRUE, GX_TRUE);
	GX_SetFieldMode(GX_FALSE, GX_FALSE);

	GX_SetPixelFmt(GX_PF_RGB8_Z24, GX_ZC_LINEAR);
	GX_SetCopyFilter(GX_FALSE, NULL, GX_FALSE, NULL);

	if (src->dirty) GX_PreloadEntireTexture(&src->obj[0], &src->region[0]);
	GX_LoadTexObjPreloaded(&src->obj[0], &src->region[0], GX_TEXMAP0);

	GX_LoadTexObj(&indtexobj[0], GX_TEXMAP5);
	GX_LoadTexObj(&indtexobj[1], GX_TEXMAP6);
	GX_LoadTexObj(&indtexobj[2], GX_TEXMAP7);

	GXPlanarCopy(dst, src);

	dst->dirty = true; src->dirty = false;
}

void GXPlanarApplyScan2x(gx_surface_t *dst, gx_surface_t *src, bool field)
{
	Mtx44 projection;
	guOrtho(projection, 0., 1024., 0., 1024., 0., 1.);

	GX_SetBlendMode(GX_BM_NONE, GX_BL_ZERO, GX_BL_ZERO, GX_LO_CLEAR);
	GX_SetAlphaCompare(GX_GREATER, 0, GX_AOP_AND, GX_GREATER, 0);
	GX_SetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
	GX_SetZCompLoc(GX_FALSE);

	GX_SetNumChans(0);
	GX_SetNumTexGens(1);
	GX_SetNumIndStages(0);
	GX_SetNumTevStages(1);

	GX_SetTevSwapModeTable(GX_TEV_SWAP0, GX_CH_BLUE, GX_CH_GREEN, GX_CH_RED, GX_CH_ALPHA);

	GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
	GX_SetTevColorIn(GX_TEVSTAGE0, GX_CC_TEXC, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO);
	GX_SetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevKAlphaSel(GX_TEVSTAGE0, GX_TEV_KASEL_1);
	GX_SetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_KONST, GX_CA_ZERO);
	GX_SetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_COMP_BGR24_GT, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevDirect(GX_TEVSTAGE0);

	GX_ClearVtxDesc();
	GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
	GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XY, GX_S16, 0);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_S16, 0);

	GX_LoadProjectionMtx(projection, GX_ORTHOGRAPHIC);
	GX_SetCurrentMtx(GX_PNMTX0);
	GX_SetViewport(0., 0., 1024., 1024., 0., 1.);

	GX_SetFieldMask(field, !field);
	GX_SetFieldMode(GX_FALSE, GX_FALSE);

	GX_SetPixelFmt(GX_PF_RGB8_Z24, GX_ZC_LINEAR);
	GX_SetCopyFilter(GX_FALSE, NULL, GX_FALSE, NULL);

	if (src->dirty) GX_PreloadEntireTexture(&src->obj[0], &src->region[0]);
	GX_LoadTexObjPreloaded(&src->obj[0], &src->region[0], GX_TEXMAP0);

	GXPlanarCopy(dst, src);

	dst->dirty = true; src->dirty = false;
}

/*
 * Scale3x. Around a source pixel E, with its neighbours
 *
 *	A B C
 *	D E F
 *	G H I
 *
 * nothing changes unless B != H and D != F. Then a corner output pixel takes
 * its two sides' colour if they match (D == B for the top left), and one in
 * the middle of a side takes that side's colour N if N matches a side next to
 * it (P1 or P2) and E differs from the corner on the other side (Q1 = N + P2,
 * Q2 = N + P1): the top takes B if D == B and E != C, or B == F and E != A.
 *
 * The corners use the same test: P1 is their other side and P2 is E, which
 * makes Q1 = N, and where E == N or N == P2 both choices are one colour.
 */
void GXPlanarApplyScale3x(gx_surface_t *dst, gx_surface_t *src)
{
	Mtx44 projection;
	guOrtho(projection, 0., 1024., 0., 1024., 0., 1.);

	GX_SetBlendMode(GX_BM_NONE, GX_BL_ZERO, GX_BL_ZERO, GX_LO_CLEAR);
	GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
	GX_SetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
	GX_SetZCompLoc(GX_FALSE);

	GX_SetNumChans(0);
	GX_SetNumTexGens(6);
	GX_SetNumIndStages(3);
	GX_SetNumTevStages(12);

	GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
	GX_SetTexCoordGen2(GX_TEXCOORD1, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY, GX_FALSE, GX_DTTMTX2);
	GX_SetTexCoordGen2(GX_TEXCOORD2, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY, GX_FALSE, GX_DTTMTX8);
	GX_SetTexCoordGen2(GX_TEXCOORD3, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY, GX_FALSE, GX_DTTMTX4);
	GX_SetTexCoordGen2(GX_TEXCOORD4, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY, GX_FALSE, GX_DTTMTX6);
	GX_SetTexCoordGen(GX_TEXCOORD5, GX_TG_MTX2x4, GX_TG_TEX0, GX_TEXMTX1);

	for (int i = 0; i < 3; i++)
		GX_SetIndTexOrder(GX_INDTEXSTAGE0 + i, GX_TEXCOORD5, GX_TEXMAP5 + i);
	GX_SetIndTexMatrix(GX_ITM_0, indtexmtx[0], 0);

	GX_SetTevSwapModeTable(GX_TEV_SWAP0, GX_CH_BLUE, GX_CH_GREEN, GX_CH_RED, GX_CH_ALPHA);

	/* C0 = E, C1 = N. */
	GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
	GX_SetTevColorIn(GX_TEVSTAGE0, GX_CC_TEXC, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO);
	GX_SetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVREG0);
	GX_SetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_APREV);
	GX_SetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevDirect(GX_TEVSTAGE0);

	GX_SetTevOrder(GX_TEVSTAGE1, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
	GX_SetTevColorIn(GX_TEVSTAGE1, GX_CC_TEXC, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO);
	GX_SetTevColorOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVREG1);
	GX_SetTevAlphaIn(GX_TEVSTAGE1, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_APREV);
	GX_SetTevAlphaOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevIndWarp(GX_TEVSTAGE1, GX_INDTEXSTAGE0, GX_TRUE, GX_FALSE, GX_ITM_0);

	/* A0 = N == P1. */
	GX_SetTevOrder(GX_TEVSTAGE2, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
	GX_SetTevColorIn(GX_TEVSTAGE2, GX_CC_C1, GX_CC_TEXC, GX_CC_ZERO, GX_CC_ZERO);
	GX_SetTevColorOp(GX_TEVSTAGE2, GX_TEV_COMP_BGR24_EQ, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevKAlphaSel(GX_TEVSTAGE2, GX_TEV_KASEL_1);
	GX_SetTevAlphaIn(GX_TEVSTAGE2, GX_CA_ZERO, GX_CA_ZERO, GX_CA_KONST, GX_CA_ZERO);
	GX_SetTevAlphaOp(GX_TEVSTAGE2, GX_TEV_COMP_BGR24_EQ, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVREG0);
	GX_SetTevIndWarp(GX_TEVSTAGE2, GX_INDTEXSTAGE1, GX_TRUE, GX_FALSE, GX_ITM_0);

	/* A1 = E == Q2: N's offset on top of the last stage's coordinate. */
	GX_SetTevOrder(GX_TEVSTAGE3, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
	GX_SetTevColorIn(GX_TEVSTAGE3, GX_CC_C0, GX_CC_TEXC, GX_CC_ZERO, GX_CC_ZERO);
	GX_SetTevColorOp(GX_TEVSTAGE3, GX_TEV_COMP_BGR24_EQ, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevKAlphaSel(GX_TEVSTAGE3, GX_TEV_KASEL_1);
	GX_SetTevAlphaIn(GX_TEVSTAGE3, GX_CA_ZERO, GX_CA_ZERO, GX_CA_KONST, GX_CA_ZERO);
	GX_SetTevAlphaOp(GX_TEVSTAGE3, GX_TEV_COMP_BGR24_EQ, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVREG1);
	GX_SetTevIndirect(GX_TEVSTAGE3, GX_INDTEXSTAGE0, GX_ITF_8, GX_ITB_STU, GX_ITM_0, GX_ITW_0, GX_ITW_0, GX_TRUE, GX_FALSE, GX_ITBA_OFF);

	/* A2 = N == P2, then APREV = E == Q1. */
	GX_SetTevOrder(GX_TEVSTAGE4, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
	GX_SetTevColorIn(GX_TEVSTAGE4, GX_CC_C1, GX_CC_TEXC, GX_CC_ZERO, GX_CC_ZERO);
	GX_SetTevColorOp(GX_TEVSTAGE4, GX_TEV_COMP_BGR24_EQ, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevKAlphaSel(GX_TEVSTAGE4, GX_TEV_KASEL_1);
	GX_SetTevAlphaIn(GX_TEVSTAGE4, GX_CA_ZERO, GX_CA_ZERO, GX_CA_KONST, GX_CA_ZERO);
	GX_SetTevAlphaOp(GX_TEVSTAGE4, GX_TEV_COMP_BGR24_EQ, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVREG2);
	GX_SetTevIndWarp(GX_TEVSTAGE4, GX_INDTEXSTAGE2, GX_TRUE, GX_FALSE, GX_ITM_0);

	GX_SetTevOrder(GX_TEVSTAGE5, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
	GX_SetTevColorIn(GX_TEVSTAGE5, GX_CC_C0, GX_CC_TEXC, GX_CC_ZERO, GX_CC_ZERO);
	GX_SetTevColorOp(GX_TEVSTAGE5, GX_TEV_COMP_BGR24_EQ, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevKAlphaSel(GX_TEVSTAGE5, GX_TEV_KASEL_1);
	GX_SetTevAlphaIn(GX_TEVSTAGE5, GX_CA_ZERO, GX_CA_ZERO, GX_CA_KONST, GX_CA_ZERO);
	GX_SetTevAlphaOp(GX_TEVSTAGE5, GX_TEV_COMP_BGR24_EQ, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevIndirect(GX_TEVSTAGE5, GX_INDTEXSTAGE0, GX_ITF_8, GX_ITB_STU, GX_ITM_0, GX_ITW_0, GX_ITW_0, GX_TRUE, GX_FALSE, GX_ITBA_OFF);

	/* A0 = N == P1 && E != Q1; APREV = D == F. */
	GX_SetTevOrder(GX_TEVSTAGE6, GX_TEXCOORD3, GX_TEXMAP0, GX_COLOR_NULL);
	GX_SetTevColorIn(GX_TEVSTAGE6, GX_CC_TEXC, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO);
	GX_SetTevColorOp(GX_TEVSTAGE6, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevAlphaIn(GX_TEVSTAGE6, GX_CA_APREV, GX_CA_ZERO, GX_CA_ZERO, GX_CA_A0);
	GX_SetTevAlphaOp(GX_TEVSTAGE6, GX_TEV_SUB, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVREG0);
	GX_SetTevDirect(GX_TEVSTAGE6);

	GX_SetTevOrder(GX_TEVSTAGE7, GX_TEXCOORD4, GX_TEXMAP0, GX_COLOR_NULL);
	GX_SetTevColorIn(GX_TEVSTAGE7, GX_CC_CPREV, GX_CC_TEXC, GX_CC_ZERO, GX_CC_ZERO);
	GX_SetTevColorOp(GX_TEVSTAGE7, GX_TEV_COMP_BGR24_EQ, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevKAlphaSel(GX_TEVSTAGE7, GX_TEV_KASEL_1);
	GX_SetTevAlphaIn(GX_TEVSTAGE7, GX_CA_ZERO, GX_CA_ZERO, GX_CA_KONST, GX_CA_ZERO);
	GX_SetTevAlphaOp(GX_TEVSTAGE7, GX_TEV_COMP_BGR24_EQ, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevDirect(GX_TEVSTAGE7);

	/* A2 = N == P2 && E != Q2; APREV = D == F || B == H. */
	GX_SetTevOrder(GX_TEVSTAGE8, GX_TEXCOORD1, GX_TEXMAP0, GX_COLOR_NULL);
	GX_SetTevColorIn(GX_TEVSTAGE8, GX_CC_TEXC, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO);
	GX_SetTevColorOp(GX_TEVSTAGE8, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevAlphaIn(GX_TEVSTAGE8, GX_CA_A1, GX_CA_ZERO, GX_CA_ZERO, GX_CA_A2);
	GX_SetTevAlphaOp(GX_TEVSTAGE8, GX_TEV_SUB, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVREG2);
	GX_SetTevDirect(GX_TEVSTAGE8);

	GX_SetTevOrder(GX_TEVSTAGE9, GX_TEXCOORD2, GX_TEXMAP0, GX_COLOR_NULL);
	GX_SetTevColorIn(GX_TEVSTAGE9, GX_CC_CPREV, GX_CC_TEXC, GX_CC_ZERO, GX_CC_ZERO);
	GX_SetTevColorOp(GX_TEVSTAGE9, GX_TEV_COMP_BGR24_EQ, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevKAlphaSel(GX_TEVSTAGE9, GX_TEV_KASEL_1);
	GX_SetTevAlphaIn(GX_TEVSTAGE9, GX_CA_ZERO, GX_CA_ZERO, GX_CA_KONST, GX_CA_APREV);
	GX_SetTevAlphaOp(GX_TEVSTAGE9, GX_TEV_COMP_BGR24_EQ, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevDirect(GX_TEVSTAGE9);

	/* CPREV = that ? E : N; APREV = A0 || A2. Then N only where that holds. */
	GX_SetTevOrder(GX_TEVSTAGE10, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR_NULL);
	GX_SetTevColorIn(GX_TEVSTAGE10, GX_CC_C1, GX_CC_C0, GX_CC_APREV, GX_CC_ZERO);
	GX_SetTevColorOp(GX_TEVSTAGE10, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevAlphaIn(GX_TEVSTAGE10, GX_CA_A0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_A2);
	GX_SetTevAlphaOp(GX_TEVSTAGE10, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevDirect(GX_TEVSTAGE10);

	GX_SetTevOrder(GX_TEVSTAGE11, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR_NULL);
	GX_SetTevColorIn(GX_TEVSTAGE11, GX_CC_C0, GX_CC_CPREV, GX_CC_APREV, GX_CC_ZERO);
	GX_SetTevColorOp(GX_TEVSTAGE11, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevAlphaIn(GX_TEVSTAGE11, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_APREV);
	GX_SetTevAlphaOp(GX_TEVSTAGE11, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	GX_SetTevDirect(GX_TEVSTAGE11);

	GX_ClearVtxDesc();
	GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
	GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XY, GX_S16, 0);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_S16, 0);

	GX_LoadProjectionMtx(projection, GX_ORTHOGRAPHIC);
	GX_SetCurrentMtx(GX_PNMTX0);
	GX_SetViewport(0., 0., 1024., 1024., 0., 1.);

	GX_SetFieldMask(GX_TRUE, GX_TRUE);
	GX_SetFieldMode(GX_FALSE, GX_FALSE);

	GX_SetPixelFmt(GX_PF_RGB8_Z24, GX_ZC_LINEAR);
	GX_SetCopyFilter(GX_FALSE, NULL, GX_FALSE, NULL);

	if (src->dirty) GX_PreloadEntireTexture(&src->obj[0], &src->region[0]);
	GX_LoadTexObjPreloaded(&src->obj[0], &src->region[0], GX_TEXMAP0);

	for (int i = 0; i < 3; i++)
		GX_LoadTexObj(&scale3xobj[i], GX_TEXMAP5 + i);

	GXPlanarCopy(dst, src);

	dst->dirty = true; src->dirty = false;
}

void GXPlanarAllocState(void)
{
	GX_InitTexObj(&indtexobj[0], indtexdata[0], 2, 2, GX_TF_IA8, GX_REPEAT, GX_REPEAT, GX_FALSE);
	GX_InitTexObj(&indtexobj[1], indtexdata[1], 2, 2, GX_TF_IA8, GX_REPEAT, GX_REPEAT, GX_FALSE);
	GX_InitTexObj(&indtexobj[2], indtexdata[2], 2, 2, GX_TF_IA8, GX_REPEAT, GX_REPEAT, GX_FALSE);
	GX_InitTexObjFilterMode(&indtexobj[0], GX_NEAR, GX_NEAR);
	GX_InitTexObjFilterMode(&indtexobj[1], GX_NEAR, GX_NEAR);
	GX_InitTexObjFilterMode(&indtexobj[2], GX_NEAR, GX_NEAR);

	for (int i = 0; i < 3; i++) {
		GX_InitTexObj(&scale3xobj[i], scale3xdata[i], 4, 4, GX_TF_IA8, GX_REPEAT, GX_REPEAT, GX_FALSE);
		GX_InitTexObjFilterMode(&scale3xobj[i], GX_NEAR, GX_NEAR);
	}
}
