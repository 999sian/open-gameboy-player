/*-------------------------------------------------------------

 vi_rice.h -- libogc-rice VI timing and register setup on top of libogc2

 Copyright (C) 2004 - 2026
   Michael Wiedenbauer (shagkur)
   Dave Murphy (WinterMute)
   Extrems' Corner.org

 Redistribution and use in source and binary forms, with or without modification,
 are permitted provided that the following conditions are met:

  1. Redistributions of source code must retain the above copyright notice,
     this list of conditions and the following disclaimer.
  2. Redistributions in binary form must reproduce the above copyright notice,
     this list of conditions and the following disclaimer in the documentation and/or
     other materials provided with the distribution.
  3. The name of the author may not be used to endorse or promote products derived
     from this software without specific prior written permission.

 THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR IMPLIED
 WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY
 AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE AUTHOR BE
 LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE,
 EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

 Modified for SameBoy GC: the timing table, mode selection and register
 arithmetic of libogc-rice's video.c and the SI poll tables of its si.c, cut
 down to an overlay for libogc2's VIDEO_* layer (see vi_rice.c), plus timing
 records 48-67 derived by tools/vi_custom_timings.py.

-------------------------------------------------------------*/

#ifndef SBGC_VI_RICE_H
#define SBGC_VI_RICE_H

#include <stdbool.h>
#include <stdint.h>
#include <ogc/gx_struct.h>

/*
 * libogc-rice's mode word is VIR_TVMODE(fmt, flags) = fmt << 4 | flags. This
 * is not libogc2's VI_TVMODE (fmt << 2 | scan, where VI_NON_INTERLACE is 1),
 * so everything here carries a VIR_ prefix.
 */
#define VIR_CLOCK_54MHZ   (1 << 0) /* clock2x: 54 MHz VI clock */
#define VIR_ENHANCED      (1 << 1) /* 31 kHz family (480p, 960i, HD 540-line) */
#define VIR_NON_INTERLACE (1 << 2)
#define VIR_STEREO        (1 << 3) /* size2x: twice the samples per line */

#define VIR_TVMODE(fmt, flags) (((fmt) << 4) | (flags))

enum {
	VIR_NTSC,
	VIR_PAL,
	VIR_MPAL,
	VIR_DEBUG,
	VIR_DEBUG_PAL, /* "ntsc-50" */
	VIR_EURGB60,   /* "pal-60" */
	VIR_CUSTOM,    /* NTSC-like, retimed to the Game Boy's 59.7275 Hz */
	VIR_MCUSTOM,   /* the same, keeping NTSC's line rate within 0.25 % */
	VIR_HD60,
	VIR_HD50,
	VIR_HD48,
	VIR_HDCUSTOM,  /* HD60 retimed to 59.7275 Hz; no interlaced modes */
	VIR_FORMATS
};

/* True if (fmt, flags) has a timing record. */
bool VIRiceSupported(uint32_t fmt, uint32_t flags);

/* True if libogc2's own VIDEO_Configure can set (fmt, flags) up, so no
 * overlay is needed: NTSC/PAL/MPAL/ntsc-50/pal-60 in 480i, 240p or 480p. */
bool VIRiceNative(uint32_t fmt, uint32_t flags);

/* The libogc2 mode (VI_TVMODE(tv, scan)) used as the base for an overlay. */
uint32_t VIRiceBaseTvMode(uint32_t fmt, uint32_t flags);

/*
 * Sets up (fmt, flags) for rm, which must be filled in as for VIDEO_Configure
 * except viTVMode. Calls libogc2's VIDEO_Configure with a base mode and
 * records the libogc-rice registers that replace its timing. They are written
 * from VIRiceRetrace, right after libogc2 flushes its own. Returns false (and
 * does nothing) if there is no timing record.
 */
bool VIRiceConfigure(const GXRModeObj *rm, uint32_t fmt, uint32_t flags);

/* Stops overriding libogc2; call before a libogc2 VIDEO_Configure. */
void VIRiceDisable(void);
bool VIRiceActive(void);

/* VIDEO_SetBlack for the active mode (also tells libogc2). */
void VIRiceSetBlack(bool black);

/* Recomputes the overlay's registers after VIDEO_SetAdjustingValues. */
void VIRiceUpdate(void);

/* libogc-rice VIDEO_GetRetraceRate / VIDEO_GetNextField for (fmt, flags). */
float VIRiceRetraceRate(uint32_t fmt, uint32_t flags, uint32_t xfbMode);
uint32_t VIRiceGetNextField(void);

/* Field length changes, for the display lock (vi_lock.h). SetTrimming allows
 * them (moving the picture up a line to make room) and returns whether the
 * mode can: only the modes this file sets up. SetTrim, called just before
 * VIRiceRetrace, makes the field then beginning that many lines (-1 to 1)
 * longer than the mode's. LineTicks is a line's length, 0 if it can't. */
bool VIRiceSetTrimming(bool on);
void VIRiceSetTrim(int lines);
uint32_t VIRiceLineTicks(uint32_t ticks_per_second);

/* Call from the VI post-retrace callback, which runs right after libogc2 has
 * flushed its registers and refreshed the SI poll position. */
void VIRiceRetrace(void);

#endif /* SBGC_VI_RICE_H */
