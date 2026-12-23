/*
 * SameBoy GC: the link-cable protocol between the GameCube and the GBA
 * controller program in this directory. Shared by both sides.
 *
 * Copyright (c) 2026 SameBoy GC contributors. MIT licence, see gba/LICENSE.
 *
 * Everything runs over the GBA's JOY Bus registers, which the GameCube
 * reaches with the standard SI commands: 0x00 status, 0xFF reset,
 * 0x14 read (JOY_TRANS) and 0x15 write (JOY_RECV). The status reply's
 * third byte, and the read reply's fifth, is the GBA's JOYSTAT.
 *
 * - JOYSTAT bits 4-5 (the free "general purpose" flags) say who is
 *   listening: the GBA BIOS sets 0x10 while it waits for a multiboot
 *   image, the controller program sets 0x20.
 * - The GBA keeps JOY_TRANS = SBGC_LINK_MAGIC << 16 | keys, where keys is
 *   KEYINPUT inverted (bit set = pressed). The GameCube reads it once per
 *   frame.
 * - The GameCube writes JOY_RECV = SBGC_LINK_MAGIC << 16 | player (1-4)
 *   now and then, which the GBA shows on its screen.
 */

#ifndef SBGC_GBA_LINK_H
#define SBGC_GBA_LINK_H

#define SBGC_LINK_MAGIC         0x5342u /* "SB" */

#define SBGC_LINK_JOYSTAT_MASK  0x30
#define SBGC_LINK_JOYSTAT_BIOS  0x10
#define SBGC_LINK_JOYSTAT_READY 0x20

/* KEYINPUT bits. */
#define SBGC_LINK_KEY_A      0x0001
#define SBGC_LINK_KEY_B      0x0002
#define SBGC_LINK_KEY_SELECT 0x0004
#define SBGC_LINK_KEY_START  0x0008
#define SBGC_LINK_KEY_RIGHT  0x0010
#define SBGC_LINK_KEY_LEFT   0x0020
#define SBGC_LINK_KEY_UP     0x0040
#define SBGC_LINK_KEY_DOWN   0x0080
#define SBGC_LINK_KEY_R      0x0100
#define SBGC_LINK_KEY_L      0x0200
#define SBGC_LINK_KEY_ALL    0x03FF

#endif /* SBGC_GBA_LINK_H */
