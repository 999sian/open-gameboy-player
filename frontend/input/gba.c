/* 
 * Copyright (c) 2015-2025, Extrems' Corner.org
 * 
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Modified for SameBoy GC: multiboots SameBoy GC's own GBA controller program
 * (gba/) instead of emgba's, reads the GBA's buttons from it each frame, and
 * lets go of the buttons of a wheel or N64 pad that was pulled out.
 * Moved from SameBoy GC into Open GameBoy Player's shared frontend.
 */

#include <string.h>
#include <gccore.h>
#include <ogc/machine/processor.h>
#include "gba.h"
#include "gba_controller_bin.h"
#include "link.h"
#include "input.h"
#include "state.h"

static lwpq_t queue = LWP_TQUEUE_NULL;
static lwp_t thread = LWP_THREAD_NULL;

/* Buttons of the GBA controller on each port (SBGC_LINK_KEY_*), written by
 * the SI thread, read by GBAKeys(). Zero when there's no controller. */
static volatile uint16_t gba_keys[SI_MAX_CHAN];

/* SI error bits of the last transfer (0 = it worked). */
static volatile uint32_t xfer_err;

static void transfer_cb(int32_t chan, uint32_t type)
{
	xfer_err = type;
	LWP_ThreadSignal(queue);
}

uint32_t GBAResetCommand(int32_t chan)
{
	uint32_t level;
	uint8_t outbuf[1] = {0xFF};
	uint8_t inbuf[3] = {0x00};

	_CPU_ISR_Disable(level);

	xfer_err = SI_ERROR_BUSY;
	if (SI_Transfer(chan, outbuf, 1, inbuf, 3, transfer_cb, 65))
		LWP_ThreadSleep(queue);

	_CPU_ISR_Restore(level);

	return inbuf[0] << 24 | inbuf[1] << 16 | inbuf[2] << 8;
}

uint32_t GBAStatusCommand(int32_t chan)
{
	uint32_t level;
	uint8_t outbuf[1] = {0x00};
	uint8_t inbuf[3] = {0x00};

	_CPU_ISR_Disable(level);

	xfer_err = SI_ERROR_BUSY;
	if (SI_Transfer(chan, outbuf, 1, inbuf, 3, transfer_cb, 65))
		LWP_ThreadSleep(queue);

	_CPU_ISR_Restore(level);

	return inbuf[0] << 24 | inbuf[1] << 16 | inbuf[2] << 8;
}

uint32_t GBAReadCommand(int32_t chan)
{
	uint32_t level;
	uint8_t outbuf[1] = {0x14};
	uint8_t inbuf[5] = {0x00};

	_CPU_ISR_Disable(level);

	xfer_err = SI_ERROR_BUSY;
	if (SI_Transfer(chan, outbuf, 1, inbuf, 5, transfer_cb, 65))
		LWP_ThreadSleep(queue);

	_CPU_ISR_Restore(level);

	return inbuf[3] << 24 | inbuf[2] << 16 | inbuf[1] << 8 | inbuf[0];
}

void GBAWriteCommand(int32_t chan, uint32_t val)
{
	uint32_t level;
	uint8_t outbuf[5] = {0x15, val, val >> 8, val >> 16, val >> 24};
	uint8_t inbuf[1] = {0x00};

	_CPU_ISR_Disable(level);

	xfer_err = SI_ERROR_BUSY;
	if (SI_Transfer(chan, outbuf, 5, inbuf, 1, transfer_cb, 65))
		LWP_ThreadSleep(queue);

	_CPU_ISR_Restore(level);
}

static uint32_t GBAChecksum(uint32_t crc, uint32_t val)
{
	crc ^= val;

	for (int bit = 0; bit < 32; bit++)
		crc = crc & 1 ? crc >> 1 ^ 0xA1C1 : crc >> 1;

	return crc;
}

static uint32_t GBAEncrypt(uint32_t addr, uint32_t val, uint32_t *key)
{
	*key = *key * bswap32('Kawa') + 1;
	val ^= *key;
	val ^= -addr;
	val ^= bswap32(' by ');
	return val;
}

static uint32_t GBAGetKey(uint32_t size)
{
	uint32_t key;
	key  = (size - 0x200) >> 3;
	key  = (key & 0x7F) | (key & 0x3F80) << 1 | (key & 0x4000) << 2 | 0x700000;
	key |= (key + (key >> 8) + (key >> 16)) << 24 | 0x80808080;

	if ((key & 0x200) == 0x200)
		return key ^ bswap32('sedo');
	else
		return key ^ bswap32('Kawa');
}

static uint32_t payload_word(uint32_t off)
{
	return off + 4 <= gba_controller_bin_size ? __lwbrx(gba_controller_bin, off) : 0;
}

/* Multiboots the controller program to a GBA whose BIOS is waiting for one.
 * Gives up at the first failed transfer; the next poll starts again. */
static void gba_upload(int32_t chan)
{
	uint32_t off, size = gba_controller_bin_size < 0x200 ? 0x200 : (gba_controller_bin_size + 7) & ~7;
	uint32_t crc = 0x15A0, key = bswap32('sedo'), val;

	key ^= GBAReadCommand(chan);
	if (xfer_err)
		return;
	GBAWriteCommand(chan, GBAGetKey(size));

	for (off = 0; off < 0xC0 && !xfer_err; off += 4) {
		val = payload_word(off);
		GBAWriteCommand(chan, val);
	}

	for (off = 0xC0; off < size && !xfer_err; off += 4) {
		val = payload_word(off);
		crc = GBAChecksum(crc, val);
		val = GBAEncrypt(0x02000000 + off, val, &key);
		GBAWriteCommand(chan, val);
	}

	if (xfer_err)
		return;

	crc |= size << 16;
	crc  = GBAEncrypt(0x02000000 + off, crc, &key);
	GBAWriteCommand(chan, crc);
	GBAReadCommand(chan);
}

/* Per port: frames the controller program has answered (for the
 * occasional player-number write), and failed transfers in a row. */
static unsigned gba_frames[SI_MAX_CHAN], gba_fails[SI_MAX_CHAN];

static void gba_forget(int32_t chan)
{
	gba_keys[chan] = 0;
	gba_frames[chan] = 0;
	gba_fails[chan] = 0;
}

/* A transfer failed. "No response" means the GBA has gone; anything else
 * (the channel busy with libogc's type check, a collision) is usually
 * gone by the next frame, so keep the last keys for a few frames rather
 * than letting a held button drop out. */
static void gba_failed(int32_t chan)
{
	if ((xfer_err & SI_ERROR_NO_RESPONSE) || ++gba_fails[chan] > 4)
		gba_forget(chan);
}

/* One poll of the GBA on chan: updates gba_keys[chan] if the controller
 * program is running there, otherwise multiboots the program if the GBA
 * is ready for it. A running controller costs a status and a read command
 * per frame: well under a millisecond of this thread's time, and none of
 * the main loop's. */
static void gba_poll(int32_t chan)
{
	uint32_t joystat = GBAStatusCommand(chan) >> 8 & 0xFF;

	if (xfer_err) {
		gba_failed(chan);
		return;
	}

	if ((joystat & SBGC_LINK_JOYSTAT_MASK) == SBGC_LINK_JOYSTAT_READY) {
		uint32_t trans = GBAReadCommand(chan);

		if (xfer_err) {
			gba_failed(chan);
		} else if (trans >> 16 == SBGC_LINK_MAGIC) {
			gba_keys[chan] = trans & SBGC_LINK_KEY_ALL;
			gba_fails[chan] = 0;

			if (gba_frames[chan]++ % 60 == 0)
				GBAWriteCommand(chan, SBGC_LINK_MAGIC << 16 | (chan + 1));
		} else {
			gba_forget(chan);
		}
		return;
	}

	/* Not our program: as emgba, reset the link and upload if the BIOS is
	 * waiting for a multiboot image (a GBA switched on with no cartridge,
	 * or holding Start + Select while it boots). */
	gba_forget(chan);
	GBAResetCommand(chan);
	joystat = GBAStatusCommand(chan) >> 8 & 0xFF;

	if (xfer_err == 0 && (joystat & SBGC_LINK_JOYSTAT_MASK) == SBGC_LINK_JOYSTAT_BIOS)
		gba_upload(chan);
}

static void *thread_func(void *arg)
{
	do {
		uint32_t type, reset = 0;

		for (int chan = 0; chan < SI_MAX_CHAN; chan++) {
			switch (type = SI_Probe(chan)) {
				case SI_GC_CONTROLLER:
				case SI_GC_WAVEBIRD:
					if (gc_controller.status[chan].err == PAD_ERR_NO_CONTROLLER) {
						gc_controller.status[chan].err  = PAD_ERR_NOT_READY;
						reset |= SI_CHAN_BIT(chan);
					}
					break;
				case SI_GC_STEERING:
					if (gc_steering.status[chan].err == SI_STEERING_ERR_NO_CONTROLLER)
						gc_steering.status[chan].err  = SI_ResetSteering(chan);
					break;
				case SI_N64_CONTROLLER:
					N64_ReadAsync(chan, &n64_controller.status[chan], NULL);
					break;
				case SI_GBA:
					gba_poll(chan);
					/* fall through */
				default:
					/* libogc reports "busy" while it re-checks the device
					 * type every 50-75 ms: keep polling a GBA through that. */
					if (type == SI_ERROR_BUSY && gba_frames[chan])
						gba_poll(chan);
					else if (type != SI_GBA)
						gba_forget(chan);
					/* What was pulled out holds nothing any more, but
					 * libogc2 leaves these two's last buttons there.
					 * (Busy and unknown: it can still be there.) */
					if (type != SI_ERROR_BUSY && type != SI_ERROR_UNKNOWN) {
						gc_steering.status[chan] = (SISteeringStatus){0};
						n64_controller.status[chan] = (N64Status){0};
					}
					gc_controller.status[chan].err = PAD_ERR_NO_CONTROLLER;
					gc_steering.status[chan].err = SI_STEERING_ERR_NO_CONTROLLER;
					n64_controller.status[chan].err = N64_ERR_NO_CONTROLLER;
					break;
			}
		}

		if (reset) PAD_Reset(reset);
		VIDEO_WaitVSync();
	} while (!state.quit);

	return NULL;
}

uint16_t GBAKeys(int32_t chan)
{
	return gba_keys[chan];
}

void GBAInit(void)
{
	LWP_InitQueue(&queue);

	/* Above the main thread, so a busy emulator doesn't starve controller
	 * polling; the thread spends nearly all its time asleep. */
	if (!LWP_CreateThread(&thread, thread_func, NULL, NULL, 0, LWP_PRIO_NORMAL + 8))
		LWP_DetachThread(thread);
}
