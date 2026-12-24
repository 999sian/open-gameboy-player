/*
 * SameBoy GC: GBA controller program. The GameCube multiboots this onto a
 * GBA on the link cable; it then reports the GBA's buttons over the JOY Bus
 * (see link.h) and shows which player it is.
 *
 * Copyright (c) 2026 SameBoy GC contributors. MIT licence, see gba/LICENSE.
 *
 * Moved into Open GameBoy Player's shared frontend; the title line and the
 * menu line are GBA_TITLE and GBA_MENU, set by the program that embeds it
 * (Makefile TITLE= and MENU=).
 */

#include <stdint.h>
#include "link.h"
#include "font8x8.h"

#define REG16(a) (*(volatile uint16_t *)(a))
#define REG32(a) (*(volatile uint32_t *)(a))

#define REG_DISPCNT   REG16(0x04000000)
#define REG_DISPSTAT  REG16(0x04000004)
#define REG_VCOUNT    REG16(0x04000006)
#define REG_BG0CNT    REG16(0x04000008)
#define REG_SOUNDCNT_X REG16(0x04000084)
#define REG_KEYINPUT  REG16(0x04000130)
#define REG_RCNT      REG16(0x04000134)
#define REG_JOYCNT    REG16(0x04000140)
#define REG_JOY_RECV  REG32(0x04000150)
#define REG_JOY_TRANS REG32(0x04000154)
#define REG_JOYSTAT   REG16(0x04000158)
#define REG_IE        REG16(0x04000200)
#define REG_IF        REG16(0x04000202)

#define IRQ_VBLANK 0x0001
#define IRQ_SERIAL 0x0080

#define JOYCNT_RESET 0x0001
#define JOYCNT_RECV  0x0002
#define JOYCNT_SEND  0x0004
#define JOYCNT_IRQ   0x0040
#define JOYSTAT_RECV 0x0002

#define BG_PALETTE ((volatile uint16_t *)0x05000000)
#define CHARBLOCK0 ((volatile uint16_t *)0x06000000)
#define MAP        ((volatile uint16_t *)0x0600F800) /* screen block 31 */

#define RGB(r, g, b) ((r) | (g) << 5 | (b) << 10)

enum { PAL_TEXT, PAL_TITLE, PAL_DIM, PAL_LIT }; /* 16-colour palette rows */

/* No interrupt handler is installed (IME stays 0): Halt still wakes when
 * IE & IF is non-zero, which is all this needs. */
static inline void halt(void)
{
	__asm__ volatile ("swi 0x02" ::: "r0", "r1", "r2", "r3", "memory");
}

static void put_text(int x, int y, int pal, const char *s)
{
	volatile uint16_t *p = &MAP[y * 32 + x];
	for (; *s; s++)
		*p++ = (uint16_t)((*s - 0x20 + 1) | pal << 12); /* tile 0 is blank */
}

static void clear_line(int y)
{
	for (int x = 0; x < 30; x++)
		MAP[y * 32 + x] = 0;
}

static void load_font(void)
{
	/* 4bpp tiles: each row is 4 bytes, low nibble = left pixel. Colour 1. */
	for (int t = 0; t < 95; t++) {
		volatile uint16_t *tile = &CHARBLOCK0[(t + 1) * 16];
		for (int y = 0; y < 8; y++) {
			uint8_t bits = font8x8[t][y];
			uint32_t row = 0;
			for (int x = 0; x < 8; x++)
				if (bits & 1 << x) row |= 1u << (x * 4);
			tile[y * 2]     = (uint16_t)row;
			tile[y * 2 + 1] = (uint16_t)(row >> 16);
		}
	}
	for (int i = 0; i < 16; i++)
		CHARBLOCK0[i] = 0;
}

static const struct { uint16_t key; uint8_t x, y; const char *label; } key_labels[] = {
	{ SBGC_LINK_KEY_L,      2, 15, "L" },
	{ SBGC_LINK_KEY_UP,     6, 14, "Up" },
	{ SBGC_LINK_KEY_LEFT,   2, 16, "Left" },
	{ SBGC_LINK_KEY_RIGHT,  7, 16, "Right" },
	{ SBGC_LINK_KEY_DOWN,   5, 17, "Down" },
	{ SBGC_LINK_KEY_SELECT, 13, 17, "Select" },
	{ SBGC_LINK_KEY_START,  13, 15, "Start" },
	{ SBGC_LINK_KEY_B,      21, 16, "B" },
	{ SBGC_LINK_KEY_A,      24, 15, "A" },
	{ SBGC_LINK_KEY_R,      27, 15, "R" },
};

static void draw_static(void)
{
	put_text(1, 1, PAL_TITLE, GBA_TITLE);
	put_text(1, 7, PAL_DIM, "A, B, Start, Select, D-pad:");
	put_text(1, 8, PAL_DIM, " the Game Boy buttons");
	put_text(1, 10, PAL_DIM, GBA_MENU);
	put_text(1, 11, PAL_DIM, "L / R: page up / down");
}

static void draw_status(unsigned player, int connected, unsigned keys)
{
	static unsigned shown_player = ~0u, shown_keys = ~0u;
	static int shown_connected = -1;

	if (player != shown_player) {
		char digit[2] = { player >= 1 && player <= 4 ? (char)('0' + player) : '?', 0 };
		put_text(1, 3, PAL_TEXT, "Player");
		put_text(8, 3, PAL_TEXT, digit);
		shown_player = player;
	}

	if (connected != shown_connected) {
		clear_line(4);
		put_text(1, 4, connected ? PAL_TEXT : PAL_DIM,
		         connected ? "Connected" : "Waiting for the GameCube...");
		shown_connected = connected;
	}

	if (keys != shown_keys) {
		for (unsigned i = 0; i < sizeof key_labels / sizeof key_labels[0]; i++)
			put_text(key_labels[i].x, key_labels[i].y,
			         keys & key_labels[i].key ? PAL_LIT : PAL_DIM, key_labels[i].label);
		shown_keys = keys;
	}
}

int main(void)
{
	REG_DISPCNT = 0x0080; /* forced blank while VRAM is set up */
	REG_SOUNDCNT_X = 0;

	BG_PALETTE[PAL_TEXT * 16 + 0] = RGB(2, 3, 6);
	BG_PALETTE[PAL_TEXT * 16 + 1] = RGB(31, 31, 31);
	BG_PALETTE[PAL_TITLE * 16 + 1] = RGB(31, 25, 8);
	BG_PALETTE[PAL_DIM * 16 + 1] = RGB(16, 18, 22);
	BG_PALETTE[PAL_LIT * 16 + 1] = RGB(8, 31, 12);

	load_font();
	for (int i = 0; i < 32 * 32; i++)
		MAP[i] = 0;
	draw_static();
	draw_status(0, 0, 0);

	REG_BG0CNT = 0x1F00; /* charblock 0, screen block 31, 4bpp, 256x256 */
	REG_DISPCNT = 0x0100; /* mode 0, BG0 */

	/* Stay in JOY Bus mode, as the BIOS left it, and say we're running. */
	REG_RCNT = 0xC000;
	REG_JOYCNT = JOYCNT_RESET | JOYCNT_RECV | JOYCNT_SEND | JOYCNT_IRQ;
	REG_JOYSTAT = SBGC_LINK_JOYSTAT_READY;

	REG_DISPSTAT = 0x0008; /* V-blank IRQ (wakes Halt) */
	REG_IE = IRQ_VBLANK | IRQ_SERIAL;

	unsigned player = 0, sent = ~0u, idle_frames = 60;

	for (;;) {
		uint16_t irqs = REG_IF;
		REG_IF = irqs; /* write 1 to clear */

		/* Keep JOY_TRANS current; the GameCube reads it each frame. */
		unsigned keys = ~REG_KEYINPUT & SBGC_LINK_KEY_ALL;
		if (keys != sent) {
			REG_JOY_TRANS = (uint32_t)SBGC_LINK_MAGIC << 16 | keys;
			sent = keys;
		}

		uint16_t joycnt = REG_JOYCNT;
		if (joycnt & JOYCNT_SEND)
			idle_frames = 0;
		if (REG_JOYSTAT & JOYSTAT_RECV) {
			uint32_t v = REG_JOY_RECV;
			if (v >> 16 == SBGC_LINK_MAGIC)
				player = v & 0xFF;
		}
		/* Acknowledge (write 1 to clear) whatever happened. */
		if (joycnt & (JOYCNT_RESET | JOYCNT_RECV | JOYCNT_SEND))
			REG_JOYCNT = (joycnt & (JOYCNT_RESET | JOYCNT_RECV | JOYCNT_SEND)) | JOYCNT_IRQ;

		if (irqs & IRQ_VBLANK) {
			if (idle_frames < 60)
				idle_frames++;
			draw_status(player, idle_frames < 30, keys);
		}

		halt();
	}
}
