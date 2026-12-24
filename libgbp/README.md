# libgbp

Game Boy Player driver for the GameCube (devkitPPC + libogc2): detection,
the Hi-Speed Port service loop, video and audio capture, keys, power and
sleep, and the link tunnel. It has no dependency on any video pipeline.

```sh
make            # lib/libgbp.a
make test       # host unit tests (majority votes, chunk unpack/checksum/tiling, PWM audio, interpolation timing)
```

| Header | What |
|---|---|
| `gbp/gbp.h` | the driver: `gbp_probe`, `gbp_start` with frame/audio/link callbacks, `gbp_set_keys`, `gbp_set_power`, `gbp_reset`, `gbp_get_state`, `gbp_get_control`, `gbp_get_stats` |
| `gbp/gbp_codec.h` | pure bus encoding/decoding, host-testable |
| `gbp/gbp_interp.h` | frame timing for temporal interpolation, host-testable |
| `gbp/gbp_regs.h` | every bus constant, each tagged confirmed / confirmed-hw / likely / guess |

How it works, briefly:

- Registers are 32-byte lines at `AR_GetInternalSize() + (index << 20)`,
  written replicated and read back by majority vote (byte 0 of a read is
  unreliable and is always outvoted).
- One service pass per Hi-Speed Port interrupt (about 6500 a second): read
  the IRQ register; queue the audio, video and link reads; answer a sleep
  with the wake keys; write the keys and the acknowledge; read and write
  back CONTROL and SIOCTL; assemble the frame; re-arm. All transfers use the
  ARQ high-priority queue, which runs them whole and in order. Audio is
  decoded in the DMA completion callback.
- The service thread runs at `LWP_PRIO_TIME_CRITICAL` with no time slicing.
  Callbacks run on it: keep them short, and never do file I/O there.
- Once off, the GBA stays off for at least a second, and until the contacts of
  a cartridge that was just put in have settled. `gbp_get_state` tells why it
  is off.
- With `cart_watch`, which is off by default, taking the cartridge out or
  putting one into an empty slot cuts the power, and the GBA starts again by
  itself when a cartridge is in. If the cartridge signal follows the power, or
  goes back right after such a cut, the driver stops watching it until the
  next `gbp_start`, so a cartridge that only seems to come out can still be
  played. The rules are in `src/gbp_power.c`.

Frames are 240x160 RGB555 with red in the high bits. The driver unpacks
each four-row chunk and computes its checksum in one pass. The 40 sums
can detect changes between captures. `gbp_tile_rgb5a3` writes a GX RGB5A3
texture, swapping red and blue if your pipeline expects the GBA's BGR order.
In GB mode the GBA draws the 160x144 Game Boy picture at (40, 8);
`GBP_GB_X/Y/WIDTH/HEIGHT` give the crop. L and R are masked in GB mode, so
the GBA's stretch toggle never runs (`gb_lr` passes them).

Audio is interleaved stereo s16 at nominally 65536 Hz; measure the real rate
with `gbp_get_stats` and match the output pitch to it. The decoder window
(512 cycles in GBA mode, 256 in GB mode) and the PWM streams (3 and
7) can be changed live with `gbp_set_audio`.

## Testing without a Game Boy Player

`make GBP_CFLAGS=-DGBP_SIMULATE=2` (1: GBA mode) replaces the ARQ bus with a
simulated Game Boy Player at the register level (`src/gbp_sim.c`): the real
service loop, votes, frame assembly and audio decoding all run, so Dolphin
shows a test pattern. The D-pad moves a square, A plays a tone, and holding
B for two seconds puts the GBA to sleep until the driver sends the wake
combination. Holding Select for two seconds takes the cartridge out for three.
Clean the build first when switching.

Recent Dolphin builds emulate a Game Boy Player through mGBA. That is a
smoke test only: its audio byte layout and interrupt model are known to
differ from the hardware, so never tune the decoder or the acknowledge logic
against it.

## What is unverified

Earlier builds have run on a real Game Boy Player, but the checks in
[`docs/hardware-tests.md`](../docs/hardware-tests.md) haven't been worked through. The switches most likely to need a change are build-time,
so they can be tried with `make GBP_CFLAGS=-D...`:

- `GBP_PIXEL_SWAP_RB=1`: if red and blue come out swapped (notes: RGB, red high).
- `GBP_FRAME_START_MASK=0x80800000u`: the stricter frame-start test (both copies), if
  byte 1 alone gives false starts.
- `GBP_RESET_OFF_MS`: the shortest time the power stays off (1000).

At run time: the audio window and streams (`gbp_set_audio`), and the cartridge
watch (`gbp_set_cart_watch`). Nobody has measured the cartridge signal yet.
`gbp_get_stats` tells how steady it is, with the watch on or off: how often it
went away during play (`cart_drops`), for how long at most (`cart_drop_us`),
and how many passes reported a cartridge interrupt (`cart_irqs`).
