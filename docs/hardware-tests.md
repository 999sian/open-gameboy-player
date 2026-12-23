# Hardware test checklist

Earlier builds have run on a real Game Boy Player, but these checks haven't been
worked through one by one. Each step depends on the ones before it; within that
order, the riskiest unknowns come first.

Record for every session: the console model, the Game Boy Player revision,
the loader used (Swiss, SD Media Launcher, PicoBoot, GC Loader, Start-up
Disc), the cartridge, and the Open GameBoy Player commit.

Where a test needs raw data, log whole 32-byte lines, not only decoded
values, and write the log to the memory card or SD card **after** the
session, never from the service thread: one synchronous SD write during a
session loses about 100 audio blocks.

The in-game menu (X) shows two status lines: what the GBA is running and
whether it is powered; then the measured frame rate, audio rate, interrupts
per second, CONTROL before power-on and now, and the number of sleeps
answered.

| # | Test | How | Pass | Risk it covers |
|---|---|---|---|---|
| T1 | **Detection**, without and then with a Game Boy Player | Boot `open-gameboy-player.dol`. The "not found" screen shows how long the check took and why it failed; the `OGBP_PROBE_SELFTEST` build also shows whether ARAM survived | No GBP: "no echo" in microseconds, ARAM intact. GBP: goes straight to the game | ARAM base and Hi-Speed Port routing under libogc2 |
| T2 | **Expansion code and CONTROL** | Menu: `ctl XX>YY` is CONTROL before power-on, then now | `90` without a cartridge, `92` with one; after power-on bits 2-3 set, bit 4 clear (e.g. `8E`, `8F` with a GB cartridge) | the ARAM expansion-size write (code 3) |
| T3 | **Power-on and the first pass** | Start a session; check that the picture appears | The first audio source about 0.1 s after power-on; CONTROL bit 0 settles about 1 ms after it | power sequence; IRQ register protocol; the first-pass re-arm |
| T4 | **Interrupt delivery** | Menu: irq/s | About 6500 a second, steady for 60 s, no stall | libogc2 IRQ 26, semaphore and thread priority; ARQ high queue |
| T5 | **Audio drain** | Menu: Hz | 65536 ± 16 (4096 blocks a second) for 60 s | service latency, the main risk for audio |
| T6 | **Video framing** | Menu: fps; resyncs stay at 0 after the first frame | About 59.73 fps; 40 chunks between frame starts | frame-start marker (byte 1 test) |
| T7 | **Picture** | GBA BIOS logo, then a colour-bar ROM | White field; red where red belongs | red/blue order (`GBP_PIXEL_SWAP_RB`); the opaque bit |
| T8 | **Keys** | A key-tester ROM; press each button | A B Select Start Right Left Up Down, and L = bit 8, R = bit 9 | KEYPAD L/R order |
| T9 | **Audio decode** | Settings → Sound decoder: Auto, 256 and 512, on a GBA game and on a GB game. Settings → Swap left/right if the sides are reversed | A clean tone at the right pitch; no drift over 10 minutes | stream choice (3/7); the GBA-mode window; the pitch loop |
| T10 | **GB mode** | A DMG and a CGB cartridge | "Game Boy Game Pak"; 160x144 picture at (40, 8); L/R do nothing | GB geometry; L/R masking |
| T11 | **Power cycle / cartridge swap** | Hold the console's Reset button, swap the cartridge, release. Also tap B+X+Start | The GBA cold-boots with the new cartridge; no hang | teardown order (interrupt masked before touching the device) |
| T12 | **Sleep** | A GBA game with a sleep feature | Menu: "sleep 1"; the game wakes at once | status bit 4 meaning; the 0x0304/0x0300 wake write |
| T13 | **Link tunnel** | Not driven by Open GameBoy Player yet (libgbp has `gbp_link_send`/`on_link`). Needs GBP-logo detection, then the rumble handshake | — | link word layout; CONTROL bit 7 / SIOCTL bit 7 handshake |
| T14 | **Exit and relaunch** with the GBA left running (`gbp_detach`) | Exit, start Open GameBoy Player again | Record whether the game resumes or the GBA reboots | power-edge semantics |

## If something fails

- **T1 finds nothing with a GBP attached:** check that no ARAM expansion
  reports itself (the probe refuses to run with one). Note the probe result
  shown under "No Game Boy Player found".
- **T3/T4, no picture or 0 irq/s:** the re-arm and acknowledge protocol, or
  libogc2's IRQ masking. As a fallback, libgbp still runs a pass every 2 ms
  without interrupts; irq/s then shows the pass rate. Audio cannot keep up
  that way, but the picture should appear.
- **T7 colours wrong:** rebuild with `GBP_CFLAGS=-DGBP_PIXEL_SWAP_RB=1`.
- **T6 resyncs keep climbing:** try `GBP_CFLAGS=-DGBP_FRAME_START_MASK=0x80800000u`.
- **T9 buzz or wrong pitch:** compare the 256 and 512 windows, and log a few
  raw audio blocks for the decoder.

## Dolphin

Recent Dolphin builds emulate a Game Boy Player through mGBA. It is useful
before T1 as a smoke test, but its audio byte layout and interrupt model
differ from the hardware: do not tune the audio decoder or the acknowledge
logic against it. Use a separate Dolphin user directory, with a GBA BIOS
file in `<userdir>/GBA/gba_bios.bin` (a stand-in that just jumps to the
cartridge at 0x08000000 is enough for homebrew; never a copied BIOS), then:

```sh
dolphin-emu -u <userdir> -C Dolphin.Core.HSPDevice=2 \
  -C Dolphin.GBA.GBPlayerRom=<homebrew.gba> -e open-gameboy-player.dol
```

(`HSPDevice=1` is the ARAM expansion, which the probe must refuse.) On
Dolphin 2609 this showed the picture, 59.72 fps, 65536 Hz audio, about 4100
interrupts a second (fewer than hardware's 6500: Dolphin's model), CONTROL
`03` before power-on (hardware: `90`/`92`), and the GBA's R on the
GameCube's R. For day-to-day work, the simulated Game Boy Player
(`GBP_CFLAGS=-DGBP_SIMULATE=1` or `2`) runs the real service loop against a
register-level model.
