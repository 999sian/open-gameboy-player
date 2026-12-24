/*
 * libgbp: Game Boy Player bus constants.
 *
 * Every number the driver depends on is here, so details can be corrected in
 * one place once they are confirmed on hardware. Each is tagged with the
 * confidence given in the behavioural notes (gbi-notes/08-gbp-implementation.md,
 * which corrects 01-game-boy-player.md):
 *   [confirmed]    read from the reference program's behaviour
 *   [confirmed-hw] also measured on real hardware by a third party
 *   [likely]       strong inference
 *   [guess]        plausible, unverified; check on a real Game Boy Player
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#ifndef GBP_REGS_H
#define GBP_REGS_H

/* ---- Bus ---------------------------------------------------------------
 * The Game Boy Player sits on the Hi-Speed Port and is reached through the
 * ARAM DMA engine at addresses above internal ARAM: AR_GetInternalSize() +
 * offset, re-read on every access. [confirmed] Every transfer is a multiple
 * of one 32-byte line, from 32-byte aligned buffers. Requests go to the ARQ
 * high-priority queue, which runs each request at full length, in order
 * (libogc2's arqueue.c is the same as libogc-rice's here). [confirmed] */
#define GBP_LINE                 32u
#define GBP_ARQ_CHUNK            0x3C0u     /* ARQ_SetChunkSize; no effect on the high queue */

/* ---- Registers [confirmed; confirmed-hw] ------------------------------
 * The register index is bits 20-23 of the offset; each register answers
 * anywhere in its 1 MB window. A 64-byte transfer that starts on the last
 * line of one window reaches two registers at once. */
#define GBP_REG(index)           ((unsigned)(index) << 20)
#define GBP_REG_INDEX(offset)    (((offset) >> 20) & 0xFu)
#define GBP_REG_LAST_LINE(index) (GBP_REG((index) + 1) - GBP_LINE)

#define GBP_IDX_TEST             0x0u       /* presence: reads back the complement */
#define GBP_IDX_VIDEO            0x1u       /* one video chunk */
#define GBP_IDX_CONTROL          0x4u       /* power, cartridge, link control */
#define GBP_IDX_SIOCTL           0x5u       /* link tunnel control */
#define GBP_IDX_AUDIO            0x8u       /* one audio block */
#define GBP_IDX_SIODATA          0x9u       /* link tunnel data, one 32-bit word */
#define GBP_IDX_KEYPAD           0xCu       /* GBA keys */
#define GBP_IDX_IRQ              0xDu       /* interrupt status / acknowledge */

#define GBP_REG_TEST             GBP_REG(GBP_IDX_TEST)
#define GBP_FIFO_VIDEO           GBP_REG(GBP_IDX_VIDEO)
#define GBP_REG_CONTROL          GBP_REG(GBP_IDX_CONTROL)            /* 0x400000 */
#define GBP_REG_CONTROL_SIOCTL   GBP_REG_LAST_LINE(GBP_IDX_CONTROL)  /* 0x4FFFE0: CONTROL, then SIOCTL */
#define GBP_FIFO_AUDIO           GBP_REG(GBP_IDX_AUDIO)
#define GBP_REG_SIODATA          GBP_REG(GBP_IDX_SIODATA)
#define GBP_REG_KEYPAD           GBP_REG(GBP_IDX_KEYPAD)             /* 0xC00000 */
#define GBP_REG_KEYPAD_IRQ       GBP_REG_LAST_LINE(GBP_IDX_KEYPAD)   /* 0xCFFFE0: KEYPAD, then IRQ */
#define GBP_REG_IRQ              GBP_REG(GBP_IDX_IRQ)                /* 0xD00000 */

#define GBP_VIDEO_CHUNK_SIZE     0xF00u     /* [confirmed] */
#define GBP_AUDIO_BLOCK_SIZE     0x1000u    /* [confirmed] */

/* ---- Detection [confirmed] -------------------------------------------- */
/* Write v, expect ~v; write ~v back, expect v. For v = 0xC3, then 0xFF. */
#define GBP_PROBE_VALUE_1        0xC3u
#define GBP_PROBE_VALUE_2        0xFFu

/* DSP AR_SIZE register 0xCC005012 after detection: expansion size code 3
 * ("16 MB expansion", bits 3-5), so the ARAM controller forwards DMA above
 * internal ARAM to the Hi-Speed Port. [confirmed write; purpose likely.
 * Hardware: DMA also works with code 0, but CONTROL and IRQ reads differ,
 * so keep the write.] */
#define GBP_DSP_ARSIZE_INDEX     9          /* 0xCC005000 + 2 * 9 */
#define GBP_DSP_ARSIZE_MASK      0xFFC7u
#define GBP_DSP_ARSIZE_SET       0x0018u

/* ---- Interrupt [confirmed] -------------------------------------------- */
/* PI interrupt 26 (IRQ_PI_HSP); acknowledged by writing 0x2000 (write 1 to
 * clear) to the PI interrupt cause register. The device only interrupts
 * after its IRQ register has been re-armed (written 0) once, so the first
 * service pass runs without waiting. [confirmed; confirmed-hw] */
#define GBP_PI_INTSR             0xCC003000u
#define GBP_PI_HSP_ACK           0x2000u

/* ---- IRQ register (16-bit) -------------------------------------------- */
#define GBP_IRQ_LINK             0x0001u    /* [likely name] not used */
#define GBP_IRQ_GAMEPAK          0x0004u    /* Game Pak event [likely name] only counted */
#define GBP_IRQ_SLEEP            0x0010u    /* the GBA entered stop mode [likely] */
#define GBP_IRQ_LINK_RX          0x0040u    /* link word received [confirmed] */
#define GBP_IRQ_VIDEO            0x0100u    /* video chunk ready [confirmed] */
#define GBP_IRQ_AUDIO            0x0400u    /* audio block ready [confirmed] */
#define GBP_IRQ_SOURCE_MASK      0x0AAAu    /* odd bits: 1 = source masked; always written 0 [confirmed-hw] */
#define GBP_IRQ_ACK              0x8000u    /* OR'd into the acknowledge, cleared by the re-arm [confirmed] */
/* Acknowledge = the sources serviced | GBP_IRQ_ACK (write 1 to clear); then
 * re-arm by writing 0. A source left unacknowledged stays pending. */

/* After GBP_IRQ_SLEEP: two KEYPAD lines, L+R+Select then L+R, the GBA wake
 * combination. [confirmed values; meaning likely] */
#define GBP_WAKE_KEYS_1          0x0304u
#define GBP_WAKE_KEYS_2          0x0300u

/* ---- CONTROL (index 4) ------------------------------------------------ */
#define GBP_CTRL_GB_MODE         0x01u      /* GB/GBC Game Pak; valid 0.2-1.1 ms after power-on [confirmed; hw] */
#define GBP_CTRL_CART            0x02u      /* Game Pak present [confirmed; hw] */
#define GBP_CTRL_POWER_MASK      0x0Cu      /* supply bits, both set = on [confirmed use] */
#define GBP_CTRL_IRQ_MASK        0x10u      /* 1 = device interrupt masked [likely] */
#define GBP_CTRL_LINK_PORT       0x40u      /* accessory on the link port: blocks the tunnel [confirmed use; meaning guess] */
#define GBP_CTRL_LINK_BLOCKED    0x80u      /* written 1 while the tunnel is blocked or idle [confirmed write] */
/* SIOCTL (index 5): written back as read, | this in a pass that wrote a
 * SIODATA word (a start strobe). [confirmed write; meaning guess] */
#define GBP_SIOCTL_START         0x80u

/* Power: read CONTROL at GBP_REG_CONTROL, then write. [confirmed] */
#define GBP_POWER_ON(v)          (((v) & 0xE7u) | 0x0Cu)  /* supply on, device IRQ unmasked */
#define GBP_POWER_OFF(v)         (((v) & 0xE3u) | 0x10u)  /* supply off, device IRQ masked */
/* The shortest time the power stays off, whatever cut it. [Start-up Disc:
 * more than 1000 ms] */
#ifndef GBP_RESET_OFF_MS
#define GBP_RESET_OFF_MS         1000u
#endif
/* A cartridge that was just put in gets power once it has been there for this
 * long without a break. [Start-up Disc: 61 ticks of 5 ms] */
#define GBP_CART_SETTLE_MS       305u
/* For the cartridge watch (gbp_config_t.cart_watch), a cartridge is in once
 * the bit has been set for this long without a break, and out once it has been
 * clear for this long. Shorter changes are only counted: contacts bounce, and
 * some cartridges may use the line behind GBP_CTRL_CART for interrupts.
 * [our choice] */
#define GBP_CART_STEADY_MS       20u
#define GBP_CART_OUT_MS          500u
/* A change cuts the power. If the bit goes back sooner than this after the
 * cut, and stays that way, no hand did that, and the watch gives up.
 * [our choice] */
#define GBP_CART_BACK_MS         500u       /* set again after "out" */
#define GBP_CART_GONE_MS         100u       /* clear again after "in" */
/* It also gives up if the bit still reads differently this long after power-on
 * than it did before: it follows the power then. An empty slot is watched only
 * from this moment on. [our choice] */
#define GBP_CART_START_MS        2000u

/* ---- KEYPAD (16-bit, 1 = pressed) [confirmed; confirmed-hw] ----------- */
/* GBA KEYINPUT order, except that L and R are swapped (L = bit 8). */
#define GBP_KEY_A                0x0001u
#define GBP_KEY_B                0x0002u
#define GBP_KEY_SELECT           0x0004u
#define GBP_KEY_START            0x0008u
#define GBP_KEY_RIGHT            0x0010u
#define GBP_KEY_LEFT             0x0020u
#define GBP_KEY_UP               0x0040u
#define GBP_KEY_DOWN             0x0080u
#define GBP_KEY_L                0x0100u
#define GBP_KEY_R                0x0200u
#define GBP_KEY_MASK             0x03FFu

/* ---- Majority decoding [confirmed] ------------------------------------
 * Writes replicate the value over a line (byte: 32 copies; halfword: hi lo
 * x16; word: big-endian x8). Reads come back byte-doubled (hh hh ll ll) and
 * byte 0 of a line is unreliable, so every read is voted. */
/* Byte registers: 32 samples, bit set if >= 17 (strict majority). */
#define GBP_VOTE8_SAMPLES        32u
#define GBP_VOTE8_THRESHOLD      17u
/* Halfword (IRQ): high byte from bytes 1 mod 4, low byte from bytes 3 mod 4,
 * 8 samples each, bit set if >= 5. */
#define GBP_VOTE16_HI_LANE       1u
#define GBP_VOTE16_LO_LANE       3u
#define GBP_VOTE16_STRIDE        4u
#define GBP_VOTE16_THRESHOLD     5u
/* Word (SIODATA): byte k (MSB first) from bytes 2k+1 + 8j, j = 0..3, 4
 * samples each, bit set if >= 3. */
#define GBP_VOTE32_STRIDE        8u
#define GBP_VOTE32_THRESHOLD     3u

/* ---- Video [confirmed; confirmed-hw] ---------------------------------- */
#define GBP_WIDTH                240u
#define GBP_HEIGHT               160u
#define GBP_CHUNK_LINES          4u
#define GBP_CHUNKS_PER_FRAME     (GBP_HEIGHT / GBP_CHUNK_LINES)   /* 40 */
#define GBP_CHUNK_PIXELS         (GBP_WIDTH * GBP_CHUNK_LINES)    /* 960, line after line */
/* One 32-bit word per pixel, byte-doubled; bytes 1 and 3 are the reliable
 * copies: pixel = byte1 << 8 | byte3. */
#define GBP_PIXEL_HI_BYTE        1u
#define GBP_PIXEL_LO_BYTE        3u
/* RGB555 with red in bits 10-14: the same order as GX RGB5A3, so no swap.
 * Set to 1 only if a colour-bar test (T7) shows red and blue swapped. */
#ifndef GBP_PIXEL_SWAP_RB
#define GBP_PIXEL_SWAP_RB        0
#endif
#define GBP_PIXEL_COLOUR_MASK    0x7FFFu
/* Frame start: bit 15 of pixel (0,0) of chunk 0, on no other pixel. GBI
 * tests bit 7 of bytes 0 and 1 of the first word (0x80800000); byte 0 is the
 * unreliable copy, so by default only byte 1 is tested, as the Start-up Disc
 * does. */
#ifndef GBP_FRAME_START_MASK
#define GBP_FRAME_START_MASK     0x00800000u
#endif

/* GB/GBC picture inside the GBA frame. GBI masks L and R in GB mode, so
 * the GBA's stretch toggle never runs and the picture stays here. [likely
 * geometry; confirmed that GBI assumes it] */
#define GBP_GB_WIDTH             160u
#define GBP_GB_HEIGHT            144u
#define GBP_GB_X                 ((GBP_WIDTH - GBP_GB_WIDTH) / 2)     /* 40 */
#define GBP_GB_Y                 ((GBP_HEIGHT - GBP_GB_HEIGHT) / 2)   /* 8 */

/* ---- Audio ------------------------------------------------------------ */
/* A block is 4096 GBA cycles: 512 groups of 8 bytes, byte j of each group
 * being one PWM bit per cycle of stream j. [confirmed size; likely layout]
 * Streams 1/3 and 5/7 are identical copies; even streams carry extra bits.
 * GBI uses stream 3 as left, 7 as right. [confirmed choice; which side is
 * physically left is likely] */
#define GBP_AUDIO_GROUP          8u
#define GBP_AUDIO_LEFT_STREAM    3u
#define GBP_AUDIO_RIGHT_STREAM   7u
#define GBP_AUDIO_FRAMES         16u        /* stereo frames out per block: 65536 Hz */
/* Boxcar window in GBA cycles. GBI: 512 in GBA mode (one 9-bit PWM period at
 * 32768 Hz; each value is output twice), 256 in GB mode. Hardware data
 * suggests 256 is exact in both. [confirmed GBI; test both, T9] */
#define GBP_AUDIO_WINDOW_GBA     512u
#define GBP_AUDIO_WINDOW_GB      256u
/* 4096 blocks/s: 2^24 Hz GBA clock, one PWM bit per clock. [confirmed-hw] */
#define GBP_AUDIO_BLOCK_HZ       4096.0
#define GBP_AUDIO_RATE           65536.0

/* GBA frame rate: 2^24 / 280896. */
#define GBP_FRAME_HZ             (16777216.0 / 280896.0)

/* ---- Link tunnel protocol words (GBA side) [confirmed] ----------------
 * The rumble greeting is gbp_rumble.c's. The words after it hold a command
 * number (bits 28-31), data (4-27) and a check digit (0-3): the XOR of the
 * other seven hex digits. [Start-up Disc] */
#define GBP_RUMBLE_POLL          0x30000003u
#define GBP_RUMBLE_REPLY         0x4u       /* the answer's command number */
/* The answer's data: two bits for each controller port, port 1's (here 0)
 * lowest. The upper 16 bits are ignored. [Start-up Disc] GBATEK only has port
 * 1's words: 40000004, 40000015 and 40000026. */
#define GBP_RUMBLE_MOTOR(word, port) ((word) >> (4 + 2 * (port)) & 3u)
/* Not in the order of gbp_motor_t. */
#define GBP_RUMBLE_MOTOR_STOP    0u
#define GBP_RUMBLE_MOTOR_HARD    1u         /* hard stop */
#define GBP_RUMBLE_MOTOR_ON      2u
#define GBP_RUMBLE_MOTOR_KEEP    3u         /* no command: it stays as it was */
/* Multiboot length word: (length rounded up to 16) / 4 - 100. */
#define GBP_MULTIBOOT_LENGTH_WORD(len) ((((len) + 15u) & ~15u) / 4u - 100u)

#endif /* GBP_REGS_H */
